"""
End-to-end API tests for the Caffeine backend.

Standard library only. Start the server first, then run:
    python tests/test_api.py
Set CAFFEINE_TEST_URL to test another address (default http://127.0.0.1:8080).
The tests create demo orders in the running database; use a fresh data/ folder
when you want an empty order list.
"""
import http.client
import json
import os
import re
import unittest
import urllib.error
import urllib.parse
import urllib.request

BASE_URL = os.environ.get("CAFFEINE_TEST_URL", "http://127.0.0.1:8080").rstrip("/")
PARSED = urllib.parse.urlparse(BASE_URL)
HOST = PARSED.hostname or "127.0.0.1"
PORT = PARSED.port or 80

EXPECTED_MENU = [
    ("Cappuccino", "Milk Coffee", 145),
    ("Americano", "Black", 140),
    ("Espresso", "Espresso", 135),
    ("Latte", "Milk Coffee", 148),
    ("Mocha", "Milk Coffee", 160),
    ("Doppio", "Doppio", 155),
    ("Cold Coffee", "Cold Coffee", 170),
    ("Caramel Macchiato", "Milk Coffee", 190),
    ("Flat White", "Milk Coffee", 165),
]


def request(method, path, payload=None, raw_body=None, headers=None):
    """Return (status, headers_dict, parsed_json_or_text)."""
    url = BASE_URL + path
    body = raw_body
    request_headers = dict(headers or {})
    if payload is not None:
        body = json.dumps(payload).encode("utf-8")
        request_headers.setdefault("Content-Type", "application/json")
    req = urllib.request.Request(url, data=body, method=method, headers=request_headers)
    try:
        with urllib.request.urlopen(req, timeout=15) as response:
            status = response.status
            raw = response.read().decode("utf-8", errors="replace")
            response_headers = dict(response.headers.items())
    except urllib.error.HTTPError as exc:
        status = exc.code
        raw = exc.read().decode("utf-8", errors="replace")
        response_headers = dict(exc.headers.items())
    try:
        parsed = json.loads(raw)
    except json.JSONDecodeError:
        parsed = raw
    return status, response_headers, parsed


def valid_payload(**overrides):
    payload = {
        "customer": {
            "name": "Asha Rao",
            "email": "asha.rao@example.com",
            "phone": "9876543210",
        },
        "fulfillment": "takeaway",
        "notes": "Less ice, please.",
        "items": [
            {"product_id": 4, "size": "large", "temperature": "hot", "quantity": 2}
        ],
    }
    payload.update(overrides)
    return payload


