/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include <JSON.h>

#include <TestApp.h>

using namespace ST;

namespace {

JSONValue number(std::string_view text)
{
    auto const json = JSONValue::deserialize(text);
    CHECK(json.has_value());
    return json.value_or(JSONValue { });
}

void test_integers()
{
    CHECK(number("42").is_integer());
    int64_t value { 0 };
    CHECK(number("-80").convert(value).has_value());
    CHECK_EQ(value, -80);
    CHECK(number("24790584050").convert(value).has_value());
    CHECK_EQ(value, 24790584050);
    i8 small { 0 };
    CHECK(number("-128").convert(small).has_value());
    CHECK_EQ(small, -128);
    CHECK(!number("-129").convert(small).has_value());
    CHECK(!number("128").convert(small).has_value());
    CHECK(!number("-1.5e3").convert(small).has_value());
}

// Garmin's activity IDs are read as u64: a negative number isn't one.
void test_unsigned_range()
{
    u64 id { 7 };
    CHECK(number("24790584050").convert(id).has_value());
    CHECK_EQ(id, 24790584050ull);
    CHECK(!number("-1").convert(id).has_value());
    CHECK(!number("-1.5").convert(id).has_value());
    u8 small { 0 };
    CHECK(!number("256").convert(small).has_value());
    int64_t big { 0 };
    CHECK(!number("1e19").convert(big).has_value());
    CHECK(!number("-1e19").convert(big).has_value());
}

// Garmin Connect's activity lists have negative coordinates, and doubles
// with exponents.
void test_decimals()
{
    double value { 0 };
    CHECK(number("-80.4925").convert(value).has_value());
    CHECK_EQ(value, -80.4925);
    CHECK(number("1.5e3").convert(value).has_value());
    CHECK_EQ(value, 1500.0);
    CHECK(number("2.5E-2").convert(value).has_value());
    CHECK_EQ(value, 0.025);
    CHECK(number("-1e+2").convert(value).has_value());
    CHECK_EQ(value, -100.0);
    // Too big for an integer.
    CHECK(number("123456789012345678901234567890").convert(value).has_value());
    CHECK(value > 1e29);
}

void test_in_objects_and_arrays()
{
    auto const json = number(R"({"startLongitude": -80.4925, "list": [-1, 2.5e1, -0.5]})");
    CHECK_EQ(json.try_get<double>("startLongitude").value_or(0), -80.4925);
    auto const list = json.try_get_array<double>("list");
    CHECK(list.has_value() && list->size() == 3);
    if (list && list->size() == 3) {
        CHECK_EQ(list->at(0), -1.0);
        CHECK_EQ(list->at(1), 25.0);
        CHECK_EQ(list->at(2), -0.5);
    }
}

void test_not_numbers()
{
    for (auto const *text : { "-", "[-]", "[1.]", "[.5]", "[1e]", "[--1]" }) {
        CHECK(!JSONValue::deserialize(text).has_value());
    }
}

void test_erase()
{
    auto json = MUST_EVAL(JSONValue::deserialize(R"({"title": "Ride", "name": "Morning Ride"})"));
    json.erase("title");
    CHECK(!json.has("title"));
    CHECK_EQ(json.try_get<std::string>("name").value_or(""), "Morning Ride");
    // A key that isn't there, and a value that isn't an object.
    json.erase("title");
    CHECK_EQ(json.size(), 1uz);
    auto number = MUST_EVAL(JSONValue::deserialize("12"));
    number.erase("title");
    CHECK_EQ(number.serialize(), "12");
}

// Layout files have comments: the lexer skips them.
void test_comments()
{
    auto const json = JSONValue::deserialize(R"({ // the speed
        "a": 1, /* and
        more */ "b": "// not a comment"
    })");
    CHECK(json.has_value());
    if (json) {
        CHECK_EQ(json->try_get<int>("a").value_or(0), 1);
        CHECK_EQ(json->try_get<std::string>("b").value_or(""), "// not a comment");
    }
}
// The string in `{ "s": <text> }`, or "<error>".
std::string string_in(std::string_view text)
{
    auto const json = JSONValue::deserialize(std::format(R"({{ "s": {} }})", text));
    if (!json) {
        return "<error>";
    }
    return json->try_get<std::string>("s").value_or("<error>");
}

// Every escape JSON has, each read once: "\\n" is a backslash and an n.
void test_reading_escapes()
{
    CHECK_EQ(string_in(R"("a\\b")"), R"(a\b)");
    CHECK_EQ(string_in(R"("\\\"Union St\\\"")"), R"(\"Union St\")");
    CHECK_EQ(string_in(R"("\\n")"), R"(\n)");
    CHECK_EQ(string_in(R"("\"\/\b\f\n\r\t")"), "\"/\b\f\n\r\t");
    CHECK_EQ(string_in(R"("café — 😀")"), "café — 😀");
    // A JSON string can't have \', but the files SweatTrails wrote may.
    CHECK_EQ(string_in(R"("it\'s")"), "it's");
    CHECK_EQ(string_in(R"("\u12")"), "<error>");
    CHECK_EQ(string_in(R"("\q")"), "<error>");
}

// What's written reads back as it was, and is JSON another reader takes:
// Claude's answer, inside the API's, is a string with escapes in it.
void test_writing_escapes()
{
    for (std::string const text : std::vector<std::string> { R"(a\b)", R"({"explanation": "Titles with \"Union St\""})", "tab\there\nnew line", std::string { "\x01 bell" } + "\x07", R"(\n)" }) {
        auto json = JSONValue::object();
        json.set("s", JSONValue { text });
        auto const written = json.serialize();
        auto const read = JSONValue::deserialize(written);
        CHECK(read.has_value());
        if (read) {
            CHECK_EQ(read->try_get<std::string>("s").value_or("<error>"), text);
        }
    }
    auto json = JSONValue::object();
    json.set("s", JSONValue { std::string { "a\\b\x01" } });
    CHECK_EQ(json.serialize(), R"({ "s": "a\\b\u0001" })");
}

}

int main()
{
    test_integers();
    test_unsigned_range();
    test_decimals();
    test_in_objects_and_arrays();
    test_not_numbers();
    test_erase();
    test_comments();
    test_reading_escapes();
    test_writing_escapes();
    return ST::Test::test_result();
}
