-- Caffeine database schema (SQLite 3)
-- Money is stored as whole Indian rupees (INTEGER) to avoid floating-point
-- rounding problems.

CREATE TABLE IF NOT EXISTS products (
    id                INTEGER PRIMARY KEY,
    slug              TEXT    NOT NULL UNIQUE,
    name              TEXT    NOT NULL,
    category          TEXT    NOT NULL CHECK (category IN ('Black', 'Espresso', 'Doppio', 'Milk Coffee', 'Cold Coffee')),
    base_price        INTEGER NOT NULL CHECK (base_price > 0),
    short_description TEXT    NOT NULL,
    description       TEXT    NOT NULL,
    image             TEXT    NOT NULL,
    rating            REAL    NOT NULL DEFAULT 0 CHECK (rating >= 0 AND rating <= 5),
    review_count      INTEGER NOT NULL DEFAULT 0 CHECK (review_count >= 0),
    is_featured       INTEGER NOT NULL DEFAULT 0 CHECK (is_featured IN (0, 1)),
    available_hot     INTEGER NOT NULL DEFAULT 1 CHECK (available_hot IN (0, 1)),
    available_cold    INTEGER NOT NULL DEFAULT 0 CHECK (available_cold IN (0, 1)),
    roast_level       TEXT    NOT NULL DEFAULT '',
    origin            TEXT    NOT NULL DEFAULT '',
    created_at        TEXT    NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%fZ', 'now'))
);

CREATE TABLE IF NOT EXISTS product_sizes (
    product_id INTEGER NOT NULL REFERENCES products(id) ON DELETE CASCADE,
    code       TEXT    NOT NULL,
    label      TEXT    NOT NULL,
    price      INTEGER NOT NULL CHECK (price > 0),
    sort_order INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY (product_id, code)
);

CREATE TABLE IF NOT EXISTS product_tags (
    product_id INTEGER NOT NULL REFERENCES products(id) ON DELETE CASCADE,
    tag        TEXT    NOT NULL,
    PRIMARY KEY (product_id, tag)
);

CREATE TABLE IF NOT EXISTS orders (
    id             INTEGER PRIMARY KEY AUTOINCREMENT,
    order_id       TEXT    NOT NULL UNIQUE,
    customer_name  TEXT    NOT NULL,
    customer_email TEXT    NOT NULL,
    customer_phone TEXT    NOT NULL,
    fulfillment    TEXT    NOT NULL CHECK (fulfillment IN ('takeaway', 'dine-in')),
    notes          TEXT    NOT NULL DEFAULT '',
    subtotal       INTEGER NOT NULL CHECK (subtotal >= 0),
    total          INTEGER NOT NULL CHECK (total >= 0),
    currency       TEXT    NOT NULL DEFAULT 'INR',
    status         TEXT    NOT NULL DEFAULT 'confirmed',
    created_at     TEXT    NOT NULL
);

CREATE TABLE IF NOT EXISTS order_items (
    id           INTEGER PRIMARY KEY AUTOINCREMENT,
    order_id     INTEGER NOT NULL REFERENCES orders(id) ON DELETE CASCADE,
    product_id   INTEGER NOT NULL,
    product_name TEXT    NOT NULL,
    size_code    TEXT    NOT NULL,
    size_label   TEXT    NOT NULL,
    temperature  TEXT    NOT NULL,
    quantity     INTEGER NOT NULL CHECK (quantity > 0),
    unit_price   INTEGER NOT NULL CHECK (unit_price > 0),
    line_total   INTEGER NOT NULL CHECK (line_total > 0),
    image        TEXT    NOT NULL DEFAULT ''
);

CREATE INDEX IF NOT EXISTS idx_products_category ON products(category);
CREATE INDEX IF NOT EXISTS idx_order_items_order ON order_items(order_id);
