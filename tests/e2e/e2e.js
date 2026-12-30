/*
 * End-to-end browser checks for the Caffeine site.
 *
 * Drives real Google Chrome through Playwright. Start the server first
 * (double-click start.bat), then from this folder run:
 *
 *     npm install
 *     node e2e.js
 *
 * Optional environment variables:
 *   CAFFEINE_TEST_URL  site to test       (default http://127.0.0.1:8080)
 *   CHROME_PATH        Chrome executable  (default: standard Windows install path)
 *   E2E_SHOTS          screenshot folder  (default ..\screenshots, ignored by git)
 *
 * The test uses its own fresh browser profile, so it starts with an empty
 * bag and no saved favourites. It places two demo orders (one takeaway,
 * one dine-in) in the running database when the checkout checks run.
 */
const { chromium } = require('playwright-core');
const fs = require('fs');
const path = require('path');

const BASE = (process.env.CAFFEINE_TEST_URL || 'http://127.0.0.1:8080').replace(/\/+$/, '') + '/';
const SHOTS = process.env.E2E_SHOTS || process.argv[2] || path.join(__dirname, '..', 'screenshots');
fs.mkdirSync(SHOTS, { recursive: true });
const CHROME = process.env.CHROME_PATH || 'C:/Program Files/Google/Chrome/Application/chrome.exe';

let passed = 0;
const failures = [];
function check(name, cond, detail) {
  if (cond) { passed++; console.log('  PASS ' + name); }
  else { failures.push(name + (detail !== undefined ? ' :: ' + JSON.stringify(detail) : '')); console.log('  FAIL ' + name + (detail !== undefined ? ' :: ' + JSON.stringify(detail) : '')); }
}
function eq(name, actual, expected) { check(name, actual === expected, { actual, expected }); }

