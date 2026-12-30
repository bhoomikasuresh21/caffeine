# Caffeine — Design Document

Date: 2026-12-30
Status: Approved by the detailed project brief; implementation decisions recorded below.

## Intent

Build a complete, locally hosted coffee shop website called **Caffeine** that feels premium, elegant, minimalist, and quietly vintage. The look follows the four supplied reference screenshots: cream paper-like surfaces, warm beige panels, coffee-brown typography, thin rules, generous whitespace, and a calm editorial layout.

The site is a demonstration, not a commercial storefront. Orders are saved and confirmed by the C backend, but no payment is collected, and the "Sign In" feature is a browser-only demo profile.

## Goals

- A visitor can browse the menu, search/filter products, favourite drinks, open details, choose size/temperature/quantity, and add items to a cart.
- A visitor can review the cart, enter details, choose takeaway or dine-in, place a demo order, and receive a unique order ID.
- The C backend owns product data, price lookup, order validation, totals, persistence, and logging.
- The project runs on a Windows laptop with one double-click (`start.bat`), including the prebuilt `bin/caffeine.exe`.
- The code stays readable for a beginner: small modules, named constants, comments explaining the "why", and a README with architecture and API notes.

## Non-goals / anti-goals

- No real payment gateway, bank integration, or card storage.
- No real user accounts, passwords, or server-side sessions.
- No admin dashboard, delivery routing, inventory reservation, or email sending.
- No Node/Python/PHP runtime in the application itself. Python/Node may be used only by optional test tooling during development.
- No bright colours, glassmorphism, heavy gradients, carousels that autoplay aggressively, or generic SaaS dashboard visuals.

## Constraints

- Frontend: HTML5, CSS3, vanilla JavaScript, JSON over `fetch`.
- Backend: C11, Winsock HTTP server (no framework), SQLite (vendored amalgamation), custom JSON reader/writer, file logging.
- Database: `data/caffeine.db`, created and seeded automatically on first run.
- Must run on Windows 10/11. Prebuilt MinGW-w64 executable is included; rebuilding uses the bundled portable `tools/w64devkit` compiler.
- Fonts and photography are stored locally so the site works offline once loaded.

## Approaches considered

1. **Civetweb/Mongoose + separate business modules (not chosen).** Mature embedded servers, but adds a large third-party dependency and build configuration that is harder for a beginner to follow.
2. **C backend using a minimal Winsock HTTP server + SQLite + small modules (chosen).** Keeps every moving part visible and explained in a few files. More C code to write, but fully controlled and dependency-light; SQLite remains the only substantial vendored library.
3. **Static frontend with no backend (rejected).** Violates the requirement that C performs product lookup, price calculation, order validation, and persistence.

## Architecture (chosen approach)

```
Browser (HTML/CSS/JS)
   |  fetch JSON + static assets
   v
C HTTP server (Winsock, thread per connection)
   |-- static files from public/
   |-- /api/products, /api/products/:id
   |-- /api/orders (POST, GET)
   v
api.c -> validation / JSON
   v
db.c (mutex-protected SQLite connection) -> data/caffeine.db
log.c -> logs/app.log
```

### Backend modules

- `src/main.c` — resolve project root, parse `--port`, initialise logging/database, start server.
- `src/server.c/.h` — listen socket, one worker thread per connection, HTTP parsing, static file serving, request-to-API routing.
- `src/api.c/.h` — REST endpoints, validation, status codes, JSON responses.
- `src/db.c/.h` — SQLite lifecycle, schema/seed loading, product and order queries.
- `src/json.c/.h` — growable string buffer with JSON escaping, plus a small recursive-descent JSON parser for request bodies.
- `src/log.c/.h` — thread-safe append-only application log using `FILE*`.

### Data model

- `products`: id, slug, name, category, base_price, short_description, description, image, rating, review_count, is_featured, available_hot, available_cold, roast_level, origin.
- `product_sizes`: product_id, code (`regular`, `medium`, `large`), label, price, sort_order. Base price = regular price.
- `product_tags`: product_id, tag.
- `orders`: id, order_id (unique public ID), customer name/email/phone, fulfillment, notes, subtotal, total, currency, status, created_at.
- `order_items`: id, order_id (FK to orders.id), product_id, product_name, size_code, size_label, temperature, quantity, unit_price, line_total.

Size upcharges: Medium +₹30, Large +₹55 on every drink. The database is the sole source of prices.

### API