class ProductApiTests(unittest.TestCase):
    def test_health_endpoint(self):
        status, headers, body = request("GET", "/api/health")
        self.assertEqual(status, 200)
        self.assertIn("application/json", headers.get("Content-Type", ""))
        self.assertTrue(body["success"])
        self.assertEqual(body["service"], "caffeine")

    def test_products_list_matches_menu(self):
        status, headers, body = request("GET", "/api/products")
        self.assertEqual(status, 200)
        self.assertIn("application/json", headers.get("Content-Type", ""))
        self.assertIn("no-store", headers.get("Cache-Control", ""))
        self.assertTrue(body["success"])
        self.assertEqual(body["count"], 9)
        self.assertEqual(len(body["products"]), 9)
        actual = [(p["name"], p["category"], p["price"]) for p in body["products"]]
        self.assertEqual(actual, EXPECTED_MENU)

    def test_every_product_has_complete_fields(self):
        _, _, body = request("GET", "/api/products")
        for product in body["products"]:
            with self.subTest(product=product["name"]):
                for key in ("id", "slug", "name", "category", "price", "short_description",
                            "description", "image", "rating", "review_count", "is_featured",
                            "temperatures", "roast_level", "origin", "tags", "sizes"):
                    self.assertIn(key, product)
                self.assertTrue(product["image"].startswith("/assets/images/"))
                self.assertGreaterEqual(product["rating"], 4.0)
                self.assertLessEqual(product["rating"], 5.0)
                self.assertGreater(product["review_count"], 0)
                self.assertEqual(len(product["tags"]), 3)
                self.assertEqual([s["code"] for s in product["sizes"]],
                                 ["regular", "medium", "large"])
                self.assertEqual(product["sizes"][0]["price"], product["price"])
                self.assertEqual(product["sizes"][1]["price"], product["price"] + 30)
                self.assertEqual(product["sizes"][2]["price"], product["price"] + 55)
                self.assertEqual(len(product["description"]), len(product["description"].strip()))
                self.assertGreater(len(product["description"]), 80)

    def test_product_detail_latte(self):
        status, _, body = request("GET", "/api/products/4")
        self.assertEqual(status, 200)
        self.assertTrue(body["success"])
        product = body["product"]
        self.assertEqual(product["id"], 4)
        self.assertEqual(product["name"], "Latte")
        self.assertEqual(product["price"], 148)
        self.assertEqual(product["temperatures"], ["hot", "cold"])
        self.assertEqual([s["price"] for s in product["sizes"]], [148, 178, 203])
        self.assertEqual(product["tags"], ["Creamy", "Smooth", "Mellow"])
        self.assertIn("Creamy milk coffee with a smooth finish.", product["description"])

    def test_temperatures_by_product(self):
        expectations = {
            1: ["hot"], 2: ["hot", "cold"], 3: ["hot"], 4: ["hot", "cold"],
            5: ["hot", "cold"], 6: ["hot"], 7: ["cold"], 8: ["hot", "cold"], 9: ["hot"],
        }
        for product_id, expected in expectations.items():
            with self.subTest(product_id=product_id):
                status, _, body = request("GET", f"/api/products/{product_id}")
                self.assertEqual(status, 200)
                self.assertEqual(body["product"]["temperatures"], expected)

    def test_category_filters(self):
        cases = {
            "All": 9,
            "Black": 1,
            "Espresso": 1,
            "Doppio": 1,
            "Milk Coffee": 5,
            "Cold Coffee": 1,
        }
        for category, count in cases.items():
            with self.subTest(category=category):
                query = urllib.parse.urlencode({"category": category})
                status, _, body = request("GET", f"/api/products?{query}")
                self.assertEqual(status, 200)
                self.assertEqual(body["count"], count)
                self.assertEqual(len(body["products"]), count)
                if category != "All":
                    self.assertTrue(all(p["category"] == category for p in body["products"]))
        # Category matching is case-insensitive.
        _, _, body = request("GET", "/api/products?category=espresso")
        self.assertEqual(body["count"], 1)
        self.assertEqual(body["products"][0]["name"], "Espresso")

    def test_search_matches_name_description_and_tags(self):
        cases = {
            "caramel": ["Caramel Macchiato"],
            "chocolatey": ["Mocha"],
            "chilled": ["Cold Coffee"],
            "smooth finish": ["Latte"],
            # Search covers name, category, both descriptions and tags. Every
            # "Milk Coffee" drink (Cappuccino, Latte, Mocha, Caramel Macchiato,
            # Flat White) matches through its category, plus Cold Coffee.
            "COFFEE": ["Cappuccino", "Latte", "Mocha", "Cold Coffee",
                       "Caramel Macchiato", "Flat White"],
        }
        for term, names in cases.items():
            with self.subTest(term=term):
                query = urllib.parse.urlencode({"search": term})
                status, _, body = request("GET", f"/api/products?{query}")
                self.assertEqual(status, 200)
                self.assertEqual([p["name"] for p in body["products"]], names)

    def test_search_escapes_like_wildcards(self):
        # A lone "%" must be treated as a literal character, not "match
        # everything". Only Mocha's description ("55% dark couverture cocoa")
        # contains a percent sign, so the result should be just Mocha.
        query = urllib.parse.urlencode({"search": "%"})
        _, _, body = request("GET", f"/api/products?{query}")
        self.assertEqual(body["count"], 1)
        self.assertEqual([p["name"] for p in body["products"]], ["Mocha"])

        for term in ("_", "100%", "\\"):
            with self.subTest(term=term):
                query = urllib.parse.urlencode({"search": term})
                _, _, body = request("GET", f"/api/products?{query}")
                self.assertEqual(body["count"], 0)
                self.assertEqual(body["products"], [])

    def test_featured_filter(self):
        status, _, body = request("GET", "/api/products?featured=1")
        self.assertEqual(status, 200)
        self.assertEqual(body["count"], 4)
        self.assertEqual([p["name"] for p in body["products"]],
                         ["Cappuccino", "Latte", "Cold Coffee", "Caramel Macchiato"])
        self.assertTrue(all(p["is_featured"] for p in body["products"]))

    def test_unknown_product_returns_404_json(self):
        for path in ("/api/products/999", "/api/products/0", "/api/products/abc",
                     "/api/products/4/extra", "/api/products/-1"):
            with self.subTest(path=path):
                status, headers, body = request("GET", path)
                self.assertEqual(status, 404)
                self.assertIn("application/json", headers.get("Content-Type", ""))
                self.assertFalse(body["success"])
                self.assertIn("error", body)

    def test_unknown_api_route_returns_404_json(self):
        status, _, body = request("GET", "/api/nope")
        self.assertEqual(status, 404)
        self.assertFalse(body["success"])

    def test_wrong_method_returns_405_json(self):
        status, headers, body = request("POST", "/api/products", payload={"x": 1})
        self.assertEqual(status, 405)
        self.assertFalse(body["success"])
        self.assertEqual(headers.get("Allow"), "GET")
        status, headers, body = request("DELETE", "/api/orders")
        self.assertEqual(status, 405)
        self.assertEqual(headers.get("Allow"), "GET, POST")


