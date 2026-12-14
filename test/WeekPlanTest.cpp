/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests the weekly plan's box: its rows, its hint, wrapping, and going
 * through the weeks with Left and Right, and R (specs/77-weekly-plan.md).
 */

#include <chrono>
#include <format>
#include <string>
#include <vector>

#include <storage/Plan.h>
#include <widget/WeekPlan.h>

#include <TempDir.h>
#include <TestApp.h>

using namespace ST;
using namespace std::chrono;

namespace {

year_month_day date(int y, unsigned m, unsigned d)
{
    return year { y } / month { m } / day { d };
}

auto const Monday = date(2026, 12, 14);
auto const Thursday = date(2026, 12, 17);
auto const NextMonday = date(2026, 12, 21);
auto const LastMonday = date(2026, 12, 7);

WeekPlan plan(year_month_day monday, std::string_view what)
{
    WeekPlan ret { .monday = monday, .notes = std::format("{} notes", what) };
    for (auto ix = 0; ix < 7; ++ix) {
        ret.days[static_cast<size_t>(ix)] = PlanDay {
            .date = year_month_day { sys_days { monday } + days { ix } },
            .sport = (ix == 0) ? PlanSport::Rest : PlanSport::Running,
            .plan = std::format("{} {}", what, ix),
        };
    }
    return ret;
}

// One character, one unit.
float measure(std::string_view text)
{
    return static_cast<float>(text.size());
}

void test_lines()
{
    auto const lines = plan_lines(plan(Monday, "Easy"), Thursday);
    CHECK_EQ(lines.size(), 7uz);
    if (lines.size() != 7) {
        return;
    }
    CHECK(lines[0] == (PlanLine { .day = "Mon 14", .icon = "", .plan = "Easy 0" }));
    CHECK(lines[3] == (PlanLine { .day = "Thu 17", .icon = "icons8-running-skin-type-2-96.png", .plan = "Easy 3", .today = true }));
    CHECK(!lines[4].today);
}

void test_icons()
{
    CHECK(plan_sport_icon(PlanSport::Rest).empty());
    CHECK_EQ(plan_sport_icon(PlanSport::Cycling), "icons8-cycling-skin-type-2-96.png");
    CHECK_EQ(plan_sport_icon(PlanSport::Strength), "icons8-hyperactive-skin-type-3-96.png");
    CHECK_EQ(plan_sport_icon(PlanSport::Other), "icons8-hyperactive-skin-type-3-96.png");
}

void test_weeks()
{
    PlanWeeks const without { .today = Thursday };
    CHECK(without.this_monday() == Monday);
    CHECK(without.next_monday() == NextMonday);
    // Without plans, back no further than this week.
    CHECK(!without.can_go_back(Monday));
    CHECK(without.can_go_forward(Monday));
    CHECK(!without.can_go_forward(NextMonday));
    CHECK(without.can_go_back(NextMonday));

    PlanWeeks const with { .today = Thursday, .earliest = date(2026, 11, 30) };
    CHECK(with.can_go_back(Monday));
    CHECK(with.can_go_back(LastMonday));
    CHECK(!with.can_go_back(date(2026, 11, 30)));

    // Claude is asked for this week and next, not for weeks gone.
    CHECK(with.can_ask(Monday));
    CHECK(with.can_ask(NextMonday));
    CHECK(!with.can_ask(LastMonday));
}

void test_no_plan_and_hint()
{
    PlanWeeks const weeks { .today = Thursday, .earliest = LastMonday };
    CHECK_EQ(no_plan_lines(weeks, Monday, false), (std::vector<std::string> { "No plan for this week", "R asks Claude for one" }));
    CHECK_EQ(no_plan_lines(weeks, LastMonday, false), (std::vector<std::string> { "No plan for this week" }));
    // R does nothing while a plan is on its way.
    CHECK_EQ(no_plan_lines(weeks, Monday, true), (std::vector<std::string> { "No plan for this week" }));
    CHECK_EQ(plan_hint(weeks, Monday, true, false), "Left, Right: other weeks · R: ask Claude again · Esc: close");
    CHECK_EQ(plan_hint(weeks, Monday, false, false), "Left, Right: other weeks · R: ask Claude · Esc: close");
    CHECK_EQ(plan_hint(weeks, LastMonday, true, false), "Left, Right: other weeks · Esc: close");
    CHECK_EQ(plan_hint(weeks, Monday, true, true), "Asking Claude for a plan… · Left, Right: other weeks · Esc: close");
    CHECK_EQ(plan_ready_line(NextMonday), "The plan for the week of 21 Dec 2026 is ready: Left and Right go to it");
    CHECK(no_plan_md_line("/config/PLAN.md").ends_with("how you like your week in /config/PLAN.md"));
}

// A long plan wraps under its column; nothing is cut.
void test_layout()
{
    auto lines = plan_lines(plan(Monday, "Easy"), Thursday);
    lines[1].plan = "Swim 2 km with drills · Run 8 km easy";
    lines[2].plan = "";
    auto const laid_out = layout_plan(lines, "Recovery week before the race", 20, 15, measure);
    CHECK_EQ(laid_out.rows.size(), 7uz);
    if (laid_out.rows.size() == 7) {
        CHECK_EQ(laid_out.rows[0], (std::vector<std::string> { "Easy 0" }));
        CHECK_EQ(laid_out.rows[1], (std::vector<std::string> { "Swim 2 km with", "drills · Run 8 km", "easy" }));
        // An empty plan still has its row.
        CHECK_EQ(laid_out.rows[2], (std::vector<std::string> { "" }));
    }
    CHECK_EQ(laid_out.notes, (std::vector<std::string> { "Recovery week", "before the race" }));
    CHECK(layout_plan(lines, "", 20, 15, measure).notes.empty());
}

// A box that doesn't measure: resize() needs fonts.
struct TestBox : public PlanBox {
    std::vector<year_month_day> asked { };

