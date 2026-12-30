/*
 * Unit tests for backend/src/json.c.
 * Build & run from the project root:
 *   gcc -std=c11 -Wall -Wextra -Ibackend/src tests/test_json.c backend/src/json.c -o tests/test_json.exe
 *   tests/test_json.exe
 */
#include <stdio.h>
#include <string.h>

#include "json.h"

static int tests_run = 0;
static int tests_failed = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        tests_run++;                                                            \
        if (!(condition)) {                                                     \
            tests_failed++;                                                     \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        }                                                                       \
    } while (0)

static void test_string_builder_and_escaping(void)
{
    StrBuf sb;
    char err[128];
    sb_init(&sb);
    CHECK(sb_append(&sb, "{") == 0);
    CHECK(sb_append(&sb, "\"greeting\":") == 0);
    CHECK(sb_append_json_string(&sb, "hi \"coffee\"\nline\\slash") == 0);
    CHECK(sb_append(&sb, ",\"price\":145}") == 0);

    JsonValue *root = json_parse(sb.data, err, sizeof(err));
    CHECK(root != NULL);
    if (root != NULL) {
        JsonValue *greeting = json_object_get(root, "greeting");
        CHECK(greeting != NULL && greeting->type == JSON_STRING);
        CHECK(greeting != NULL && strcmp(greeting->as.string, "hi \"coffee\"\nline\\slash") == 0);
        JsonValue *price = json_object_get(root, "price");
        long price_value = 0;
        CHECK(price != NULL && json_int_value(price, &price_value) == 1 && price_value == 145);
        json_free(root);
    }
    sb_free(&sb);

    sb_init(&sb);
    CHECK(sb_append_json_string(&sb, "tab\there\x01") == 0);
    CHECK(strcmp(sb.data, "\"tab\\there\\u0001\"") == 0);
    sb_free(&sb);

    sb_init(&sb);
    CHECK(sb_append_json_string(&sb, NULL) == 0);
    CHECK(strcmp(sb.data, "\"\"") == 0);
    sb_free(&sb);
}

static void test_parse_order_shape_and_unicode(void)
{
    const char *input =
        "{\n"
        "  \"customer\": {\"name\": \"Asha Rao\", \"email\": \"asha@example.com\", \"phone\": \"9876543210\"},\n"
        "  \"fulfillment\": \"takeaway\",\n"
        "  \"items\": [\n"
        "    {\"product_id\": 4, \"size\": \"large\", \"temperature\": \"iced\", \"quantity\": 2, \"price\": 1},\n"
        "    {\"product_id\": 7, \"size\": \"regular\", \"temperature\": \"cold\", \"quantity\": 1}\n"
        "  ],\n"
        "  \"note\": \"caf\\u00e9 \\u20b9 \\ud83c\\udf75\",\n"
        "  \"paid\": false, \"extra\": null, \"ratio\": -1.5e2\n"
        "}";
    char err[128] = "";
    JsonValue *root = json_parse(input, err, sizeof(err));
    CHECK(root != NULL);
    if (root == NULL) {
        fprintf(stderr, "parse error: %s\n", err);
        return;
    }
    JsonValue *customer = json_object_get(root, "customer");
    CHECK(customer != NULL && customer->type == JSON_OBJECT);
    JsonValue *name = customer ? json_object_get(customer, "name") : NULL;
    CHECK(name != NULL && strcmp(name->as.string, "Asha Rao") == 0);

    JsonValue *items = json_object_get(root, "items");
    CHECK(items != NULL && items->type == JSON_ARRAY && items->as.array.count == 2);
    JsonValue *first = items ? items->as.array.items[0] : NULL;
    long quantity = 0;
    JsonValue *q = first ? json_object_get(first, "quantity") : NULL;
    CHECK(q != NULL && json_int_value(q, &quantity) == 1 && quantity == 2);
    JsonValue *price = first ? json_object_get(first, "price") : NULL;
    CHECK(price != NULL && json_int_value(price, &quantity) == 1 && quantity == 1);

    JsonValue *note = json_object_get(root, "note");
    CHECK(note != NULL && strcmp(note->as.string, "caf\xc3\xa9 \xe2\x82\xb9 \xf0\x9f\x8d\xb5") == 0);

    JsonValue *paid = json_object_get(root, "paid");
    CHECK(paid != NULL && paid->type == JSON_BOOL && paid->as.boolean == 0);
    JsonValue *extra = json_object_get(root, "extra");
    CHECK(extra != NULL && extra->type == JSON_NULL);
    JsonValue *ratio = json_object_get(root, "ratio");
    CHECK(ratio != NULL && ratio->type == JSON_NUMBER && ratio->as.number == -150.0);
    CHECK(json_object_get(root, "missing") == NULL);
    json_free(root);
}

