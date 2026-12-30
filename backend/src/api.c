/*
 * api.c - JSON API for the Caffeine coffee shop.
 *
 * Routes:
 *   GET  /api/health
 *   GET  /api/products            (?category=..&search=..&featured=1)
 *   GET  /api/products/<id>
 *   POST /api/orders
 *   GET  /api/orders
 *
 * The golden rule for orders: never trust prices or totals from the browser.
 * The request only names products, sizes, temperatures and quantities; this
 * file validates every field and asks db.c for the real menu price.
 */
#include "api.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "db.h"
#include "log.h"

/* ==========================================================================
 * Small response helpers
 * ========================================================================== */

static void set_content_type(char *content_type, size_t size)
{
    snprintf(content_type, size, "application/json; charset=utf-8");
}

/* Build {"success":false,"error":"..."} and record the HTTP status code. */
static void reply_error(StrBuf *body, int *status, int code, const char *message)
{
    *status = code;
    sb_append(body, "{\"success\":false,\"error\":");
    sb_append_json_string(body, message);
    sb_append(body, "}");
}

/* Format an error message into a fixed buffer (like sprintf, but bounded). */
static void fail(char *err, size_t err_size, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    vsnprintf(err, err_size, fmt, args);
    va_end(args);
}

/* ==========================================================================
 * Query string support
 * ========================================================================== */

static int hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Decode one query-string component; '+' means space here. */
static int decode_query_part(const char *src, size_t src_len, char *dst, size_t dst_size)
{
    size_t out = 0;
    size_t i;
    for (i = 0; i < src_len; i++) {
        unsigned char ch;
        if (src[i] == '%') {
            int hi, lo;
            if (i + 2 >= src_len) {
                return -1;
            }
            hi = hex_value(src[i + 1]);
            lo = hex_value(src[i + 2]);
            if (hi < 0 || lo < 0) {
                return -1;
            }
            ch = (unsigned char)((hi << 4) | lo);
            i += 2;
        } else if (src[i] == '+') {
            ch = ' ';
        } else {
            ch = (unsigned char)src[i];
        }
        if (ch == 0) {
            return -1;
        }
        if (out + 1 >= dst_size) {
            return -1;
        }
        dst[out++] = (char)ch;
    }
    dst[out] = '\0';
    return 0;
}

/*
 * Look for a named query parameter. Returns 1 when found (value copied to
 * out), 0 when absent, or -1 when the parameter is malformed or too long.
 */
static int query_param(const char *query, const char *name, char *out, size_t out_size)
{
    const char *p = query;
    char key[64];

    if (out_size > 0) {
        out[0] = '\0';
    }
    if (query == NULL || query[0] == '\0') {
        return 0;
    }

    while (*p != '\0') {
        const char *amp = strchr(p, '&');
        size_t pair_len = amp != NULL ? (size_t)(amp - p) : strlen(p);
        const char *eq = memchr(p, '=', pair_len);
        size_t key_len = eq != NULL ? (size_t)(eq - p) : pair_len;
        const char *value = eq != NULL ? eq + 1 : p + pair_len;
        size_t value_len = eq != NULL ? pair_len - key_len - 1 : 0;

        if (key_len > 0 && key_len < sizeof(key) &&
            decode_query_part(p, key_len, key, sizeof(key)) == 0 &&
            strcmp(key, name) == 0) {
            if (decode_query_part(value, value_len, out, out_size) != 0) {
                return -1;
            }
            return 1;
        }
        if (amp == NULL) {
            break;
        }
        p = amp + 1;
    }
    return 0;
}

/* ==========================================================================
 * GET handlers
 * ========================================================================== */

static void handle_health(StrBuf *body, int *status)
{
    time_t now = time(NULL);
    struct tm utc;
    char stamp[32];

    gmtime_s(&utc, &now);
    strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%SZ", &utc);

    *status = 200;
    sb_append(body, "{\"success\":true,\"service\":\"caffeine\",\"status\":\"ok\",\"time\":");
    sb_append_json_string(body, stamp);
    sb_append(body, "}");
}

