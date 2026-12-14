/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests the weekly plan's JSON, merging a new plan into the old, and the
 * plans' files (specs/77-weekly-plan.md).
 */

#include <chrono>
#include <filesystem>
#include <format>
#include <string>

#include <FileIO.h>
#include <JSON.h>

#include <storage/Plan.h>

#include <TempDir.h>
#include <TestApp.h>

using namespace ST;
using namespace std::chrono;

namespace {

year_month_day const Monday { year { 2026 }, December, day { 14 } };

JSONValue parse(std::string_view text)
{
    return MUST_EVAL(JSONValue::deserialize(text));
}

// Claude's answer for the week of Monday, with `count` days, all runs
// named after `what` and the day.
std::string answer(std::string_view what, size_t count = 7)
{
    std::string listed;
    for (auto ix = 0uz; ix < count; ++ix) {
        auto const date = year_month_day { sys_days { Monday } + days { ix } };
        listed += std::format(R"({}{{ "date": "{:%F}", "sport": "running", "plan": "{} {}" }})", ix == 0 ? "" : ", ", sys_days { date }, what, ix);
    }
    return std::format(R"({{ "week": "2026-12-14", "days": [ {} ], "notes": "{} notes" }})", listed, what);
}

WeekPlan plan(std::string_view what)
{
    return MUST_EVAL(decode_plan(parse(answer(what)), Monday));
}

void test_monday_of()
{
    CHECK(monday_of(Monday) == Monday);
    CHECK(monday_of(year_month_day { year { 2026 }, December, day { 20 } }) == Monday);
    CHECK(monday_of(year_month_day { year { 2026 }, December, day { 13 } }) == (year_month_day { year { 2026 }, December, day { 7 } }));
    // Across a year's end.
    CHECK(monday_of(year_month_day { year { 2027 }, January, day { 1 } }) == (year_month_day { year { 2026 }, December, day { 28 } }));
}

void test_week_heading()
{
    CHECK_EQ(week_heading(Monday), "Week of 14 Dec 2026");
    CHECK_EQ(week_heading(year_month_day { year { 2027 }, January, day { 4 } }), "Week of 4 Jan 2027");
}

void test_decode()
{
    auto const decoded = decode_plan(parse(answer("Easy")), Monday);
    CHECK(decoded.has_value());
    if (!decoded) {
        return;
    }
    CHECK(decoded->monday == Monday);
    CHECK_EQ(decoded->notes, "Easy notes");
    CHECK_EQ(decoded->days[0].plan, "Easy 0");
    CHECK(decoded->days[0].sport == PlanSport::Running);
    CHECK(decoded->days[6].date == (year_month_day { year { 2026 }, December, day { 20 } }));
}

// The dates are the week's, whatever Claude says.
void test_dates_are_the_weeks()
{
    auto const json = parse(R"({ "week": "2026-12-15", "notes": "", "days": [
        { "date": "2026-12-15", "sport": "rest", "plan": "Rest" },
        { "date": "2026-12-16", "sport": "running", "plan": "a" },
        { "date": "2026-12-17", "sport": "cycling", "plan": "b" },
        { "date": "2026-12-18", "sport": "swimming", "plan": "c" },
        { "date": "2026-12-19", "sport": "strength", "plan": "d" },
        { "date": "2026-12-20", "sport": "hiking", "plan": "e" },
        { "date": "2026-12-21", "sport": "quidditch", "plan": "f" } ] })");
    auto const decoded = decode_plan(json, Monday);
    CHECK(decoded.has_value());
    if (!decoded) {
        return;
    }
    CHECK(decoded->days[0].date == Monday);
    CHECK(decoded->days[0].sport == PlanSport::Rest);
    CHECK(decoded->days[4].sport == PlanSport::Strength);
    // An unknown sport is another.
    CHECK(decoded->days[6].sport == PlanSport::Other);
}

void test_not_a_plan()
{
    CHECK(!decode_plan(parse(answer("Six", 6)), Monday));
    CHECK(!decode_plan(parse(answer("Eight", 8)), Monday));
    CHECK(!decode_plan(parse(R"({ "notes": "" })"), Monday));
    CHECK(!decode_plan(parse(R"([])"), Monday));
    CHECK(!decode_plan(parse(R"({ "days": [ {}, {}, {}, {}, {}, {}, {} ] })"), Monday));
    // Without notes, it's a plan without notes.
    auto const without_notes = decode_plan(parse(R"({ "days": [ { "plan": "a" }, { "plan": "b" }, { "plan": "c" }, { "plan": "d" }, { "plan": "e" }, { "plan": "f" }, { "plan": "g" } ] })"), Monday);
    CHECK(without_notes.has_value());
    if (without_notes) {
        CHECK(without_notes->notes.empty());
        CHECK(without_notes->days[0].sport == PlanSport::Other);
    }
}

