/*
 * log.c - minimal file logger using the C standard library plus a Windows
 * critical section so worker threads never interleave their log lines.
 */
#include "log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static CRITICAL_SECTION g_log_lock;
static int g_lock_ready = 0;
static FILE *g_log_file = NULL;
static char g_log_path[512] = "logs/app.log";

void log_init(const char *path)
{
    if (!g_lock_ready) {
        InitializeCriticalSection(&g_log_lock);
        g_lock_ready = 1;
    }
    EnterCriticalSection(&g_log_lock);
    if (path != NULL && path[0] != '\0') {
        strncpy(g_log_path, path, sizeof(g_log_path) - 1);
        g_log_path[sizeof(g_log_path) - 1] = '\0';
    }
    if (g_log_file != NULL) {
        fclose(g_log_file);
    }
    g_log_file = fopen(g_log_path, "a");
    LeaveCriticalSection(&g_log_lock);
}

void log_write(const char *level, const char *fmt, ...)
{
    time_t now;
    struct tm local_time;
    char timestamp[32];
    char message[2048];
    va_list args;

    if (!g_lock_ready) {
        return;
    }

    now = time(NULL);
    localtime_s(&local_time, &now);
    strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", &local_time);

    va_start(args, fmt);
    vsnprintf(message, sizeof(message), fmt, args);
    va_end(args);

    EnterCriticalSection(&g_log_lock);
    if (g_log_file == NULL) {
        g_log_file = fopen(g_log_path, "a");
    }
    if (g_log_file != NULL) {
        fprintf(g_log_file, "%s [%s] %s\n", timestamp, level ? level : "INFO", message);
        fflush(g_log_file);
    }
    LeaveCriticalSection(&g_log_lock);
}

void log_close(void)
{
    if (!g_lock_ready) {
        return;
    }
    EnterCriticalSection(&g_log_lock);
    if (g_log_file != NULL) {
        fclose(g_log_file);
        g_log_file = NULL;
    }
    LeaveCriticalSection(&g_log_lock);
    DeleteCriticalSection(&g_log_lock);
    g_lock_ready = 0;
}