static void test_integer_detection(void)
{
    const char *input = "[2, 2.0, 2.5, \"2\", 1e20, -3, 0, true, null]";
    char err[128];
    JsonValue *root = json_parse(input, err, sizeof(err));
    CHECK(root != NULL && root->type == JSON_ARRAY && root->as.array.count == 9);
    if (root == NULL) {
        return;
    }
    long out = 0;
    CHECK(json_int_value(root->as.array.items[0], &out) == 1 && out == 2);
    CHECK(json_int_value(root->as.array.items[1], &out) == 1 && out == 2);
    CHECK(json_int_value(root->as.array.items[2], &out) == 0);
    CHECK(json_int_value(root->as.array.items[3], &out) == 0);
    CHECK(json_int_value(root->as.array.items[4], &out) == 0);
    CHECK(json_int_value(root->as.array.items[5], &out) == 1 && out == -3);
    CHECK(json_int_value(root->as.array.items[6], &out) == 1 && out == 0);
    CHECK(json_int_value(root->as.array.items[7], &out) == 0);
    CHECK(json_int_value(root->as.array.items[8], &out) == 0);
    json_free(root);
}

static void expect_parse_failure(const char *input, const char *label)
{
    char err[128] = "";
    JsonValue *root = json_parse(input, err, sizeof(err));
    tests_run++;
    if (root != NULL || err[0] == '\0') {
        tests_failed++;
        fprintf(stderr, "FAIL invalid input accepted [%s]: %s\n", label, input);
    }
    json_free(root);
}

static void test_invalid_inputs(void)
{
    expect_parse_failure("", "empty");
    expect_parse_failure("   ", "whitespace only");
    expect_parse_failure("{", "unfinished object");
    expect_parse_failure("{\"a\":}", "missing value");
    expect_parse_failure("{\"a\":1,}", "trailing comma object");
    expect_parse_failure("[1,]", "trailing comma array");
    expect_parse_failure("\"unterminated", "unterminated string");
    expect_parse_failure("{\"a\":1} trailing", "trailing garbage");
    expect_parse_failure("tru", "bad literal");
    expect_parse_failure("01", "leading zero");
    expect_parse_failure("1.", "missing fraction");
    expect_parse_failure("1e", "missing exponent");
    expect_parse_failure("{\"a\" 1}", "missing colon");
    expect_parse_failure("{a:1}", "unquoted key");
    expect_parse_failure("\"line\nbreak\"", "raw newline in string");
    expect_parse_failure("\"bad \\q escape\"", "bad escape");
    expect_parse_failure("\"\\u12G4\"", "bad unicode escape");
    expect_parse_failure("\"\\ud83c\"", "lone high surrogate");
    expect_parse_failure("[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]", "too deep");
}

int main(void)
{
    test_string_builder_and_escaping();
    test_parse_order_shape_and_unicode();
    test_integer_detection();
    test_invalid_inputs();

    printf("test_json: %d checks, %d failed\n", tests_run, tests_failed);
    return tests_failed == 0 ? 0 : 1;
}