// Days that aren't objects are no plan, and don't crash.
void test_days_that_are_not_objects()
{
    CHECK(!decode_plan(parse(R"({ "days": [ 1, 2, 3, 4, 5, 6, 7 ] })"), Monday));
    CHECK(!decode_plan(parse(R"({ "days": [ "a", "b", "c", "d", "e", "f", "g" ] })"), Monday));
    CHECK(!decode_plan(parse(R"({ "days": [ null, null, null, null, null, null, null ] })"), Monday));
    CHECK(!decode_plan(parse(R"({ "days": "none" })"), Monday));
    CHECK(!decode_plan(parse(R"({ "days": [ { "plan": 5 }, {}, {}, {}, {}, {}, {} ] })"), Monday));
}

// Asked again on the Monday and on the Sunday: the days gone are those
// before today, so the Sunday keeps six days of the old plan.
void test_merge_edges()
{
    auto const sunday = year_month_day { year { 2026 }, December, day { 20 } };
    auto const merged = merge_plan(plan("Old"), plan("New"), sunday);
    CHECK_EQ(merged.days[5].plan, "Old 5");
    CHECK_EQ(merged.days[6].plan, "New 6");
    CHECK_EQ(merged.notes, "New notes");
    // A plan for another week isn't merged, whatever the day.
    auto other = plan("Old");
    other.monday = year_month_day { year { 2026 }, December, day { 7 } };
    CHECK(merge_plan(other, plan("New"), sunday) == plan("New"));
}

void test_encode_round_trip()
{
    auto const original = plan("Hard");
    auto const encoded = encode_plan(original);
    CHECK(encoded.try_get<std::string>("week") == "2026-12-14");
    auto const decoded = decode_plan(encoded, Monday);
    CHECK(decoded.has_value() && *decoded == original);
}

void test_schema()
{
    auto const schema = plan_schema();
    auto const properties = schema.get("properties");
    CHECK(properties && properties->get("days") && properties->get("notes") && properties->get("week"));
    CHECK(schema.serialize().contains(R"("strength")"));
}

// Asked again on Thursday, Monday to Wednesday keep the old plan.
void test_merge_this_week()
{
    auto const thursday = year_month_day { year { 2026 }, December, day { 17 } };
    auto const merged = merge_plan(plan("Old"), plan("New"), thursday);
    CHECK_EQ(merged.days[0].plan, "Old 0");
    CHECK_EQ(merged.days[2].plan, "Old 2");
    CHECK_EQ(merged.days[3].plan, "New 3");
    CHECK_EQ(merged.days[6].plan, "New 6");
    CHECK_EQ(merged.notes, "New notes");
    // On Monday, all of it is new.
    CHECK(merge_plan(plan("Old"), plan("New"), Monday) == plan("New"));
}

// Next week's, asked this week, is all new.
void test_merge_next_week()
{
    auto const sunday_before = year_month_day { year { 2026 }, December, day { 13 } };
    CHECK(merge_plan(plan("Old"), plan("New"), sunday_before) == plan("New"));
    CHECK(merge_plan({ }, plan("New"), year_month_day { year { 2026 }, December, day { 17 } }) == plan("New"));
}

void test_files()
{
    Test::TempDir config { "plan" };
    auto const    dir = plans_dir(config.path);
    CHECK(dir == config.path / "plans");
    CHECK(plan_md_path(config.path) == config.path / "PLAN.md");
    CHECK(plan_file(dir, Monday) == dir / "2026-12-14.json");
    CHECK(!read_plan(dir, Monday));
    CHECK(!earliest_plan(dir));

    // The directory is made.
    CHECK(write_plan(dir, plan("Kept")).has_value());
    CHECK(read_plan(dir, Monday) == plan("Kept"));
    auto const earlier = year_month_day { year { 2026 }, November, day { 30 } };
    auto       older = plan("Older");
    older.monday = earlier;
    CHECK(write_plan(dir, older).has_value());
    CHECK(earliest_plan(dir) == earlier);

    // Other files don't count.
    CHECK(write_file_by_name((dir / "2026-11-03.json").string(), std::string { "{}" }).has_value()); // A Tuesday
    CHECK(write_file_by_name((dir / "notes.txt").string(), std::string { "x" }).has_value());
    CHECK(write_file_by_name((dir / "2026-11-02.txt").string(), std::string { "x" }).has_value());
    CHECK(earliest_plan(dir) == earlier);

    // A damaged file is no plan.
    CHECK(write_file_by_name(plan_file(dir, Monday).string(), std::string { "{ \"days\": [" }).has_value());
    CHECK(!read_plan(dir, Monday));
}

}

int main()
{
    test_monday_of();
    test_week_heading();
    test_decode();
    test_dates_are_the_weeks();
    test_not_a_plan();
    test_days_that_are_not_objects();
    test_merge_edges();
    test_encode_round_trip();
    test_schema();
    test_merge_this_week();
    test_merge_next_week();
    test_files();
    return ST::Test::test_result();
}
