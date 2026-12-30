/*
 * log.h - thread-safe append-only application log file.
 */
#ifndef CAFFEINE_LOG_H
#define CAFFEINE_LOG_H

/* Open (or create) the log file. path is copied internally. */
void log_init(const char *path);

/* Write one timestamped line, e.g. log_write("INFO", "server on port %d", port). */
void log_write(const char *level, const char *fmt, ...);

/* Flush and release resources. Safe to call more than once. */
void log_close(void);

#endif /* CAFFEINE_LOG_H */