static void handle_products_list(const HttpRequest *req, StrBuf *body, int *status)
{
    char category[128];
    char search[256];
    char value[64];
    char err[256];
    int rc;
    int featured_only = 0;
    int count = 0;
    StrBuf products;

    rc = query_param(req->query, "category", category, sizeof(category));
    if (rc < 0) {
        reply_error(body, status, 400, "The category filter is not valid.");
        return;
    }
    rc = query_param(req->query, "search", search, sizeof(search));
    if (rc < 0) {
        reply_error(body, status, 400, "The search term is too long or not valid.");
        return;
    }
    rc = query_param(req->query, "featured", value, sizeof(value));
    if (rc < 0) {
        reply_error(body, status, 400, "The featured filter is not valid.");
        return;
    }
    if (rc > 0 && strcmp(value, "1") == 0) {
        featured_only = 1;
    }

    /* "All" means no category filter at all. */
    if (strcmp(category, "All") == 0) {
        category[0] = '\0';
    }

    sb_init(&products);
    rc = db_list_products_json(category[0] != '\0' ? category : NULL,
                               search[0] != '\0' ? search : NULL,
                               featured_only, &products, &count, err, sizeof(err));
    if (rc != 0) {
        sb_free(&products);
        log_write("ERROR", "Product list failed: %s", err);
        reply_error(body, status, 500, "The menu could not be loaded right now.");
        return;
    }

    *status = 200;
    sb_appendf(body, "{\"success\":true,\"count\":%d,\"products\":", count);
    sb_append_n(body, products.data, products.len);
    sb_append(body, "}");
    sb_free(&products);
}

static void handle_product_detail(const char *id_text, StrBuf *body, int *status)
{
    char err[256];
    char *end = NULL;
    long id;
    int rc;
    StrBuf product;

    /* Only digits are allowed, so "4/extra", "-1" and "abc" are not found. */
    if (id_text == NULL || id_text[0] == '\0' || strlen(id_text) > 9) {
        reply_error(body, status, 404, "Product not found.");
        return;
    }
    for (const char *p = id_text; *p != '\0'; p++) {
        if (!isdigit((unsigned char)*p)) {
            reply_error(body, status, 404, "Product not found.");
            return;
        }
    }
    id = strtol(id_text, &end, 10);
    if (end == id_text || *end != '\0' || id < 1) {
        reply_error(body, status, 404, "Product not found.");
        return;
    }

    sb_init(&product);
    rc = db_get_product_json((int)id, &product, err, sizeof(err));
    if (rc == 0) {
        sb_free(&product);
        reply_error(body, status, 404, "Product not found.");
        return;
    }
    if (rc < 0) {
        sb_free(&product);
        log_write("ERROR", "Product detail failed: %s", err);
        reply_error(body, status, 500, "This product could not be loaded right now.");
        return;
    }

    *status = 200;
    sb_append(body, "{\"success\":true,\"product\":");
    sb_append_n(body, product.data, product.len);
    sb_append(body, "}");
    sb_free(&product);
}

static void handle_orders_list(StrBuf *body, int *status)
{
    char err[256];
    int count = 0;
    StrBuf orders;

    sb_init(&orders);
    if (db_list_orders_json(&orders, &count, err, sizeof(err)) != 0) {
        sb_free(&orders);
        log_write("ERROR", "Order list failed: %s", err);
        reply_error(body, status, 500, "Orders could not be loaded right now.");
        return;
    }
    *status = 200;
    sb_appendf(body, "{\"success\":true,\"count\":%d,\"orders\":", count);
    sb_append_n(body, orders.data, orders.len);
    sb_append(body, "}");
    sb_free(&orders);
}

/* ==========================================================================
 * Order validation helpers
 * ========================================================================== */

/* Find the first and last non-whitespace characters without copying. */
static void trim_view(const char *text, const char **start, size_t *length)
{
    const char *begin = text;
    const char *end = text + strlen(text);
    while (begin < end && isspace((unsigned char)*begin)) {
        begin++;
    }
    while (end > begin && isspace((unsigned char)end[-1])) {
        end--;
    }
    *start = begin;
    *length = (size_t)(end - begin);
}

