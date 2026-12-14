/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <JSONSchema.h>

#include <TestApp.h>

using namespace ST;

namespace {

// The expected text, read and written again: the serializer
// sorts the keys.
std::string as_json(std::string_view text)
{
    auto const json = JSONValue::deserialize(text);
    CHECK(json.has_value());
    return json ? json->serialize() : std::string { };
}

void test_nullable_number()
{
    CHECK_EQ(nullable(number_schema("km")).serialize(), as_json(R"({"anyOf":[{"type":"number","description":"km"},{"type":"null"}]})"));
}

void test_enum_is_sorted()
{
    CHECK_EQ(enum_schema({ "running", "cycling" }).serialize(), as_json(R"({"type":"string","enum":["cycling","running"]})"));
}

void test_array()
{
    CHECK_EQ(array_schema(string_schema()).serialize(), as_json(R"({"type":"array","items":{"type":"string"}})"));
}

// Every property is required, and no others are allowed, as structured
// output wants it.
void test_object()
{
    CHECK_EQ(object_schema({ { "b", string_schema() }, { "a", number_schema("m") } }).serialize(), as_json(R"({"type":"object","properties":{"b":{"type":"string"},"a":{"type":"number","description":"m"}},"required":["b","a"],"additionalProperties":false})"));
}

}

int main()
{
    test_nullable_number();
    test_enum_is_sorted();
    test_array();
    test_object();
    return ST::Test::test_result();
}
