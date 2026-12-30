/*
 * json.c - growable strings, JSON escaping, and a small JSON parser.
 *
 * Only standard C is used here. The parser accepts strict JSON (RFC 8259)
 * and has a nesting limit so hostile input cannot exhaust the stack.
 */
#include "json.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define JSON_MAX_DEPTH 32

/* ==========================================================================
 * String buffer
 * ========================================================================== */

void sb_init(StrBuf *sb)
{
    sb->data = NULL;
    sb->len = 0;
    sb->cap = 0;
    sb->failed = 0;
}

void sb_free(StrBuf *sb)
{
    free(sb->data);
    sb_init(sb);
}

/* Make room for at least (needed + 1) bytes including the trailing NUL. */
static int sb_reserve(StrBuf *sb, size_t needed)
{
    size_t required;
    size_t new_cap;
    char *new_data;

    if (sb->failed) {
        return -1;
    }
    if (needed <= sb->cap) {
        return 0;
    }

    required = needed + 1;
    new_cap = sb->cap ? sb->cap : 64;
    while (new_cap < required) {
        if (new_cap > ((size_t)-1) / 2) {
            sb->failed = 1;
            return -1;
        }
        new_cap *= 2;
    }

    new_data = (char *)realloc(sb->data, new_cap);
    if (new_data == NULL) {
        sb->failed = 1;
        return -1;
    }
    sb->data = new_data;
    sb->cap = new_cap;
    if (sb->len == 0) {
        sb->data[0] = '\0';
    }
    return 0;
}

int sb_append_n(StrBuf *sb, const char *s, size_t n)
{
    if (s == NULL) {
        return sb->failed ? -1 : 0;
    }
    if (n == 0) {
        /* Even an empty append should leave us with a valid empty string. */
        return sb_reserve(sb, 0);
    }
    if (sb_reserve(sb, sb->len + n) != 0) {
        return -1;
    }
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
    return 0;
}

int sb_append(StrBuf *sb, const char *s)
{
    return sb_append_n(sb, s, s ? strlen(s) : 0);
}

int sb_appendf(StrBuf *sb, const char *fmt, ...)
{
    va_list args;
    va_list copy;
    int needed;
    char local[512];

    if (sb->failed) {
        return -1;
    }

    va_start(args, fmt);
    va_copy(copy, args);
    needed = vsnprintf(local, sizeof(local), fmt, args);
    va_end(args);
    if (needed < 0) {
        va_end(copy);
        sb->failed = 1;
        return -1;
    }

    if ((size_t)needed < sizeof(local)) {
        va_end(copy);
        return sb_append_n(sb, local, (size_t)needed);
    }

    /* The text did not fit in the stack buffer; format straight into sb. */
    if (sb_reserve(sb, sb->len + (size_t)needed) != 0) {
        va_end(copy);
        return -1;
    }
    vsnprintf(sb->data + sb->len, sb->cap - sb->len, fmt, copy);
    va_end(copy);
    sb->len += (size_t)needed;
    return 0;
}

int sb_append_json_string(StrBuf *sb, const char *s)
{
    const unsigned char *p = (const unsigned char *)(s ? s : "");

    if (sb_append_n(sb, "\"", 1) != 0) {
        return -1;
    }
    while (*p != '\0') {
        char escape[8];
        switch (*p) {
        case '"':  if (sb_append_n(sb, "\\\"", 2) != 0) return -1; break;
        case '\\': if (sb_append_n(sb, "\\\\", 2) != 0) return -1; break;
        case '\b': if (sb_append_n(sb, "\\b", 2) != 0) return -1; break;
        case '\f': if (sb_append_n(sb, "\\f", 2) != 0) return -1; break;
        case '\n': if (sb_append_n(sb, "\\n", 2) != 0) return -1; break;
        case '\r': if (sb_append_n(sb, "\\r", 2) != 0) return -1; break;
        case '\t': if (sb_append_n(sb, "\\t", 2) != 0) return -1; break;
        default:
            if (*p < 0x20) {
                snprintf(escape, sizeof(escape), "\\u%04x", (unsigned int)*p);
                if (sb_append_n(sb, escape, 6) != 0) return -1;
            } else {
                if (sb_append_n(sb, (const char *)p, 1) != 0) return -1;
            }
            break;
        }
        p++;
    }
    return sb_append_n(sb, "\"", 1);
}

/* ==========================================================================
 * Parser
 * ========================================================================== */

typedef struct {
    const char *start;
    const char *p;
    int depth;
    char *err;
    size_t err_size;
} Parser;

static void parser_error(Parser *ps, const char *message)
{
    size_t pos;
    if (ps->err == NULL || ps->err_size == 0 || ps->err[0] != '\0') {
        return;
    }
    pos = (size_t)(ps->p - ps->start);
    snprintf(ps->err, ps->err_size, "Invalid JSON at position %zu: %s", pos, message);
}