/* Copy a trimmed view and add a terminating NUL. Caller checked the length. */
static void copy_view(char *dest, const char *start, size_t length)
{
    memcpy(dest, start, length);
    dest[length] = '\0';
}

/*
 * Basic email check: something@domain.tld, no spaces, one @, a dot in the
 * domain, and a sensible last part. It is intentionally simple for a demo.
 */
static int is_valid_email(const char *email)
{
    const char *at = strchr(email, '@');
    const char *domain;
    const char *last_dot;
    const char *p;

    if (at == NULL || at == email) {
        return 0;
    }
    if (strchr(at + 1, '@') != NULL) {
        return 0;
    }
    if ((size_t)(at - email) > 64) {
        return 0;
    }
    domain = at + 1;
    if (domain[0] == '\0' || domain[0] == '.' || domain[strlen(domain) - 1] == '.') {
        return 0;
    }
    if (strstr(domain, "..") != NULL) {
        return 0;
    }
    for (p = email; *p != '\0'; p++) {
        unsigned char ch = (unsigned char)*p;
        if (ch <= 32 || ch == 127 || ch == ',' || ch == ';' || ch == '<' || ch == '>' ||
            ch == '(' || ch == ')' || ch == '[' || ch == ']' || ch == '\\' || ch == '"') {
            return 0;
        }
    }
    last_dot = strrchr(domain, '.');
    if (last_dot == NULL || last_dot == domain) {
        return 0;
    }
    {
        const char *tld = last_dot + 1;
        size_t tld_len = strlen(tld);
        if (tld_len < 2) {
            return 0;
        }
        for (p = tld; *p != '\0'; p++) {
            if (!isalnum((unsigned char)*p)) {
                return 0;
            }
        }
    }
    return 1;
}

/* Phone number: 10 to 15 digits; spaces, '+' and '-' are allowed as separators. */
static int is_valid_phone(const char *phone)
{
    int digits = 0;
    const char *p;
    for (p = phone; *p != '\0'; p++) {
        unsigned char ch = (unsigned char)*p;
        if (ch >= '0' && ch <= '9') {
            digits++;
        } else if (ch != ' ' && ch != '+' && ch != '-') {
            return 0;
        }
    }
    return digits >= 10 && digits <= 15;
}

/* Validate customer, fulfillment and notes, copying clean values into order. */
static int validate_customer(const JsonValue *root, Order *order, char *err, size_t err_size)
{
    const JsonValue *customer = json_object_get(root, "customer");
    const JsonValue *value;
    const char *start;
    size_t length;

    if (customer == NULL || customer->type != JSON_OBJECT) {
        fail(err, err_size, "Customer details are required.");
        return 0;
    }

    /* ---- name ---- */
    value = json_object_get(customer, "name");
    if (value == NULL || value->type != JSON_STRING) {
        fail(err, err_size, "Please enter your name.");
        return 0;
    }
    trim_view(value->as.string, &start, &length);
    if (length < 2 || length > 80) {
        fail(err, err_size, "Name must be between 2 and 80 characters.");
        return 0;
    }
    copy_view(order->customer_name, start, length);

    /* ---- email ---- */
    value = json_object_get(customer, "email");
    if (value == NULL || value->type != JSON_STRING) {
        fail(err, err_size, "Please enter your email address.");
        return 0;
    }
    trim_view(value->as.string, &start, &length);
    if (length < 3 || length >= sizeof(order->customer_email)) {
        fail(err, err_size, "Please enter a valid email address.");
        return 0;
    }
    copy_view(order->customer_email, start, length);
    if (!is_valid_email(order->customer_email)) {
        fail(err, err_size, "Please enter a valid email address (for example, name@example.com).");
        return 0;
    }

    /* ---- phone ---- */
    value = json_object_get(customer, "phone");
    if (value == NULL || value->type != JSON_STRING) {
        fail(err, err_size, "Please enter your phone number.");
        return 0;
    }
    trim_view(value->as.string, &start, &length);
    if (length < 10 || length >= sizeof(order->customer_phone)) {
        fail(err, err_size, "Phone number must contain 10 to 15 digits.");
        return 0;
    }
    copy_view(order->customer_phone, start, length);
    if (!is_valid_phone(order->customer_phone)) {
        fail(err, err_size, "Phone number must contain 10 to 15 digits.");
        return 0;
    }

    /* ---- fulfillment ---- */
    value = json_object_get(root, "fulfillment");
    if (value == NULL || value->type != JSON_STRING ||
        (strcmp(value->as.string, "takeaway") != 0 && strcmp(value->as.string, "dine-in") != 0)) {
        fail(err, err_size, "Fulfilment must be either takeaway or dine-in.");
        return 0;
    }
    snprintf(order->fulfillment, sizeof(order->fulfillment), "%s", value->as.string);

    /* ---- notes (optional) ---- */
    value = json_object_get(root, "notes");
    if (value == NULL) {
        order->notes[0] = '\0';
    } else if (value->type != JSON_STRING) {
        fail(err, err_size, "Special instructions must be text.");
        return 0;
    } else if (strlen(value->as.string) > 300) {
        fail(err, err_size, "Special instructions must be 300 characters or fewer.");
        return 0;
    } else {
        snprintf(order->notes, sizeof(order->notes), "%s", value->as.string);
    }
    return 1;
}

