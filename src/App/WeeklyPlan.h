/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Asking Claude for a week's training plan (specs/77-weekly-plan.md).
 * Claude is told today's date and the week's, what the user wrote in
 * PLAN.md, their thresholds, fitness and recent training, and when
 * asked again, the plan there was. Unlike the search, this sends the
 * user's training data: that is what a plan is made from.
 */

#pragma once

#include <chrono>
#include <expected>
#include <optional>
#include <string>

#include <Claude.h>
#include <storage/Plan.h>
#include <storage/Training.h>

namespace ST {

// A plan is a longer answer from a slower model than a search.
constexpr long PlanTimeout = 120; // s
constexpr int  PlanMaxTokens = 16000;

// For no_login_message().
constexpr char const WeeklyPlanNeeds[] = "A weekly plan";

struct PlanQuestion {
    std::chrono::year_month_day today { };
    std::chrono::year_month_day monday { }; // Of the week to plan
    std::optional<std::string>  plan_md { };
    TrainingSnapshot            snapshot { };
    std::optional<WeekPlan>     old_plan { }; // When asking again
};

[[nodiscard]] std::string plan_system_prompt();
// The message: the dates, the days gone, the old plan, PLAN.md and the
// training.
[[nodiscard]] std::string plan_message(PlanQuestion const &question);
[[nodiscard]] ClaudeCall  plan_call(ClaudeSettings const &settings, PlanQuestion const &question);

using PlanResult = std::expected<WeekPlan, AskError>;

// The plan in Claude's answer to plan_call(), for the week of `monday`.
[[nodiscard]] PlanResult parse_plan_answer(std::expected<HttpResponse, LibCError> const &response, std::chrono::year_month_day monday);

// Asks, and reads the plan. It's Claude's answer: merge_plan() makes it
// the plan to keep.
[[nodiscard]] PlanResult ask_for_plan(HttpFetch const &fetch, ProgramRunner const &run, ClaudeSettings const &settings, PlanQuestion const &question);

}