class OrderApiTests(unittest.TestCase):
    def order_count(self):
        status, _, body = request("GET", "/api/orders")
        self.assertEqual(status, 200)
        return body["count"]

    def test_place_order_calculates_server_side_total_and_ignores_forged_prices(self):
        payload = {
            "customer": {
                "name": "Asha Rao",
                "email": "asha.rao@example.com",
                "phone": "+91 98765 43210",
            },
            "fulfillment": "takeaway",
            "notes": "Less ice, please.",
            "subtotal": 1,
            "total": 1,
            "items": [
                {"product_id": 4, "size": "large", "temperature": "hot", "quantity": 2,
                 "price": 1, "unit_price": 1, "name": "Free Latte", "line_total": 1},
                {"product_id": 7, "size": "regular", "temperature": "cold", "quantity": 1,
                 "price": 0, "line_total": 0},
            ],
        }
        status, headers, body = request("POST", "/api/orders", payload=payload)
        self.assertEqual(status, 201, body)
        self.assertIn("application/json", headers.get("Content-Type", ""))
        self.assertTrue(body["success"])

        order = body["order"]
        self.assertRegex(order["order_id"], r"^CAF-\d{8}-[0-9A-F]{6}$")
        self.assertEqual(order["status"], "confirmed")
        self.assertEqual(order["fulfillment"], "takeaway")
        self.assertEqual(order["customer"], {
            "name": "Asha Rao",
            "email": "asha.rao@example.com",
            "phone": "+91 98765 43210",
        })
        self.assertEqual(order["notes"], "Less ice, please.")
        self.assertEqual(order["subtotal"], 576)
        self.assertEqual(order["total"], 576)
        self.assertEqual(order["currency"], "INR")
        self.assertRegex(order["created_at"], r"^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}Z$")

        self.assertEqual(len(order["items"]), 2)
        latte = order["items"][0]
        self.assertEqual(latte["product_id"], 4)
        self.assertEqual(latte["name"], "Latte")  # forged name is ignored
        self.assertEqual(latte["size"], "large")
        self.assertEqual(latte["size_label"], "Large")
        self.assertEqual(latte["temperature"], "hot")
        self.assertEqual(latte["quantity"], 2)
        self.assertEqual(latte["unit_price"], 203)
        self.assertEqual(latte["line_total"], 406)
        self.assertEqual(latte["image"], "/assets/images/product-latte.jpg")

        cold = order["items"][1]
        self.assertEqual(cold["name"], "Cold Coffee")
        self.assertEqual(cold["size_label"], "Regular")
        self.assertEqual(cold["unit_price"], 170)
        self.assertEqual(cold["line_total"], 170)

        # The new order must be first in GET /api/orders and match exactly.
        status, _, listing = request("GET", "/api/orders")
        self.assertEqual(status, 200)
        self.assertTrue(listing["success"])
        self.assertEqual(listing["count"], len(listing["orders"]))
        self.assertGreaterEqual(listing["count"], 1)
        self.assertEqual(listing["orders"][0]["order_id"], order["order_id"])
        self.assertEqual(listing["orders"][0]["total"], 576)
        self.assertEqual(len(listing["orders"][0]["items"]), 2)

    def test_order_ids_are_unique(self):
        first = request("POST", "/api/orders", payload=valid_payload())[2]["order"]
        second = request("POST", "/api/orders", payload=valid_payload())[2]["order"]
        self.assertNotEqual(first["order_id"], second["order_id"])
        _, _, listing = request("GET", "/api/orders")
        ids = [o["order_id"] for o in listing["orders"]]
        self.assertEqual(len(ids), len(set(ids)))

    def test_dine_in_order_with_medium_cold_americano(self):
        payload = valid_payload(
            fulfillment="dine-in",
            notes="",
            items=[{"product_id": 2, "size": "medium", "temperature": "cold", "quantity": 3}],
        )
        status, _, body = request("POST", "/api/orders", payload=payload)
        self.assertEqual(status, 201, body)
        order = body["order"]
        self.assertEqual(order["fulfillment"], "dine-in")
        self.assertEqual(order["items"][0]["size_label"], "Medium")
        self.assertEqual(order["items"][0]["temperature"], "cold")
        self.assertEqual(order["items"][0]["unit_price"], 170)
        self.assertEqual(order["total"], 510)

    def test_minimal_valid_payload_gets_defaults(self):
        payload = valid_payload(notes="")
        del payload["notes"]
        payload["customer"]["phone"] = "98765-43210"
        status, _, body = request("POST", "/api/orders", payload=payload)
        self.assertEqual(status, 201, body)
        self.assertEqual(body["order"]["notes"], "")
        self.assertEqual(body["order"]["total"], 406)

    def test_invalid_json_and_structure_return_400(self):
        cases = [
            ("empty body", b"", "application/json"),
            ("broken json", b'{"customer":', "application/json"),
            ("trailing junk", b'{"a":1} xyz', "application/json"),
            ("top-level array", b"[]", "application/json"),
            ("top-level string", b'"hello"', "application/json"),
            ("numeric body", b"42", "application/json"),
        ]
        before = self.order_count()
        for label, raw, content_type in cases:
            with self.subTest(case=label):
                status, _, body = request("POST", "/api/orders", raw_body=raw,
                                          headers={"Content-Type": content_type})
                self.assertEqual(status, 400, f"{label}: {body}")
                self.assertFalse(body["success"])
                self.assertTrue(body["error"])
        self.assertEqual(self.order_count(), before)

    def test_validation_rejects_bad_customer_and_fulfillment(self):
        cases = []
        p = valid_payload(); del p["customer"]; cases.append(("missing customer", p))
        p = valid_payload(); p["customer"] = "Asha"; cases.append(("customer not object", p))
        p = valid_payload(); del p["customer"]["name"]; cases.append(("missing name", p))
        p = valid_payload(); p["customer"]["name"] = "A"; cases.append(("short name", p))
        p = valid_payload(); p["customer"]["name"] = "   "; cases.append(("blank name", p))
        p = valid_payload(); p["customer"]["name"] = "A" * 81; cases.append(("long name", p))
        p = valid_payload(); p["customer"]["name"] = 42; cases.append(("name not string", p))
        p = valid_payload(); del p["customer"]["email"]; cases.append(("missing email", p))
        for bad_email in ("", "plainaddress", "a@b", "a@b.", "@b.com", "a b@c.com", "a@@b.com"):
            p = valid_payload(); p["customer"]["email"] = bad_email
            cases.append((f"bad email {bad_email!r}", p))
        for bad_phone in ("", "12345", "123456789", "abcdefghij", "1234567890123456", "+91 call me"):
            p = valid_payload(); p["customer"]["phone"] = bad_phone
            cases.append((f"bad phone {bad_phone!r}", p))
        p = valid_payload(); p["customer"]["phone"] = 9876543210; cases.append(("phone not string", p))
        for fulfillment in ("", "delivery", "Takeaway", None, 1):
            p = valid_payload(); p["fulfillment"] = fulfillment
            cases.append((f"bad fulfillment {fulfillment!r}", p))
        p = valid_payload(); del p["fulfillment"]; cases.append(("missing fulfillment", p))
        p = valid_payload(); p["notes"] = "x" * 301; cases.append(("long notes", p))
        p = valid_payload(); p["notes"] = 123; cases.append(("notes not string", p))

        before = self.order_count()
        for label, payload in cases:
            with self.subTest(case=label):
                status, _, body = request("POST", "/api/orders", payload=payload)
                self.assertEqual(status, 400, f"{label}: {body}")
                self.assertFalse(body["success"])
                self.assertTrue(body["error"])
        self.assertEqual(self.order_count(), before)

    def test_validation_rejects_bad_items(self):
        def item_payload(**item_overrides):
            item = {"product_id": 4, "size": "regular", "temperature": "hot", "quantity": 1}
            item.update(item_overrides)
            return valid_payload(items=[item])

        cases = []
        p = valid_payload(); del p["items"]; cases.append(("missing items", p))
        p = valid_payload(items=[]); cases.append(("empty items", p))
        p = valid_payload(items={"product_id": 4}); cases.append(("items not array", p))
        p = valid_payload(items=["Latte"]); cases.append(("item not object", p))
        p = valid_payload(items=[None]); cases.append(("item null", p))

        before = self.order_count()
        for label, payload in cases:
            with self.subTest(case=label):
                status, _, body = request("POST", "/api/orders", payload=payload)
                self.assertEqual(status, 400, f"{label}: {body}")
                self.assertFalse(body["success"])
                self.assertTrue(body["error"])
        self.assertEqual(self.order_count(), before)

        one_item_cases = []
        for bad_pid in (0, -1, 999, 10, "4", 4.5, None, True):
            one_item_cases.append((f"product_id {bad_pid!r}", item_payload(product_id=bad_pid)))
        p = valid_payload(items=[{"size": "regular", "temperature": "hot", "quantity": 1}])
        one_item_cases.append(("missing product_id", p))
        for bad_qty in (0, -1, 2.5, 21, "2", None, True, 1e20):
            one_item_cases.append((f"quantity {bad_qty!r}", item_payload(quantity=bad_qty)))
        p = valid_payload(items=[{"product_id": 4, "size": "regular", "temperature": "hot"}])
        one_item_cases.append(("missing quantity", p))
        for bad_size in ("", "extra-large", "Large", "REGULAR", None, 3):
            one_item_cases.append((f"size {bad_size!r}", item_payload(size=bad_size)))
        for bad_temp in ("", "warm", "iced", "Hot", None, 0):
            one_item_cases.append((f"temperature {bad_temp!r}", item_payload(temperature=bad_temp)))
        # Options that exist in general, but not for this particular drink.
        one_item_cases.append(("iced espresso", item_payload(product_id=3, temperature="cold")))
        one_item_cases.append(("hot cold-coffee", item_payload(product_id=7, temperature="hot")))
        one_item_cases.append(("hot cappuccino cold", item_payload(product_id=1, temperature="cold")))
        one_item_cases.append(("cold doppio", item_payload(product_id=6, temperature="cold")))
        one_item_cases.append(("cold flat white", item_payload(product_id=9, temperature="cold")))

        for label, payload in one_item_cases:
            with self.subTest(case=label):
                status, _, body = request("POST", "/api/orders", payload=payload)
                self.assertEqual(status, 400, f"{label}: {body}")
                self.assertFalse(body["success"])
                self.assertTrue(body["error"])
        self.assertEqual(self.order_count(), before)

    def test_validation_rejects_too_many_items_or_units(self):
        before = self.order_count()
        item = {"product_id": 4, "size": "regular", "temperature": "hot", "quantity": 1}
        status, _, body = request("POST", "/api/orders", payload=valid_payload(items=[dict(item)] * 21))
        self.assertEqual(status, 400, body)
        self.assertIn("20", body["error"])

        heavy = {"product_id": 4, "size": "regular", "temperature": "hot", "quantity": 17}
        status, _, body = request("POST", "/api/orders", payload=valid_payload(items=[dict(heavy)] * 3))
        self.assertEqual(status, 400, body)
        self.assertIn("50", body["error"])
        self.assertEqual(self.order_count(), before)

        # Right at the limits should succeed: 2 lines x 20 = 40 units.
        heavy_ok = {"product_id": 4, "size": "regular", "temperature": "hot", "quantity": 20}
        status, _, body = request("POST", "/api/orders",
                                  payload=valid_payload(items=[dict(heavy_ok), dict(heavy_ok)]))
        self.assertEqual(status, 201, body)
        self.assertEqual(body["order"]["total"], 40 * 148)

    def test_order_with_many_valid_lines_totals_correctly(self):
        items = [
            {"product_id": 1, "size": "medium", "temperature": "hot", "quantity": 1},   # 175
            {"product_id": 2, "size": "large", "temperature": "cold", "quantity": 2},   # 195*2
            {"product_id": 3, "size": "regular", "temperature": "hot", "quantity": 3},  # 135*3
            {"product_id": 5, "size": "medium", "temperature": "hot", "quantity": 1},   # 190
            {"product_id": 8, "size": "large", "temperature": "cold", "quantity": 1},   # 245
            {"product_id": 9, "size": "medium", "temperature": "hot", "quantity": 2},   # 195*2
        ]
        status, _, body = request("POST", "/api/orders", payload=valid_payload(items=items))
        self.assertEqual(status, 201, body)
        expected = 175 + 195 * 2 + 135 * 3 + 190 + 245 + 195 * 2
        self.assertEqual(body["order"]["total"], expected)
        self.assertEqual(sum(i["line_total"] for i in body["order"]["items"]), expected)


