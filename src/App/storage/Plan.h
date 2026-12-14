/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * A week's training plan, as Claude makes it (specs/77-weekly-plan.md):
 * a line a day, Monday to Sunday, and a note on the week. Each week's is
 * kept in `plans/<monday>.json` in the user's config directory, as
 * Claude's JSON, next to `PLAN.md`, which says what Claude is to plan
 * for.
 */

#pragma once

#include <array>
#include <chrono>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include <Error.h>
#include <JSON.h>

namespace ST {

namespace fs = std::filesystem;

// The sports a plan's day can have, and their names in its JSON. A day
// of more than one session has the first's.
#define PLANSPORTS(S)       \
    S(Rest, "rest")         \
    S(Running, "running")   \
    S(Cycling, "cycling")   \
    S(Swimming, "swimming") \
    S(Strength, "strength") \
    S(Walking, "walking")   \
    S(Hiking, "hiking")     \
    S(Other, "other")

enum class PlanSport {
#undef S
#define S(V, N) V,
    PLANSPORTS(S)
#undef S
};

char const *PlanSport_name(PlanSport sport);
// Other for a name that isn't one of them.
PlanSport PlanSport_by_name(std::string_view name);

struct PlanDay {
    std::chrono::year_month_day date { };
    PlanSport                   sport { PlanSport::Rest };
    std::string                 plan { }; // "8 km easy, Z2 · 6 × 20 s strides"

    bool operator==(PlanDay const &) const = default;
};

struct WeekPlan {
    std::chrono::year_month_day monday { };
    std::array<PlanDay, 7>      days { };
    std::string                 notes { }; // Why the week is set up this way

    bool operator==(WeekPlan const &) const = default;
};

// The Monday of the week `day` is in.
[[nodiscard]] std::chrono::year_month_day monday_of(std::chrono::year_month_day day);

// "Week of 14 Dec 2026".
[[nodiscard]] std::string week_heading(std::chrono::year_month_day monday);

// The schema Claude answers with.
[[nodiscard]] JSONValue plan_schema();

// The plan for the week of `monday` in Claude's JSON. The days get the
// week's dates, whatever the JSON says, so that a date Claude got wrong
// doesn't lose the plan; there have to be seven. An unknown sport is
// Other.
[[nodiscard]] std::expected<WeekPlan, LibCError> decode_plan(JSONValue const &json, std::chrono::year_month_day monday);
[[nodiscard]] JSONValue                          encode_plan(WeekPlan const &plan);

// For this week, the old plan's days before `today` and the answer's from
// today on, with the answer's notes. For another week, or without an old
// plan, the answer.
[[nodiscard]] WeekPlan merge_plan(std::optional<WeekPlan> const &old, WeekPlan answer, std::chrono::year_month_day today);

// `plans` in the config directory.
[[nodiscard]] fs::path plans_dir(fs::path const &config_dir);
// `PLAN.md` in the config directory.
[[nodiscard]] fs::path plan_md_path(fs::path const &config_dir);
// `<monday>.json` in `dir`.
[[nodiscard]] fs::path plan_file(fs::path const &dir, std::chrono::year_month_day monday);

// The week's plan in `dir`. None if there's none; a file that can't be
// read is logged, and is none as well.
[[nodiscard]] std::optional<WeekPlan> read_plan(fs::path const &dir, std::chrono::year_month_day monday);
// Writes the plan's file, making `dir` if it isn't there.
[[nodiscard]] std::expected<void, LibCError> write_plan(fs::path const &dir, WeekPlan const &plan);
// The Monday of the earliest plan in `dir`, from the files' names.
[[nodiscard]] std::optional<std::chrono::year_month_day> earliest_plan(fs::path const &dir);

}