static int is_valid_size(const char *size)
{
    return strcmp(size, "regular") == 0 || strcmp(size, "medium") == 0 ||
           strcmp(size, "large") == 0;
}

static int is_valid_temperature(const char *temperature)
{
    return strcmp(temperature, "hot") == 0 || strcmp(temperature, "cold") == 0;
}

/*
 * Validate the items array and fill order->items using real database prices.
 * Returns 1 on success, 0 for a customer-facing validation error (err filled),
 * or -1 for an unexpected database failure.
 */
static int validate_items(const JsonValue *root, Order *order, char *err, size_t err_size)
{
    const JsonValue *items = json_object_get(root, "items");
    char db_err[256];
    int total_units = 0;
    size_t i;

    if (items == NULL || items->type != JSON_ARRAY) {
        fail(err, err_size, "Your order must include a list of items.");
        return 0;
    }
    if (items->as.array.count == 0) {
        fail(err, err_size, "Your cart is empty. Add at least one drink.");
        return 0;
    }
    if (items->as.array.count > DB_MAX_ORDER_ITEMS) {
        fail(err, err_size, "An order can contain at most %d items.", DB_MAX_ORDER_ITEMS);
        return 0;
    }

    for (i = 0; i < items->as.array.count; i++) {
        const JsonValue *item = items->as.array.items[i];
        const JsonValue *field;
        long product_id = 0;
        long quantity = 0;
        const char *size;
        const char *temperature;
        char size_copy[16];
        char temperature_copy[16];
        OrderItem *target;
        int variant;

        if (item == NULL || item->type != JSON_OBJECT) {
            fail(err, err_size, "Item %lu is not valid.", (unsigned long)(i + 1));
            return 0;
        }

        /* product_id: a real whole number, not a string or boolean */
        field = json_object_get(item, "product_id");
        if (field == NULL || !json_int_value(field, &product_id) || product_id < 1) {
            fail(err, err_size, "Item %lu needs a valid product_id.", (unsigned long)(i + 1));
            return 0;
        }

        /* size: one of three exact lowercase codes */
        field = json_object_get(item, "size");
        if (field == NULL || field->type != JSON_STRING || !is_valid_size(field->as.string)) {
            fail(err, err_size, "Item %lu needs a size of regular, medium or large.",
                 (unsigned long)(i + 1));
            return 0;
        }
        snprintf(size_copy, sizeof(size_copy), "%s", field->as.string);
        size = size_copy;

        /* temperature: hot or cold (the database checks per product below) */
        field = json_object_get(item, "temperature");
        if (field == NULL || field->type != JSON_STRING ||
            !is_valid_temperature(field->as.string)) {
            fail(err, err_size, "Item %lu must be either hot or cold.",
                 (unsigned long)(i + 1));
            return 0;
        }
        snprintf(temperature_copy, sizeof(temperature_copy), "%s", field->as.string);
        temperature = temperature_copy;

        /* quantity: a whole number from 1 to 20 */
        field = json_object_get(item, "quantity");
        if (field == NULL || !json_int_value(field, &quantity) || quantity < 1 || quantity > 20) {
            fail(err, err_size, "Item %lu quantity must be between 1 and 20.",
                 (unsigned long)(i + 1));
            return 0;
        }

        total_units += (int)quantity;
        if (total_units > 50) {
            fail(err, err_size, "An order can contain at most 50 drinks in total.");
            return 0;
        }

        /* The database supplies the name, label, image and authoritative price. */
        target = &order->items[i];
        db_err[0] = '\0';
        variant = db_lookup_variant((int)product_id, size, temperature, target,
                                    db_err, sizeof(db_err));
        if (variant == DB_VARIANT_OK) {
            target->quantity = (int)quantity;
            target->line_total = target->unit_price * target->quantity;
            order->item_count++;
        } else if (variant == DB_VARIANT_ERROR) {
            fail(err, err_size, "The menu could not be checked right now.");
            return -1;
        } else if (variant == DB_VARIANT_NOT_FOUND) {
            /* A product that is not on the menu is treated as a bad order (400). */
            fail(err, err_size, "Item %lu: product %ld was not found.",
                 (unsigned long)(i + 1), product_id);
            return 0;
        } else {
            fail(err, err_size, "Item %lu: %s", (unsigned long)(i + 1),
                 db_err[0] != '\0' ? db_err : "That option is not available.");
            return 0;
        }
    }
    return 1;
}

