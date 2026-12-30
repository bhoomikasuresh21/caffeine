/*
 * db.c - SQLite access for products and orders.
 *
 * SQLite is compiled directly into caffeine.exe (see backend/vendor/sqlite3.c),
 * so there is nothing extra to install. One connection is opened at startup
 * and every public function locks it, which keeps concurrent browser requests
 * safe.
 */
#include "db.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "log.h"
#include "sqlite3.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static sqlite3 *g_db = NULL;
static CRITICAL_SECTION g_lock;
static int g_lock_ready = 0;
static int g_rand_seeded = 0;

/* ==========================================================================
 * Small helpers
 * ========================================================================== */

static void set_error(char *err, size_t err_size, const char *fmt, ...)
{
    va_list args;

    if (err == NULL || err_size == 0) {
        return;
    }
    va_start(args, fmt);
    vsnprintf(err, err_size, fmt, args);
    va_end(args);
}

static void copy_text(char *dest, size_t dest_size, const char *src)
{
    if (dest == NULL || dest_size == 0) {
        return;
    }
    if (src == NULL) {
        src = "";
    }
    strncpy(dest, src, dest_size - 1);
    dest[dest_size - 1] = '\0';
}

static void lock_db(void)
{
    if (g_lock_ready) {
        EnterCriticalSection(&g_lock);
    }
}

static void unlock_db(void)
{
    if (g_lock_ready) {
        LeaveCriticalSection(&g_lock);
    }
}

/* Read a whole text file into a heap-allocated, NUL-terminated buffer. */
static int read_text_file(const char *path, char **out, char *err, size_t err_size)
{
    FILE *file;
    long size;
    size_t read_bytes;
    char *buffer;

    *out = NULL;
    file = fopen(path, "rb");
    if (file == NULL) {
        set_error(err, err_size, "Could not open SQL file: %s", path);
        return -1;
    }
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        set_error(err, err_size, "Could not read SQL file: %s", path);
        return -1;
    }
    size = ftell(file);
    if (size < 0 || size > 2 * 1024 * 1024) {
        fclose(file);
        set_error(err, err_size, "SQL file is empty or too large: %s", path);
        return -1;
    }
    rewind(file);

    buffer = (char *)malloc((size_t)size + 1);
    if (buffer == NULL) {
        fclose(file);
        set_error(err, err_size, "Out of memory reading %s", path);
        return -1;
    }
    read_bytes = fread(buffer, 1, (size_t)size, file);
    fclose(file);
    buffer[read_bytes] = '\0';

    if (read_bytes != (size_t)size) {
        free(buffer);
        set_error(err, err_size, "Could not read SQL file: %s", path);
        return -1;
    }
    *out = buffer;
    return 0;
}

/* Run a multi-statement SQL script and capture SQLite's error message. */
static int exec_sql(sqlite3 *db, const char *sql, char *err, size_t err_size)
{
    char *sqlite_error = NULL;
    int rc = sqlite3_exec(db, sql, NULL, NULL, &sqlite_error);

    if (rc != SQLITE_OK) {
        set_error(err, err_size, "%s", sqlite_error ? sqlite_error : sqlite3_errmsg(db));
        log_write("ERROR", "SQLite exec failed: %s", sqlite_error ? sqlite_error : sqlite3_errmsg(db));
        sqlite3_free(sqlite_error);
        return -1;
    }
    return 0;
}

/* Column order used by every product SELECT (see append_product_json). */
#define PRODUCT_COLUMNS                                                       \
    "p.id, p.slug, p.name, p.category, p.base_price, p.short_description, "  \
    "p.description, p.image, p.rating, p.review_count, p.is_featured, "      \
    "p.available_hot, p.available_cold, p.roast_level, p.origin"

/*
 * Append the tags and sizes arrays for one product, then close the object.
 * Tags keep their insertion order; sizes keep their sort_order.
 */
