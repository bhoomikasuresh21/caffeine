/*
 * main.c - entry point for the Caffeine server.
 *
 * Starts the logger, opens (and if needed creates) the SQLite database,
 * then runs the HTTP server. Stop it with Ctrl+C.
 *
 * Usage: caffeine.exe [--port 8080] [--help]
 * The CAFFEINE_PORT environment variable is used when --port is not given.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "db.h"
#include "log.h"
#include "server.h"

/* Print friendly usage instructions. */
static void print_usage(const char *program)
{
    printf("Caffeine - local coffee shop server\n\n");
    printf("Usage: %s [--port 8080]\n\n", program);
    printf("  --port PORT   Port to listen on (default 8080, or CAFFEINE_PORT).\n");
    printf("  --help        Show this message.\n\n");
    printf("Then open http://localhost:8080 in your browser.\n");
}

/* Parse a port number strictly: digits only, between 1 and 65535. */
static int parse_port(const char *text, int *port_out)
{
    char *end = NULL;
    long value;

    if (text == NULL || text[0] == '\0') {
        return 0;
    }
    for (const char *p = text; *p != '\0'; p++) {
        if (!isdigit((unsigned char)*p)) {
            return 0;
        }
    }
    value = strtol(text, &end, 10);
    if (end == text || *end != '\0' || value < 1 || value > 65535) {
        return 0;
    }
    *port_out = (int)value;
    return 1;
}

/*
 * Work out the project folder from the .exe location so the server works
 * even when it is started from another folder. For example, running
 * C:\...\caffeine\bin\caffeine.exe switches to C:\...\caffeine.
 */
static int change_to_project_root(void)
{
    char path[MAX_PATH];
    char *slash;
    DWORD length = GetModuleFileNameA(NULL, path, (DWORD)sizeof(path));

    if (length == 0 || length >= sizeof(path)) {
        return 0;
    }

    slash = strrchr(path, '\\');
    if (slash == NULL) {
        slash = strrchr(path, '/');
    }
    if (slash != NULL) {
        *slash = '\0'; /* remove "caffeine.exe" */
        slash = strrchr(path, '\\');
        if (slash == NULL) {
            slash = strrchr(path, '/');
        }
        /* If the program sits in a folder named "bin", go up one more level. */
        if (slash != NULL && _stricmp(slash + 1, "bin") == 0) {
            *slash = '\0';
        }
    }

    if (path[0] == '\0') {
        return 0;
    }
    return SetCurrentDirectoryA(path) != 0;
}

int main(int argc, char **argv)
{
    int port = 8080;
    const char *env_port = getenv("CAFFEINE_PORT");
    char error[512];
    int i;
    int server_result;

    /* Let Windows show our UTF-8 output (rupee sign, accents) correctly. */
    SetConsoleOutputCP(65001);

    if (env_port != NULL && env_port[0] != '\0') {
        if (!parse_port(env_port, &port)) {
            fprintf(stderr, "CAFFEINE_PORT must be a number from 1 to 65535.\n");
            return 2;
        }
    }

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            if (!parse_port(argv[++i], &port)) {
                fprintf(stderr, "--port must be a number from 1 to 65535.\n");
                return 2;
            }
        } else if (strncmp(argv[i], "--port=", 7) == 0) {
            if (!parse_port(argv[i] + 7, &port)) {
                fprintf(stderr, "--port must be a number from 1 to 65535.\n");
                return 2;
            }
        } else {
            fprintf(stderr, "Unknown option: %s\n\n", argv[i]);
            print_usage(argv[0]);
            return 2;
        }
    }

    /* All data/, logs/ and public/ paths are relative to the project root. */
    if (!change_to_project_root()) {
        fprintf(stderr, "Could not switch to the project folder.\n");
        return 1;
    }
    CreateDirectoryA("data", NULL);
    CreateDirectoryA("logs", NULL);

    log_init("logs/app.log");
    log_write("INFO", "---- Caffeine server starting on port %d ----", port);

    error[0] = '\0';
    if (db_init("data/caffeine.db", "backend/sql/schema.sql", "backend/sql/seed.sql",
                error, sizeof(error)) != 0) {
        fprintf(stderr, "Database could not be opened: %s\n", error);
        log_write("ERROR", "Database init failed: %s", error);
        log_close();
        return 1;
    }

    /* Non-zero when the port is busy or Winsock fails, so start.bat can warn. */
    server_result = server_run(port);

    db_shutdown();
    log_write("INFO", "Caffeine server stopped");
    log_close();
    return server_result == 0 ? 0 : 1;
}