/* ==========================================================================
 * POST /api/orders
 * ========================================================================== */

static void append_order_json(StrBuf *body, const Order *order, const char *created_at)
{
    int i;

    sb_append(body, "{\"success\":true,\"message\":\"Order placed successfully\",\"order\":{");
    sb_append(body, "\"order_id\":");
    sb_append_json_string(body, order->order_id);
    sb_append(body, ",\"status\":\"confirmed\",\"fulfillment\":");
    sb_append_json_string(body, order->fulfillment);
    sb_append(body, ",\"notes\":");
    sb_append_json_string(body, order->notes);
    sb_append(body, ",\"customer\":{\"name\":");
    sb_append_json_string(body, order->customer_name);
    sb_append(body, ",\"email\":");
    sb_append_json_string(body, order->customer_email);
    sb_append(body, ",\"phone\":");
    sb_append_json_string(body, order->customer_phone);
    sb_append(body, "},\"items\":[");
    for (i = 0; i < order->item_count; i++) {
        const OrderItem *item = &order->items[i];
        if (i > 0) {
            sb_append(body, ",");
        }
        sb_appendf(body, "{\"product_id\":%d,\"name\":", item->product_id);
        sb_append_json_string(body, item->name);
        sb_append(body, ",\"size\":");
        sb_append_json_string(body, item->size_code);
        sb_append(body, ",\"size_label\":");
        sb_append_json_string(body, item->size_label);
        sb_append(body, ",\"temperature\":");
        sb_append_json_string(body, item->temperature);
        sb_appendf(body, ",\"quantity\":%d,\"unit_price\":%d,\"line_total\":%d,\"image\":",
                   item->quantity, item->unit_price, item->line_total);
        sb_append_json_string(body, item->image);
        sb_append(body, "}");
    }
    sb_appendf(body, "],\"subtotal\":%d,\"total\":%d,\"currency\":\"INR\",\"created_at\":",
               order->subtotal, order->total);
    sb_append_json_string(body, created_at);
    sb_append(body, "}}");
}