static int append_product_relations(sqlite3 *db, int product_id, StrBuf *out,
                                    char *err, size_t err_size)
{
    sqlite3_stmt *stmt = NULL;
    int rc;
    int first;

    sb_append(out, ",\"tags\":[");
    rc = sqlite3_prepare_v2(db,
        "SELECT tag FROM product_tags WHERE product_id = ? ORDER BY rowid", -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        set_error(err, err_size, "Could not read product tags: %s", sqlite3_errmsg(db));
        return -1;
    }
    sqlite3_bind_int(stmt, 1, product_id);
    first = 1;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (!first) sb_append(out, ",");
        sb_append_json_string(out, (const char *)sqlite3_column_text(stmt, 0));
        first = 0;
    }
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        set_error(err, err_size, "Could not read product tags: %s", sqlite3_errmsg(db));
        return -1;
    }

    sb_append(out, "],\"sizes\":[");
    rc = sqlite3_prepare_v2(db,
        "SELECT code, label, price FROM product_sizes WHERE product_id = ? "
        "ORDER BY sort_order, code", -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        set_error(err, err_size, "Could not read product sizes: %s", sqlite3_errmsg(db));
        return -1;
    }
    sqlite3_bind_int(stmt, 1, product_id);
    first = 1;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (!first) sb_append(out, ",");
        sb_append(out, "{\"code\":");
        sb_append_json_string(out, (const char *)sqlite3_column_text(stmt, 0));
        sb_append(out, ",\"label\":");
        sb_append_json_string(out, (const char *)sqlite3_column_text(stmt, 1));
        sb_appendf(out, ",\"price\":%d}", sqlite3_column_int(stmt, 2));
        first = 0;
    }
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        set_error(err, err_size, "Could not read product sizes: %s", sqlite3_errmsg(db));
        return -1;
    }

    sb_append(out, "]}");
    if (out->failed) {
        set_error(err, err_size, "Out of memory while building product JSON");
        return -1;
    }
    return 0;
}

/* Append one product object from a row selected with PRODUCT_COLUMNS. */
static int append_product_json(sqlite3 *db, sqlite3_stmt *stmt, StrBuf *out,
                               char *err, size_t err_size)
{
    int id = sqlite3_column_int(stmt, 0);
    int hot = sqlite3_column_int(stmt, 11);
    int cold = sqlite3_column_int(stmt, 12);

    sb_appendf(out, "{\"id\":%d,\"slug\":", id);
    sb_append_json_string(out, (const char *)sqlite3_column_text(stmt, 1));
    sb_append(out, ",\"name\":");
    sb_append_json_string(out, (const char *)sqlite3_column_text(stmt, 2));
    sb_append(out, ",\"category\":");
    sb_append_json_string(out, (const char *)sqlite3_column_text(stmt, 3));
    sb_appendf(out, ",\"price\":%d,\"short_description\":", sqlite3_column_int(stmt, 4));
    sb_append_json_string(out, (const char *)sqlite3_column_text(stmt, 5));
    sb_append(out, ",\"description\":");
    sb_append_json_string(out, (const char *)sqlite3_column_text(stmt, 6));
    sb_append(out, ",\"image\":");
    sb_append_json_string(out, (const char *)sqlite3_column_text(stmt, 7));
    sb_appendf(out, ",\"rating\":%g,\"review_count\":%d,\"is_featured\":%s",
               sqlite3_column_double(stmt, 8), sqlite3_column_int(stmt, 9),
               sqlite3_column_int(stmt, 10) ? "true" : "false");
    sb_append(out, ",\"temperatures\":[");
    if (hot) sb_append(out, "\"hot\"");
    if (hot && cold) sb_append(out, ",");
    if (cold) sb_append(out, "\"cold\"");
    sb_append(out, "],\"roast_level\":");
    sb_append_json_string(out, (const char *)sqlite3_column_text(stmt, 13));
    sb_append(out, ",\"origin\":");
    sb_append_json_string(out, (const char *)sqlite3_column_text(stmt, 14));

    return append_product_relations(db, id, out, err, err_size);
}

