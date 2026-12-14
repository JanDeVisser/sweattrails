/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Building JSON schemas, as Claude's structured output takes them: the
 * search (specs/72-ask-for-activities.md) and the weekly plan
 * (specs/77-weekly-plan.md).
 */

#pragma once

#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <JSON.h>

namespace ST {

[[nodiscard]] JSONValue string_schema();

// A number, with a description that says what it is, and in which unit.
[[nodiscard]] JSONValue number_schema(std::string_view description);

// `schema`, or null.
[[nodiscard]] JSONValue nullable(JSONValue const &schema);

// A string that is one of `names`.
[[nodiscard]] JSONValue enum_schema(std::set<std::string> const &names);

// An array of `items`.
[[nodiscard]] JSONValue array_schema(JSONValue const &items);

// An object of `properties`, all of them required, and no others, as
// structured output wants it.
[[nodiscard]] JSONValue object_schema(std::vector<std::pair<std::string, JSONValue>> const &properties);

}