static void handle_order_create(const HttpRequest *req, StrBuf *body, int *status)
{
    char err[320];
    char created_at[40];
    JsonValue *root;
    Order order;
    int valid;

    memset(&order, 0, sizeof(order));
    err[0] = '\0';

    /* 1. Parse JSON. The parser is strict, so empty or broken bodies fail. */
    root = json_parse(req->body != NULL ? req->body : "", err, sizeof(err));
    if (root == NULL) {
        log_write("WARN", "Order rejected: %s", err[0] != '\0' ? err : "Invalid JSON");
        reply_error(body, status, 400, err[0] != '\0' ? err : "Request body must be valid JSON.");
        return;
    }
    if (root->type != JSON_OBJECT) {
        json_free(root);
        log_write("WARN", "Order rejected: JSON body was not an object");
        reply_error(body, status, 400, "Request body must be a JSON object.");
        return;
    }

    /* 2. Validate customer, fulfillment and notes. Any client price is ignored. */
    valid = validate_customer(root, &order, err, sizeof(err));
    if (!valid) {
        json_free(root);
        log_write("WARN", "Order rejected: %s", err);
        reply_error(body, status, 400, err);
        return;
    }

    /* 3. Validate items and load the real prices from SQLite. */
    valid = validate_items(root, &order, err, sizeof(err));
    json_free(root);
    if (valid <= 0) {
        if (valid < 0) {
            log_write("ERROR", "Menu lookup failed while placing order: %s", err);
            reply_error(body, status, 500, "The menu could not be checked right now. Please try again.");
        } else {
            log_write("WARN", "Order rejected: %s", err);
            reply_error(body, status, 400, err);
        }
        return;
    }

    /* 4. Save atomically. db_create_order recalculates subtotal/total too. */
    if (db_create_order(&order, created_at, sizeof(created_at), err, sizeof(err)) != 0) {
        log_write("ERROR", "Order could not be saved: %s", err);
        reply_error(body, status, 500, "We could not save your order right now. Please try again.");
        return;
    }

    /* 5. Reply with the server-confirmed order snapshot. */
    *status = 201;
    append_order_json(body, &order, created_at);
    log_write("INFO", "Order %s placed: %d line(s), total INR %d",
              order.order_id, order.item_count, order.total);
}

/* ==========================================================================
 * Router
 * ========================================================================== */

static void method_not_allowed(StrBuf *body, int *status, char *extra_headers,
                               size_t extra_headers_size, const char *allow)
{
    snprintf(extra_headers, extra_headers_size, "Allow: %s\r\n", allow);
    reply_error(body, status, 405, "Method not allowed for this endpoint.");
}

int api_handle(const HttpRequest *req, StrBuf *body, int *status,
               char *content_type, size_t content_type_size,
               char *extra_headers, size_t extra_headers_size)
{
    const char *path = req->path;

    /* Only /api and /api/... belong to this module. */
    if (strncmp(path, "/api", 4) != 0 || (path[4] != '\0' && path[4] != '/')) {
        return 0;
    }

    set_content_type(content_type, content_type_size);
    if (extra_headers_size > 0) {
        extra_headers[0] = '\0';
    }
    *status = 500;

    if (strcmp(path, "/api/health") == 0) {
        if (strcmp(req->method, "GET") != 0) {
            method_not_allowed(body, status, extra_headers, extra_headers_size, "GET");
            return 1;
        }
        handle_health(body, status);
        return 1;
    }

    if (strcmp(path, "/api/products") == 0) {
        if (strcmp(req->method, "GET") != 0) {
            method_not_allowed(body, status, extra_headers, extra_headers_size, "GET");
            return 1;
        }
        handle_products_list(req, body, status);
        return 1;
    }

    if (strncmp(path, "/api/products/", 14) == 0) {
        if (strcmp(req->method, "GET") != 0) {
            method_not_allowed(body, status, extra_headers, extra_headers_size, "GET");
            return 1;
        }
        handle_product_detail(path + 14, body, status);
        return 1;
    }

    if (strcmp(path, "/api/orders") == 0) {
        if (strcmp(req->method, "POST") == 0) {
            handle_order_create(req, body, status);
        } else if (strcmp(req->method, "GET") == 0) {
            handle_orders_list(body, status);
        } else {
            method_not_allowed(body, status, extra_headers, extra_headers_size, "GET, POST");
        }
        return 1;
    }

    reply_error(body, status, 404, "API endpoint not found.");
    return 1;
}
