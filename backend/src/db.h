/*
 * db.h - SQLite storage for menu products and customer orders.
 *
 * All functions are thread-safe: they share one SQLite connection that is
 * guarded by a critical section inside db.c.
 */
#ifndef CAFFEINE_DB_H
#define CAFFEINE_DB_H

#include <stddef.h>

#include "json.h"

#define DB_MAX_ORDER_ITEMS 20

enum {
    DB_VARIANT_ERROR = -1,
    DB_VARIANT_NOT_FOUND = 0,
    DB_VARIANT_OK = 1,
    DB_VARIANT_BAD_SIZE = 2,
    DB_VARIANT_BAD_TEMPERATURE = 3
};

typedef struct {
    int product_id;
    char name[96];
    char size_code[16];
    char size_label[32];
    char temperature[16];
    int quantity;
    int unit_price;
    int line_total;
    char image[256];
} OrderItem;

typedef struct {
    char order_id[40];
    char customer_name[96];
    char customer_email[128];
    char customer_phone[32];
    char fulfillment[16];
    char notes[512];
    int subtotal;
    int total;
    OrderItem items[DB_MAX_ORDER_ITEMS];
    int item_count;
} Order;

/* Open the database, apply schema.sql and seed.sql (when empty). */
int db_init(const char *db_path, const char *schema_path, const char *seed_path,
            char *err, size_t err_size);
void db_shutdown(void);

/*
 * Build a JSON array of products. Optional filters: category (exact,
 * case-insensitive), search (name/tag/category/description) and featured_only.
 * Returns 1 on success, -1 on failure.
 */
int db_list_products_json(const char *category, const char *search, int featured_only,
                          StrBuf *json_array, int *count, char *err, size_t err_size);

/* Build one JSON product object. Returns 1 found, 0 not found, -1 error. */
int db_get_product_json(int id, StrBuf *json_object, char *err, size_t err_size);

/*
 * Validate a product/size/temperature choice and copy the authoritative price
 * and labels into *out. Quantity/line_total are left for the caller to set.
 */
int db_lookup_variant(int product_id, const char *size_code, const char *temperature,
                      OrderItem *out, char *err, size_t err_size);

/*
 * Insert an order and its items atomically. Generates order->order_id,
 * recomputes subtotal/total from item unit prices, and writes created_at.
 * Returns 1 on success, -1 on failure.
 */
int db_create_order(Order *order, char *created_at, size_t created_at_size,
                    char *err, size_t err_size);

/* Build a JSON array of orders (newest first, each with its items). */
int db_list_orders_json(StrBuf *json_array, int *count, char *err, size_t err_size);

#endif /* CAFFEINE_DB_H */