class HttpBehaviourTests(unittest.TestCase):
    def raw(self, method, raw_path, body=None, headers=None):
        conn = http.client.HTTPConnection(HOST, PORT, timeout=15)
        conn.request(method, raw_path, body=body, headers=headers or {})
        response = conn.getresponse()
        data = response.read().decode("utf-8", errors="replace")
        result = (response.status, dict(response.getheaders()), data)
        conn.close()
        return result

    def test_root_served_as_html(self):
        status, headers, body = self.raw("GET", "/")
        self.assertEqual(status, 200)
        self.assertIn("text/html", headers.get("Content-Type", ""))
        self.assertIn("Caffeine", body)

    def test_path_traversal_is_rejected(self):
        attempts = [
            "/../README.md",
            "/../../Windows/win.ini",
            "/assets/../index.html",
            "/%2e%2e/README.md",
            "/%2e%2e%2fbackend%2fsrc%2fmain.c",
            "/..%5cbackend%5csrc%5cmain.c",
            "/assets/images/../../backend/src/main.c",
            "/%2e%2e/%2e%2e/Windows/win.ini",
        ]
        for path in attempts:
            with self.subTest(path=path):
                status, _, body = self.raw("GET", path)
                self.assertIn(status, (400, 403, 404), f"{path} -> {status}")
                self.assertNotIn("[project]", body)
                self.assertNotIn("void main", body)
                self.assertNotIn("SQLite", body)

    def test_oversized_body_is_rejected(self):
        conn = http.client.HTTPConnection(HOST, PORT, timeout=15)
        try:
            conn.putrequest("POST", "/api/orders")
            conn.putheader("Content-Type", "application/json")
            conn.putheader("Content-Length", "70000")
            conn.endheaders()
            try:
                conn.send(b"x" * 70000)
            except (BrokenPipeError, ConnectionResetError):
                pass
            response = conn.getresponse()
            status = response.status
            data = response.read().decode("utf-8", errors="replace")
        finally:
            conn.close()
        self.assertEqual(status, 413, data[:200])
        self.assertIn("too large", data.lower())

    def test_malformed_request_line_is_rejected(self):
        status, _, _ = self.raw("BADREQUEST", "/")
        self.assertIn(status, (400, 405, 501))

    def test_security_headers_present(self):
        status, headers, _ = self.raw("GET", "/api/health")
        self.assertEqual(status, 200)
        self.assertEqual(headers.get("X-Content-Type-Options"), "nosniff")
        self.assertEqual(headers.get("X-Frame-Options"), "DENY")

    def test_unknown_static_file_returns_404(self):
        status, headers, _ = self.raw("GET", "/does-not-exist.png")
        self.assertEqual(status, 404)
        self.assertNotIn("application/json", headers.get("Content-Type", ""))


if __name__ == "__main__":
    unittest.main(verbosity=2)
