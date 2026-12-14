/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * The weekly plan's box (specs/77-weekly-plan.md): a line a day, with
 * the sport's icon, wrapped under its column, and Claude's notes under
 * the days. Left and Right go through the weeks, R asks Claude again.
 * What it shows is plain functions, so that tests check it without
 * fonts; draw() only draws their layout.
 */

#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <raylib.h>

#include <Modal.h>

#include <storage/Plan.h>

namespace ST {

namespace fs = std::filesystem;

// A day's row, as shown.
struct PlanLine {
    std::string day { };  // "Mon 14"
    std::string icon { }; // The sport's icon's file in the icons directory; none for rest
    std::string plan { };
    bool        today { false };

    bool operator==(PlanLine const &) const = default;
};

// The icon of a plan's sport: the activities' icons, the generic one for
// strength and other sports, and none for rest.
[[nodiscard]] std::string_view plan_sport_icon(PlanSport sport);

[[nodiscard]] std::vector<PlanLine> plan_lines(WeekPlan const &plan, std::chrono::year_month_day today);

// Which weeks the box goes to: back to the earliest plan, or this week
// without one, and forward to next week. Claude is asked only for this
// week and next.
struct PlanWeeks {
    std::chrono::year_month_day                today { };
    std::optional<std::chrono::year_month_day> earliest { }; // The earliest plan's Monday

    [[nodiscard]] std::chrono::year_month_day this_monday() const;
    [[nodiscard]] std::chrono::year_month_day next_monday() const;
    [[nodiscard]] bool                        can_go_back(std::chrono::year_month_day monday) const;
    [[nodiscard]] bool                        can_go_forward(std::chrono::year_month_day monday) const;
    [[nodiscard]] bool                        can_ask(std::chrono::year_month_day monday) const;
};

// What the box shows of the week of `monday`, besides the days: the
// lines in place of the days for a week without a plan (without saying R
// asks for one while a plan is on its way), the note when
// there's no PLAN.md, and the hint at the bottom.
[[nodiscard]] std::vector<std::string> no_plan_lines(PlanWeeks const &weeks, std::chrono::year_month_day monday, bool asking);
[[nodiscard]] std::string              no_plan_md_line(fs::path const &plan_md);
// The status line's, when a plan arrives for a week the box isn't on.
[[nodiscard]] std::string plan_ready_line(std::chrono::year_month_day monday);
[[nodiscard]] std::string plan_hint(PlanWeeks const &weeks, std::chrono::year_month_day monday, bool has_plan, bool asking);

using Measure = std::function<float(std::string_view)>;

// The days' rows, wrapped: each plan's lines under the plan's column,
// `plan_width` wide, and the notes, `notes_width` wide. A row is never
// empty.
struct PlanLayout {
    std::vector<std::vector<std::string>> rows { };
    std::vector<std::string>              notes { };
};

[[nodiscard]] PlanLayout layout_plan(std::vector<PlanLine> const &lines, std::string_view notes, float plan_width, float notes_width, Measure const &measure);

struct PlanBox : public Modal {
    // Asks Claude for the week of the Monday given.
    using Ask = std::function<void(std::chrono::year_month_day)>;

    fs::path                    dir;
    PlanWeeks                   weeks;
    std::chrono::year_month_day monday;
    std::optional<WeekPlan>     plan { };
    // PLAN.md, when it isn't there, for the line that says where it goes.
    std::optional<fs::path>          missing_plan_md { };
    bool                             asking { false };
    Ask                              ask_fnc;
    std::map<std::string, Texture2D> icons { }; // By file, loaded when first drawn

    PlanBox(fs::path dir, std::chrono::year_month_day today, std::optional<fs::path> missing_plan_md, Ask ask);
    ~PlanBox() override;

    // Reads the week's plan from its file.
    void show_week(std::chrono::year_month_day week);
    // A plan Claude made, saved already: shown if it's the week on show.
    void plan_arrived(WeekPlan const &arrived);
    void show();
    void close();

    // Left and Right: other weeks; R: ask again; Escape: close.
    bool process_key(KeyboardModifier modifier, int key) override;
    void resize() override;
    void draw() override;

private:
    [[nodiscard]] PlanLayout            layout() const;
    [[nodiscard]] Texture2D const      &icon(std::string const &file);
    [[nodiscard]] std::string           title() const;
    [[nodiscard]] std::vector<PlanLine> lines() const;
};

}
