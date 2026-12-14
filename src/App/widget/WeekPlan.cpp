/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <algorithm>
#include <format>

#include <StringUtil.h>

#include <App.h>

#include <DataDir.h>
#include <widget/WeekPlan.h>

namespace ST {

namespace chrono = std::chrono;

namespace {

constexpr float Margin = 10.0f;
constexpr float ColumnGap = 12.0f; // After the day, and after the icon
constexpr float RowSpacing = 6.0f;
constexpr float WidthShare = 0.6f; // Of the screen
constexpr float MinWidth = 480.0f;

Color const DimColor = GRAY;
Color const TodayColor = GOLD;

// "Mon 14".
std::string day_label(chrono::year_month_day day)
{
    return std::format("{:%a} {}", chrono::weekday { chrono::sys_days { day } }, static_cast<unsigned>(day.day()));
}

float text_width(std::string_view text, FontSize size)
{
    return text.empty() ? 0.0f : App::measure_text(std::string { text }.c_str(), size).x;
}

float line_height(FontSize size)
{
    return App::the()->cells[static_cast<size_t>(size)].y;
}

std::vector<std::string> wrap(std::string_view text, float width, Measure const &measure)
{
    auto ret = wrap_words(text, width, measure);
    if (ret.empty()) {
        ret.emplace_back();
    }
    return ret;
}

}

std::string_view plan_sport_icon(PlanSport sport)
{
    switch (sport) {
    case PlanSport::Rest:
        return { };
    case PlanSport::Running:
        return "icons8-running-skin-type-2-96.png";
    case PlanSport::Cycling:
        return "icons8-cycling-skin-type-2-96.png";
    case PlanSport::Swimming:
        return "icons8-swimming-skin-type-2-96.png";
    case PlanSport::Walking:
        return "icons8-walking-skin-type-2-96.png";
    case PlanSport::Hiking:
        return "icons8-trekking-skin-type-2-96.png";
    case PlanSport::Strength:
    case PlanSport::Other:
        return "icons8-hyperactive-skin-type-3-96.png";
    }
    return { };
}

std::vector<PlanLine> plan_lines(WeekPlan const &plan, chrono::year_month_day today)
{
    std::vector<PlanLine> ret;
    for (auto const &day : plan.days) {
        ret.push_back(PlanLine {
            .day = day_label(day.date),
            .icon = std::string { plan_sport_icon(day.sport) },
            .plan = day.plan,
            .today = day.date == today,
        });
    }
    return ret;
}

chrono::year_month_day PlanWeeks::this_monday() const
{
    return monday_of(today);
}

chrono::year_month_day PlanWeeks::next_monday() const
{
    return chrono::year_month_day { chrono::sys_days { this_monday() } + chrono::weeks { 1 } };
}

bool PlanWeeks::can_go_back(chrono::year_month_day monday) const
{
    auto const first = std::min(chrono::sys_days { this_monday() }, earliest ? chrono::sys_days { *earliest } : chrono::sys_days { this_monday() });
    return chrono::sys_days { monday } > first;
}

bool PlanWeeks::can_go_forward(chrono::year_month_day monday) const
{
    return chrono::sys_days { monday } < chrono::sys_days { next_monday() };
}

bool PlanWeeks::can_ask(chrono::year_month_day monday) const
{
    return monday == this_monday() || monday == next_monday();
}

std::vector<std::string> no_plan_lines(PlanWeeks const &weeks, chrono::year_month_day monday, bool asking)
{
    std::vector<std::string> ret { "No plan for this week" };
    if (weeks.can_ask(monday) && !asking) {
        ret.emplace_back("R asks Claude for one");
    }
    return ret;
}

std::string no_plan_md_line(fs::path const &plan_md)
{
    return std::format("No PLAN.md: put your races, injuries and how you like your week in {}", plan_md.string());
}

std::string plan_ready_line(chrono::year_month_day monday)
{
    return std::format("The plan for the week of {} {:%b} {} is ready: Left and Right go to it",
        static_cast<unsigned>(monday.day()), monday.month(), static_cast<int>(monday.year()));
}

std::string plan_hint(PlanWeeks const &weeks, chrono::year_month_day monday, bool has_plan, bool asking)
{
    std::vector<std::string> parts;
    if (asking) {
        parts.emplace_back("Asking Claude for a plan…");
    }
    if (weeks.can_go_back(monday) || weeks.can_go_forward(monday)) {
        parts.emplace_back("Left, Right: other weeks");
    }
    if (weeks.can_ask(monday) && !asking) {
        parts.emplace_back(has_plan ? "R: ask Claude again" : "R: ask Claude");
    }
    parts.emplace_back("Esc: close");
    return join(parts, " · ");
}

PlanLayout layout_plan(std::vector<PlanLine> const &lines, std::string_view notes, float plan_width, float notes_width, Measure const &measure)
{
    PlanLayout ret;
    for (auto const &line : lines) {
        ret.rows.push_back(wrap(line.plan, plan_width, measure));
    }
    if (!notes.empty()) {
        ret.notes = wrap_words(notes, notes_width, measure);
    }
    return ret;
}

PlanBox::PlanBox(fs::path dir, chrono::year_month_day today, std::optional<fs::path> missing_plan_md, Ask ask)
    : Modal(week_heading(monday_of(today)))
    , dir(std::move(dir))
    , weeks(PlanWeeks { .today = today })
    , monday(monday_of(today))
    , missing_plan_md(std::move(missing_plan_md))
    , ask_fnc(std::move(ask))
{
    background = BLACK;
}

PlanBox::~PlanBox()
{
    for (auto const &[file, texture] : icons) {
        UnloadTexture(texture);
    }
}

void PlanBox::show_week(chrono::year_month_day week)
{
    monday = week;
    plan = read_plan(dir, monday);
    weeks.earliest = earliest_plan(dir);
    prompt = week_heading(monday);
}

void PlanBox::plan_arrived(WeekPlan const &arrived)
{
    weeks.earliest = earliest_plan(dir);
    if (arrived.monday == monday) {
        plan = arrived;
    }
    if (status == ModalStatus::Active) {
        resize();
    }
}

void PlanBox::show()
{
    make_visible();
    resize();
}

void PlanBox::close()
{
    status = ModalStatus::Dismissed;
    hide();
}

bool PlanBox::process_key(KeyboardModifier modifier, int key)
{
    if (status == ModalStatus::Dormant || modifier != KModNone) {
        return false;
    }
    auto const go = [this](int step) {
        show_week(chrono::year_month_day { chrono::sys_days { monday } + chrono::weeks { step } });
        resize();
    };
    switch (key) {
    case KEY_ESCAPE:
        close();
        return true;
    case KEY_LEFT:
        if (weeks.can_go_back(monday)) {
            go(-1);
        }
        return true;
    case KEY_RIGHT:
        if (weeks.can_go_forward(monday)) {
            go(1);
        }
        return true;
    case KEY_R:
        if (weeks.can_ask(monday) && !asking && ask_fnc) {
            ask_fnc(monday);
        }
        return true;
    default:
        return false;
    }
}

std::string PlanBox::title() const
{
    return week_heading(monday);
}

std::vector<PlanLine> PlanBox::lines() const
{
    return plan ? plan_lines(*plan, weeks.today) : std::vector<PlanLine> { };
}

Texture2D const &PlanBox::icon(std::string const &file)
{
    if (auto const it = icons.find(file); it != icons.end()) {
        return it->second;
    }
    auto texture = LoadTexture((data_dir() / "icons" / file).string().c_str());
    SetTextureFilter(texture, TEXTURE_FILTER_BILINEAR);
    return icons[file] = texture;
}

// The plan's column starts after the widest day and the icon.
PlanLayout PlanBox::layout() const
{
    auto const measure = [](std::string_view text) { return text_width(text, FontSize::Medium); };
    auto       day_width = 0.0f;
    for (auto const &line : lines()) {
        day_width = std::max(day_width, measure(line.day));
    }
    auto const plan_x = Margin + day_width + ColumnGap + line_height(FontSize::Medium) + ColumnGap;
    return layout_plan(lines(), plan ? plan->notes : std::string { }, viewport.width - plan_x - Margin, viewport.width - 2 * Margin, measure);
}

void PlanBox::resize()
{
    auto const &screen = App::the()->viewport;
    viewport.width = std::clamp(screen.width * WidthShare, std::min(MinWidth, screen.width), screen.width);
    auto const row = line_height(FontSize::Medium);
    auto const small = line_height(FontSize::Small);
    auto       height = Margin + row + Margin; // The title
    if (plan) {
        auto const laid_out = layout();
        for (auto const &lines : laid_out.rows) {
            height += static_cast<float>(lines.size()) * row + RowSpacing;
        }
        height += Margin + static_cast<float>(laid_out.notes.size()) * row;
    } else {
        height += static_cast<float>(no_plan_lines(weeks, monday, asking).size()) * (row + RowSpacing);
    }
    if (missing_plan_md) {
        height += Margin + static_cast<float>(wrap_words(no_plan_md_line(*missing_plan_md), viewport.width - 2 * Margin, [](std::string_view text) { return text_width(text, FontSize::Small); }).size()) * small;
    }
    height += Margin + small + Margin; // The hint
    viewport.height = std::min(height, screen.height);
    viewport.x = (screen.width - viewport.width) / 2;
    viewport.y = std::max(0.0f, (screen.height - viewport.height) / 3);
}

void PlanBox::draw()
{
    auto const row = line_height(FontSize::Medium);
    auto const small = line_height(FontSize::Small);
    draw_rectangle(0.0f, 0.0f, 0.0f, 0.0f, BLACK);
    draw_outline(2, 2, -2.0f, -2.0f, RAYWHITE);

    auto y = Margin;
    render_text(Margin, y, title(), FontSize::Medium, RAYWHITE);
    y += row;
    draw_line(2, y + Margin / 2, -2, y + Margin / 2, RAYWHITE);
    y += Margin;

    if (plan) {
        auto const day_lines = lines();
        auto const laid_out = layout();
        auto       day_width = 0.0f;
        for (auto const &line : day_lines) {
            day_width = std::max(day_width, text_width(line.day, FontSize::Medium));
        }
        auto const icon_x = Margin + day_width + ColumnGap;
        auto const plan_x = icon_x + row + ColumnGap;
        for (auto ix = 0uz; ix < day_lines.size(); ++ix) {
            auto const &line = day_lines[ix];
            auto const &wrapped = laid_out.rows[ix];
            auto const  height = static_cast<float>(wrapped.size()) * row;
            if (line.today) {
                draw_rectangle(4, y - RowSpacing / 2, -4, height + RowSpacing, Fade(RAYWHITE, 0.12f));
            }
            render_text(Margin, y, line.day, FontSize::Medium, line.today ? TodayColor : LIGHTGRAY);
            if (!line.icon.empty()) {
                auto const &texture = icon(line.icon);
                DrawTexturePro(texture, Rectangle { 0, 0, static_cast<float>(texture.width), static_cast<float>(texture.height) },
                    Rectangle { viewport.x + icon_x, viewport.y + y, row - 2, row - 2 }, Vector2 { }, 0, RAYWHITE);
            }
            for (auto const &text : wrapped) {
                render_text(plan_x, y, text, FontSize::Medium, RAYWHITE);
                y += row;
            }
            y += RowSpacing;
        }
        if (!laid_out.notes.empty()) {
            y += Margin;
            for (auto const &text : laid_out.notes) {
                render_text(Margin, y, text, FontSize::Medium, LIGHTGRAY);
                y += row;
            }
        }
    } else {
        for (auto const &text : no_plan_lines(weeks, monday, asking)) {
            render_text(Margin, y, text, FontSize::Medium, LIGHTGRAY);
            y += row + RowSpacing;
        }
    }
    if (missing_plan_md) {
        y += Margin;
        for (auto const &text : wrap_words(no_plan_md_line(*missing_plan_md), viewport.width - 2 * Margin, [](std::string_view t) { return text_width(t, FontSize::Small); })) {
            render_text(Margin, y, text, FontSize::Small, DimColor);
            y += small;
        }
    }
    draw_line(2, y + Margin / 2, -2, y + Margin / 2, RAYWHITE);
    y += Margin;
    render_text(Margin, y, plan_hint(weeks, monday, plan.has_value(), asking), FontSize::Small, DimColor);
}

}