/*
 * Turn user search text into a safe LIKE pattern. "%" and "_" are escaped so a
 * search for "100%" does not behave as a wildcard.
 */
static void make_like_pattern(const char *search, char *out, size_t out_size)
{
    size_t used = 0;
    const unsigned char *p = (const unsigned char *)search;

    if (out_size < 4) {
        return;
    }
    out[used++] = '%';
    while (*p != '\0' && used + 4 < out_size) {
        if (*p == '%' || *p == '_' || *p == '\\') {
            out[used++] = '\\';
        }
        out[used++] = (char)*p++;
    }
    out[used++] = '%';
    out[used] = '\0';
}

/* ==========================================================================
 * Initialisation
 * ========================================================================== */

int db_init(const char *db_path, const char *schema_path, const char *seed_path,
            char *err, size_t err_size)
{
    char *sql = NULL;
    sqlite3_stmt *stmt = NULL;
    int product_count = 0;
    int rc;

    if (!g_lock_ready) {
        InitializeCriticalSection(&g_lock);
        g_lock_ready = 1;
    }
    if (!g_rand_seeded) {
        srand((unsigned int)time(NULL) ^ (unsigned int)GetCurrentProcessId());
        g_rand_seeded = 1;
    }

    if (sqlite3_open_v2(db_path, &g_db,
                        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
                        NULL) != SQLITE_OK) {
        set_error(err, err_size, "Could not open database: %s",
                  g_db ? sqlite3_errmsg(g_db) : "unknown error");
        if (g_db) sqlite3_close(g_db);
        g_db = NULL;
        return -1;
    }

    if (exec_sql(g_db, "PRAGMA foreign_keys = ON; PRAGMA journal_mode = WAL; PRAGMA busy_timeout = 5000;",
                 err, err_size) != 0) {
        goto fail;
    }

    if (read_text_file(schema_path, &sql, err, err_size) != 0) {
        goto fail;
    }
    rc = exec_sql(g_db, sql, err, err_size);
    free(sql);
    sql = NULL;
    if (rc != 0) {
        goto fail;
    }

    rc = sqlite3_prepare_v2(g_db, "SELECT COUNT(*) FROM products", -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        set_error(err, err_size, "Could not inspect products table: %s", sqlite3_errmsg(g_db));
        goto fail;
    }
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        product_count = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    stmt = NULL;

    if (product_count == 0) {
        if (read_text_file(seed_path, &sql, err, err_size) != 0) {
            goto fail;
        }
        if (exec_sql(g_db, sql, err, err_size) != 0) {
            free(sql);
            sql = NULL;
            sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
            goto fail;
        }
        free(sql);
        sql = NULL;
        log_write("INFO", "Database seeded from %s", seed_path);
    }

    log_write("INFO", "Database ready: %s", db_path);
    return 0;

fail:
    free(sql);
    if (stmt) sqlite3_finalize(stmt);
    if (g_db) {
        sqlite3_close(g_db);
        g_db = NULL;
    }
    return -1;
}

void db_shutdown(void)
{
    lock_db();
    if (g_db != NULL) {
        sqlite3_close(g_db);
        g_db = NULL;
    }
    unlock_db();
}

/* ==========================================================================
 * Products
 * ========================================================================== */

