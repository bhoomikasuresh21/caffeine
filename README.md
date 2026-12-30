# Caffeine — Coffee Heaven

A complete, beginner-friendly coffee shop website with a **C backend**, a
**SQLite database** and a hand-written **HTML / CSS / JavaScript** front end.

Everything runs locally on Windows: one small `.exe` serves the pages, answers
the JSON API and stores demo orders in a SQLite file. No Python, PHP, Node.js
or internet connection is needed at runtime.

**Live online preview:** <https://bhoomikasuresh21.github.io/caffeine/> — a
permanent GitHub Pages copy of the website. It runs without the C server and
saves demo orders in each visitor's browser; see
[Permanent public link](#permanent-public-link-github-pages-preview) for how it
works and how to update it.

The design is a warm, editorial coffee-shop look: cream `#F3E8D5` paper,
beige `#D2B48C`, caramel `#B77A3B`, coffee brown `#654321` and dark espresso
`#2C1B12`, with Playfair Display headings, Lora body text and self-hosted
coffee photography.

---

## 1. Run it

**The short version:** double-click **`start.bat`**, wait two seconds, and your
browser opens <http://localhost:8080>. Keep the black window open while you
browse; press `Ctrl+C` in it (or close it) to stop the server.

You can also start the server directly:

```bat
bin\caffeine.exe
```

Useful options:

| Command | What it does |
| --- | --- |
| `bin\caffeine.exe` | Start on port 8080 |
| `bin\caffeine.exe --port 8081` | Start on another port |
| `set CAFFEINE_PORT=8081` then `bin\caffeine.exe` | Same, using an environment variable |
| `bin\caffeine.exe --help` | Show usage |
| `set CAFFEINE_NO_BROWSER=1` then `start.bat` | Start without opening a browser tab |

Requirements:

- **Windows 10 or 11 (64-bit).**
- A modern browser (Chrome, Edge, Firefox).
- To simply run the site: nothing else. `bin\caffeine.exe` is ready to use.
- To **rebuild** the C program from source: the bundled compiler in
  `tools\w64devkit` (see [section 6](#6-rebuilding-from-source)). If that
  folder is missing, run `setup.ps1` once — it downloads the compiler for you.

### Working in VS Code

The `.vscode` folder sets the project up for [Visual Studio Code](https://code.visualstudio.com/):

1. Open VS Code, choose **File → Open Folder…**, and pick this project folder (or
   run `code .` inside it).
2. Install the recommended extensions when VS Code asks (C/C++ tooling, Python,
   and optionally REST Client for trying the API by hand).
3. Use **Terminal → Run Task…** to run any of these:

   | Task | What it does |
   | --- | --- |
   | **Caffeine: Build** (also `Ctrl+Shift+B`) | Compile `bin\caffeine.exe` |
   | **Caffeine: Start website** | Run `start.bat` — starts the server and opens the browser |
   | **Caffeine: Share publicly** | Run `share.bat` — opens a temporary public link for phones and other PCs (see below) |
   | **Caffeine: Deploy public preview** | Run `deploy-pages.bat` — publish the permanent GitHub Pages copy of the website |
   | **Caffeine: Setup (first time)** | Download the compiler/SQLite if missing, then build |
   | **Caffeine: Test JSON (unit)** | Compile and run the 52 JSON checks (no server needed) |
   | **Caffeine: Test API** | Run `tests\test_api.py` (start the server first; use a second terminal) |
   | **Caffeine: Test browser E2E** | Run `tests\e2e\e2e.js` in headless Chrome (run `npm install` in `tests\e2e` once; server must be running) |

4. Press **F5** to build an unoptimised copy and start the server under the
   debugger. Set breakpoints in `backend\src\*.c` first. Stop the normal server
   (or use another port) so port 8080 is free.

### Share it on your phone or another PC (temporary public link)

`http://localhost:8080` only works on this computer. To let someone on a
different PC or phone open your site:

1. Double-click **`share.bat`** (or run the VS Code task **Caffeine: Share
   publicly**). It starts the server if needed, then opens a secure public
   tunnel with the free [tunnelmole](https://tunnelmole.com) service.
2. After a few seconds the window prints a link such as
   `https://abc123-ip-….tunnelmole.net`. That link is your live website — open
   it on any phone or PC with internet, or send it to a friend.
3. **Keep both windows open** (the `share.bat` window and the server window)
   while people are visiting. If the link ever stops working, `share.bat`
   waits a few seconds and prints a **fresh link** by itself — send the newest
   address to your visitors. Press `Ctrl+C` in the `share.bat` window to stop
   sharing; the local site keeps working.

Things to know:

- It needs **Node.js** (the LTS installer from <https://nodejs.org>) and an
  internet connection. The first run downloads the small tunnel program.
- The address is **temporary and random**: every run gives a new link, and it
  stops working when you close the window or turn off the PC. The free tunnel
  service also ends tunnels after 12 hours, and it can drop a link sooner if
  your internet connection hiccups. `share.bat` handles this for you: when a
  link drops it automatically creates a new one and prints the new address.
  Always send visitors the **newest** link shown in the window. If you closed
  the window, just run `share.bat` again.
- Only a `share.bat` window that you keep open counts. A link that someone (or
  a helper tool) started in the background belongs to that background job and
  stops when the job ends, even if the server is still running.
- It is the **same demo site**, so visitors can place demo orders (no payment)
  and anyone with the link can call `/api/orders`. Share it only with people
  you trust, and do not type real personal details into the demo.
- The free address contains your internet connection's public IP address.
- On the **same Wi-Fi** you do not need a tunnel at all: other devices can open
  `http://<your-computer's-IP>:8080` (for example `http://192.168.1.20:8080`)
  while the server runs; allow Caffeine through Windows Firewall if asked.
- For a **permanent** public link that keeps working when your PC is off, see
  **Permanent public link (GitHub Pages preview)** just below.

### Permanent public link (GitHub Pages preview)

GitHub Pages gives the project a public HTTPS address that stays online even
when your computer is off: **<https://bhoomikasuresh21.github.io/caffeine/>**.

A free Pages site can only serve static files, so this online copy does not
run the C server. Instead, `deploy\build-pages.js` copies `public\` and adds a
small file, `js/static-demo.js`, that answers the `/api/...` calls inside the
visitor's browser (same URLs and JSON shapes as the C backend, with the menu
bundled from `deploy\static-products.json`). A thin bar at the top of the page
says it is the public preview. Demo orders placed there are checked, priced
and saved only in that visitor's browser (`localStorage` key
`caffeine.static.orders.v1`), so every visitor sees only their own orders.

Publish a new version after you change the website:

1. Edit files in `public\` as usual and test on `http://localhost:8080`.
2. If you changed the menu in `seed.sql`, refresh the snapshot with the server
   running: `curl.exe -s http://127.0.0.1:8080/api/products -o deploy\static-products.json`
3. Double-click **`deploy-pages.bat`** (or run the VS Code task **Caffeine:
   Deploy public preview**). It needs Node.js and pushes the built copy to the
   `gh-pages` branch. A small GitHub Actions workflow
   (`.github/workflows/pages.yml`) then publishes that branch to Pages; the
   live link updates after a minute or so. You can watch it in the repository's
   **Actions** tab, or start it by hand with **Run workflow**.

The real checkout (SQLite database, every visitor's orders stored on the
server) exists only while the C server is running — on your computer or on any
machine where `bin\caffeine.exe` can run.

---

## 2. What is in the website

| Page | File | Highlights |
| --- | --- | --- |
| **Home** | `public/index.html` | "Coffee Heaven" hero, guest-favourite drinks, why choose us, testimonials, live open/closed badge, opening hours, footer |
| **Shop** | `public/shop.html` | Category filters (All, Black, Espresso, Doppio, Milk Coffee, Cold Coffee), instant search, "Saved only" favourites view, shareable filter URLs |
| **Product details** | `public/product.html?id=4` | Photo, description, tags, size and hot/iced choices, quantity stepper, live total, favourite heart, Add to Cart, Buy Now |
| **About Us** | `public/about.html` | "We Craft Coffee With Purpose", Mission / Vision / Our Values tabs, "Take A Closer Look At Our Craft" four-step story |
| **Facilities** | `public/facilities.html` | Free Wi-Fi, comfortable seating, study and work spaces, freshly brewed coffee, takeaway service, charging points, hygienic environment |
| **Cart & checkout** | `public/cart.html` | Edit quantities, remove items, demo customer form, takeaway or dine-in, server-priced order confirmation with a unique order ID |

The shared header appears on every page: **Caffeine.** logo, Home, Shop,
About Us, Facilities, Sign In, search icon and a cart icon with a live item
count. The current page is underlined.

### Menu (base / Regular prices)

| Drink | Category | Regular | Medium (+₹30) | Large (+₹55) |
| --- | --- | ---: | ---: | ---: |
| Cappuccino | Milk Coffee | ₹145 | ₹175 | ₹200 |
| Americano | Black | ₹140 | ₹170 | ₹195 |
| Espresso | Espresso | ₹135 | ₹165 | ₹190 |
| Latte | Milk Coffee | ₹148 | ₹178 | ₹203 |
| Mocha | Milk Coffee | ₹160 | ₹190 | ₹215 |
| Doppio | Doppio | ₹155 | ₹185 | ₹210 |
| Cold Coffee | Cold Coffee | ₹170 | ₹200 | ₹225 |
| Caramel Macchiato | Milk Coffee | ₹190 | ₹220 | ₹245 |
| Flat White | Milk Coffee | ₹165 | ₹195 | ₹220 |

These prices live in `backend/sql/seed.sql`. The browser never decides how
much an order costs — the server looks up every price in the database.

---

## 3. Project map

```text
caffeine/
├─ start.bat               Double-click me: start server + open browser
├─ share.bat               Temporary public link (https://….tunnelmole.net) for phones / other PCs
├─ deploy-pages.bat        Publish the permanent GitHub Pages preview (https://bhoomikasuresh21.github.io/caffeine/)
├─ deploy/
│  ├─ build-pages.js       Builds public/ + js/static-demo.js and pushes it to the gh-pages branch
│  ├─ static-demo.template.js  Browser stand-in for the JSON API, used only by the Pages copy
│  └─ static-products.json Menu snapshot (the 9 drinks) bundled into the Pages copy
├─ build.bat               Compile the C backend into bin\caffeine.exe
├─ setup.ps1               One-time download of the compiler / SQLite (if missing)
├─ bin/caffeine.exe        The compiled server (created by build.bat)
├─ backend/
│  ├─ include/sqlite3.h    SQLite public header
│  ├─ vendor/sqlite3.c     SQLite "amalgamation" (the whole database in one C file)
│  ├─ sql/schema.sql       Tables: products, product_sizes, product_tags, orders, order_items
│  ├─ sql/seed.sql         The 9 drinks, their sizes and tags
│  └─ src/
│     ├─ main.c            Entry point: options, logging, database, server
│     ├─ server.c / .h     Winsock HTTP server: sockets, headers, static files, responses
│     ├─ api.c / .h        JSON API routes, order validation, pricing rules
│     ├─ db.c / .h         SQLite queries and transactions (products, orders)
│     ├─ json.c / .h       Small JSON writer and parser
│     └─ log.c / .h        Thread-safe append-only log file
├─ public/                 Everything the browser downloads
│  ├─ index.html, shop.html, product.html, about.html, facilities.html, cart.html
│  ├─ css/base.css         Design tokens, reset, typography, animations
│  ├─ css/components.css   Header, footer, buttons, cards, forms, dialogs, toasts
│  ├─ css/pages.css        Page layouts and responsive rules
│  ├─ js/utils.js          Formatting (₹, dates), escaping, small DOM helpers
│  ├─ js/api.js            fetch() wrapper for the JSON API
│  ├─ js/store.js          Cart, favourites and demo customer in localStorage
│  ├─ js/cards.js          Product card and state-panel markup
│  ├─ js/ui.js             Header counts, sign-in/search dialogs, mobile menu, toasts, scroll reveal
│  ├─ js/transitions.js    Soft fade between pages
│  ├─ js/home.js, shop.js, product.js, about.js, cart.js   One script per page
│  ├─ favicon.svg
│  └─ assets/
│     ├─ fonts/            Playfair Display + Lora (self-hosted WOFF2)
│     ├─ images/           Photos used by the pages
│     └─ CREDITS.md        Photo and font licences
├─ data/caffeine.db        SQLite database (created automatically on first start)
├─ logs/app.log            Server log (created automatically)
├─ build/sqlite3.o         Compiled SQLite object file (build cache)
├─ tests/
│  ├─ test_json.c          Unit tests for the JSON module
│  ├─ test_api.py          HTTP/API test suite (Python standard library only)
│  └─ e2e/e2e.js           Optional browser end-to-end checks (Playwright)
├─ docs/design.md          Design document and decisions
├─ .vscode/                VS Code build/run/test tasks, settings and debug config
└─ tools/w64devkit/        Bundled C compiler used by build.bat
```

Folders that are generated or downloaded (`bin/`, `build/`, `data/`, `logs/`,
`tools/`, `node_modules/`) are listed in `.gitignore`.

---

## 4. How it works

```text
 Browser (HTML + CSS + JS)
        │  1. GET /index.html, /css/..., /js/...
        │  2. GET /api/products, /api/products/4
        │  3. POST /api/orders  { customer, fulfillment, notes, items }
        ▼
 ┌──────────────────────────────────────────────────────────────┐
 │  caffeine.exe  (C11 + Winsock)                               │
 │                                                              │
 │  server.c   one worker thread per connection                 │
 │             reads the request, sends static files or calls   │
 │             the API router                                    │
 │  api.c      routes /api/*, checks the JSON body,             │
 │             validates every field, builds the reply          │
 │  db.c       SQLite queries: loads the menu, creates orders   │
 │             inside a transaction, lists orders                │
 │  json.c     parses request JSON, writes safe JSON replies    │
 │  log.c      appends events to logs/app.log                   │
 └──────────────────────────────┬───────────────────────────────┘
                                ▼
                     data/caffeine.db  (SQLite)
```

### The life of an order

1. In the cart, the browser keeps only **what** you chose: product id, size,
   temperature and quantity. Prices shown in the cart are a preview.
2. **Place Demo Order** sends `POST /api/orders` with those identifiers.
3. `api.c` validates the customer name, email, phone, fulfilment, notes and
   every item. It ignores any price, total or product name the browser might
   send.
4. `db.c` looks up the real price of each product and size, checks that the
   chosen temperature is offered, calculates `line_total = unit_price × quantity`
   and the order total, and saves everything in one SQLite transaction.
5. The server replies `201 Created` with the confirmed order and a unique ID
   such as `CAF-20261230-3F9A1C`. The cart is cleared and the confirmation
   screen shows exactly what the server saved.

### Backend modules in one line each

| File | Job |
| --- | --- |
| `main.c` | Reads `--port` / `CAFFEINE_PORT`, switches to the project folder, opens the log and database, runs the server |
| `server.c` | Winsock start-up, listening socket, one thread per connection, HTTP parsing and responses, static files from `public/` |
| `api.c` | `/api/health`, `/api/products`, `/api/products/:id`, `/api/orders`; request validation and pricing rules |
| `db.c` | Opens SQLite, applies `schema.sql` and `seed.sql`, product queries, order creation and listing |
| `json.c` | A growable string buffer (`StrBuf`) with JSON escaping, and a small JSON parser for request bodies |
| `log.c` | Thread-safe log lines in `logs/app.log` |

Server limits: request headers up to 32 KB, request bodies up to 64 KB
(larger bodies get a JSON `413`), 5-second socket read timeout, and
`Connection: close` on every response. Static files are served only from
`public/`; `..` path traversal attempts are rejected.

### Browser storage (localStorage)

| Key | Contents |
| --- | --- |
| `caffeine.cart.v1` | Items in the bag (product, size, temperature, quantity) |
| `caffeine.favourites.v1` | Product ids you hearted |
| `caffeine.customer.v1` | Demo sign-in profile: name, email, phone |

These are convenience features for the demo and stay in **your browser only**
— they are never used as a login or as the source of truth for an order.

---

## 5. API reference

All API responses are JSON with an envelope:

- Success: `{ "success": true, ... }`
- Failure: `{ "success": false, "error": "readable message" }`

| Method | Path | Purpose |
| --- | --- | --- |
| `GET` | `/api/health` | Quick check that the server is awake |
| `GET` | `/api/products` | All 9 drinks; optional `category`, `search`, `featured=1` filters (combinable) |
| `GET` | `/api/products/:id` | One drink with its sizes, temperatures, tags, rating and origin |
| `POST` | `/api/orders` | Validate, price and save a demo order; replies `201` |
| `GET` | `/api/orders` | Saved demo orders, newest first, with their items |

Unknown `/api/...` paths return `404` JSON and wrong methods return `405`
with an `Allow` header.

### Examples

> In Windows PowerShell, `curl` is an alias for `Invoke-WebRequest`. Type
> **`curl.exe`** (with `.exe`) to use the real curl, or use `Invoke-RestMethod`
> as shown further down.

**Products**

```bat
curl.exe http://localhost:8080/api/products
curl.exe "http://localhost:8080/api/products?category=Cold%20Coffee"
curl.exe "http://localhost:8080/api/products?search=caramel"
curl.exe "http://localhost:8080/api/products?featured=1"
curl.exe http://localhost:8080/api/products/4
```

`GET /api/products/4` returns:

```json
{
  "success": true,
  "product": {
    "id": 4,
    "slug": "latte",
    "name": "Latte",
    "category": "Milk Coffee",
    "price": 148,
    "short_description": "Silky steamed milk and mellow espresso, finished with a delicate layer of microfoam.",
    "description": "Creamy milk coffee with a smooth finish. ...",
    "image": "/assets/images/product-latte.jpg",
    "rating": 4.8,
    "review_count": 210,
    "is_featured": true,
    "temperatures": ["hot", "cold"],
    "roast_level": "Medium",
    "origin": "Coorg, India",
    "tags": ["Creamy", "Smooth", "Mellow"],
    "sizes": [
      { "code": "regular", "label": "Regular", "price": 148 },
      { "code": "medium", "label": "Medium", "price": 178 },
      { "code": "large", "label": "Large", "price": 203 }
    ]
  }
}
```

**Place a demo order**

Save this as `order.json`:

```json
{
  "customer": {
    "name": "Ananya Rao",
    "email": "ananya.rao@example.com",
    "phone": "98765 43210"
  },
  "fulfillment": "takeaway",
  "notes": "Less ice, please.",
  "items": [
    { "product_id": 4, "size": "medium", "temperature": "cold", "quantity": 2 }
  ]
}
```

Temperature values are `hot` or `cold` (the website displays `cold` as
"Iced").

```bat
curl.exe -X POST http://localhost:8080/api/orders -H "Content-Type: application/json" --data-binary "@order.json"
```

Or with PowerShell:

```powershell
$body = @{
  customer    = @{ name = "Ananya Rao"; email = "ananya.rao@example.com"; phone = "98765 43210" }
  fulfillment = "takeaway"
  notes       = "Less ice, please."
  items       = @(@{ product_id = 4; size = "medium"; temperature = "cold"; quantity = 2 })
} | ConvertTo-Json -Depth 5

Invoke-RestMethod -Method Post -Uri http://localhost:8080/api/orders -ContentType 'application/json' -Body $body
```

The reply (`201 Created`) is the server-confirmed order:

```json
{
  "success": true,
  "message": "Order placed successfully",
  "order": {
    "order_id": "CAF-20261230-3F9A1C",
    "status": "confirmed",
    "fulfillment": "takeaway",
    "notes": "Less ice, please.",
    "customer": { "name": "Ananya Rao", "email": "ananya.rao@example.com", "phone": "98765 43210" },
    "subtotal": 356,
    "total": 356,
    "currency": "INR",
    "created_at": "2026-12-30T13:27:31Z",
    "items": [
      {
        "product_id": 4,
        "name": "Latte",
        "size": "medium",
        "size_label": "Medium",
        "temperature": "cold",
        "quantity": 2,
        "unit_price": 178,
        "line_total": 356,
        "image": "/assets/images/product-latte.jpg"
      }
    ]
  }
}
```

**Saved orders**

```bat
curl.exe http://localhost:8080/api/orders
```

```powershell
(Invoke-RestMethod http://localhost:8080/api/products).count       # 9
(Invoke-RestMethod http://localhost:8080/api/orders).orders[0]     # newest order
```

### Order validation rules

The server is strict on purpose, and always answers with a readable `400`
message when something is wrong:

| Field | Rule |
| --- | --- |
| Body | Valid JSON object, under 64 KB |
| `customer.name` | 2–80 characters |
| `customer.email` | Looks like `name@domain.tld`, up to 120 characters |
| `customer.phone` | Contains 10–15 digits (spaces, `+` and `-` are allowed) |
| `fulfillment` | `"takeaway"` or `"dine-in"` |
| `notes` | Optional text, up to 300 characters |
| `items` | 1–20 line items; each is an object |
| `items[].product_id` | Must exist on the menu |
| `items[].size` | Must exist for that product (`regular`, `medium`, `large`) |
| `items[].temperature` | Must be offered for that product (`hot` / `cold`) |
| `items[].quantity` | Whole number from 1 to 20; total cups across the order at most 50 |

Any `price`, `total`, `name` or similar fields sent inside an item are
ignored. Prices come from the database, and order IDs look like
`CAF-YYYYMMDD-XXXXXX`.

---

## 6. Rebuilding from source

The C sources compile with GCC. A ready-to-use compiler is included in
`tools\w64devkit`; `build.bat` finds it automatically (or falls back to a
`gcc` on your `PATH`).

```bat
build.bat
```

`build.bat` runs two steps:

1. Compile SQLite once: `gcc -c backend\vendor\sqlite3.c -o build\sqlite3.o`
2. Compile the server with warnings turned on and link it statically:

```bat
tools\w64devkit\bin\gcc.exe -std=c11 -O2 -Wall -Wextra -Wpedantic ^
    -Ibackend\include -Ibackend\src ^
    backend\src\main.c backend\src\server.c backend\src\api.c ^
    backend\src\db.c backend\src\json.c backend\src\log.c ^
    build\sqlite3.o -o bin\caffeine.exe -lws2_32 -static
```

Stop a running server before rebuilding so Windows lets the compiler replace
`bin\caffeine.exe`.

### If `tools\w64devkit` or `bin\caffeine.exe` is missing

Run the one-time setup script (it uses the internet only to fetch what is
missing):

```powershell
powershell -ExecutionPolicy Bypass -File setup.ps1
```

It:

1. downloads **w64devkit 2.12.1** (about 66 MB) into `tools\w64devkit` if
   `tools\w64devkit\bin\gcc.exe` is missing;
2. restores the SQLite amalgamation into `backend\vendor\sqlite3.c` and
   `backend\include\sqlite3.h` if those files were deleted (they are normally
   shipped with the project);
3. calls `build.bat`.

Then start the site with `start.bat` again.

---

## 7. Database and logs

| What | Where | Notes |
| --- | --- | --- |
| Database | `data\caffeine.db` | Created and seeded automatically the first time the server starts |
| Schema | `backend\sql\schema.sql` | 5 tables, foreign keys and `CHECK` constraints |
| Seed data | `backend\sql\seed.sql` | 9 products, 27 sizes, 27 tags |
| Log | `logs\app.log` | Requests, orders, rejected orders and errors; appended across restarts |

Both folders are created automatically if missing.

**See the stored orders:**

```powershell
Invoke-RestMethod http://localhost:8080/api/orders | ConvertTo-Json -Depth 5
```

**Reset everything to a clean shop:** stop the server (Ctrl+C), delete the
`data` folder (or `data\caffeine.db*`), then start it again. The menu is
re-seeded and the order list starts empty. Delete `logs\app.log` too if you
want a fresh log.

> Money is stored as whole rupees (`INTEGER`), so there are no floating-point
> rounding surprises. SQLite access is serialised with a lock inside
> `db.c`, which keeps concurrent browser requests safe.

---

## 8. Tests

### JSON unit tests (no server needed)

```bat
tools\w64devkit\bin\gcc.exe -std=c11 -O2 -Wall -Wextra -Wpedantic -Ibackend\src tests\test_json.c backend\src\json.c -o tests\test_json.exe
tests\test_json.exe
```

Expected ending: `52 checks, 0 failed`.

### API and HTTP tests (server must be running)

```bat
python -W ignore tests/test_api.py
```

- Uses only the Python 3 standard library. If `python` is not installed, any
  Python 3.9+ works.
- Runs 27 tests covering the menu, filtering and search, single products,
  404/405/413 responses, security headers, path traversal, every order
  validation failure, server-side pricing (forged prices are ignored),
  persistence via `GET /api/orders`, and unique order IDs.
- The tests **create demo orders** in the running database. Reset the
  database (section 7) when you want an empty order list again.
- Point the tests at another address with the `CAFFEINE_TEST_URL` environment
  variable, for example `set CAFFEINE_TEST_URL=http://127.0.0.1:8081`.

### Browser end-to-end tests (optional, Node.js)

`tests/e2e/e2e.js` drives real Google Chrome through Playwright: navigation,
filters, search, favourites, product options and totals, cart editing,
checkout validation, a real demo order and its confirmation, sign-in, the
search dialog, About tabs, the mobile menu and horizontal-overflow checks at
390 / 768 / 1440 pixels.

```bat
cd tests\e2e
npm install
node e2e.js
```

- Needs Node.js 18+ and Google Chrome installed
  (`C:\Program Files\Google\Chrome\Application\chrome.exe`, or set
  `CHROME_PATH`).
- The site must already be running. The script uses
  `http://127.0.0.1:8080` by default; set `CAFFEINE_TEST_URL` to change it.
- Screenshots are written to `tests\screenshots\` (ignored by git).
- Expected ending: `168 passed, 0 failed`. Like the API tests, it creates a
  couple of demo orders.

---

## 9. Demo limitations

This is a learning/demo project, not an online shop. On purpose:

- **No real payment** is taken anywhere. Checkout is labelled "Demo
  checkout" / "Demo only" and the confirmation explains that no coffee is
  being prepared.
- **Sign In is not real authentication.** Name, email and phone are kept in
  your browser's `localStorage` to prefill the checkout form. There are no
  passwords, accounts or sessions on the server.
- **Favourites and the cart** live in `localStorage` too; clearing site data
  clears them.
- **`GET /api/orders` has no login.** It lists every demo order stored on
  this computer. Do not put personal data you care about into the demo.
- **HTTP only, local use.** The server speaks plain HTTP and is meant for
  `localhost` (it listens on all network interfaces, so a Windows Firewall
  prompt may appear the first time; allowing it lets other devices on your
  network open the site too).
- **Prices are fixed in Indian rupees** (₹, `INR`) in `seed.sql`; there is no
  admin panel or payment gateway.
- **Public sharing is temporary.** `share.bat` uses a free third-party tunnel,
  so the link only works while your PC is on and the `share.bat` window is
  open, and it changes on every run. The free tunnel ends after 12 hours and
  can drop earlier if the connection hiccups; leave the `share.bat` window open
  and it prints a fresh link automatically (send visitors the newest one).
  Anyone with the link can browse the demo,
  place demo orders and read `GET /api/orders` — there is no login, so share it
  only with people you trust.
- **The GitHub Pages preview is static.** The online copy at
  <https://bhoomikasuresh21.github.io/caffeine/> runs without the C server: its
  menu comes from a bundled snapshot (`deploy\static-products.json`), and demo
  orders are checked, priced and stored in each visitor's own browser only —
  nothing is sent to a server and other visitors cannot see those orders. The
  SQLite database and server-side pricing described in this README apply
  whenever the real `caffeine.exe` server is running.

---

## 10. Credits

- **Photography:** Unsplash photos (Unsplash License), Pexels photos (Pexels
  License) and one Flickr photo by Theo Crazzolara (CC BY 2.0) for the hero.
  Every file is listed with its source in
  [`public/assets/CREDITS.md`](public/assets/CREDITS.md).
- **Fonts:** Playfair Display by Claus Eggers Sørensen and Lora by Cyreal,
  both under the SIL Open Font License 1.1, self-hosted as WOFF2 in
  `public/assets/fonts/`.
- **Icons:** small inline SVG drawings made for this project.
- **Code:** C backend, SQLite schema, JSON parser, front end and tests written
  for this project. SQLite itself is public domain.

---

## 11. Troubleshooting

| Problem | Fix |
| --- | --- |
| `Could not listen on port 8080 ... Is another copy already running?` | Another Caffeine (or app) is using the port. Close the other Caffeine window, or run `taskkill /IM caffeine.exe /F` in a terminal. To find the culprit: `Get-NetTCPConnection -LocalPort 8080 -State Listen` (look at `OwningProcess`). Or simply use another port: `bin\caffeine.exe --port 8081` and open <http://localhost:8081>. |
| The `start.bat` window opens and closes immediately | Open a terminal in the project folder and run `start.bat` there to read the message, or run `bin\caffeine.exe` directly. |
| `Could not build Caffeine` / `No C compiler found` | Run `powershell -ExecutionPolicy Bypass -File setup.ps1` once (internet needed), then `start.bat`. |
| PowerShell says running scripts is disabled | Use the full command `powershell -ExecutionPolicy Bypass -File setup.ps1`. |
| `build.bat` fails with "Permission denied" while writing `bin\caffeine.exe` | The server is still running. Stop it (Ctrl+C) and build again. |
| Code changes do not appear after editing `.c` files | Rebuild with `build.bat` and restart the server. HTML/CSS/JS changes only need a browser refresh. |
| An image looks unchanged after you replace it | Images are cached for one day; press `Ctrl+F5` for a hard refresh. HTML, CSS and JS are always revalidated. |
| The page loads but the menu says it could not be loaded | Make sure the server window is still open and the address is `http://localhost:8080` (not `file://`). Check `logs\app.log` for details. |
| A fresh copy of the folder has no `bin\` or `data\` | Run `setup.ps1` (or `build.bat`) and then `start.bat`; the database is created automatically. |
| I want to start over with no orders | Stop the server, delete the `data` folder, start again. |

---

## 12. Documentation for the curious

- `docs/design.md` — the design brief, architecture, data model, validation
  rules and verification plan.
- `docs/superpowers/plans/2026-12-30-caffeine.md` — the step-by-step build
  plan used while making the project.
- `backend/src/*.c` — generously commented; start with `main.c`, then
  `server.c` and `api.c`.
