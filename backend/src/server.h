/*
 * server.h - a very small HTTP/1.1 server built on Winsock.
 *
 * It understands just enough HTTP for this project: one request per
 * connection, GET/POST/HEAD, Content-Length bodies, and static files.
 */
#ifndef CAFFEINE_SERVER_H
#define CAFFEINE_SERVER_H

#include <stddef.h>

/* One parsed request, passed to the API layer and the static file handler. */
typedef struct {
    char method[8];   /* "GET", "POST", "HEAD" */
    char path[512];   /* URL-decoded path, e.g. "/api/products" */
    char query[512];  /* raw query string without the '?', e.g. "category=Black" */
    const char *body; /* request body bytes (NUL-terminated for convenience) */
    size_t body_len;
} HttpRequest;

/*
 * Start listening on 0.0.0.0:<port> and serve requests until the process is
 * stopped. Returns 0 when the loop ends normally, non-zero on failure.
 */
int server_run(int port);

#endif /* CAFFEINE_SERVER_H */