int db_list_products_json(const char *category, const char *search, int featured_only,
                          StrBuf *json_array, int *count, char *err, size_t err_size)
{
    char sql[2048];
    char pattern[256];
    sqlite3_stmt *stmt = NULL;
    int rc;
    int bind_index = 1;
    int total = 0;
    int first = 1;

    if (count) *count = 0;
    if (g_db == NULL) {
        set_error(err, err_size, "Database is not open");
        return -1;
    }

    /* Build the WHERE clause from whichever optional filters are present. */
    snprintf(sql, sizeof(sql), "SELECT %s FROM products p WHERE 1 = 1", PRODUCT_COLUMNS);
    if (category != NULL && category[0] != '\0') {
        strncat(sql, " AND p.category = ? COLLATE NOCASE", sizeof(sql) - strlen(sql) - 1);
    }
    if (search != NULL && search[0] != '\0') {
        strncat(sql,
                " AND (p.name LIKE ? ESCAPE '\\' COLLATE NOCASE"
                " OR p.category LIKE ? ESCAPE '\\' COLLATE NOCASE"
                " OR p.short_description LIKE ? ESCAPE '\\' COLLATE NOCASE"
                " OR p.description LIKE ? ESCAPE '\\' COLLATE NOCASE"
                " OR EXISTS (SELECT 1 FROM product_tags t WHERE t.product_id = p.id"
                " AND t.tag LIKE ? ESCAPE '\\' COLLATE NOCASE))",
                sizeof(sql) - strlen(sql) - 1);
    }
    if (featured_only) {
        strncat(sql, " AND p.is_featured = 1", sizeof(sql) - strlen(sql) - 1);
    }
    strncat(sql, " ORDER BY p.id", sizeof(sql) - strlen(sql) - 1);

    lock_db();
    rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        set_error(err, err_size, "Could not read products: %s", sqlite3_errmsg(g_db));
        unlock_db();
        return -1;
    }

    if (category != NULL && category[0] != '\0') {
        sqlite3_bind_text(stmt, bind_index++, category, -1, SQLITE_TRANSIENT);
    }
    if (search != NULL && search[0] != '\0') {
        make_like_pattern(search, pattern, sizeof(pattern));
        for (int i = 0; i < 5; i++) {
            sqlite3_bind_text(stmt, bind_index++, pattern, -1, SQLITE_TRANSIENT);
        }
    }

    sb_append(json_array, "[");
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (!first) sb_append(json_array, ",");
        if (append_product_json(g_db, stmt, json_array, err, err_size) != 0) {
            sqlite3_finalize(stmt);
            unlock_db();
            return -1;
        }
        first = 0;
        total++;
    }
    sqlite3_finalize(stmt);
    sb_append(json_array, "]");
    unlock_db();

    if (rc != SQLITE_DONE) {
        set_error(err, err_size, "Could not read products: %s", sqlite3_errmsg(g_db));
        return -1;
    }
    if (json_array->failed) {
        set_error(err, err_size, "Out of memory while building products JSON");
        return -1;
    }
    if (count) *count = total;
    return 0;
}

int db_get_product_json(int id, StrBuf *json_object, char *err, size_t err_size)
{
    char sql[512];
    sqlite3_stmt *stmt = NULL;
    int rc;
    int result = 0;

    if (g_db == NULL) {
        set_error(err, err_size, "Database is not open");
        return -1;
    }
    snprintf(sql, sizeof(sql), "SELECT %s FROM products p WHERE p.id = ?", PRODUCT_COLUMNS);

    lock_db();
    rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        set_error(err, err_size, "Could not read product: %s", sqlite3_errmsg(g_db));
        unlock_db();
        return -1;
    }
    sqlite3_bind_int(stmt, 1, id);
    rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        result = append_product_json(g_db, stmt, json_object, err, err_size) == 0 ? 1 : -1;
    } else if (rc == SQLITE_DONE) {
        result = 0;
    } else {
        set_error(err, err_size, "Could not read product: %s", sqlite3_errmsg(g_db));
        result = -1;
    }
    sqlite3_finalize(stmt);
    unlock_db();
    return result;
}