static void skip_whitespace(Parser *ps)
{
    while (*ps->p == ' ' || *ps->p == '\t' || *ps->p == '\n' || *ps->p == '\r') {
        ps->p++;
    }
}

static JsonValue *new_value(JsonType type)
{
    JsonValue *value = (JsonValue *)calloc(1, sizeof(JsonValue));
    if (value != NULL) {
        value->type = type;
    }
    return value;
}

static JsonValue *parse_value(Parser *ps);

/* Encode one Unicode code point as UTF-8 and append it to sb. */
static int append_utf8(StrBuf *sb, unsigned long cp)
{
    char bytes[4];
    size_t n;

    if (cp <= 0x7F) {
        bytes[0] = (char)cp;
        n = 1;
    } else if (cp <= 0x7FF) {
        bytes[0] = (char)(0xC0 | (cp >> 6));
        bytes[1] = (char)(0x80 | (cp & 0x3F));
        n = 2;
    } else if (cp <= 0xFFFF) {
        bytes[0] = (char)(0xE0 | (cp >> 12));
        bytes[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        bytes[2] = (char)(0x80 | (cp & 0x3F));
        n = 3;
    } else if (cp <= 0x10FFFF) {
        bytes[0] = (char)(0xF0 | (cp >> 18));
        bytes[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        bytes[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        bytes[3] = (char)(0x80 | (cp & 0x3F));
        n = 4;
    } else {
        return -1;
    }
    return sb_append_n(sb, bytes, n);
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int parse_hex4(Parser *ps, unsigned long *out)
{
    unsigned long value = 0;
    int i;

    for (i = 0; i < 4; i++) {
        int digit = hex_digit(ps->p[i]);
        if (digit < 0) {
            parser_error(ps, "invalid \\u escape");
            return -1;
        }
        value = (value << 4) | (unsigned long)digit;
    }
    ps->p += 4;
    *out = value;
    return 0;
}

/* Parses a string starting at the opening quote. Returns heap string/NULL. */
static char *parse_string_raw(Parser *ps)
{
    StrBuf sb;

    if (*ps->p != '"') {
        parser_error(ps, "expected a string");
        return NULL;
    }
    ps->p++;
    sb_init(&sb);

    while (*ps->p != '\0') {
        unsigned char c = (unsigned char)*ps->p;

        if (c == '"') {
            ps->p++;
            if (sb_append_n(&sb, "", 1) != 0) {
                sb_free(&sb);
                parser_error(ps, "out of memory");
                return NULL;
            }
            return sb.data;
        }
        if (c == '\\') {
            ps->p++;
            switch (*ps->p) {
            case '"':  if (sb_append_n(&sb, "\"", 1) != 0) goto oom; ps->p++; break;
            case '\\': if (sb_append_n(&sb, "\\", 1) != 0) goto oom; ps->p++; break;
            case '/':  if (sb_append_n(&sb, "/", 1) != 0) goto oom; ps->p++; break;
            case 'b':  if (sb_append_n(&sb, "\b", 1) != 0) goto oom; ps->p++; break;
            case 'f':  if (sb_append_n(&sb, "\f", 1) != 0) goto oom; ps->p++; break;
            case 'n':  if (sb_append_n(&sb, "\n", 1) != 0) goto oom; ps->p++; break;
            case 'r':  if (sb_append_n(&sb, "\r", 1) != 0) goto oom; ps->p++; break;
            case 't':  if (sb_append_n(&sb, "\t", 1) != 0) goto oom; ps->p++; break;
            case 'u': {
                unsigned long cp;
                ps->p++;
                if (parse_hex4(ps, &cp) != 0) goto fail;
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    unsigned long low;
                    /* High surrogate must be followed by a low surrogate. */
                    if (ps->p[0] != '\\' || ps->p[1] != 'u') {
                        parser_error(ps, "missing low surrogate after high surrogate");
                        goto fail;
                    }
                    ps->p += 2;
                    if (parse_hex4(ps, &low) != 0) goto fail;
                    if (low < 0xDC00 || low > 0xDFFF) {
                        parser_error(ps, "invalid low surrogate");
                        goto fail;
                    }
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    parser_error(ps, "unexpected low surrogate");
                    goto fail;
                }
                if (append_utf8(&sb, cp) != 0) goto oom;
                break;
            }
            case '\0':
                parser_error(ps, "unfinished escape sequence");
                goto fail;
            default:
                parser_error(ps, "unknown escape sequence");
                goto fail;
            }
        } else if (c < 0x20) {
            parser_error(ps, "unescaped control character in string");
            goto fail;
        } else {
            if (sb_append_n(&sb, (const char *)ps->p, 1) != 0) goto oom;
            ps->p++;
        }
    }

    parser_error(ps, "unterminated string");
fail:
    sb_free(&sb);
    return NULL;

oom:
    parser_error(ps, "out of memory");
    sb_free(&sb);
    return NULL;
}

static JsonValue *parse_number(Parser *ps)
{
    const char *start = ps->p;
    char buffer[64];
    size_t length;
    char *endptr = NULL;
    double number;
    JsonValue *value;

    if (*ps->p == '-') {
        ps->p++;
    }
    if (*ps->p == '0') {
        ps->p++;
        if (isdigit((unsigned char)*ps->p)) {
            parser_error(ps, "leading zeros are not allowed");
            return NULL;
        }
    } else if (isdigit((unsigned char)*ps->p)) {
        while (isdigit((unsigned char)*ps->p)) {
            ps->p++;
        }
    } else {
        parser_error(ps, "expected a number");
        return NULL;
    }

    if (*ps->p == '.') {
        ps->p++;
        if (!isdigit((unsigned char)*ps->p)) {
            parser_error(ps, "expected digits after decimal point");
            return NULL;
        }
        while (isdigit((unsigned char)*ps->p)) {
            ps->p++;
        }
    }
    if (*ps->p == 'e' || *ps->p == 'E') {
        ps->p++;
        if (*ps->p == '+' || *ps->p == '-') {
            ps->p++;
        }
        if (!isdigit((unsigned char)*ps->p)) {
            parser_error(ps, "expected digits in exponent");
            return NULL;
        }
        while (isdigit((unsigned char)*ps->p)) {
            ps->p++;
        }
    }

    length = (size_t)(ps->p - start);
    if (length >= sizeof(buffer)) {
        parser_error(ps, "number is too long");
        return NULL;
    }
    memcpy(buffer, start, length);
    buffer[length] = '\0';

    errno = 0;
    number = strtod(buffer, &endptr);
    if (errno == ERANGE || endptr == buffer || *endptr != '\0') {
        parser_error(ps, "number is out of range");
        return NULL;
    }

    value = new_value(JSON_NUMBER);
    if (value == NULL) {
        parser_error(ps, "out of memory");
        return NULL;
    }
    value->as.number = number;
    return value;
}

static JsonValue *parse_array(Parser *ps)
{
    JsonValue *array;
    size_t capacity = 0;

    ps->p++; /* '[' */
    if (ps->depth >= JSON_MAX_DEPTH) {
        parser_error(ps, "nesting is too deep");
        return NULL;
    }
    ps->depth++;

    array = new_value(JSON_ARRAY);
    if (array == NULL) {
        parser_error(ps, "out of memory");
        return NULL;
    }

    skip_whitespace(ps);
    if (*ps->p == ']') {
        ps->p++;
        ps->depth--;
        return array;
    }

    for (;;) {
        JsonValue *item;
        JsonValue **grown;

        skip_whitespace(ps);
        if (*ps->p == '\0') {
            parser_error(ps, "unterminated array");
            goto fail;
        }
        item = parse_value(ps);
        if (item == NULL) {
            goto fail;
        }

        if (array->as.array.count == capacity) {
            size_t new_cap = capacity ? capacity * 2 : 4;
            grown = (JsonValue **)realloc(array->as.array.items, new_cap * sizeof(JsonValue *));
            if (grown == NULL) {
                json_free(item);
                parser_error(ps, "out of memory");
                goto fail;
            }
            array->as.array.items = grown;
            capacity = new_cap;
        }
        array->as.array.items[array->as.array.count++] = item;

        skip_whitespace(ps);
        if (*ps->p == ',') {
            ps->p++;
            continue;
        }
        if (*ps->p == ']') {
            ps->p++;
            ps->depth--;
            return array;
        }
        parser_error(ps, "expected ',' or ']' in array");
        goto fail;
    }

fail:
    json_free(array);
    return NULL;
}

static JsonValue *parse_object(Parser *ps)
{
    JsonValue *object;
    size_t capacity = 0;

    ps->p++; /* '{' */
    if (ps->depth >= JSON_MAX_DEPTH) {
        parser_error(ps, "nesting is too deep");
        return NULL;
    }
    ps->depth++;

    object = new_value(JSON_OBJECT);
    if (object == NULL) {
        parser_error(ps, "out of memory");
        return NULL;
    }

    skip_whitespace(ps);
    if (*ps->p == '}') {
        ps->p++;
        ps->depth--;
        return object;
    }

    for (;;) {
        char *key;
        JsonValue *value;
        JsonMember *grown;

        skip_whitespace(ps);
        if (*ps->p != '"') {
            parser_error(ps, "expected a quoted object key");
            goto fail;
        }
        key = parse_string_raw(ps);
        if (key == NULL) {
            goto fail;
        }

        skip_whitespace(ps);
        if (*ps->p != ':') {
            free(key);
            parser_error(ps, "expected ':' after object key");
            goto fail;
        }
        ps->p++;
        skip_whitespace(ps);
        value = parse_value(ps);
        if (value == NULL) {
            free(key);
            goto fail;
        }

        if (object->as.object.count == capacity) {
            size_t new_cap = capacity ? capacity * 2 : 4;
            grown = (JsonMember *)realloc(object->as.object.members, new_cap * sizeof(JsonMember));
            if (grown == NULL) {
                free(key);
                json_free(value);
                parser_error(ps, "out of memory");
                goto fail;
            }
            object->as.object.members = grown;
            capacity = new_cap;
        }
        object->as.object.members[object->as.object.count].key = key;
        object->as.object.members[object->as.object.count].value = value;
        object->as.object.count++;

        skip_whitespace(ps);
        if (*ps->p == ',') {
            ps->p++;
            continue;
        }
        if (*ps->p == '}') {
            ps->p++;
            ps->depth--;
            return object;
        }
        parser_error(ps, "expected ',' or '}' in object");
        goto fail;
    }

fail:
    json_free(object);
    return NULL;
}

static JsonValue *parse_value(Parser *ps)
{
    JsonValue *value;

    skip_whitespace(ps);
    switch (*ps->p) {
    case '{':
        return parse_object(ps);
    case '[':
        return parse_array(ps);
    case '"': {
        char *text = parse_string_raw(ps);
        if (text == NULL) {
            return NULL;
        }
        value = new_value(JSON_STRING);
        if (value == NULL) {
            free(text);
            parser_error(ps, "out of memory");
            return NULL;
        }
        value->as.string = text;
        return value;
    }
    case 't':
        if (strncmp(ps->p, "true", 4) == 0) {
            ps->p += 4;
            value = new_value(JSON_BOOL);
            if (value != NULL) value->as.boolean = 1;
            return value;
        }
        break;
    case 'f':
        if (strncmp(ps->p, "false", 5) == 0) {
            ps->p += 5;
            return new_value(JSON_BOOL);
        }
        break;
    case 'n':
        if (strncmp(ps->p, "null", 4) == 0) {
            ps->p += 4;
            return new_value(JSON_NULL);
        }
        break;
    default:
        if (*ps->p == '-' || isdigit((unsigned char)*ps->p)) {
            return parse_number(ps);
        }
        break;
    }

    parser_error(ps, "unexpected token");
    return NULL;
}

JsonValue *json_parse(const char *text, char *err, size_t err_size)
{
    Parser ps;
    JsonValue *root;

    if (err != NULL && err_size > 0) {
        err[0] = '\0';
    }
    if (text == NULL) {
        if (err != NULL && err_size > 0) {
            snprintf(err, err_size, "Empty JSON input");
        }
        return NULL;
    }

    ps.start = text;
    ps.p = text;
    ps.depth = 0;
    ps.err = err;
    ps.err_size = err_size;

    skip_whitespace(&ps);
    if (*ps.p == '\0') {
        parser_error(&ps, "empty input");
        return NULL;
    }

    root = parse_value(&ps);
    if (root == NULL) {
        return NULL;
    }

    skip_whitespace(&ps);
    if (*ps.p != '\0') {
        parser_error(&ps, "unexpected trailing characters");
        json_free(root);
        return NULL;
    }
    return root;
}

void json_free(JsonValue *value)
{
    size_t i;

    if (value == NULL) {
        return;
    }
    switch (value->type) {
    case JSON_STRING:
        free(value->as.string);
        break;
    case JSON_ARRAY:
        for (i = 0; i < value->as.array.count; i++) {
            json_free(value->as.array.items[i]);
        }
        free(value->as.array.items);
        break;
    case JSON_OBJECT:
        for (i = 0; i < value->as.object.count; i++) {
            free(value->as.object.members[i].key);
            json_free(value->as.object.members[i].value);
        }
        free(value->as.object.members);
        break;
    default:
        break;
    }
    free(value);
}

JsonValue *json_object_get(const JsonValue *object, const char *key)
{
    size_t i;

    if (object == NULL || object->type != JSON_OBJECT || key == NULL) {
        return NULL;
    }
    for (i = 0; i < object->as.object.count; i++) {
        if (strcmp(object->as.object.members[i].key, key) == 0) {
            return object->as.object.members[i].value;
        }
    }
    return NULL;
}

int json_int_value(const JsonValue *value, long *out)
{
    double d;
    long number;

    if (value == NULL || out == NULL || value->type != JSON_NUMBER) {
        return 0;
    }
    d = value->as.number;
    if (d < -2147483648.0 || d > 2147483647.0) {
        return 0;
    }
    number = (long)d;
    if ((double)number != d) {
        return 0;
    }
    *out = number;
    return 1;
}