(async () => {
  const browser = await chromium.launch({ executablePath: CHROME, headless: true });
  const ctx = await browser.newContext({ viewport: { width: 1440, height: 900 } });
  const page = await ctx.newPage();
  const errors = [];
  page.on('console', m => { if (m.type() === 'error') errors.push('CONSOLE ' + m.text()); });
  page.on('pageerror', e => errors.push('PAGEERROR ' + e.message));
  page.on('requestfailed', r => errors.push('REQFAIL ' + r.url() + ' ' + (r.failure() && r.failure().errorText)));

  const shot = async name => { await page.screenshot({ path: path.join(SHOTS, name), fullPage: true }); };
  const count = sel => page.locator(sel).count();
  const text = async sel => (await page.locator(sel).first().innerText()).replace(/\s+/g, ' ').trim();

  /* ------------------------------------------------------------------ */
  console.log('\n== A. Home + Shop ==');
  await page.goto(BASE + 'index.html', { waitUntil: 'networkidle' });
  await page.waitForSelector('#featured-grid .product-card');
  eq('home featured cards', await count('#featured-grid .product-card'), 4);
  const homeNames = await page.locator('#featured-grid .product-card__name').allInnerTexts();
  console.log('  featured:', homeNames.join(' | '));
  const heroP = await text('.hero-desc');
  eq('hero paragraph exact', heroP, 'Step into a space where every cup is brewed with care. We select high-quality beans, roast them to perfection, and craft each drink to deliver rich flavour, balance and aroma in every sip.');
  const h1 = await text('h1.hero-title');
  check('hero heading Coffee Heaven', /Coffee\s*Heaven/.test(h1), h1);
  eq('home nav active', await text('#primary-nav a.is-active'), 'Home');
  eq('featured heart aria-pressed=false initially', await page.locator('#featured-grid .favorite-btn').first().getAttribute('aria-pressed'), 'false');

  // Heart on home saves favourite + toast + persists after reload
  await page.locator('#featured-grid .favorite-btn').first().click();
  await page.waitForTimeout(250);
  eq('home heart toggles to true', await page.locator('#featured-grid .favorite-btn').first().getAttribute('aria-pressed'), 'true');
  check('favourite toast shown', (await text('#toast-region')).length > 0, await text('#toast-region'));
  await page.locator('#featured-grid .favorite-btn').first().click(); // undo so shop "saved" tests start clean
  await page.waitForTimeout(150);
  eq('home heart toggles back to false', await page.locator('#featured-grid .favorite-btn').first().getAttribute('aria-pressed'), 'false');

  // Hero View All -> shop
  await page.locator('.hero-actions a.btn--dark').click();
  await page.waitForURL('**/shop.html', { timeout: 5000 });
  await page.waitForSelector('#shop-grid .product-card');
  eq('hero View All goes to shop', new URL(page.url()).pathname, '/shop.html');
  eq('shop nav active', await text('#primary-nav a.is-active'), 'Shop');
  check('active nav has aria-current=page', await page.locator('#primary-nav a.is-active').getAttribute('aria-current') === 'page');
  eq('shop shows 9 coffees', await count('#shop-grid .product-card'), 9);
  eq('shop status text', await text('#shop-count'), 'Showing 9 of 9 coffees');
  eq('clear filters hidden initially', await page.locator('#clear-filters').isHidden(), true);

  // Filter counts
  const expectedCats = { 'Black': 1, 'Espresso': 1, 'Doppio': 1, 'Milk Coffee': 5, 'Cold Coffee': 1, 'All': 9 };
  for (const [cat, n] of Object.entries(expectedCats)) {
    await page.locator('.filter-tab[data-category="' + cat + '"]').click();
    await page.waitForTimeout(120);
    const c = await count('#shop-grid .product-card');
    const pressed = await page.locator('.filter-tab[data-category="' + cat + '"]').getAttribute('aria-pressed');
    eq('filter ' + cat + ' count', c, n);
    eq('filter ' + cat + ' aria-pressed', pressed, 'true');
    eq('filter ' + cat + ' status', await text('#shop-count'), 'Showing ' + n + ' of 9 coffees');
    const names = (await page.locator('#shop-grid .product-card__name').allInnerTexts()).map(s => s.trim());
    console.log('    ' + cat + ':', names.join(', '));
    if (cat === 'Milk Coffee') await shot('shop-milk-coffee.png');
  }

  // Search
  await page.locator('#shop-search').fill('caramel');
  await page.waitForTimeout(350);
  eq('search "caramel" count', await count('#shop-grid .product-card'), 1);
  eq('search "caramel" result', (await text('#shop-grid .product-card__name')), 'Caramel Macchiato');
  check('search "caramel" in URL', decodeURIComponent(page.url()).includes('search=caramel'), page.url());
  eq('clear filters visible with search', await page.locator('#clear-filters').isVisible(), true);

  // Case-insensitivity + description match
  await page.locator('#shop-search').fill('JAGGERY');
  await page.waitForTimeout(300);
  const jaggeryCount = await count('#shop-grid .product-card');
  check('search "JAGGERY" finds Cold Coffee via description (1)', jaggeryCount === 1 && (await text('#shop-grid .product-card__name')) === 'Cold Coffee', { jaggeryCount });
  await page.locator('#shop-search').fill('zzzz');
  await page.waitForTimeout(300);
  eq('search no match shows empty panel', await count('#shop-grid .shop-empty'), 1);
  eq('search no match status', await text('#shop-count'), 'Showing 0 of 9 coffees');
  await shot('shop-empty.png');
  await page.locator('#shop-grid [data-clear-filters]').click();
  await page.waitForTimeout(200);
  eq('clear all filters restores 9', await count('#shop-grid .product-card'), 9);
  eq('search input cleared', await page.locator('#shop-search').inputValue(), '');

  // Saved only with no favourites
  await page.locator('#saved-toggle').click();
  await page.waitForTimeout(200);
  eq('saved-only empty panel shown', await count('#shop-grid .shop-empty'), 1);
  check('saved-only empty title', (await text('#shop-grid .state-panel')).includes('No favourites saved yet'), await text('#shop-grid .state-panel'));
  await page.locator('#saved-toggle').click();
  await page.waitForTimeout(200);

  // Favourite from shop card, saved-only filter
  await page.locator('#shop-grid .product-card', { hasText: 'Cold Coffee' }).locator('.favorite-btn').click();
  await page.waitForTimeout(200);
  eq('shop heart pressed', await page.locator('#shop-grid .product-card', { hasText: 'Cold Coffee' }).locator('.favorite-btn').getAttribute('aria-pressed'), 'true');
  await page.locator('#saved-toggle').click();
  await page.waitForTimeout(200);
  eq('saved-only shows 1 favourite', await count('#shop-grid .product-card'), 1);
  eq('saved-only shows Cold Coffee', await text('#shop-grid .product-card__name'), 'Cold Coffee');
  await page.reload({ waitUntil: 'networkidle' });
  await page.waitForSelector('#shop-grid .product-card');
  eq('favourite + saved filter survive reload', await count('#shop-grid .product-card'), 1);
  await page.locator('#saved-toggle').click();
  await page.waitForTimeout(150);
  eq('after toggling saved off, all 9 shown', await count('#shop-grid .product-card'), 9);

  // Category + search combined
  await page.locator('.filter-tab[data-category="Milk Coffee"]').click();
  await page.locator('#shop-search').fill('mocha');
  await page.waitForTimeout(350);
  eq('Milk Coffee + mocha = 1', await count('#shop-grid .product-card'), 1);
  eq('Milk Coffee + mocha name', await text('#shop-grid .product-card__name'), 'Mocha');
  await page.locator('#clear-filters').click();
  await page.waitForTimeout(200);

  /* ------------------------------------------------------------------ */
  console.log('\n== B. Product detail + Cart + Checkout ==');
  // Open Latte from shop card link
  await page.locator('#shop-grid .product-card', { hasText: 'Latte' }).locator('.product-card__name a').click();
  await page.waitForURL(/product\.html\?id=\d+$/, { timeout: 5000 });
  await page.waitForSelector('#product-content:not([hidden])');
  eq('Latte product name', await text('#product-name'), 'Latte');
  eq('Latte title', await page.title(), 'Latte | Caffeine');
  const sizes = await page.locator('#size-options [data-size]').evaluateAll(els => els.map(e => e.getAttribute('data-size') + '=' + e.querySelector('span').textContent));
  eq('Latte sizes', JSON.stringify(sizes), JSON.stringify(['regular=₹148', 'medium=₹178', 'large=₹203']));
  eq('Latte default total', await text('#product-total'), '₹148');
  eq('Latte default breakdown', await text('#total-breakdown'), '1 × Regular · Hot');
  eq('qty decrease disabled at 1', await page.locator('#qty-decrease').isDisabled(), true);
  await page.locator('#size-options [data-size="medium"]').click();
  eq('Latte medium total', await text('#product-total'), '₹178');
  eq('medium aria-checked', await page.locator('#size-options [data-size="medium"]').getAttribute('aria-checked'), 'true');
  eq('regular aria-checked false', await page.locator('#size-options [data-size="regular"]').getAttribute('aria-checked'), 'false');
  await page.locator('#qty-increase').click();
  eq('qty 2 total = 356', await text('#product-total'), '₹356');
  eq('qty 2 breakdown', await text('#total-breakdown'), '2 × Medium · Hot');
  eq('qty output', await text('#qty-value'), '2');
  await page.locator('#temperature-options [data-temperature="cold"]').click();
  eq('cold selection shows Iced label', await text('#total-breakdown'), '2 × Medium · Iced');
  await page.locator('#temperature-options [data-temperature="hot"]').click();

  // Keyboard radio navigation on size group
  await page.locator('#size-options [data-size="medium"]').focus();
  await page.keyboard.press('ArrowRight');
  eq('ArrowRight moves to large', await page.locator('#size-options [data-size="large"]').getAttribute('aria-checked'), 'true');
  eq('large total for qty 2 = 406', await text('#product-total'), '₹406');
  await page.keyboard.press('ArrowLeft');
  eq('ArrowLeft returns to medium', await page.locator('#size-options [data-size="medium"]').getAttribute('aria-checked'), 'true');
  eq('back to 356', await text('#product-total'), '₹356');

  // Favourite on product page
  await page.locator('#product-favorite').click();
  await page.waitForTimeout(150);
  eq('product favourite pressed', await page.locator('#product-favorite').getAttribute('aria-pressed'), 'true');
  await page.locator('#product-favorite').click();
  await page.waitForTimeout(150);

  // Add to cart (Latte x2 medium hot = 356)
  eq('cart count starts at 0', await text('[data-cart-count]'), '0');
  await page.locator('#add-to-cart').click();
  await page.waitForTimeout(200);
  eq('cart count 2 after add', await text('[data-cart-count]'), '2');
  check('add-to-cart toast', (await text('#toast-region')).includes('Latte'), await text('#toast-region'));
  await shot('product-latte.png');

  // Buy Now with qty 3? bump quantity to 1 for a second line of same product different size
  await page.locator('#size-options [data-size="regular"]').click();
  await page.locator('#qty-increase').click(); // qty 2 regular hot? currently qty is 2 -> 3
  eq('qty 3 regular total = 444', await text('#product-total'), '₹444');
  await page.locator('#buy-now').click();
  await page.waitForURL('**/cart.html?checkout=1', { timeout: 5000 });
  await page.waitForSelector('#cart-filled:not([hidden])');
  eq('Buy Now opens cart and cleans the shortcut from URL', new URL(page.url()).pathname + new URL(page.url()).search, '/cart.html');
  eq('cart has 2 lines (same coffee, different size)', await count('#cart-list .cart-item'), 2);
  const lineTexts = (await page.locator('#cart-list .cart-item').allInnerTexts()).map(s => s.replace(/\s+/g, ' ').trim());
  console.log('  cart lines:', JSON.stringify(lineTexts));
  eq('cart count badge 5', await text('[data-cart-count]'), '5');
  eq('cart subtotal 800', await text('#summary-subtotal'), '₹800');
  eq('cart total 800', await text('#summary-total'), '₹800');
  eq('cart line count label', await text('#cart-line-count'), '(5 cups)');
  await shot('cart-filled.png');

  // Checkout focus request -> name field focused?
  await page.waitForTimeout(700);
  const focusedId = await page.evaluate(() => document.activeElement && document.activeElement.id);
  check('checkout prefill/focus lands on a form field', ['customer-name', 'customer-email', 'customer-phone'].includes(focusedId), focusedId);

  // Cart quantity +/-, remove
  const firstKey = await page.locator('#cart-list .cart-item').first().getAttribute('data-key');
  await page.locator('[data-action="increase"][data-key="' + firstKey + '"]').click();
  await page.waitForTimeout(200);
  eq('increase first line -> subtotal 978', await text('#summary-subtotal'), '₹978');
  eq('badge after increase', await text('[data-cart-count]'), '6');
  await page.locator('[data-action="decrease"][data-key="' + firstKey + '"]').click();
  await page.waitForTimeout(200);
  eq('decrease first line -> subtotal 800', await text('#summary-subtotal'), '₹800');
  // Remove the regular line
  const regularKey = await page.locator('#cart-list .cart-item', { hasText: 'Regular' }).getAttribute('data-key');
  await page.locator('[data-action="remove"][data-key="' + regularKey + '"]').click();
  await page.waitForTimeout(250);
  eq('remove line -> 1 line left', await count('#cart-list .cart-item'), 1);
  eq('remove line -> subtotal 356', await text('#summary-subtotal'), '₹356');
  eq('badge after remove', await text('[data-cart-count]'), '2');

  // Add two more products from product pages: Cold Coffee (id 7) and Espresso (id 3)
  await page.goto(BASE + 'product.html?id=7', { waitUntil: 'networkidle' });
  await page.waitForSelector('#product-content:not([hidden])');
  eq('Cold Coffee name', await text('#product-name'), 'Cold Coffee');
  const coldTemps = await page.locator('#temperature-options [data-temperature]').evaluateAll(els => els.map(e => e.getAttribute('data-temperature')));
  eq('Cold Coffee temperatures only cold', JSON.stringify(coldTemps), JSON.stringify(['cold']));
  eq('Cold Coffee label text', await text('#temperature-hint'), 'This coffee is served iced only.');
  eq('Cold Coffee default total', await text('#product-total'), '₹170');
  await page.locator('#add-to-cart').click();
  await page.waitForTimeout(200);
  await page.goto(BASE + 'product.html?id=3', { waitUntil: 'networkidle' });
  await page.waitForSelector('#product-content:not([hidden])');
  eq('Espresso name', await text('#product-name'), 'Espresso');
  const espTemps = await page.locator('#temperature-options [data-temperature]').evaluateAll(els => els.map(e => e.getAttribute('data-temperature')));
  eq('Espresso temperatures only hot', JSON.stringify(espTemps), JSON.stringify(['hot']));
  eq('Espresso default total', await text('#product-total'), '₹135');
  await page.locator('#add-to-cart').click();
  await page.waitForTimeout(200);
  eq('badge 4 after adding Cold Coffee + Espresso', await text('[data-cart-count]'), '4');

  // Unknown product -> friendly error
  await page.goto(BASE + 'product.html?id=999', { waitUntil: 'networkidle' });
  await page.waitForSelector('#product-error:not([hidden])');
  check('unknown product shows friendly error', (await text('#product-error')).includes('We could not find that coffee'), await text('#product-error'));
  await shot('product-missing.png');

  await page.goto(BASE + 'cart.html', { waitUntil: 'networkidle' });
  await page.waitForSelector('#cart-filled:not([hidden])');
  eq('cart fresh view 3 lines', await count('#cart-list .cart-item'), 3);
  eq('cart subtotal 661', await text('#summary-subtotal'), '₹661');
  eq('cart total 661', await text('#summary-total'), '₹661');

  // Empty submit -> validation errors, no POST
  let orderRequests = [];
  page.on('request', r => { if (r.method() === 'POST' && r.url().includes('/api/orders')) orderRequests.push(r.url()); });
  await page.locator('#place-order-btn').click();
  await page.waitForTimeout(400);
  const errName = await text('[data-error-for="name"]');
  const errEmail = await text('[data-error-for="email"]');
  const errPhone = await text('[data-error-for="phone"]');
  check('empty submit -> name error', /name/i.test(errName), errName);
  check('empty submit -> email error', /email/i.test(errEmail), errEmail);
  check('empty submit -> phone error', /phone/i.test(errPhone), errPhone);
  eq('no POST on invalid form', orderRequests.length, 0);
  eq('cart still visible after invalid submit', await page.locator('#cart-filled').isVisible(), true);
  await shot('cart-validation.png');

  // Invalid email only
  await page.locator('#customer-name').fill('Ananya Rao');
  await page.locator('#customer-email').fill('ananya@');
  await page.locator('#customer-phone').fill('98765 43210');
  await page.locator('#place-order-btn').click();
  await page.waitForTimeout(300);
  check('bad email -> email error only', (await page.locator('[data-error-for="email"]').isVisible()) && (await page.locator('[data-error-for="name"]').isHidden()), await text('[data-error-for="email"]'));
  eq('no POST on bad email', orderRequests.length, 0);

  // Valid submit
  await page.locator('#customer-email').fill('ananya.rao@example.com');
  await page.locator('.choice-card', { hasText: 'Dine-in' }).click();
  check('Dine-in radio checked after clicking card', await page.locator('input[name="fulfillment"][value="dine-in"]').isChecked());
  await page.locator('#order-notes').fill('Less sugar, please. Dine-in table near the window.');
  await page.locator('#place-order-btn').click();
  await page.waitForSelector('#order-confirmation:not([hidden])', { timeout: 10000 });
  const confirmText = await text('#order-confirmation');
  console.log('  confirmation:', confirmText.slice(0, 260));
  const orderId = await text('.confirmation__id strong');
  check('confirmation has order id', /^[A-Z0-9-]{6,}$/.test(orderId), orderId);
  check('confirmation thanks first name', confirmText.includes('Thank you, Ananya!'), confirmText.slice(0, 80));
  check('confirmation shows Dine-in', confirmText.includes('Dine-in'));
  check('confirmation shows total ₹661', confirmText.includes('₹661'));
  check('confirmation mentions demo', /demonstration order/i.test(confirmText));
  eq('cart badge reset to 0 after order', await text('[data-cart-count]'), '0');
  eq('cart filled hidden after order', await page.locator('#cart-filled').isHidden(), true);
  eq('cart empty hidden after order', await page.locator('#cart-empty').isHidden(), true);
  await shot('cart-confirmation.png');
  // Order persisted in backend?
  const ordersRes = await page.evaluate(async () => { const r = await fetch('/api/orders'); return { status: r.status, body: await r.json() }; });
  const ordersList = ordersRes.body.orders || ordersRes.body.data || [];
  const savedOrder = ordersList.find(o => o.order_id === orderId);
  check('order visible via GET /api/orders', !!savedOrder, { status: ordersRes.status, keys: Object.keys(ordersRes.body), count: ordersList.length });
  if (savedOrder) {
    eq('backend total 661', savedOrder.total, 661);
    eq('backend fulfillment dine-in', savedOrder.fulfillment, 'dine-in');
    check('backend notes stored', String(savedOrder.notes || '').includes('Less sugar'), savedOrder.notes);
  }
  const itemSum = savedOrder ? savedOrder.items.reduce((s, i) => s + i.line_total, 0) : null;
  eq('backend line totals sum to total', itemSum, 661);

  // Reload after order: empty state, no confirmation
  await page.reload({ waitUntil: 'networkidle' });
  await page.waitForSelector('#cart-empty:not([hidden])');
  eq('after reload bag empty', await page.locator('#cart-empty').isVisible(), true);
  eq('after reload confirmation hidden', await page.locator('#order-confirmation').isHidden(), true);

  /* ------------------------------------------------------------------ */
  console.log('\n== C. Sign in modal, search modal, About, Facilities ==');
  await page.goto(BASE + 'index.html', { waitUntil: 'networkidle' });
  await page.locator('[data-open-signin]').first().click();
  await page.waitForSelector('#signin-modal[open]');
  await page.locator('#signin-form button[type="submit"]').click();
  await page.waitForTimeout(200);
  check('sign-in empty -> error message', (await text('#signin-error')).length > 10, await text('#signin-error'));
  await page.locator('#signin-name').fill('Rohan Verma');
  await page.locator('#signin-email').fill('rohan@example.com');
  await page.locator('#signin-phone').fill('12345');
  await page.locator('#signin-form button[type="submit"]').click();
  await page.waitForTimeout(200);
  check('sign-in bad phone -> error', (await text('#signin-error')).includes('phone'), await text('#signin-error'));
  await page.locator('#signin-phone').fill('98765 43210');
  await page.locator('#signin-form button[type="submit"]').click();
  await page.waitForTimeout(400);
  eq('sign-in modal closes after save', await page.locator('#signin-modal[open]').count(), 0);
  const signinLabel = await text('[data-open-signin]');
  check('header shows first name after sign-in', signinLabel.includes('Rohan'), signinLabel);
  await page.reload({ waitUntil: 'networkidle' });
  check('sign-in persists after reload', (await text('[data-open-signin]')).includes('Rohan'), await text('[data-open-signin]'));
  const storedCustomer = await page.evaluate(() => localStorage.getItem('caffeine.customer.v1') || localStorage.getItem('caffeine_demo_customer') || JSON.stringify(Object.keys(localStorage)));
  console.log('  localStorage keys:', await page.evaluate(() => Object.keys(localStorage).join(', ')));
  // Cart form prefill from saved customer
  await page.goto(BASE + 'product.html?id=1', { waitUntil: 'networkidle' });
  await page.waitForSelector('#product-content:not([hidden])');
  await page.locator('#add-to-cart').click();
  await page.waitForTimeout(200);
  await page.goto(BASE + 'cart.html', { waitUntil: 'networkidle' });
  await page.waitForSelector('#cart-filled:not([hidden])');
  eq('checkout name prefilled', await page.locator('#customer-name').inputValue(), 'Rohan Verma');
  eq('checkout email prefilled', await page.locator('#customer-email').inputValue(), 'rohan@example.com');
  eq('checkout phone prefilled', await page.locator('#customer-phone').inputValue(), '98765 43210');

  // Sign out from modal
  await page.locator('[data-open-signin]').first().click();
  await page.waitForSelector('#signin-modal[open]');
  eq('sign-in fields prefilled for saved customer', await page.locator('#signin-name').inputValue(), 'Rohan Verma');
  await page.locator('#signin-clear').click();
  await page.waitForTimeout(400);
  check('sign out resets header label', (await text('[data-open-signin]')).trim() === 'Sign In', await text('[data-open-signin]'));
  await page.evaluate(() => { if (window.Caffeine && window.Caffeine.store) window.Caffeine.store.clearCart(); });

  // Search modal
  await page.goto(BASE + 'index.html', { waitUntil: 'networkidle' });
  await page.locator('[data-open-search]').first().click();
  await page.waitForSelector('#search-modal[open]');
  await page.waitForTimeout(300);
  const idleResults = await text('#search-results');
  check('search modal shows popular searches', /Popular searches/i.test(idleResults), idleResults.slice(0, 80));
  await page.locator('#site-search').fill('mocha');
  await page.waitForTimeout(350);
  const mochaResults = await page.locator('#search-results .search-result').allInnerTexts();
  check('search modal finds Mocha', mochaResults.length === 1 && /Mocha/.test(mochaResults[0]), mochaResults);
  await shot('search-modal.png');
  await page.locator('#site-search').press('Enter');
  await page.waitForURL(/shop\.html\?search=mocha/, { timeout: 5000 });
  await page.waitForSelector('#shop-grid .product-card');
  eq('search submit -> shop filtered to 1', await count('#shop-grid .product-card'), 1);
  eq('search submit -> input carries query', await page.locator('#shop-search').inputValue(), 'mocha');
  eq('search submit -> result name', await text('#shop-grid .product-card__name'), 'Mocha');

  // About tabs + exact copy
  const pageErrorsBefore = errors.length;
  await page.goto(BASE + 'about.html', { waitUntil: 'networkidle' });
  eq('about h1 exact', await text('.about-copy h1'), 'We Craft Coffee With Purpose');
  eq('craft heading exact', await text('#craft-title'), 'Take A Closer Look At Our Craft');
  eq('craft subtitle exact', await text('.craft-intro p'), 'From sourcing to serving, every step matters. This is how we brew intention, care, and consistency into every cup.');
  eq('about craft cards', await count('.craft-card'), 4);
  eq('Mission panel visible by default', await page.locator('#panel-mission').isVisible(), true);
  eq('Vision panel hidden by default', await page.locator('#panel-vision').isHidden(), true);
  await page.locator('#tab-vision').click();
  eq('Vision panel visible after click', await page.locator('#panel-vision').isVisible(), true);
  eq('Mission panel hidden after click', await page.locator('#panel-mission').isHidden(), true);
  eq('Vision tab aria-selected', await page.locator('#tab-vision').getAttribute('aria-selected'), 'true');
  await page.locator('#tab-vision').focus();
  await page.keyboard.press('ArrowRight');
  eq('ArrowRight -> Values tab selected', await page.locator('#tab-values').getAttribute('aria-selected'), 'true');
  eq('Values panel visible', await page.locator('#panel-values').isVisible(), true);
  await page.keyboard.press('ArrowRight');
  eq('ArrowRight wraps to Mission', await page.locator('#tab-mission').getAttribute('aria-selected'), 'true');
  await page.keyboard.press('End');
  eq('End -> Values', await page.locator('#tab-values').getAttribute('aria-selected'), 'true');
  await page.keyboard.press('Home');
  eq('Home -> Mission', await page.locator('#tab-mission').getAttribute('aria-selected'), 'true');
  eq('about nav active', await text('#primary-nav a.is-active'), 'About Us');

  // Facilities
  await page.goto(BASE + 'facilities.html', { waitUntil: 'networkidle' });
  const facilities = (await page.locator('.facility-card h3').allInnerTexts()).map(s => s.trim());
  eq('facilities ris list', JSON.stringify(facilities), JSON.stringify(['Free Wi-Fi', 'Comfortable seating', 'Study and work spaces', 'Freshly brewed coffee', 'Takeaway service', 'Charging points', 'Hygienic environment']));
  eq('facilities nav active', await text('#primary-nav a.is-active'), 'Facilities');

  console.log('  errors during desktop flow:', JSON.stringify(errors));

  /* ------------------------------------------------------------------ */
  console.log('\n== D. Mobile 390 + tablet 768 ==');
  const mctx = await browser.newContext({ viewport: { width: 390, height: 844 } });
  const mp = await mctx.newPage();
  const merrors = [];
  mp.on('console', m => { if (m.type() === 'error') merrors.push('CONSOLE ' + m.text()); });
  mp.on('pageerror', e => merrors.push('PAGEERROR ' + e.message));
  await mp.goto(BASE + 'index.html', { waitUntil: 'networkidle' });
  await mp.waitForTimeout(500);
  eq('mobile nav hidden before toggle', await mp.locator('#primary-nav').evaluate(el => getComputedStyle(el).visibility === 'hidden' || el.getBoundingClientRect().height < 5 || el.getBoundingClientRect().width < 5), true);
  await mp.locator('.menu-toggle').click();
  await mp.waitForTimeout(350);
  const navOpen = await mp.locator('#primary-nav').evaluate(el => el.classList.contains('is-open'));
  eq('mobile menu toggles open', navOpen, true);
  eq('menu toggle aria-expanded true', await mp.locator('.menu-toggle').getAttribute('aria-expanded'), 'true');
  await mp.screenshot({ path: path.join(SHOTS, 'mobile-menu.png') });
  await mp.locator('#primary-nav a[data-nav="shop"]').click();
  await mp.waitForURL('**/shop.html', { timeout: 5000 });
  await mp.waitForSelector('#shop-grid .product-card');
  eq('mobile nav link navigates to shop', new URL(mp.url()).pathname, '/shop.html');

  for (const [w, h, label] of [[390, 844, 'mobile'], [768, 1024, 'tablet']]) {
    await mp.setViewportSize({ width: w, height: h });
    for (const p of ['index.html', 'shop.html', 'product.html?id=4', 'about.html', 'facilities.html', 'cart.html']) {
      await mp.goto(BASE + p, { waitUntil: 'networkidle' });
      await mp.waitForTimeout(350);
      const sw = await mp.evaluate(() => document.documentElement.scrollWidth);
      const cw = await mp.evaluate(() => document.documentElement.clientWidth);
      check(label + ' ' + p + ' no horizontal overflow', sw <= cw + 1, { sw, cw });
    }
  }
  console.log('  mobile errors:', JSON.stringify(merrors));

  console.log('\n===== SUMMARY: ' + passed + ' passed, ' + failures.length + ' failed =====');
  if (failures.length) console.log(failures.join('\n'));
  await browser.close();
  process.exit(failures.length ? 1 : 0);
})().catch(err => { console.error('E2E crashed:', err); process.exit(2); });
