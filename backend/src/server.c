/*
 * server.c - minimal HTTP/1.1 server using Winsock2.
 *
 * Big picture for beginners:
 *   1. Open a TCP socket and listen on a port (8080 by default).
 *   2. For every visitor, start a small worker thread.
 *   3. Read one HTTP request, hand API requests to api.c, and serve
 *      everything else as a file from the public/ folder.
 *   4. Send one response and close the connection.
 */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "api.h"
#include "log.h"
#include "server.h"

#define SERVER_HEADER_LIMIT 32768u  /* largest accepted request header block */
#define SERVER_BODY_LIMIT 65536u    /* largest accepted request body */
#define SERVER_RECV_CHUNK 8192      /* bytes read from a socket at a time */
#define SERVER_RECV_TIMEOUT_MS 5000 /* a slow client is disconnected after 5s */
#define SERVER_MAX_FILE_SIZE (32 * 1024 * 1024)

/* ==========================================================================
 * Small helpers: sending data and building simple responses
 * ========================================================================== */

/* send() may send fewer bytes than asked, so keep calling it until done. */
static int send_all(SOCKET client, const char *data, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
        int n = send(client, data + sent, (int)(len - sent), 0);
        if (n <= 0) {
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
}

static const char *status_text(int status)
{
    switch (status) {
    case 200: return "OK";
    case 201: return "Created";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 413: return "Payload Too Large";
    case 414: return "URI Too Long";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    default:  return "OK";
    }
}

/*
 * Send a complete response. Every response gets a few safety headers:
 * - nosniff stops browsers guessing file types
 * - X-Frame-Options stops the site being embedded in another page
 * - Connection: close keeps this simple server easy to follow
 */
static void send_response(SOCKET client, int status, const char *content_type,
                          const char *extra_headers, const char *cache_control,
                          const char *body, size_t body_len, int send_body)
{
    char header[2048];
    int header_len;

    header_len = snprintf(header, sizeof(header),
                          "HTTP/1.1 %d %s\r\n"
                          "Content-Type: %s\r\n"
                          "Content-Length: %llu\r\n"
                          "Connection: close\r\n"
                          "X-Content-Type-Options: nosniff\r\n"
                          "X-Frame-Options: DENY\r\n"
                          "Referrer-Policy: no-referrer\r\n"
                          "Cache-Control: %s\r\n"
                          "%s"
                          "\r\n",
                          status, status_text(status), content_type,
                          (unsigned long long)body_len,
                          cache_control ? cache_control : "no-store",
                          extra_headers ? extra_headers : "");

    if (header_len <= 0 || (size_t)header_len >= sizeof(header)) {
        return;
    }
    if (send_all(client, header, (size_t)header_len) == 0 && send_body && body_len > 0) {
        send_all(client, body, body_len);
    }
}

/* A plain-text error for problems that happen before we reach the API. */
static void send_plain_error(SOCKET client, int status, const char *message,
                             const char *extra_headers)
{
    send_response(client, status, "text/plain; charset=utf-8", extra_headers,
                  "no-store", message, strlen(message), 1);
}

/* A JSON error for early failures such as an oversized order body. */
static void send_json_error(SOCKET client, int status, const char *message)
{
    char body[512];
    int len = snprintf(body, sizeof(body),
                       "{\"success\":false,\"error\":\"%s\"}", message);
    if (len < 0) {
        return;
    }
    send_response(client, status, "application/json; charset=utf-8", "", "no-store",
                  body, (size_t)len, 1);
}

/*
 * When we reject a large upload early, unread bytes can still be arriving.
 * Closing immediately can make Windows reset the connection before the client
 * reads our 413 reply. Draining a little data first keeps the reply readable.
 */
static void drain_and_close(SOCKET client)
{
    char sink[4096];
    size_t drained = 0;
    while (drained < 4u * 1024u * 1024u) {
        int n = recv(client, sink, (int)sizeof(sink), 0);
        if (n <= 0) {
            break;
        }
        drained += (size_t)n;
    }
    closesocket(client);
}

/* ==========================================================================
 * URL decoding and path safety
 * ========================================================================== */

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/*
 * Decode %XX escapes. Returns 0 on success, -1 for a bad escape, -2 when the
 * result does not fit, or -3 when the decoded text contains a NUL byte.
 * When plus_as_space is non-zero, '+' becomes a space (used for query values).
 */
static int url_decode(const char *src, char *dst, size_t dst_size, int plus_as_space)
{
    size_t out = 0;
    size_t i;

    for (i = 0; src[i] != '\0'; i++) {
        unsigned char ch;
        if (src[i] == '%') {
            int hi = hex_digit(src[i + 1]);
            int lo = (hi >= 0) ? hex_digit(src[i + 2]) : -1;
            if (hi < 0 || lo < 0) {
                return -1;
            }
            ch = (unsigned char)((hi << 4) | lo);
            i += 2;
        } else if (src[i] == '+' && plus_as_space) {
            ch = ' ';
        } else {
            ch = (unsigned char)src[i];
        }
        if (ch == 0) {
            return -3;
        }
        if (out + 1 >= dst_size) {
            return -2;
        }
        dst[out++] = (char)ch;
    }
    dst[out] = '\0';
    return 0;
}

/* ==========================================================================
 * Reading and parsing one HTTP request
 * ========================================================================== */

/* Find the CRLFCRLF that marks the end of the header block. */
static char *find_header_end(char *buffer, size_t len)
{
    size_t i;
    if (len < 4) {
        return NULL;
    }
    for (i = 0; i + 3 < len; i++) {
        if (buffer[i] == '\r' && buffer[i + 1] == '\n' &&
            buffer[i + 2] == '\r' && buffer[i + 3] == '\n') {
            return buffer + i;
        }
    }
    return NULL;
}

/* Remove leading/trailing spaces and tabs from a header value in place. */
static char *trim_whitespace(char *text)
{
    char *end;
    while (*text == ' ' || *text == '\t') {
        text++;
    }
    end = text + strlen(text);
    while (end > text && (end[-1] == ' ' || end[-1] == '\t')) {
        end--;
    }
    *end = '\0';
    return text;
}

/*
 * Parse the request line, headers and body. Returns 0 when a complete request
 * is ready, or an HTTP status code (400, 405, 413, 414, 431) on failure. When
 * returning 413 the caller should drain the socket after sending the reply.
 */
static int read_request(SOCKET client, HttpRequest *req, char **body_out,
                        int *should_drain)
{
    /* Header bytes plus at most one extra read chunk; relative to the stack,
       this is about 40 KB, which is safe for a worker thread. */
    char raw[SERVER_HEADER_LIMIT + SERVER_RECV_CHUNK + 1];
    size_t raw_len = 0;
    char *header_end = NULL;
    char *target;
    char *question;
    char *line;
    char *cursor;
    unsigned long content_length = 0;
    int have_content_length = 0;
    size_t header_bytes;
    size_t extra_len;
    char *body;
    size_t copied;
    int decode_result;

    memset(req, 0, sizeof(*req));
    *body_out = NULL;
    *should_drain = 0;

    /* ---- 1. Receive bytes until the blank line ending the headers ---- */
    while (header_end == NULL) {
        int n;
        if (raw_len > SERVER_HEADER_LIMIT) {
            return 431;
        }
        n = recv(client, raw + raw_len, SERVER_RECV_CHUNK, 0);
        if (n <= 0) {
            return raw_len == 0 ? 0 : 400; /* 0 = client went away quietly */
        }
        raw_len += (size_t)n;
        raw[raw_len] = '\0';
        header_end = find_header_end(raw, raw_len);
        if (header_end == NULL && raw_len > SERVER_HEADER_LIMIT) {
            return 431;
        }
    }

    header_bytes = (size_t)(header_end - raw) + 4;
    if (header_bytes > SERVER_HEADER_LIMIT) {
        return 431;
    }
    extra_len = raw_len - header_bytes;
    /* End the header text after the last header line's CRLF. header_end points
       at that CRLF (the first CR of CRLFCRLF), so we blank the next CR instead;
       this keeps the final header line intact for the loop below. */
    header_end[2] = '\0';

    /* ---- 2. Request line: METHOD SP target SP HTTP/1.x ---- */
    line = raw;
    cursor = strstr(line, "\r\n");
    if (cursor == NULL) {
        return 400;
    }
    *cursor = '\0';
    cursor += 2;

    {
        char *sp1 = strchr(line, ' ');
        char *sp2;
        char *version;

        if (sp1 == NULL) {
            return 400;
        }
        *sp1 = '\0';
        target = sp1 + 1;
        sp2 = strchr(target, ' ');
        if (sp2 == NULL) {
            return 400;
        }
        *sp2 = '\0';
        version = sp2 + 1;

        if (strcmp(version, "HTTP/1.1") != 0 && strcmp(version, "HTTP/1.0") != 0) {
            return 400;
        }
        /* Methods are short tokens such as GET, POST, DELETE or PATCH. We pass
           unknown methods up to the API/router so it can answer 405 with the
           correct Allow header for each endpoint. */
        if (strlen(line) == 0 || strlen(line) >= sizeof(req->method)) {
            return 400;
        }
        if (target[0] != '/') {
            return 400;
        }
        if (strlen(target) >= 1024) {
            return 414;
        }
        strcpy(req->method, line);
    }

    /* ---- 3. Headers (we only need Content-Length, but must parse lines) ---- */
    while (*cursor != '\0') {
        char *next = strstr(cursor, "\r\n");
        char *colon;
        if (next == NULL) {
            return 400;
        }
        *next = '\0';
        colon = strchr(cursor, ':');
        if (colon == NULL) {
            return 400;
        }
        *colon = '\0';
        {
            char *key = trim_whitespace(cursor);
            char *value = trim_whitespace(colon + 1);
            if (_strnicmp(key, "Content-Length", 15) == 0) {
                size_t i;
                unsigned long long parsed = 0;
                if (have_content_length) {
                    return 400; /* two Content-Length headers is suspicious */
                }
                if (*value == '\0') {
                    return 400;
                }
                for (i = 0; value[i] != '\0'; i++) {
                    if (value[i] < '0' || value[i] > '9') {
                        return 400;
                    }
                    parsed = parsed * 10 + (unsigned long long)(value[i] - '0');
                    if (parsed > 1000000000ULL) {
                        return 413; /* huge number: reject before reading */
                    }
                }
                if (parsed > SERVER_BODY_LIMIT) {
                    return 413;
                }
                content_length = (unsigned long)parsed;
                have_content_length = 1;
            }
        }
        cursor = next + 2;
    }

    /* ---- 4. Target (path + query) ---- */
    question = strchr(target, '?');
    if (question != NULL) {
        *question = '\0';
        question++;
        if (strlen(question) >= sizeof(req->query)) {
            return 414;
        }
        strcpy(req->query, question);
    }

    decode_result = url_decode(target, req->path, sizeof(req->path), 0);
    if (decode_result == -1 || decode_result == -3) {
        return 400;
    }
    if (decode_result == -2) {
        return 414;
    }

    /* ---- 5. Read the body promised by Content-Length ---- */
    body = (char *)malloc((size_t)content_length + 1);
    if (body == NULL) {
        return 500;
    }
    copied = extra_len < (size_t)content_length ? extra_len : (size_t)content_length;
    if (copied > 0) {
        memcpy(body, raw + header_bytes, copied);
    }
    while (copied < (size_t)content_length) {
        int n = recv(client, body + copied, (int)((size_t)content_length - copied), 0);
        if (n <= 0) {
            free(body);
            return 400;
        }
        copied += (size_t)n;
    }
    body[content_length] = '\0';

    req->body = body;
    req->body_len = (size_t)content_length;
    *body_out = body;
    return 0;
}

/* ==========================================================================
 * Static files (the public/ folder)
 * ========================================================================== */

static const char *mime_type_for(const char *path)
{
    const char *dot = strrchr(path, '.');
    if (dot == NULL) {
        return "application/octet-stream";
    }
    dot++;
    if (_stricmp(dot, "html") == 0 || _stricmp(dot, "htm") == 0) {
        return "text/html; charset=utf-8";
    }
    if (_stricmp(dot, "css") == 0) return "text/css; charset=utf-8";
    if (_stricmp(dot, "js") == 0) return "text/javascript; charset=utf-8";
    if (_stricmp(dot, "json") == 0) return "application/json; charset=utf-8";
    if (_stricmp(dot, "svg") == 0) return "image/svg+xml";
    if (_stricmp(dot, "png") == 0) return "image/png";
    if (_stricmp(dot, "jpg") == 0 || _stricmp(dot, "jpeg") == 0) return "image/jpeg";
    if (_stricmp(dot, "webp") == 0) return "image/webp";
    if (_stricmp(dot, "gif") == 0) return "image/gif";
    if (_stricmp(dot, "ico") == 0) return "image/x-icon";
    if (_stricmp(dot, "woff2") == 0) return "font/woff2";
    if (_stricmp(dot, "woff") == 0) return "font/woff";
    if (_stricmp(dot, "txt") == 0) return "text/plain; charset=utf-8";
    if (_stricmp(dot, "md") == 0) return "text/plain; charset=utf-8";
    return "application/octet-stream";
}

static void serve_static(SOCKET client, const HttpRequest *req)
{
    char path_used[600];
    char full_path[720];
    const char *mime;
    const char *cache;
    struct _stat64 info;
    FILE *file;
    char *data;
    size_t size;
    int send_body;

    if (strcmp(req->method, "GET") != 0 && strcmp(req->method, "HEAD") != 0) {
        send_plain_error(client, 405, "405 Method Not Allowed\n", "Allow: GET, HEAD\r\n");
        return;
    }

    /* Only simple paths inside public/ are allowed. Reject anything that
       tries to climb out with "..", a backslash, or a drive letter. */
    if (req->path[0] != '/' || strstr(req->path, "..") != NULL ||
        strchr(req->path, '\\') != NULL || strchr(req->path, ':') != NULL) {
        send_plain_error(client, 400, "Bad request path.\n", NULL);
        return;
    }

    if (strcmp(req->path, "/") == 0) {
        strcpy(path_used, "/index.html");
    } else {
        if (strlen(req->path) >= sizeof(path_used)) {
            send_plain_error(client, 414, "Path too long.\n", NULL);
            return;
        }
        strcpy(path_used, req->path);
    }

    snprintf(full_path, sizeof(full_path), "public%s", path_used);
    if (_stat64(full_path, &info) != 0 || (info.st_mode & _S_IFREG) == 0) {
        send_plain_error(client, 404, "404 - Page not found\n", NULL);
        return;
    }
    if (info.st_size < 0 || info.st_size > SERVER_MAX_FILE_SIZE) {
        send_plain_error(client, 404, "404 - Page not found\n", NULL);
        return;
    }

    size = (size_t)info.st_size;
    data = (char *)malloc(size > 0 ? size : 1);
    if (data == NULL) {
        send_plain_error(client, 500, "500 - Out of memory\n", NULL);
        return;
    }
    file = fopen(full_path, "rb");
    if (file == NULL) {
        free(data);
        send_plain_error(client, 404, "404 - Page not found\n", NULL);
        return;
    }
    if (size > 0 && fread(data, 1, size, file) != size) {
        fclose(file);
        free(data);
        send_plain_error(client, 500, "500 - Could not read file\n", NULL);
        return;
    }
    fclose(file);

    mime = mime_type_for(full_path);
    cache = (strncmp(path_used, "/assets/", 8) == 0 && strstr(path_used, "/images/") != NULL) ||
                    strstr(path_used, "/fonts/") != NULL
                ? "public, max-age=86400"
                : "no-cache";
    send_body = strcmp(req->method, "HEAD") != 0;
    send_response(client, 200, mime, NULL, cache, data, size, send_body);
    free(data);
}

/* ==========================================================================
 * Worker thread: one request, one response, then close
 * ========================================================================== */

static DWORD WINAPI client_thread(LPVOID parameter)
{
    SOCKET client = (SOCKET)(uintptr_t)parameter;
    DWORD timeout = SERVER_RECV_TIMEOUT_MS;
    HttpRequest req;
    char *body = NULL;
    int should_drain = 0;
    int result;

    /* Do not let one stuck visitor hold a thread forever. */
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof(timeout));
    setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, (const char *)&timeout, sizeof(timeout));

    result = read_request(client, &req, &body, &should_drain);
    if (result == 0) {
        /* read_request returns 0 both for success and for a client that
           disconnected before sending anything. req.method is empty then. */
        if (req.method[0] == '\0') {
            closesocket(client);
            return 0;
        }
    } else if (result == 413) {
        send_json_error(client, 413, "Request body is too large.");
        drain_and_close(client);
        return 0;
    } else if (result == 431) {
        send_plain_error(client, 431, "Request headers are too large.\n", NULL);
        closesocket(client);
        return 0;
    } else {
        const char *message = result == 414 ? "Request address is too long.\n"
                              : result == 500 ? "500 - Internal server error\n"
                                              : "400 Bad Request\n";
        send_plain_error(client, result, message, NULL);
        closesocket(client);
        return 0;
    }

    if (strncmp(req.path, "/api", 4) == 0 &&
        (req.path[4] == '\0' || req.path[4] == '/')) {
        StrBuf response;
        int status = 500;
        char content_type[80] = "application/json; charset=utf-8";
        char extra_headers[256] = "";

        sb_init(&response);
        if (api_handle(&req, &response, &status, content_type, sizeof(content_type),
                       extra_headers, sizeof(extra_headers))) {
            send_response(client, status, content_type, extra_headers, "no-store",
                          response.data != NULL ? response.data : "", response.len,
                          strcmp(req.method, "HEAD") != 0);
        } else {
            send_json_error(client, 500, "Unexpected API routing error.");
        }
        sb_free(&response);
    } else {
        serve_static(client, &req);
    }

    free(body);
    closesocket(client);
    return 0;
}

