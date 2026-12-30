/*
 * json.h - tiny JSON writer helpers and a small recursive-descent parser.
 *
 * The backend only needs to build JSON responses and read order requests, so
 * this module stays deliberately small and dependency-free.
 */
#ifndef CAFFEINE_JSON_H
#define CAFFEINE_JSON_H

#include <stddef.h>

/* ---------- Growable string buffer (used for JSON output and text) ---------- */

typedef struct {
    char *data;  /* always NUL-terminated once anything is appended */
    size_t len;  /* bytes used, not counting the NUL */
    size_t cap;  /* bytes allocated */
    int failed;  /* set to 1 if an allocation failed */
} StrBuf;

void sb_init(StrBuf *sb);
void sb_free(StrBuf *sb);
int sb_append_n(StrBuf *sb, const char *s, size_t n);
int sb_append(StrBuf *sb, const char *s);
int sb_appendf(StrBuf *sb, const char *fmt, ...);
int sb_append_json_string(StrBuf *sb, const char *s);

/* ---------- Parsed JSON values ---------- */

typedef enum {
    JSON_NULL,
    JSON_BOOL,
    JSON_NUMBER,
    JSON_STRING,
    JSON_ARRAY,
    JSON_OBJECT
} JsonType;

typedef struct JsonValue JsonValue;

typedef struct {
    char *key;
    JsonValue *value;
} JsonMember;

struct JsonValue {
    JsonType type;
    union {
        int boolean;
        double number;
        char *string;
        struct {
            JsonValue **items;
            size_t count;
        } array;
        struct {
            JsonMember *members;
            size_t count;
        } object;
    } as;
};

/*
 * Parse a NUL-terminated JSON document. Returns a heap-owned tree, or NULL on
 * error (with a readable message written to err). Free with json_free().
 */
JsonValue *json_parse(const char *text, char *err, size_t err_size);
void json_free(JsonValue *value);

/* Object lookup. Returns NULL when the object has no such key. */
JsonValue *json_object_get(const JsonValue *object, const char *key);

/*
 * Reads a whole-number JSON number into *out. Returns 1 for integer values in
 * 32-bit range (e.g. 2 or 2.0), and 0 for fractions, strings, booleans, huge
 * values, or NULL.
 */
int json_int_value(const JsonValue *value, long *out);

#endif /* CAFFEINE_JSON_H */