- `GET /api/products` — optional query params `category`, `search`, `featured=1`.
- `GET /api/products/:id` — numeric id; 404 for missing products.
- `POST /api/orders` — customer + fulfillment + items (`product_id`, `size`, `temperature`, `quantity`). Never reads prices/totals from the request. Returns 201 with the confirmed order, unique order ID, stored prices, and calculated totals.
- `GET /api/orders` — newest first, with items.
- `GET /api/health` — tiny availability check used by tooling.

Envelope convention: `{ "success": true, ... }` or `{ "success": false, "error": "readable message" }`.

Order ID format: `CAF-YYYYMMDD-XXXXXX` (six uppercase hex characters from time/rand, retried on unique collision).

### Validation rules

- JSON body under 64 KB, at most 20 line items, total quantity at most 50, each quantity an integer 1–20.
- Product must exist; size must exist for that product; temperature must be allowed for that product.
- Name 2–80 characters; email must look like `name@domain.tld`; phone must contain 10–15 digits; fulfillment is `takeaway` or `dine-in`; notes at most 300 characters.
- Client sends only identifiers and quantities. Any client-sent name/price is ignored.

## Frontend structure

- `public/index.html` — Home: reference-style hero (rotated thin frame with coffee-bean/splash art), featured drinks, why choose us, testimonials, opening hours with live open/closed badge, footer.
- `public/shop.html` — Shop: search field, category filters (All, Black, Espresso, Doppio, Milk Coffee, Cold Coffee), three-column card grid, empty/error states.
- `public/product.html?id=N` — Details: fetched product, back navigation, size and hot/cold selection, quantity, live total, favourite, Add to Cart, Buy Now.
- `public/about.html` — mission/vision/values tabs, "Take A Closer Look At Our Craft" four-step sourcing/roasting/grinding/brewing story.
- `public/facilities.html` — seven facility cards with icons and a warm editorial introduction.
- `public/cart.html` — cart editor, demo checkout form, order confirmation with order ID; clearly marked demonstration.

Shared JS modules (plain scripts, no bundler): `api.js`, `store.js` (cart/favourites/demo user in `localStorage`), `ui.js` (toasts, header counts, mobile menu, search overlay, sign-in modal, page transitions), `cards.js` (product card markup), and one page script per page.

Design tokens: cream `#F3E8D5`, beige `#D2B48C`, caramel `#B77A3B`, coffee brown `#654321`, dark espresso `#2C1B12`; Playfair Display headings, Lora body, both self-hosted; thin `#D9C7AC` borders; restrained shadows; 8px spacing system; breakpoints ~1024px and ~720px. Page transitions and reveal animations respect `prefers-reduced-motion`.

### Demo sign-in and favourites

- Sign In opens a modal; name + email are kept in `localStorage` as a demo profile and prefill checkout. The header reflects signed-in state and offers sign-out. This is clearly labelled as browser-only.
- Favourites are stored in `localStorage`, shown as a filled heart everywhere, and there is a "Saved" view toggle in the shop so the feature has a visible result.

## Assets

- Photography: local JPEG files downloaded from Unsplash (coffee drinks, barista, beans, cafe), plus generated hero artwork of roasted beans with an espresso splash if a suitable photograph is not available. Attribution/source links are recorded in `public/assets/images/CREDITS.md`.
- Fonts: self-hosted WOFF2 files for Playfair Display and Lora.
- Icons: inline SVG, consistent 1.5px stroke style.

## Build and run

- `start.bat` starts `bin/caffeine.exe` (building first if needed and a compiler is available) and opens `http://localhost:8080`.
- `build.bat` compiles with bundled `tools/w64devkit/bin/gcc.exe` or a `gcc` on PATH.
- `setup.ps1` re-downloads the toolchain only when someone wants to rebuild on a machine without the included tools.

## Verification plan

- C backend API tests: products list/detail, filters, 404s, order creation with valid data, server-side price/total ignoring forged prices, every validation failure, order listing, unique ID, SQLite state and log file writes.
- Browser UI tests (headless Chromium/Playwright if available, otherwise Chrome screenshots + scripted checks): every page loads without console errors, nav active underline, category filter counts, search, favourites persistence, product detail price recalculations, add to cart/cart count, cart quantity/remove, checkout confirmation with order ID, sign-in modal, responsive screenshots at mobile/tablet/desktop.
- Visual review of screenshots against the four references and refinement until spacing/typography/colour read as premium and consistent.
