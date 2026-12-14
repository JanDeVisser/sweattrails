/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <format>
#include <vector>

#include <StringUtil.h>
#include <WeeklyPlan.h>

namespace ST {

namespace chrono = std::chrono;

namespace {

// "Thursday 17 December 2026 (2026-12-17)".
std::string long_day(chrono::year_month_day day)
{
    chrono::sys_days const days { day };
    return std::format("{:%A} {} {:%B} {} ({:%F})", chrono::weekday { days }, static_cast<unsigned>(day.day()), day.month(), static_cast<int>(day.year()), days);
}

// "Mon 14 Dec 2026", as activity_text() writes a day.
std::string short_day(chrono::year_month_day day)
{
    return std::format("{:%a} {} {:%b} {}", chrono::weekday { chrono::sys_days { day } }, static_cast<unsigned>(day.day()), day.month(), static_cast<int>(day.year()));
}

chrono::year_month_day day_after(chrono::year_month_day day, int count)
{
    return chrono::year_month_day { chrono::sys_days { day } + chrono::days { count } };
}

// The days of the week before today, and what was done on each, from
// the snapshot's activities. Empty for a week that hasn't started.
std::string days_gone_text(PlanQuestion const &question)
{
    auto const gone = (chrono::sys_days { question.today } - chrono::sys_days { question.monday }).count();
    if (gone <= 0) {
        return "The whole week is ahead: plan all seven days.";
    }
    std::vector<std::string> lines;
    for (auto ix = 0; ix < std::min<int>(gone, 7); ++ix) {
        auto const               day = day_after(question.monday, ix);
        std::vector<std::string> done;
        for (auto const &activity : question.snapshot.recent) {
            if (activity.day == day) {
                done.push_back(activity_text(activity));
            }
        }
        if (done.empty()) {
            lines.push_back(std::format("- {}: nothing recorded", short_day(day)));
        }
        for (auto const &line : done) {
            lines.push_back(std::format("- {}", line));
        }
    }
    return std::format(
        "These days of the week are gone. For each, give what was done on it, as a short line, or rest if nothing was. Plan from today on.\n{}",
        join(lines, "\n"));
}

std::string old_plan_text(WeekPlan const &plan)
{
    auto const days = join(std::vector<PlanDay> { plan.days.begin(), plan.days.end() }, "\n", [](PlanDay const &day) {
        return std::format("- {:%F} ({}): {}", chrono::sys_days { day.date }, PlanSport_name(day.sport), day.plan);
    });
    return std::format(
        "This is the plan the week had. The user asks again, perhaps after an injury or a change to PLAN.md. Make the new plan follow on from it and from what was done.\n{}\nNotes: {}",
        days, plan.notes);
}

std::string plan_md_text(std::optional<std::string> const &plan_md)
{
    if (!plan_md || strip(*plan_md).empty()) {
        return "The user has no PLAN.md yet, so you don't know their races, injuries or wishes. Plan a sensible week from their recent training.";
    }
    return std::format("What the user wrote in PLAN.md: their races, injuries, wishes and how they like a week set up.\n<plan_md>\n{}\n</plan_md>", strip(*plan_md));
}

}

std::string plan_system_prompt()
{
    return R"(You are an endurance coach. You plan a week of training, Monday to Sunday, for one athlete, from what they wrote about their goals and from their recent training, which an app gives you from their recorded activities.

Give seven days, Monday to Sunday, each with its date, its sport and its plan:
- plan: one short line, as on a training calendar, such as "8 km easy, Z2, 5:30–5:45/km, 6 × 20 s strides" or "Rest day". Give distances or durations, and intensities as zones, paces, heart rates or watts that fit the athlete's thresholds. Keep it under about 80 characters.
- A day with more than one session, such as a swim in the morning and a run in the evening, joins them with " · " in one line, and its sport is the first session's.
- sport: rest for a rest day, else the sport of the (first) session.
- notes: a line or two on the week as a whole: why it is set up this way.

Follow the athlete's wishes and how they like a week set up. Build on their recent load: don't raise it suddenly, and plan recovery when their form (TSB) is low or a race is near. Use only the numbers you are given; where one is missing, plan by feel or heart rate instead.)";
}

std::string plan_message(PlanQuestion const &question)
{
    std::vector<std::string> parts {
        std::format("Today is {}. Plan the week from {} to {}.", long_day(question.today), long_day(question.monday), long_day(day_after(question.monday, 6))),
        days_gone_text(question),
    };
    if (question.old_plan) {
        parts.push_back(old_plan_text(*question.old_plan));
    }
    parts.push_back(plan_md_text(question.plan_md));
    parts.push_back(std::format("The athlete's training, from their activities:\n{}", snapshot_text(question.snapshot)));
    return join(parts, "\n\n");
}

ClaudeCall plan_call(ClaudeSettings const &settings, PlanQuestion const &question)
{
    return ClaudeCall {
        .model = settings.plan_model,
        .system = plan_system_prompt(),
        .message = plan_message(question),
        .schema = plan_schema(),
        .effort = "medium",
        .max_tokens = PlanMaxTokens,
        .timeout = PlanTimeout,
    };
}

PlanResult parse_plan_answer(std::expected<HttpResponse, LibCError> const &response, chrono::year_month_day monday)
{
    return decode_answer<WeekPlan>(claude_answer(response), [monday](JSONValue const &json) { return decode_plan(json, monday); });
}

PlanResult ask_for_plan(HttpFetch const &fetch, ProgramRunner const &run, ClaudeSettings const &settings, PlanQuestion const &question)
{
    auto const monday = question.monday;
    return decode_answer<WeekPlan>(ask_claude_json(fetch, run, settings, plan_call(settings, question)),
        [monday](JSONValue const &json) { return decode_plan(json, monday); });
}

}
