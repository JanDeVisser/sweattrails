/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests asking Claude for a weekly plan: what it's told, the request,
 * and reading canned answers (specs/77-weekly-plan.md).
 */

#include <chrono>
#include <format>
#include <string>

#include <JSON.h>
#include <WeeklyPlan.h>

#include <TestApp.h>

using namespace ST;
using namespace std::chrono;

namespace {

year_month_day const Monday { year { 2026 }, December, day { 14 } };
year_month_day const Thursday { year { 2026 }, December, day { 17 } };

JSONValue parse(std::string_view text)
{
    return MUST_EVAL(JSONValue::deserialize(text));
}

// Claude's plan for the week of Monday, its days named `what` and their
// number.
std::string plan_json(std::string_view what)
{
    std::string listed;
    for (auto ix = 0; ix < 7; ++ix) {
        listed += std::format(R"({}{{ "date": "{:%F}", "sport": "running", "plan": "{} {}" }})", ix == 0 ? "" : ", ", sys_days { Monday } + days { ix }, what, ix);
    }
    return std::format(R"({{ "week": "2026-12-14", "days": [ {} ], "notes": "{} notes" }})", listed, what);
}

// The API's answer, with `text` as its text block.
HttpResponse answer(std::string_view text, std::string_view stop_reason = "end_turn")
{
    auto block = JSONValue::object();
    block.set("type", JSONValue { "text" });
    block.set("text", JSONValue { std::string { text } });
    auto content = JSONValue::array();
    content.append(block);
    auto json = JSONValue::object();
    json.set("content", content);
    json.set("stop_reason", JSONValue { std::string { stop_reason } });
    return HttpResponse { .status = 200, .body = json.serialize() };
}

PlanQuestion question(year_month_day today = Thursday, year_month_day monday = Monday)
{
    return PlanQuestion {
        .today = today,
        .monday = monday,
        .plan_md = "Boxing Day 10 km. Long run on Sunday.",
        .snapshot = TrainingSnapshot {
            .today = today,
            .recent = {
                RecentActivity { .day = year_month_day { year { 2026 }, December, day { 15 } }, .sport = FIT::sport::Running, .title = "Intervals", .distance = 10000, .moving = 3000 },
            },
        },
    };
}

void test_message()
{
    auto const message = plan_message(question());
    CHECK(message.starts_with("Today is Thursday 17 December 2026 (2026-12-17). Plan the week from Monday 14 December 2026 (2026-12-14) to Sunday 20 December 2026 (2026-12-20)."));
    // Monday to Wednesday are gone, with what was done.
    CHECK(message.contains("- Mon 14 Dec 2026: nothing recorded\n- Tue 15 Dec 2026: running, \"Intervals\", 10.0 km, 0:50, 5:00/km\n- Wed 16 Dec 2026: nothing recorded\n"));
    CHECK(!message.contains("Thu 17 Dec 2026: nothing"));
    CHECK(message.contains("<plan_md>\nBoxing Day 10 km. Long run on Sunday.\n</plan_md>"));
    CHECK(message.contains("Weekly totals of the 6 weeks before this one"));
    CHECK(!message.contains("This is the plan the week had"));
}

// For next week, nothing is gone.
void test_message_next_week()
{
    auto const next_monday = year_month_day { year { 2026 }, December, day { 21 } };
    auto const message = plan_message(question(Thursday, next_monday));
    CHECK(message.contains("The whole week is ahead"));
    CHECK(!message.contains("are gone"));
    // On Monday, this week is all ahead too.
    CHECK(plan_message(question(Monday, Monday)).contains("The whole week is ahead"));
}

void test_message_without_plan_md()
{
    auto asked = question();
    asked.plan_md.reset();
    CHECK(plan_message(asked).contains("has no PLAN.md yet"));
    asked.plan_md = " \n";
    CHECK(plan_message(asked).contains("has no PLAN.md yet"));
}

// Asked again, Claude is told the plan there was.
void test_message_with_old_plan()
{
    auto asked = question();
    asked.old_plan = MUST_EVAL(decode_plan(parse(plan_json("Old")), Monday));
    auto const message = plan_message(asked);
    CHECK(message.contains("This is the plan the week had"));
    CHECK(message.contains("- 2026-12-14 (running): Old 0\n"));
    CHECK(message.contains("Notes: Old notes"));
}

void test_call()
{
    auto const call = plan_call(ClaudeSettings { .model = "claude-haiku-5-5", .plan_model = "claude-sonnet-5-5" }, question());
    CHECK_EQ(call.model, "claude-sonnet-5-5");
    CHECK_EQ(call.timeout, 120L);
    CHECK_EQ(call.effort, "medium");
    CHECK_EQ(call.system, plan_system_prompt());
    CHECK_EQ(call.message, plan_message(question()));
    CHECK(call.schema.serialize() == plan_schema().serialize());
}

void test_answer()
{
    auto const plan = parse_plan_answer(answer(plan_json("New")), Monday);
    CHECK(plan.has_value());
    if (plan) {
        CHECK_EQ(plan->days[3].plan, "New 3");
        CHECK(plan->monday == Monday);
    }
}

void test_unreadable()
{
    auto const cut = parse_plan_answer(answer(R"({ "days": [)", "max_tokens"), Monday);
    CHECK(!cut && cut.error().kind == AskError::Kind::Unreadable);
    auto const six_days = parse_plan_answer(answer(R"({ "days": [ {}, {}, {}, {}, {}, {} ], "notes": "" })"), Monday);
    CHECK(!six_days && six_days.error().kind == AskError::Kind::Unreadable);
    if (!six_days) {
        CHECK(six_days.error().answer.contains(R"("days")"));
    }
    auto const offline = parse_plan_answer(std::unexpected(LibCError { std::string { "timed out" } }), Monday);
    CHECK(!offline && offline.error().kind == AskError::Kind::Unreachable);
}

// It goes out once, with the plan's model and time limit.
void test_ask()
{
    std::vector<HttpRequest> sent;
    auto const               fetch = [&sent](HttpRequest const &request) -> std::expected<HttpResponse, LibCError> {
        sent.push_back(request);
        return answer(plan_json("New"));
    };
    auto const no_run = [](std::vector<std::string> const &) -> std::expected<ProgramOutput, LibCError> {
        CHECK(false);
        return std::unexpected(LibCError { "ran" });
    };
    auto const plan = ask_for_plan(fetch, no_run, ClaudeSettings { .api_key = "sk" }, question());
    CHECK(plan.has_value());
    CHECK_EQ(sent.size(), 1uz);
    if (sent.size() == 1) {
        CHECK_EQ(sent[0].timeout, 120L);
        CHECK(parse(sent[0].body).try_get<std::string>("model") == "claude-sonnet-5-5");
    }
}

// A token that's refused says to log in again, as for the search.
void test_refused_token()
{
    auto const refused = [](HttpRequest const &) -> std::expected<HttpResponse, LibCError> {
        return HttpResponse { .status = 401, .body = R"({ "error": { "message": "invalid token" } })" };
    };
    auto const ant = [](std::vector<std::string> const &) -> std::expected<ProgramOutput, LibCError> {
        return ProgramOutput { .out = "tok" };
    };
    auto const plan = ask_for_plan(refused, ant, ClaudeSettings { .ant = "ant" }, question());
    CHECK(!plan && plan.error().message.ends_with("Log in again with `ant auth login`."));
}

}

int main()
{
    test_message();
    test_message_next_week();
    test_message_without_plan_md();
    test_message_with_old_plan();
    test_call();
    test_answer();
    test_unreadable();
    test_ask();
    test_refused_token();
    return ST::Test::test_result();
}