/* ==========================================================================
 * Public entry point
 * ========================================================================== */

int server_run(int port)
{
    WSADATA wsa;
    SOCKET listen_socket;
    struct sockaddr_in address;
    BOOL reuse = TRUE;
    int bind_result;

    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "Could not start Winsock.\n");
        log_write("ERROR", "WSAStartup failed");
        return 1;
    }

    listen_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listen_socket == INVALID_SOCKET) {
        fprintf(stderr, "Could not create a socket (error %d).\n", WSAGetLastError());
        log_write("ERROR", "socket() failed: %d", WSAGetLastError());
        WSACleanup();
        return 1;
    }

    /* Allow quick restarts without waiting for Windows to release the port. */
    setsockopt(listen_socket, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse, sizeof(reuse));

    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons((unsigned short)port);

    bind_result = bind(listen_socket, (struct sockaddr *)&address, sizeof(address));
    if (bind_result == SOCKET_ERROR) {
        fprintf(stderr, "Could not listen on port %d (error %d). Is another copy already running?\n",
                port, WSAGetLastError());
        log_write("ERROR", "bind() failed on port %d: %d", port, WSAGetLastError());
        closesocket(listen_socket);
        WSACleanup();
        return 1;
    }

    if (listen(listen_socket, SOMAXCONN) == SOCKET_ERROR) {
        fprintf(stderr, "listen() failed (error %d).\n", WSAGetLastError());
        log_write("ERROR", "listen() failed: %d", WSAGetLastError());
        closesocket(listen_socket);
        WSACleanup();
        return 1;
    }

    printf("\n  Caffeine is open at http://localhost:%d\n", port);
    printf("  Press Ctrl+C to stop the server.\n\n");
    fflush(stdout);
    log_write("INFO", "Server listening on http://localhost:%d", port);

    for (;;) {
        SOCKET client = accept(listen_socket, NULL, NULL);
        HANDLE thread;
        if (client == INVALID_SOCKET) {
            log_write("ERROR", "accept() failed: %d", WSAGetLastError());
            break;
        }
        thread = CreateThread(NULL, 0, client_thread, (LPVOID)(uintptr_t)client, 0, NULL);
        if (thread != NULL) {
            CloseHandle(thread); /* the worker cleans up after itself */
        } else {
            log_write("ERROR", "Could not create worker thread");
            closesocket(client);
        }
    }

    closesocket(listen_socket);
    WSACleanup();
    return 0;
}
