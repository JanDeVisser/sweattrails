/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <JSONSchema.h>

namespace ST {

JSONValue string_schema()
{
    auto ret = JSONValue::object();
    ret.set("type", JSONValue { "string" });
    return ret;
}

JSONValue number_schema(std::string_view description)
{
    auto ret = JSONValue::object();
    ret.set("type", JSONValue { "number" });
    ret.set("description", JSONValue { std::string { description } });
    return ret;
}

JSONValue nullable(JSONValue const &schema)
{
    auto null = JSONValue::object();
    null.set("type", JSONValue { "null" });
    auto any_of = JSONValue::array();
    any_of.append(schema);
    any_of.append(null);
    auto ret = JSONValue::object();
    ret.set("anyOf", any_of);
    return ret;
}

JSONValue enum_schema(std::set<std::string> const &names)
{
    auto values = JSONValue::array();
    for (auto const &name : names) {
        values.append(JSONValue { name });
    }
    auto ret = string_schema();
    ret.set("enum", values);
    return ret;
}

JSONValue array_schema(JSONValue const &items)
{
    auto ret = JSONValue::object();
    ret.set("type", JSONValue { "array" });
    ret.set("items", items);
    return ret;
}

JSONValue object_schema(std::vector<std::pair<std::string, JSONValue>> const &properties)
{
    auto members = JSONValue::object();
    auto required = JSONValue::array();
    for (auto const &[name, schema] : properties) {
        members.set(name, schema);
        required.append(JSONValue { name });
    }
    auto ret = JSONValue::object();
    ret.set("type", JSONValue { "object" });
    ret.set("properties", members);
    ret.set("required", required);
    ret.set("additionalProperties", JSONValue { false });
    return ret;
}

}