    TestBox(fs::path const &dir)
        : PlanBox(dir, Thursday, { }, nullptr)
    {
        ask_fnc = [this](year_month_day monday) { asked.push_back(monday); };
    }

    void resize() override
    {
    }
};

void test_box()
{
    Test::ScopedTestApp app;
    Test::TempDir       config { "week-plan" };
    auto const          dir = plans_dir(config.path);
    CHECK(write_plan(dir, plan(Monday, "This")).has_value());
    CHECK(write_plan(dir, plan(LastMonday, "Last")).has_value());

    auto box = std::make_shared<TestBox>(dir);
    box->show_week(Monday);
    box->show();
    CHECK(box->status == ModalStatus::Active);
    CHECK_EQ(App::the()->modals.size(), 1uz);
    CHECK(box->plan == plan(Monday, "This"));
    CHECK_EQ(box->prompt, "Week of 14 Dec 2026");

    // Back to last week's plan, and no further.
    CHECK(box->process_key(KModNone, KEY_LEFT));
    CHECK(box->monday == LastMonday);
    CHECK(box->plan == plan(LastMonday, "Last"));
    CHECK(box->process_key(KModNone, KEY_LEFT));
    CHECK(box->monday == LastMonday);
    // Weeks gone aren't asked for.
    CHECK(box->process_key(KModNone, KEY_R));
    CHECK(box->asked.empty());

    // Forward to next week, without a plan, and no further.
    box->process_key(KModNone, KEY_RIGHT);
    box->process_key(KModNone, KEY_RIGHT);
    CHECK(box->monday == NextMonday);
    CHECK(!box->plan);
    box->process_key(KModNone, KEY_RIGHT);
    CHECK(box->monday == NextMonday);
    CHECK_EQ(box->prompt, "Week of 21 Dec 2026");

    // R asks for it, once while it's on its way.
    box->process_key(KModNone, KEY_R);
    CHECK(box->asked == (std::vector<year_month_day> { NextMonday }));
    box->asking = true;
    box->process_key(KModNone, KEY_R);
    CHECK_EQ(box->asked.size(), 1uz);

    // The plan arrives, saved, and shows.
    box->asking = false;
    CHECK(write_plan(dir, plan(NextMonday, "Next")).has_value());
    box->plan_arrived(plan(NextMonday, "Next"));
    CHECK(box->plan == plan(NextMonday, "Next"));
    // Another week's doesn't change what's shown.
    box->plan_arrived(plan(Monday, "Other"));
    CHECK(box->plan == plan(NextMonday, "Next"));

    // Other keys are the app's; Escape closes.
    CHECK(!box->process_key(KModNone, KEY_DOWN));
    CHECK(!box->process_key(KModControl, KEY_LEFT));
    CHECK(box->process_key(KModNone, KEY_ESCAPE));
    CHECK(App::the()->modals.empty());
}

}

int main()
{
    test_lines();
    test_icons();
    test_weeks();
    test_no_plan_and_hint();
    test_layout();
    test_box();
    return ST::Test::test_result();
}