int db_lookup_variant(int product_id, const char *size_code, const char *temperature,
                      OrderItem *out, char *err, size_t err_size)
{
    sqlite3_stmt *stmt = NULL;
    int rc;
    int available_hot;
    int available_cold;
    int result = DB_VARIANT_ERROR;

    if (g_db == NULL) {
        set_error(err, err_size, "Database is not open");
        return DB_VARIANT_ERROR;
    }
    if (size_code == NULL || temperature == NULL) {
        set_error(err, err_size, "Size and temperature are required.");
        return DB_VARIANT_BAD_SIZE;
    }

    lock_db();

    rc = sqlite3_prepare_v2(g_db,
        "SELECT id, name, image, available_hot, available_cold FROM products WHERE id = ?",
        -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        set_error(err, err_size, "Could not look up product: %s", sqlite3_errmsg(g_db));
        goto done;
    }
    sqlite3_bind_int(stmt, 1, product_id);
    rc = sqlite3_step(stmt);
    if (rc == SQLITE_DONE) {
        set_error(err, err_size, "Product %d was not found.", product_id);
        result = DB_VARIANT_NOT_FOUND;
        goto done;
    }
    if (rc != SQLITE_ROW) {
        set_error(err, err_size, "Could not look up product: %s", sqlite3_errmsg(g_db));
        goto done;
    }

    memset(out, 0, sizeof(*out));
    out->product_id = product_id;
    copy_text(out->name, sizeof(out->name), (const char *)sqlite3_column_text(stmt, 1));
    copy_text(out->image, sizeof(out->image), (const char *)sqlite3_column_text(stmt, 2));
    available_hot = sqlite3_column_int(stmt, 3);
    available_cold = sqlite3_column_int(stmt, 4);
    sqlite3_finalize(stmt);
    stmt = NULL;

    if (strcmp(temperature, "hot") == 0 && !available_hot) {
        set_error(err, err_size, "%s is not available hot. Try it cold.", out->name);
        result = DB_VARIANT_BAD_TEMPERATURE;
        goto done;
    }
    if (strcmp(temperature, "cold") == 0 && !available_cold) {
        set_error(err, err_size, "%s is not available cold. Try it hot.", out->name);
        result = DB_VARIANT_BAD_TEMPERATURE;
        goto done;
    }
    if (strcmp(temperature, "hot") != 0 && strcmp(temperature, "cold") != 0) {
        set_error(err, err_size, "Temperature must be either hot or cold.");
        result = DB_VARIANT_BAD_TEMPERATURE;
        goto done;
    }

    rc = sqlite3_prepare_v2(g_db,
        "SELECT code, label, price FROM product_sizes WHERE product_id = ? AND code = ?",
        -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        set_error(err, err_size, "Could not look up size: %s", sqlite3_errmsg(g_db));
        goto done;
    }
    sqlite3_bind_int(stmt, 1, product_id);
    sqlite3_bind_text(stmt, 2, size_code, -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(stmt);
    if (rc == SQLITE_DONE) {
        set_error(err, err_size, "That size is not available for %s.", out->name);
        result = DB_VARIANT_BAD_SIZE;
        goto done;
    }
    if (rc != SQLITE_ROW) {
        set_error(err, err_size, "Could not look up size: %s", sqlite3_errmsg(g_db));
        goto done;
    }
    copy_text(out->size_code, sizeof(out->size_code), (const char *)sqlite3_column_text(stmt, 0));
    copy_text(out->size_label, sizeof(out->size_label), (const char *)sqlite3_column_text(stmt, 1));
    out->unit_price = sqlite3_column_int(stmt, 2);
    copy_text(out->temperature, sizeof(out->temperature), temperature);
    result = DB_VARIANT_OK;

done:
    if (stmt) sqlite3_finalize(stmt);
    unlock_db();
    return result;
}

/* ==========================================================================
 * Orders
 * ========================================================================== */

/* Build a candidate public order ID such as CAF-20261230-3F9A1C. */
static void make_order_id(char *out, size_t out_size, int attempt)
{
    time_t now = time(NULL);
    struct tm local_time;
    char date_part[16];
    unsigned int token;

    localtime_s(&local_time, &now);
    strftime(date_part, sizeof(date_part), "%Y%m%d", &local_time);

    token = ((unsigned int)rand() << 8) ^ (unsigned int)GetTickCount64()
            ^ ((unsigned int)attempt * 2654435761u) ^ (unsigned int)now;
    snprintf(out, out_size, "CAF-%s-%06X", date_part, token & 0xFFFFFFu);
}

int db_create_order(Order *order, char *created_at, size_t created_at_size,
                    char *err, size_t err_size)
{
    sqlite3_stmt *insert_order = NULL;
    sqlite3_stmt *insert_item = NULL;
    sqlite3_stmt *select_time = NULL;
    time_t now = time(NULL);
    struct tm utc_time;
    char timestamp[32];
    sqlite3_int64 db_order_id = 0;
    int subtotal = 0;
    int attempt;
    int rc = SQLITE_ERROR;
    int inserted = 0;
    int i;

    if (g_db == NULL) {
        set_error(err, err_size, "Database is not open");
        return -1;
    }
    if (order == NULL || order->item_count < 1 || order->item_count > DB_MAX_ORDER_ITEMS) {
        set_error(err, err_size, "An order needs between 1 and %d items.", DB_MAX_ORDER_ITEMS);
        return -1;
    }

    gmtime_s(&utc_time, &now);
    strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%SZ", &utc_time);

    /* The backend calculates every line and the grand total itself. */
    for (i = 0; i < order->item_count; i++) {
        if (order->items[i].quantity < 1 || order->items[i].unit_price < 1) {
            set_error(err, err_size, "Invalid item quantity or price.");
            return -1;
        }
        order->items[i].line_total = order->items[i].unit_price * order->items[i].quantity;
        subtotal += order->items[i].line_total;
    }
    order->subtotal = subtotal;
    order->total = subtotal;

    lock_db();
    if (exec_sql(g_db, "BEGIN IMMEDIATE;", err, err_size) != 0) {
        unlock_db();
        return -1;
    }

    rc = sqlite3_prepare_v2(g_db,
        "INSERT INTO orders (order_id, customer_name, customer_email, customer_phone, "
        "fulfillment, notes, subtotal, total, currency, status, created_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, 'INR', 'confirmed', ?)",
        -1, &insert_order, NULL);
    if (rc != SQLITE_OK) {
        set_error(err, err_size, "Could not prepare order insert: %s", sqlite3_errmsg(g_db));
        goto rollback;
    }

    /* Retry on the very unlikely chance that a random order ID collides. */
    for (attempt = 0; attempt < 8 && !inserted; attempt++) {
        make_order_id(order->order_id, sizeof(order->order_id), attempt);
        sqlite3_reset(insert_order);
        sqlite3_clear_bindings(insert_order);
        sqlite3_bind_text(insert_order, 1, order->order_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert_order, 2, order->customer_name, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert_order, 3, order->customer_email, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert_order, 4, order->customer_phone, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert_order, 5, order->fulfillment, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert_order, 6, order->notes, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(insert_order, 7, order->subtotal);
        sqlite3_bind_int(insert_order, 8, order->total);
        sqlite3_bind_text(insert_order, 9, timestamp, -1, SQLITE_TRANSIENT);

        rc = sqlite3_step(insert_order);
        if (rc == SQLITE_DONE) {
            inserted = 1;
        } else if (rc == SQLITE_CONSTRAINT) {
            continue; /* Duplicate order_id: loop and try another. */
        } else {
            set_error(err, err_size, "Could not save order: %s", sqlite3_errmsg(g_db));
            goto rollback;
        }
    }
    if (!inserted) {
        set_error(err, err_size, "Could not generate a unique order ID. Please try again.");
        goto rollback;
    }
    db_order_id = sqlite3_last_insert_rowid(g_db);
    sqlite3_finalize(insert_order);
    insert_order = NULL;

    rc = sqlite3_prepare_v2(g_db,
        "INSERT INTO order_items (order_id, product_id, product_name, size_code, size_label, "
        "temperature, quantity, unit_price, line_total, image) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
        -1, &insert_item, NULL);
    if (rc != SQLITE_OK) {
        set_error(err, err_size, "Could not prepare item insert: %s", sqlite3_errmsg(g_db));
        goto rollback;
    }
    for (i = 0; i < order->item_count; i++) {
        const OrderItem *item = &order->items[i];
        sqlite3_reset(insert_item);
        sqlite3_clear_bindings(insert_item);
        sqlite3_bind_int64(insert_item, 1, db_order_id);
        sqlite3_bind_int(insert_item, 2, item->product_id);
        sqlite3_bind_text(insert_item, 3, item->name, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert_item, 4, item->size_code, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert_item, 5, item->size_label, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert_item, 6, item->temperature, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(insert_item, 7, item->quantity);
        sqlite3_bind_int(insert_item, 8, item->unit_price);
        sqlite3_bind_int(insert_item, 9, item->line_total);
        sqlite3_bind_text(insert_item, 10, item->image, -1, SQLITE_TRANSIENT);
        rc = sqlite3_step(insert_item);
        if (rc != SQLITE_DONE) {
            set_error(err, err_size, "Could not save order item: %s", sqlite3_errmsg(g_db));
            goto rollback;
        }
    }
    sqlite3_finalize(insert_item);
    insert_item = NULL;

    /* Read the timestamp back so the confirmation matches what is stored. */
    rc = sqlite3_prepare_v2(g_db, "SELECT created_at FROM orders WHERE id = ?", -1, &select_time, NULL);
    if (rc == SQLITE_OK) {
        sqlite3_bind_int64(select_time, 1, db_order_id);
        if (sqlite3_step(select_time) == SQLITE_ROW) {
            copy_text(timestamp, sizeof(timestamp), (const char *)sqlite3_column_text(select_time, 0));
        }
        sqlite3_finalize(select_time);
        select_time = NULL;
    }

    if (exec_sql(g_db, "COMMIT;", err, err_size) != 0) {
        sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        unlock_db();
        return -1;
    }
    unlock_db();

    if (created_at && created_at_size > 0) {
        copy_text(created_at, created_at_size, timestamp);
    }
    log_write("INFO", "Order %s saved: %d item(s), total INR %d", order->order_id,
              order->item_count, order->total);
    return 0;

rollback:
    if (insert_order) sqlite3_finalize(insert_order);
    if (insert_item) sqlite3_finalize(insert_item);
    if (select_time) sqlite3_finalize(select_time);
    sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
    unlock_db();
    log_write("ERROR", "Order rollback: %s", err ? err : "unknown database error");
    return -1;
}

int db_list_orders_json(StrBuf *json_array, int *count, char *err, size_t err_size)
{
    sqlite3_stmt *orders = NULL;
    sqlite3_stmt *items = NULL;
    int rc;
    int total = 0;
    int first_order = 1;
    int have_items = 0;

    if (count) *count = 0;
    if (g_db == NULL) {
        set_error(err, err_size, "Database is not open");
        return -1;
    }

    lock_db();
    rc = sqlite3_prepare_v2(g_db,
        "SELECT id, order_id, customer_name, customer_email, customer_phone, fulfillment, "
        "notes, subtotal, total, currency, status, created_at "
        "FROM orders ORDER BY id DESC LIMIT 200", -1, &orders, NULL);
    if (rc != SQLITE_OK) {
        set_error(err, err_size, "Could not read orders: %s", sqlite3_errmsg(g_db));
        goto fail;
    }
    rc = sqlite3_prepare_v2(g_db,
        "SELECT product_id, product_name, size_code, size_label, temperature, quantity, "
        "unit_price, line_total, image FROM order_items WHERE order_id = ? ORDER BY id",
        -1, &items, NULL);
    if (rc != SQLITE_OK) {
        set_error(err, err_size, "Could not read order items: %s", sqlite3_errmsg(g_db));
        goto fail;
    }

    sb_append(json_array, "[");
    while ((rc = sqlite3_step(orders)) == SQLITE_ROW) {
        sqlite3_int64 db_id = sqlite3_column_int64(orders, 0);
        int first_item = 1;

        if (!first_order) sb_append(json_array, ",");
        first_order = 0;

        sb_append(json_array, "{\"order_id\":");
        sb_append_json_string(json_array, (const char *)sqlite3_column_text(orders, 1));
        sb_append(json_array, ",\"status\":");
        sb_append_json_string(json_array, (const char *)sqlite3_column_text(orders, 10));
        sb_append(json_array, ",\"fulfillment\":");
        sb_append_json_string(json_array, (const char *)sqlite3_column_text(orders, 5));
        sb_append(json_array, ",\"notes\":");
        sb_append_json_string(json_array, (const char *)sqlite3_column_text(orders, 6));
        sb_append(json_array, ",\"customer\":{\"name\":");
        sb_append_json_string(json_array, (const char *)sqlite3_column_text(orders, 2));
        sb_append(json_array, ",\"email\":");
        sb_append_json_string(json_array, (const char *)sqlite3_column_text(orders, 3));
        sb_append(json_array, ",\"phone\":");
        sb_append_json_string(json_array, (const char *)sqlite3_column_text(orders, 4));
        sb_appendf(json_array, "},\"subtotal\":%d,\"total\":%d,\"currency\":",
                   sqlite3_column_int(orders, 7), sqlite3_column_int(orders, 8));
        sb_append_json_string(json_array, (const char *)sqlite3_column_text(orders, 9));
        sb_append(json_array, ",\"created_at\":");
        sb_append_json_string(json_array, (const char *)sqlite3_column_text(orders, 11));
        sb_append(json_array, ",\"items\":[");

        sqlite3_reset(items);
        sqlite3_clear_bindings(items);
        sqlite3_bind_int64(items, 1, db_id);
        have_items = 1;
        while (sqlite3_step(items) == SQLITE_ROW) {
            if (!first_item) sb_append(json_array, ",");
            first_item = 0;
            sb_appendf(json_array, "{\"product_id\":%d,\"name\":", sqlite3_column_int(items, 0));
            sb_append_json_string(json_array, (const char *)sqlite3_column_text(items, 1));
            sb_append(json_array, ",\"size\":");
            sb_append_json_string(json_array, (const char *)sqlite3_column_text(items, 2));
            sb_append(json_array, ",\"size_label\":");
            sb_append_json_string(json_array, (const char *)sqlite3_column_text(items, 3));
            sb_append(json_array, ",\"temperature\":");
            sb_append_json_string(json_array, (const char *)sqlite3_column_text(items, 4));
            sb_appendf(json_array, ",\"quantity\":%d,\"unit_price\":%d,\"line_total\":%d,\"image\":",
                       sqlite3_column_int(items, 5), sqlite3_column_int(items, 6),
                       sqlite3_column_int(items, 7));
            sb_append_json_string(json_array, (const char *)sqlite3_column_text(items, 8));
            sb_append(json_array, "}");
        }
        sb_append(json_array, "]}");
        total++;
    }

    if (rc != SQLITE_DONE) {
        set_error(err, err_size, "Could not read orders: %s", sqlite3_errmsg(g_db));
        goto fail;
    }
    sb_append(json_array, "]");
    if (json_array->failed) {
        set_error(err, err_size, "Out of memory while building orders JSON");
        goto fail;
    }
    sqlite3_finalize(orders);
    sqlite3_finalize(items);
    unlock_db();
    if (count) *count = total;
    return 0;

fail:
    if (orders) sqlite3_finalize(orders);
    if (items) sqlite3_finalize(items);
    unlock_db();
    (void)have_items;
    return -1;
}
