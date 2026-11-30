/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests the summaries screen without a window: the view's years, the
 * heading, the bars and the table's rows, and the keys' effects.
 */

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include <widget/Summaries.h>

#include <TestApp.h>

using namespace ST;

namespace {

// What the screen takes as today, in its tests.
constexpr auto Today = std::chrono::year { 2026 } / std::chrono::June / 15;

i64 local_noon(int year, unsigned month, unsigned day)
{
    std::tm tm {
        .tm_sec = 0,
        .tm_min = 0,
        .tm_hour = 12,
        .tm_mday = static_cast<int>(day),
        .tm_mon = static_cast<int>(month) - 1,
        .tm_year = year - 1900,
        .tm_isdst = -1,
    };
    return static_cast<i64>(std::mktime(&tm));
}

ActivitySummary ride(int year, unsigned month, unsigned day)
{
    return ActivitySummary {
        .start = local_noon(year, month, day),
        .sport = FIT::sport::Cycling,
        .distance = 42345,
        .moving = 5430,
        .ascent = 410,
    };
}

ActivitySummary run(int year, unsigned month, unsigned day)
{
    return ActivitySummary { .start = local_noon(year, month, day), .sport = FIT::sport::Running, .distance = 10000, .moving = 3000 };
}

std::shared_ptr<SummariesScreen> make_screen()
{
    auto screen = Widget::make<SummariesScreen>(nullptr);
    // A size to lay out the bars or the lines in, as the app's has.
    screen->viewport = Rect<float> { 0, 0, 1000, 800 };
    screen->set_summaries({ run(2021, 3, 1), ride(2023, 3, 6), ride(2023, 3, 8), ride(2025, 1, 6), ride(2025, 3, 3) });
    screen->open(VolumeSport::Cycling, Today);
    return screen;
}

void test_view_years()
{
    SummaryView view { .year = 2030 };
    view.set_years({ 2020, 2026 });
    CHECK_EQ(view.year, 2026);
    CHECK(view.step_year(-1));
    CHECK_EQ(view.year, 2025);
    view.year = 2020;
    CHECK(!view.step_year(-1));
    CHECK_EQ(view.year, 2020);
    view.period = Period::Year;
    CHECK(!view.step_year(1));
}

void test_heading()
{
    SummaryView view { .sport = VolumeSport::Cycling, .metric = Metric::Distance, .period = Period::Week, .year = 2025 };
    CHECK_EQ(volume_heading(view), "Cycling · distance by week · 2025");
    view.period = Period::Year;
    view.metric = Metric::Ascent;
    CHECK_EQ(volume_heading(view), "Cycling · ascent by year");
}

void test_format_total_time()
{
    CHECK_EQ(format_total_time(0), "0:00");
    CHECK_EQ(format_total_time(5430), "1:30");
    CHECK_EQ(format_total_time(312 * 3600 + 10 * 60 + 59), "312:10");
}

// The weeks' bars are labelled at the first week of each month only.
void test_bars()
{
    ActivitySummaries const summaries { ride(2025, 1, 6), ride(2025, 1, 7) };
    auto const              weeks = volume_totals(summaries, VolumeSport::Cycling, Period::Week, 2025);
    auto const              bars = volume_bars(weeks, Period::Week, Metric::Distance);
    CHECK_EQ(bars.size(), 52uz);
    CHECK_EQ(bars[0].label, "Jan"); // Monday 6 January
    CHECK_EQ(bars[1].label, "");
    CHECK_EQ(bars[4].label, "Feb"); // Monday 3 February
    CHECK_EQ(bars[0].value, 84.69);
    auto const hours = volume_bars(weeks, Period::Week, Metric::Time);
    CHECK_EQ(hours[0].value, 10860.0 / 3600);
    auto const count = volume_bars(weeks, Period::Week, Metric::Count);
    CHECK_EQ(count[0].value, 2.0);
    auto const ascent = volume_bars(weeks, Period::Week, Metric::Ascent);
    CHECK_EQ(ascent[0].value, 820.0);

    auto const months = volume_totals(summaries, VolumeSport::Cycling, Period::Month, 2025);
    auto const month_bars = volume_bars(months, Period::Month, Metric::Distance);
    CHECK_EQ(month_bars[11].label, "Dec");
}

void test_rows()
{
    ActivitySummaries const summaries { ride(2025, 1, 6), ride(2025, 3, 3) };
    auto const              months = volume_totals(summaries, VolumeSport::Cycling, Period::Month, 2025);
    auto const              rows = volume_rows(months, Period::Month);
    CHECK_EQ(rows.size(), 13uz);
    CHECK((rows[0] == TableRow { "January", "42.3 km", "1:30", "1", "410 m" }));
    CHECK((rows[1] == TableRow { "February", "0.0 km", "0:00", "0", "0 m" }));
    CHECK((rows[12] == TableRow { "Total", "84.7 km", "3:01", "2", "820 m" }));

    auto const weeks = volume_totals(summaries, VolumeSport::Cycling, Period::Week, 2025);
    auto const week_rows = volume_rows(weeks, Period::Week);
    CHECK_EQ(week_rows[0][0], "Mon 6 Jan");
    auto const years = volume_totals(summaries, VolumeSport::Cycling, Period::Year, 2026);
    auto const year_rows = volume_rows(years, Period::Year);
    CHECK_EQ(year_rows[0][0], "2025");
    auto const running = volume_columns(Period::Week, VolumeSport::Running);
    CHECK_EQ(running[3].header, "Runs");
    CHECK_EQ(running[0].header, "Week");
}

void test_open()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    CHECK_EQ(screen->view.year, 2026);
    CHECK(screen->view.period == Period::Week);
    CHECK_EQ(screen->view.first_year, 2023);
    CHECK_EQ(screen->heading->text, "Cycling · distance by week · 2026");
    CHECK_EQ(screen->chart->bars.size(), 52uz);
    CHECK_EQ(screen->table->rows.size(), 53uz);
}

// Left and Right stop at the sport's first year and this one.
void test_step_year()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->step_year(1);
    CHECK_EQ(screen->view.year, 2026);
    for (auto ix = 0; ix < 5; ++ix) {
        screen->step_year(-1);
    }
    CHECK_EQ(screen->view.year, 2023);
    screen->set_period(Period::Month);
    CHECK_EQ(screen->table->rows[2][3], "2");
    // Running goes back to 2021.
    screen->set_sport(VolumeSport::Running);
    CHECK_EQ(screen->view.first_year, 2021);
    CHECK_EQ(screen->table->rows[2][3], "0");
    CHECK_EQ(screen->heading->text, "Running · distance by month · 2023");
}

void test_years_view()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->set_period(Period::Year);
    CHECK_EQ(screen->chart->bars.size(), 4uz); // 2023 to 2026
    CHECK_EQ(screen->table->rows[0][0], "2023");
}

// The metric changes the bars, not the rows, and keeps the selection.
void test_metric_keeps_the_selection()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->set_period(Period::Month);
    screen->step_year(-1);
    screen->table->select(2);
    screen->set_metric(Metric::Count);
    CHECK(screen->table->selection == 2uz);
    CHECK_EQ(screen->chart->bars[2].value, 1.0);
    CHECK_EQ(screen->chart->min_step, 1.0);
}

void test_step_row()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->set_period(Period::Month);
    screen->step_row(1);
    CHECK(screen->table->selection == 0uz);
    screen->step_row(-1);
    CHECK(screen->table->selection == 0uz);
    for (auto ix = 0; ix < 20; ++ix) {
        screen->step_row(1);
    }
    CHECK(screen->table->selection == 12uz); // The total
    // The total has no bar to highlight.
    screen->on_draw();
    CHECK(!screen->chart->highlight);
    screen->step_row(-1);
    screen->on_draw();
    CHECK(screen->chart->highlight == 11uz);
}

void test_hover_selects_the_row()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->chart->on_hover(5);
    CHECK(screen->table->selection == 5uz);
    // Leaving the bars keeps it.
    screen->chart->on_hover({ });
    CHECK(screen->table->selection == 5uz);
}

// The job reads more summaries: the view and the selection stay.
void test_new_summaries()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->set_period(Period::Month);
    screen->step_year(-1);
    screen->table->select(0);
    auto more = screen->summaries;
    more.push_back(ride(2025, 1, 20));
    screen->set_summaries(more);
    CHECK_EQ(screen->view.year, 2025);
    CHECK(screen->table->selection == 0uz);
    CHECK_EQ(screen->table->rows[0][3], "2");
}

// The job sends new summaries after each chunk of the first build. A table
// the user scrolled through, with nothing selected, stays where it is.
void test_new_summaries_keep_the_scroll()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->step_year(-1); // 2025: 52 weeks
    screen->table->scroll.top_line = 20;
    screen->set_summaries(screen->summaries);
    CHECK_EQ(screen->table->scroll.top_line, 20);
}

// The years view gains a year before the first one shown: the selection
// stays on the year it was on, not on the row it was in.
void test_new_summaries_keep_the_selected_year()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->set_period(Period::Year);
    screen->table->select(2); // 2025
    auto earlier = screen->summaries;
    earlier.insert(earlier.begin(), ride(2020, 5, 1));
    screen->set_summaries(earlier);
    CHECK_EQ(screen->table->rows[0][0], "2020");
    CHECK(screen->table->selection == 5uz);
    // And the total stays the total.
    screen->step_row(10);
    screen->set_summaries(screen->summaries);
    CHECK(screen->table->selection == screen->table->rows.size() - 1);
}

// The mouse rests on a bar, which selects its row; Down then selects the
// next one. Neither new summaries nor another metric should put the
// selection back on the bar under the mouse, which didn't move.
void test_hover_doesnt_undo_the_keys()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    auto const         &chart = screen->chart;
    // Without a window the mouse is at (0, 0): put bar 5 of 52 under it.
    chart->scale_width = 100;
    chart->label_height = 20;
    chart->viewport = Rect<float> { -(100 + 5.5f * 10), -100, 100 + 52 * 10 + 10, 300 };
    chart->process_input();
    CHECK(screen->table->selection == 5uz);
    screen->step_row(1);
    chart->process_input();
    CHECK(screen->table->selection == 6uz);

    screen->set_summaries(screen->summaries);
    chart->process_input();
    CHECK(screen->table->selection == 6uz);

    screen->set_metric(Metric::Time);
    chart->process_input();
    CHECK(screen->table->selection == 6uz);
}

// An empty store, as on the first start before the job read anything:
// every view has its periods, with nothing in them, and nothing crashes.
void test_empty_store()
{
    Test::ScopedTestApp app;
    auto                screen = Widget::make<SummariesScreen>(nullptr);
    screen->set_summaries({ });
    screen->open(VolumeSport::Running, Today);
    CHECK_EQ(screen->view.first_year, 2026);
    CHECK_EQ(screen->chart->bars.size(), 52uz);
    CHECK_EQ(screen->table->rows.size(), 53uz);
    CHECK((screen->table->rows.back() == TableRow { "Total", "0.0 km", "0:00", "0", "0 m" }));
    screen->step_year(-1);
    CHECK_EQ(screen->view.year, 2026);
    screen->set_period(Period::Year);
    CHECK_EQ(screen->chart->bars.size(), 1uz);
    CHECK_EQ(screen->table->rows.size(), 2uz);
    screen->step_row(-1);
    CHECK(screen->table->selection == 1uz);
    screen->on_draw();
    CHECK(!screen->chart->highlight);
    CHECK((screen->chart->scale() == ChartScale { .top = 1, .step = 1 }));
    screen->set_metric(Metric::Count);
    screen->set_period(Period::Month);
    CHECK_EQ(screen->chart->bars.size(), 12uz);
}

// The summaries come in before the screen is ever opened: opening it
// then still starts on this year, by week.
void test_summaries_before_open()
{
    Test::ScopedTestApp app;
    auto                screen = Widget::make<SummariesScreen>(nullptr);
    screen->set_summaries({ ride(2023, 3, 6) });
    screen->open(VolumeSport::Cycling, Today);
    CHECK_EQ(screen->view.year, 2026);
    CHECK_EQ(screen->view.first_year, 2023);
    screen->set_summaries({ ride(2023, 3, 6), ride(2026, 3, 2) });
    CHECK_EQ(screen->view.year, 2026);
    CHECK_EQ(screen->table->rows.back()[3], "1");
}

std::chrono::year_month_day date(int year, unsigned month, unsigned day)
{
    return std::chrono::year { year } / std::chrono::month { month } / std::chrono::day { day };
}

void test_year_to_date_heading()
{
    SummaryView view { .sport = VolumeSport::Cycling, .metric = Metric::Time, .year = 2025, .graph = Graph::YearToDate };
    CHECK_EQ(volume_heading(view), "Cycling · time to date · 2025");
    view.graph = Graph::Bars;
    view.month = 3;
    CHECK_EQ(volume_heading(view), "Cycling · time by week · March 2025");
}

// The difference is signed, and there's no total yet after today.
void test_year_to_date_rows()
{
    std::vector<YearToDateRow> const rows {
        { .month = std::chrono::January, .year = 30000.0, .before = 40000.0 },
        { .month = std::chrono::February, .year = 150000.0, .before = 100000.0 },
        { .month = std::chrono::March, .before = 100000.0 },
    };
    auto const table = year_to_date_rows(rows, Metric::Distance);
    CHECK((table[0] == TableRow { "January", "30.0 km", "40.0 km", "-10.0 km" }));
    CHECK((table[1] == TableRow { "February", "150.0 km", "100.0 km", "+50.0 km" }));
    CHECK((table[2] == TableRow { "March", "", "100.0 km", "" }));
    auto const time = year_to_date_rows({ { .month = std::chrono::January, .year = 3600.0, .before = 6300.0 } }, Metric::Time);
    CHECK((time[0] == TableRow { "January", "1:00", "1:45", "-0:45" }));
    auto const columns = year_to_date_columns(2026);
    CHECK_EQ(columns[1].header, "2026");
    CHECK_EQ(columns[2].header, "2025");
}

// G shows the lines, with the table of months, and back.
void test_lines()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->step_year(-1); // 2025
    screen->toggle_lines();
    CHECK(screen->view.graph == Graph::YearToDate);
    CHECK(screen->chart->policy == SizePolicy::Hide);
    CHECK(screen->lines->policy == SizePolicy::Stretch);
    CHECK_EQ(screen->heading->text, "Cycling · distance to date · 2025");
    CHECK_EQ(screen->table->rows.size(), 12uz);
    CHECK_EQ(screen->table->rows[2][1], "84.7 km");
    CHECK_EQ(screen->table->rows[2][2], "0.0 km");
    // 2025, 2024 and 2023, the year of the first rides.
    CHECK_EQ(screen->lines->series.size(), 3uz);
    CHECK(screen->lines->series[0].bold);
    CHECK_EQ(screen->lines->series[0].values.size(), 365uz);
    CHECK_EQ(screen->lines->series[0].values.back(), 84.69);
    CHECK_EQ(screen->lines->ticks.size(), 12uz);
    CHECK_EQ(screen->lines->ticks[2].x, 59.0); // 1 March
    screen->step_year(-1);
    CHECK_EQ(screen->lines->series.size(), 2uz); // 2024, 2023
    screen->step_year(-1);
    CHECK_EQ(screen->lines->series.size(), 1uz); // 2023 alone
    screen->toggle_lines();
    CHECK(screen->view.graph == Graph::Bars);
    CHECK(screen->chart->policy == SizePolicy::Stretch);
    CHECK_EQ(screen->chart->bars.size(), 52uz);
}

// This year's line stops at today.
void test_line_stops_at_today()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->toggle_lines();
    CHECK_EQ(screen->lines->series[0].values.size(), 166uz); // To 15 June
    // As wide as 2024's line, two years back, a leap year.
    CHECK_EQ(screen->lines->x_count, 366uz);
    CHECK_EQ(screen->table->rows[5][0], "June to the 15th");
    CHECK_EQ(screen->table->rows[6][1], ""); // July is to come
    CHECK_EQ(screen->table->rows[4][1], "0.0 km");
}

// W, M or Y in the lines go back to the bars by that period.
void test_period_leaves_the_lines()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->toggle_lines();
    screen->set_period(Period::Month);
    CHECK(screen->view.graph == Graph::Bars);
    CHECK_EQ(screen->chart->bars.size(), 12uz);
}

// From the years to 2023's months, to March's weeks, to a week's first
// ride; and back up, with what was drilled into selected.
void test_drill_down_and_up()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    std::optional<i64>  listed { };
    screen->on_week = [&listed](ActivitySummary const &summary) { listed = summary.start; };
    screen->set_period(Period::Year);
    screen->table->select(0); // 2023
    screen->drill();
    CHECK(screen->view.period == Period::Month);
    CHECK_EQ(screen->view.year, 2023);
    CHECK_EQ(screen->trail.size(), 1uz);
    screen->drill(2); // March, by its bar
    CHECK(screen->view.period == Period::Week);
    CHECK(screen->view.month == 3u);
    CHECK_EQ(screen->chart->bars.size(), 4uz); // Mondays 6, 13, 20, 27 March
    CHECK_EQ(screen->heading->text, "Cycling · distance by week · March 2023");
    screen->drill(1); // No rides
    CHECK(!listed);
    screen->drill(0); // Two rides: the first
    CHECK(listed == local_noon(2023, 3, 6));

    CHECK(screen->up());
    CHECK(screen->view.period == Period::Month);
    CHECK(!screen->view.month);
    CHECK(screen->table->selection == 2uz); // March
    CHECK(screen->up());
    CHECK(screen->view.period == Period::Year);
    CHECK(screen->table->selection == 0uz); // 2023
    CHECK(!screen->up());
}

// The menu's items go to their graph and don't toggle; the sport and
// year stay.
void test_go_to()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->step_year(-1); // 2025
    CHECK(screen->shows(Graph::Bars));
    CHECK(!screen->shows(Graph::Fitness));
    screen->go_to(Graph::Fitness);
    CHECK(screen->view.graph == Graph::Fitness);
    CHECK(screen->shows(Graph::Fitness));
    screen->go_to(Graph::Fitness);
    CHECK(screen->view.graph == Graph::Fitness);
    screen->go_to(Graph::YearToDate);
    CHECK(screen->view.graph == Graph::YearToDate);
    CHECK_EQ(screen->view.year, 2025);
    CHECK(screen->view.sport == VolumeSport::Cycling);
    screen->go_to(Graph::Bars);
    CHECK(screen->view.graph == Graph::Bars);
    CHECK_EQ(screen->view.year, 2025);
    CHECK_EQ(screen->chart->bars.size(), 52uz);
}

// Totals while drilled down backs up to the top, as Backspace would, with
// the month drilled into selected.
void test_go_to_the_top_of_the_bars()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->set_period(Period::Year);
    screen->table->select(0); // 2023
    screen->drill();
    screen->drill(2); // March's weeks
    CHECK(!screen->shows(Graph::Bars));
    screen->go_to(Graph::Bars);
    CHECK(screen->shows(Graph::Bars));
    CHECK(screen->view.period == Period::Year);
    CHECK(!screen->view.month);
    CHECK(screen->table->selection == 0uz); // 2023
}

// Best power and Best pace: the curve on their sport. From the other
// sport's curve the window stays, as with R; from elsewhere it ends today,
// as with P.
void test_go_to_the_curves()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->go_to(Graph::Curve, VolumeSport::Running);
    CHECK(screen->view.graph == Graph::Curve);
    CHECK(screen->view.sport == VolumeSport::Running);
    CHECK(screen->shows(Graph::Curve, VolumeSport::Running));
    CHECK(!screen->shows(Graph::Curve, VolumeSport::Cycling));
    CHECK(screen->view.curve_end == Today);
    auto const earlier = std::chrono::year { 2026 } / std::chrono::May / 18;
    screen->view.curve_end = earlier;
    screen->go_to(Graph::Curve, VolumeSport::Running);
    CHECK(screen->view.curve_end == earlier);
    screen->go_to(Graph::Curve, VolumeSport::Cycling);
    CHECK(screen->view.sport == VolumeSport::Cycling);
    CHECK(screen->view.graph == Graph::Curve);
    CHECK(screen->view.curve_end == earlier);
    screen->go_to(Graph::Bars);
    screen->go_to(Graph::Curve, VolumeSport::Cycling);
    CHECK(screen->view.curve_end == Today);
}

// shows() is what go_to() would leave as it is: the graph, on the sport if
// given, and for the bars at the top.
void test_shows()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    CHECK(screen->shows(Graph::Bars));
    CHECK(screen->shows(Graph::Bars, VolumeSport::Cycling));
    CHECK(!screen->shows(Graph::Bars, VolumeSport::Running));
    CHECK(!screen->shows(Graph::YearToDate));
    CHECK(!screen->shows(Graph::Curve));
    screen->go_to(Graph::Curve, VolumeSport::Cycling);
    CHECK(screen->shows(Graph::Curve));
    CHECK(screen->shows(Graph::Curve, VolumeSport::Cycling));
    CHECK(!screen->shows(Graph::Curve, VolumeSport::Running));
    CHECK(!screen->shows(Graph::Bars));
    screen->go_to(Graph::Bars);
    screen->set_period(Period::Year);
    screen->table->select(0);
    screen->drill();
    CHECK(!screen->shows(Graph::Bars));
    CHECK(!screen->trail.empty());
    // Another graph leaves the drill-down too.
    screen->go_to(Graph::Fitness);
    CHECK(screen->trail.empty());
    CHECK(screen->shows(Graph::Fitness));
}

// Totals while drilled down, after Left moved the year: back up, the
// year kept.
void test_go_to_the_top_after_stepping()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->set_period(Period::Year);
    screen->table->select(1); // 2024
    screen->drill();
    CHECK(screen->view.period == Period::Month);
    screen->step_year(-1);
    auto const year = screen->view.year;
    screen->go_to(Graph::Bars);
    CHECK(screen->shows(Graph::Bars));
    CHECK(screen->view.period == Period::Year);
    CHECK_EQ(screen->view.year, year);
    CHECK(screen->table->selection.has_value());
}

// Starting from the weeks: a week drills to its ride; a month from the
// months view to its weeks, and back up to the months.
void test_drill_from_weeks_and_months()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    std::optional<i64>  listed { };
    screen->on_week = [&listed](ActivitySummary const &summary) { listed = summary.start; };
    screen->step_year(-1); // 2025
    screen->drill(0);      // Monday 6 January
    CHECK(listed == local_noon(2025, 1, 6));
    CHECK(screen->trail.empty());
    screen->set_period(Period::Month);
    screen->drill(0);
    CHECK(screen->view.month == 1u);
    CHECK(screen->up());
    CHECK(screen->view.period == Period::Month);
    CHECK(!screen->up());
}

// The total row, the lines and no selection have nothing to drill into.
void test_nothing_to_drill()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->set_period(Period::Year);
    screen->drill();
    CHECK(screen->trail.empty());
    screen->table->select(screen->table->rows.size() - 1);
    screen->drill();
    CHECK(screen->trail.empty());
    screen->toggle_lines();
    screen->table->select(0);
    screen->drill();
    CHECK(screen->trail.empty());
}

// W, M, Y and G start afresh: nothing to go back up to.
void test_period_clears_the_trail()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->set_period(Period::Year);
    screen->drill(0);
    screen->drill(2);
    CHECK_EQ(screen->trail.size(), 2uz);
    screen->set_period(Period::Week);
    CHECK(screen->trail.empty());
    CHECK(!screen->view.month);
    CHECK_EQ(screen->chart->bars.size(), 52uz); // 2023's weeks
    screen->set_period(Period::Year);
    screen->drill(0);
    screen->toggle_lines();
    CHECK(screen->trail.empty());
}

// In a month's weeks, Left and Right go a month, across New Year, and
// stop at the years there are.
void test_step_by_month()
{
    SummaryView view { .period = Period::Week, .year = 2025, .month = 1u, .first_year = 2025, .last_year = 2026 };
    CHECK(view.step_year(-1) == false);
    CHECK(view.month == 1u);
    view.year = 2025;
    view.month = 12u;
    CHECK(view.step_year(1));
    CHECK_EQ(view.year, 2026);
    CHECK(view.month == 1u);
    CHECK(view.step_year(-1));
    CHECK_EQ(view.year, 2025);
    CHECK(view.month == 12u);
    view.year = 2026;
    CHECK(!view.step_year(12));
}

// The lines go by year also from the years view.
void test_lines_step_by_year()
{
    SummaryView view { .period = Period::Year, .year = 2026, .graph = Graph::YearToDate, .first_year = 2020, .last_year = 2026 };
    CHECK(view.step_year(-1));
    CHECK_EQ(view.year, 2025);
}

// Added in review.

// The month today is in has its total so far: only the months after it
// are empty, as the architecture says. On 15 January the whole year would
// otherwise be blank.
void test_year_to_date_this_month()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->set_summaries({ ride(2025, 6, 2), ride(2026, 6, 10) });
    screen->toggle_lines();
    CHECK_EQ(screen->view.year, 2026);
    CHECK_EQ(screen->table->rows[5][1], "42.3 km"); // June, so far
    CHECK_EQ(screen->table->rows[5][3], "+0.0 km");
    CHECK_EQ(screen->table->rows[6][1], ""); // July
}

// R or C deep down, then back up: the year stays in the sport's years,
// and what was drilled into is selected.
void test_up_after_changing_sport()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->set_sport(VolumeSport::Running); // 2021 to 2026
    screen->set_period(Period::Year);
    screen->drill(0);                        // 2021's months
    screen->drill(2);                        // March 2021's weeks
    screen->set_sport(VolumeSport::Cycling); // 2023 to 2026: March 2023
    CHECK_EQ(screen->view.year, 2023);
    CHECK(screen->up());
    CHECK(screen->view.period == Period::Month);
    CHECK(screen->view.year >= screen->view.first_year);
    CHECK_EQ(screen->view.year, 2023);
    CHECK(screen->table->selection == 2uz); // March
}

// Left in a month's weeks, across New Year, then back up: the months of
// the year of the weeks shown, with that month selected.
void test_up_after_stepping_months()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->set_period(Period::Month);
    screen->step_year(-1); // 2025
    screen->drill(2);      // March 2025's weeks
    screen->step_year(-1);
    screen->step_year(-1);
    screen->step_year(-1); // December 2024
    CHECK_EQ(screen->view.year, 2024);
    CHECK(screen->view.month == 12u);
    CHECK(screen->up());
    CHECK_EQ(screen->view.year, 2024);
    CHECK(screen->table->selection == 11uz); // December
}

// The job's chunks while the lines show: still the lines, the same row
// selected, the new numbers in.
void test_new_summaries_in_the_lines()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->step_year(-1); // 2025
    screen->toggle_lines();
    screen->table->select(3);
    screen->set_summaries({ run(2021, 3, 1), ride(2023, 3, 6), ride(2023, 3, 8), ride(2025, 1, 6), ride(2025, 3, 3), ride(2025, 2, 3) });
    CHECK(screen->view.graph == Graph::YearToDate);
    CHECK(screen->chart->policy == SizePolicy::Hide);
    CHECK(screen->table->selection == 3uz);
    CHECK_EQ(screen->table->rows.size(), 12uz);
    CHECK_EQ(screen->table->rows[1][1], "84.7 km"); // February, with the new ride
    CHECK_EQ(screen->lines->series[0].values.back(), 127.035);
}

// The job's chunks in a month's weeks: still that month, the same week
// selected, and the trail kept.
void test_new_summaries_in_a_month()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->set_period(Period::Year);
    screen->drill(0); // 2023's months
    screen->drill(2); // March 2023's weeks
    screen->table->select(1);
    screen->set_summaries({ run(2021, 3, 1), ride(2023, 3, 6), ride(2023, 3, 8), ride(2023, 3, 14), ride(2025, 1, 6), ride(2025, 3, 3) });
    CHECK(screen->view.month == 3u);
    CHECK_EQ(screen->view.year, 2023);
    CHECK_EQ(screen->trail.size(), 2uz);
    CHECK(screen->table->selection == 1uz);
    CHECK_EQ(screen->table->rows[1][3], "1");
}

// A leap year's lines: 366 days, and March starts a day later.
void test_lines_in_a_leap_year()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->step_year(-2); // 2024
    screen->toggle_lines();
    CHECK_EQ(screen->lines->x_count, 366uz);
    CHECK_EQ(screen->lines->series[0].values.size(), 366uz);
    CHECK_EQ(screen->lines->series[1].values.size(), 365uz); // 2023
    CHECK_EQ(screen->lines->ticks[2].x, 60.0);
    CHECK_EQ(screen->lines->ticks[11].x, 335.0); // 1 December
}

// The week of Monday 31 March lists its first ride, on 2 April.
void test_drill_into_a_week_across_months()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->set_summaries({ ride(2025, 3, 3), ride(2025, 4, 2), ride(2025, 4, 3) });
    std::optional<i64> listed { };
    screen->on_week = [&listed](ActivitySummary const &summary) { listed = summary.start; };
    screen->set_period(Period::Month);
    screen->step_year(-1); // 2025
    screen->drill(2);      // March's weeks
    CHECK_EQ(screen->chart->bars.size(), 5uz);
    screen->drill(4); // Monday 31 March
    CHECK(listed == local_noon(2025, 4, 2));
}

// Nothing in the store: the lines, drilling and going up don't fall over.
void test_empty_store_lines_and_drilling()
{
    Test::ScopedTestApp app;
    auto                screen = Widget::make<SummariesScreen>(nullptr);
    screen->viewport = Rect<float> { 0, 0, 1000, 800 };
    screen->set_summaries({ });
    screen->open(VolumeSport::Running, Today);
    bool listed = false;
    screen->on_week = [&listed](ActivitySummary const &) { listed = true; };
    screen->drill(0);
    CHECK(!listed);
    screen->toggle_lines();
    CHECK_EQ(screen->lines->series.size(), 1uz);
    CHECK_EQ(screen->lines->series[0].values.size(), 166uz);
    CHECK_EQ(screen->table->rows.size(), 12uz);
    CHECK(!screen->up());
    screen->set_period(Period::Year);
    screen->drill(0);
    CHECK(screen->view.period == Period::Month);
    screen->drill(0);
    CHECK(screen->view.month == 1u);
    CHECK(screen->up());
    CHECK(screen->up());
    CHECK(!screen->up());
}

// D, T, N, A in the lines: the lines and the table in that number.
void test_metric_in_the_lines()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->step_year(-1); // 2025
    screen->toggle_lines();
    screen->table->select(2);
    screen->set_metric(Metric::Count);
    CHECK(screen->view.graph == Graph::YearToDate);
    CHECK_EQ(screen->heading->text, "Cycling · count to date · 2025");
    CHECK_EQ(screen->table->rows[2][1], "2");
    CHECK_EQ(screen->table->rows[2][3], "+2");
    CHECK_EQ(screen->lines->min_step, 1.0);
    CHECK(screen->table->selection == 2uz);
}

// In a month's weeks, Right stops at this month, and Left at the sport's
// first activity's: the rides start in March 2023.
void test_step_by_month_stops_at_the_activities()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->set_period(Period::Month);
    screen->drill(5); // June 2026, this month
    CHECK(screen->view.month == 6u);
    screen->step_year(1);
    CHECK(screen->view.month == 6u);
    CHECK_EQ(screen->view.year, 2026);
    for (auto ix = 0; ix < 60; ++ix) {
        screen->step_year(-1);
    }
    CHECK_EQ(screen->view.year, 2023);
    CHECK(screen->view.month == 3u);
}

// 2023, the rides' first year: no 2022 to compare with, so its column and
// the difference are empty.
void test_no_year_before_the_first()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->toggle_lines();
    for (auto ix = 0; ix < 3; ++ix) {
        screen->step_year(-1);
    }
    CHECK_EQ(screen->view.year, 2023);
    CHECK_EQ(screen->table->rows[2][1], "84.7 km");
    CHECK_EQ(screen->table->rows[2][2], "");
    CHECK_EQ(screen->table->rows[2][3], "");
}

// An hour at an FTP of 250 W, or at running's LTHR of 170 bpm: TSS 100.
ThresholdList fitness_thresholds()
{
    return { Thresholds { .from = std::chrono::year { 2020 } / 1 / 1, .ftp = 250, .lthr_running = 170, .lthr_cycling = 160 } };
}

ActivitySummary hard_ride(unsigned month, unsigned day)
{
    auto ret = ride(2026, month, day);
    ret.moving = 3600;
    ret.np = 250;
    return ret;
}

// A run of TSS 100 in 2021, rides of 100 every day from the 1st to the
// 14th of June 2026, and a ride without power or heart rate.
std::shared_ptr<SummariesScreen> make_fitness_screen(ThresholdList thresholds = fitness_thresholds())
{
    auto screen = Widget::make<SummariesScreen>(nullptr);
    screen->viewport = Rect<float> { 0, 0, 1000, 800 };
    auto hard_run = run(2021, 3, 1);
    hard_run.moving = 3600;
    hard_run.hr_load = 170.0 * 170 * 3600;
    ActivitySummaries summaries { hard_run, ride(2026, 5, 1) };
    for (auto day = 1u; day <= 14; ++day) {
        summaries.push_back(hard_ride(6, day));
    }
    screen->thresholds = std::move(thresholds);
    screen->set_summaries(summaries);
    screen->open(VolumeSport::Cycling, Today);
    return screen;
}

void test_fitness_heading()
{
    namespace chrono = std::chrono;
    std::vector<FitnessDay> days;
    for (auto day = 8u; day <= 15; ++day) {
        days.push_back(FitnessDay { .day = chrono::year { 2026 } / chrono::June / chrono::day { day } });
    }
    days.front().ctl = 68.2;
    days.back().ctl = 72.4;
    days.back().atl = 85.2;
    days.back().tsb = -12.6;
    CHECK_EQ(fitness_heading(days, Today, 3, true), "Fitness · CTL 72 · ATL 85 · TSB -13 · +4.2 a week · 2026 · 3 without TSS");
    CHECK_EQ(fitness_heading(days, Today, 0, true), "Fitness · CTL 72 · ATL 85 · TSB -13 · +4.2 a week · 2026");
    // A day without values, before the first activity.
    CHECK_EQ(fitness_heading(days, chrono::year { 2025 } / chrono::December / 31, 0, true), "Fitness · 2025");
    CHECK_EQ(fitness_heading(days, Today, 0, false), "Set your FTP and LTHR in settings.json to see your fitness");
    CHECK_EQ(fitness_heading(days, Today, 0, false, "threshold 2's `from` isn't a date, as \"2024-03-01\""),
        "The thresholds in settings.json can't be read: threshold 2's `from` isn't a date, as \"2024-03-01\"");
}

// Long after the last activity, CTL still decays, by less than 0.05 a
// week: the ramp rate is 0.0, not "-0.0".
void test_fitness_heading_after_a_long_rest()
{
    namespace chrono = std::chrono;
    std::vector<FitnessDay> days;
    for (auto day = 8u; day <= 15; ++day) {
        days.push_back(FitnessDay { .day = chrono::year { 2026 } / chrono::June / chrono::day { day } });
    }
    days.front().ctl = 0.02;
    days.back().ctl = 0.01;
    CHECK_EQ(fitness_heading(days, Today, 0, true), "Fitness · CTL 0 · ATL 0 · TSB 0 · +0.0 a week · 2026");
}

void test_fitness_view()
{
    Test::ScopedTestApp app;
    auto                screen = make_fitness_screen();
    screen->toggle_fitness();
    CHECK(screen->view.graph == Graph::Fitness);
    CHECK(screen->heading->text.starts_with("Fitness · CTL "));
    CHECK(screen->heading->text.ends_with(" a week · 2026 · 1 without TSS"));
    CHECK(screen->chart->policy == SizePolicy::Hide);
    CHECK(screen->lines->policy == SizePolicy::Stretch);
    // Up to today, the 15th of June: 166 days.
    CHECK_EQ(screen->lines->series.size(), 3uz);
    if (screen->lines->series.size() == 3) {
        CHECK_EQ(screen->lines->series[0].label, "CTL");
        CHECK(screen->lines->series[0].bold);
        CHECK_EQ(screen->lines->series[2].label, "TSB");
        CHECK_EQ(screen->lines->series[0].values.size(), 166uz);
    }
    CHECK_EQ(screen->lines->x_count, 365uz);
    // Two weeks of hard rides: tired, and the scale goes below 0.
    CHECK(screen->lines->scale().bottom < 0);
    // The weeks from Monday the 5th of January to this one.
    auto const &rows = screen->table->rows;
    CHECK_EQ(rows.size(), 24uz);
    if (rows.size() == 24) {
        CHECK_EQ(rows[21][0], "Mon 1 Jun");
        CHECK_EQ(rows[21][1], "700");
        CHECK_EQ(rows[23][0], "Mon 15 Jun");
        CHECK_EQ(rows[23][1], "0");
    }
    // Nothing to drill into.
    screen->step_row(1);
    screen->drill();
    CHECK(screen->view.graph == Graph::Fitness);
    CHECK(!screen->up());
}

void test_fitness_by_year()
{
    Test::ScopedTestApp app;
    auto                screen = make_fitness_screen();
    screen->toggle_fitness();
    screen->step_year(-1);
    CHECK_EQ(screen->view.year, 2025);
    CHECK(screen->heading->text.ends_with(" a week · 2025"));
    // A past year is all of it, and all its weeks.
    if (!screen->lines->series.empty()) {
        CHECK_EQ(screen->lines->series[0].values.size(), 365uz);
    }
    CHECK_EQ(screen->table->rows.size(), 52uz);
    // Back to the first activity of any sport, the run of 2021.
    for (auto step = 0; step < 10; ++step) {
        screen->step_year(-1);
    }
    CHECK_EQ(screen->view.year, 2021);
    screen->step_year(1);
    CHECK_EQ(screen->view.year, 2022);
    // Leaving it, the year is among cycling's again.
    screen->set_period(Period::Month);
    CHECK(screen->view.graph == Graph::Bars);
    CHECK_EQ(screen->view.year, 2026);
}

void test_leaving_the_fitness()
{
    Test::ScopedTestApp app;
    auto                screen = make_fitness_screen();
    screen->toggle_fitness();
    auto const heading = screen->heading->text;
    // The fitness is of all sports, in TSS.
    screen->set_sport(VolumeSport::Running);
    screen->set_metric(Metric::Ascent);
    CHECK_EQ(screen->heading->text, heading);
    screen->toggle_lines();
    CHECK(screen->view.graph == Graph::YearToDate);
    CHECK_EQ(screen->heading->text, "Running · ascent to date · 2026");
    screen->toggle_fitness();
    screen->toggle_fitness();
    CHECK(screen->view.graph == Graph::Bars);
    CHECK_EQ(screen->heading->text, "Running · ascent by week · 2026");
}

void test_fitness_without_thresholds()
{
    Test::ScopedTestApp app;
    auto                screen = make_fitness_screen({ });
    screen->toggle_fitness();
    CHECK_EQ(screen->heading->text, "Set your FTP and LTHR in settings.json to see your fitness");
    CHECK(screen->lines->series.empty());
    screen->thresholds_error = "`thresholds` isn't a list";
    screen->toggle_fitness();
    screen->toggle_fitness();
    CHECK_EQ(screen->heading->text, "The thresholds in settings.json can't be read: `thresholds` isn't a list");
    screen->thresholds_error.clear();
    CHECK_EQ(screen->table->rows.size(), 4uz);
    if (!screen->table->rows.empty()) {
        CHECK_EQ(screen->table->rows[0][0], R"("thresholds": [)");
    }
}

// A past year's last week runs into the next year, as on the bars: 2025's
// of Monday the 29th of December has the ride of Friday the 2nd of
// January 2026, and its CTL, ATL and TSB are Sunday the 4th's.
void test_fitness_last_week_into_the_new_year()
{
    Test::ScopedTestApp app;
    auto                screen = Widget::make<SummariesScreen>(nullptr);
    screen->viewport = Rect<float> { 0, 0, 1000, 800 };
    auto december = ride(2025, 12, 29);
    december.moving = 3600;
    december.np = 250;
    screen->thresholds = fitness_thresholds();
    screen->set_summaries({ december, hard_ride(1, 2) });
    screen->open(VolumeSport::Cycling, Today);
    screen->toggle_fitness();
    screen->step_year(-1);
    CHECK_EQ(screen->view.year, 2025);
    auto const &rows = screen->table->rows;
    CHECK(!rows.empty());
    if (rows.empty()) {
        return;
    }
    CHECK_EQ(rows.back()[0], "Mon 29 Dec");
    CHECK_EQ(rows.back()[1], "200");
    auto const days = fitness_days(screen->summaries, screen->thresholds, std::chrono::year { 2026 } / 1 / 4);
    CHECK_EQ(rows.back()[2], std::format("{}", std::llround(days.back().ctl)));
    CHECK_EQ(rows.back()[4], std::format("{}", std::llround(days.back().tsb)));
}

// The heading of a past year has its last day's values.
void test_fitness_heading_of_a_past_year()
{
    Test::ScopedTestApp app;
    auto                screen = make_fitness_screen();
    screen->toggle_fitness();
    screen->step_year(-5); // 2021, the run's
    CHECK_EQ(screen->view.year, 2021);
    auto const days = fitness_days(screen->summaries, screen->thresholds, std::chrono::year { 2021 } / 12 / 31);
    CHECK_EQ(screen->heading->text, fitness_heading(days, std::chrono::year { 2021 } / 12 / 31, 0, true));
    CHECK(screen->heading->text.ends_with(" a week · 2021"));
    // From New Year, at 0 before the run of the 1st of March.
    if (!screen->lines->series.empty()) {
        CHECK_EQ(screen->lines->series[0].values.size(), 365uz);
        CHECK_EQ(screen->lines->series[0].values[0], 0.0);
        CHECK(screen->lines->series[0].values[59] > 0);
    }
}

// Each key from the fitness view, and the year it leaves on.
void test_fitness_keys()
{
    Test::ScopedTestApp app;
    auto                screen = make_fitness_screen();
    // From the years view: Left and Right still go by year.
    screen->set_period(Period::Year);
    screen->toggle_fitness();
    screen->step_year(-1);
    CHECK_EQ(screen->view.year, 2025);
    CHECK(screen->heading->text.ends_with(" a week · 2025"));
    // Y back to the bars, by year.
    screen->set_period(Period::Year);
    CHECK(screen->view.graph == Graph::Bars);
    CHECK(screen->view.period == Period::Year);
    // W too, on cycling's only year.
    screen->toggle_fitness();
    screen->step_year(-5); // 2021
    CHECK_EQ(screen->view.year, 2021);
    screen->set_period(Period::Week);
    CHECK(screen->view.graph == Graph::Bars);
    CHECK_EQ(screen->view.year, 2026);
    // G to the lines, among cycling's years.
    screen->toggle_fitness();
    screen->step_year(-5);
    screen->toggle_lines();
    CHECK(screen->view.graph == Graph::YearToDate);
    CHECK_EQ(screen->view.year, 2026);
    CHECK_EQ(screen->heading->text, "Cycling · distance to date · 2026");
    // R in 2021 keeps the year, and F leaves on running's 2021.
    screen->toggle_fitness();
    screen->step_year(-5);
    screen->set_sport(VolumeSport::Running);
    CHECK_EQ(screen->view.year, 2021);
    CHECK(screen->view.graph == Graph::Fitness);
    screen->toggle_fitness();
    CHECK(screen->view.graph == Graph::Bars);
    CHECK_EQ(screen->view.year, 2021);
    CHECK_EQ(screen->heading->text, "Running · distance by week · 2021");
    // Right stops at this year.
    screen->toggle_fitness();
    for (auto step = 0; step < 10; ++step) {
        screen->step_year(1);
    }
    CHECK_EQ(screen->view.year, 2026);
}

// New summaries while the fitness is on show: the same week selected.
void test_new_summaries_in_the_fitness()
{
    Test::ScopedTestApp app;
    auto                screen = make_fitness_screen();
    screen->toggle_fitness();
    screen->table->select(21);
    auto summaries = screen->summaries;
    summaries.push_back(hard_ride(6, 15));
    screen->set_summaries(summaries);
    CHECK(screen->view.graph == Graph::Fitness);
    CHECK(screen->table->selection == 21uz);
    if (screen->table->rows.size() == 24) {
        CHECK_EQ(screen->table->rows[23][1], "100");
    }
}

void test_short_day()
{
    CHECK_EQ(short_day(Today), "Mon 15 Jun");
    CHECK_EQ(short_day(std::chrono::year { 2026 } / 3 / 12), "Thu 12 Mar");
}

FitnessDay fitness_day(unsigned month, unsigned day, double ctl, double tsb)
{
    return FitnessDay { .day = std::chrono::year { 2026 } / month / day, .ctl = ctl, .tsb = tsb };
}

// The days before the first activity are at 0, as on the chart.
void test_fitness_chart_days()
{
    std::vector<FitnessDay> const days { fitness_day(1, 3, 10, -10), fitness_day(1, 4, 12, -11), fitness_day(1, 5, 13, -12) };
    auto const                    chart_days = fitness_chart_days(days, 2026, std::chrono::year { 2026 } / 1 / 4);
    CHECK_EQ(chart_days.size(), 4uz);
    if (chart_days.size() == 4) {
        CHECK(chart_days[0].day == std::chrono::year { 2026 } / 1 / 1);
        CHECK_EQ(chart_days[0].ctl, 0.0);
        CHECK(chart_days[1].day == std::chrono::year { 2026 } / 1 / 2);
        CHECK_EQ(chart_days[2].ctl, 10.0);
        CHECK_EQ(chart_days[3].tsb, -11.0);
    }
    CHECK(fitness_chart_days({ }, 2026, Today).empty());
}

// On a tie, the first day counts; the first activity's year starts at 0.
void test_fitness_extremes()
{
    std::vector<FitnessDay> const days {
        fitness_day(1, 1, 0, 0),
        fitness_day(1, 2, 5, -2),
        fitness_day(1, 3, 5, 4),
        fitness_day(1, 4, 3, -2),
        fitness_day(1, 5, 0, 4),
    };
    auto const extremes = fitness_extremes(days);
    CHECK(extremes.has_value());
    if (extremes) {
        CHECK_EQ(extremes->ctl_high, 1uz);
        CHECK_EQ(extremes->ctl_low, 0uz);
        CHECK_EQ(extremes->tsb_high, 2uz);
        CHECK_EQ(extremes->tsb_low, 1uz);
    }
    CHECK(!fitness_extremes({ }).has_value());
}

void test_fitness_extremes_spans()
{
    std::vector<FitnessDay> const days {
        fitness_day(1, 5, 40.2, -31.6),
        fitness_day(3, 12, 84.6, 2),
        fitness_day(6, 1, 60, 17.5),
    };
    std::vector<size_t> clicked;
    auto const          spans = fitness_extremes_spans(days, FitnessExtremes { .ctl_high = 1, .ctl_low = 0, .tsb_high = 2, .tsb_low = 0 },
        [&clicked](size_t ix) { clicked.push_back(ix); });
    std::string         text;
    for (auto const &span : spans) {
        text += span.text;
        if (span.on_click) {
            span.on_click();
        }
    }
    CHECK_EQ(text, "CTL high 85 Thu 12 Mar · low 40 Mon 5 Jan    TSB high 18 Mon 1 Jun · low -32 Mon 5 Jan");
    CHECK((clicked == std::vector<size_t> { 1, 0, 2, 0 }));
}

void test_fitness_week_row()
{
    std::vector<FitnessWeek> const weeks {
        FitnessWeek { .monday = std::chrono::year { 2026 } / 1 / 5 },
        FitnessWeek { .monday = std::chrono::year { 2026 } / 1 / 12 },
    };
    CHECK(!fitness_week_row(weeks, std::chrono::year { 2026 } / 1 / 4).has_value());
    CHECK_EQ(fitness_week_row(weeks, std::chrono::year { 2026 } / 1 / 5).value_or(99), 0uz);
    CHECK_EQ(fitness_week_row(weeks, std::chrono::year { 2026 } / 1 / 11).value_or(99), 0uz);
    CHECK_EQ(fitness_week_row(weeks, std::chrono::year { 2026 } / 1 / 18).value_or(99), 1uz);
    CHECK(!fitness_week_row(weeks, std::chrono::year { 2026 } / 1 / 19).has_value());
}

// Day 151 of 2026 is Monday the 1st of June.
void test_fitness_mark()
{
    Test::ScopedTestApp app;
    auto                screen = make_fitness_screen();
    screen->toggle_fitness();
    CHECK(screen->lines->x_label != nullptr);
    screen->mark_day(152);
    CHECK(screen->lines->mark == 152uz);
    CHECK(screen->table->selection == 21uz); // Mon 1 Jun
    auto const legend = screen->lines->legend();
    CHECK_EQ(legend.size(), 4uz);
    if (legend.size() == 4) {
        CHECK(legend[0].text.starts_with("CTL "));
        CHECK(!legend[0].text.contains('.'));
        CHECK_EQ(legend[3].text, "Tue 2 Jun");
    }
    // Saturday the 3rd of January is in last year's week: no row.
    screen->mark_day(2);
    CHECK(!screen->table->selection);
    // Up and Down move the selection, not the mark.
    screen->step_row(1);
    CHECK(screen->lines->mark == 2uz);
    // Another year clears it.
    screen->step_year(-1);
    CHECK(!screen->lines->mark);
}

// Clicking the highest CTL marks its day: the 14th, the last hard ride.
void test_fitness_extremes_line()
{
    Test::ScopedTestApp app;
    auto                screen = make_fitness_screen();
    CHECK(screen->extremes->policy == SizePolicy::Hide);
    screen->toggle_fitness();
    CHECK(screen->extremes->policy != SizePolicy::Hide);
    auto const &spans = screen->extremes->spans;
    CHECK_EQ(spans.size(), 8uz);
    if (spans.size() == 8) {
        CHECK(spans[1].text.starts_with("high "));
        CHECK(spans[1].text.ends_with(" Sun 14 Jun"));
        // Before the first ride of the year, CTL had decayed from 2021's
        // run to 0.
        CHECK(spans[3].text.starts_with("low 0 "));
        spans[1].on_click();
        CHECK(screen->lines->mark == 164uz);
        CHECK(screen->table->selection == 22uz); // Mon 8 Jun
    }
    // Leaving the fitness clears the mark and hides the line.
    screen->toggle_fitness();
    CHECK(!screen->lines->mark);
    CHECK(screen->extremes->policy == SizePolicy::Hide);
}

void test_fitness_extremes_without_thresholds()
{
    Test::ScopedTestApp app;
    auto                screen = make_fitness_screen({ });
    screen->toggle_fitness();
    CHECK(screen->extremes->spans.empty());
    CHECK(screen->extremes->policy == SizePolicy::Hide);
}

// New summaries, as from the job: the same day stays marked.
void test_new_summaries_keep_the_mark()
{
    Test::ScopedTestApp app;
    auto                screen = make_fitness_screen();
    screen->toggle_fitness();
    screen->mark_day(152);
    auto summaries = screen->summaries;
    summaries.push_back(hard_ride(6, 15));
    screen->set_summaries(summaries);
    CHECK(screen->lines->mark == 152uz);
    CHECK(screen->table->selection == 21uz);
}

// The year-to-date lines are marked by day of the year, also past today,
// where only the years before have values.
void test_year_to_date_mark()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->toggle_lines();
    screen->mark_day(200);
    CHECK(screen->table->selection == 6uz); // July
    auto const legend = screen->lines->legend();
    CHECK_EQ(legend.size(), 3uz);
    if (legend.size() == 3) {
        CHECK_EQ(legend[0].text, "2025 84.7 km");
        CHECK_EQ(legend[1].text, "2024 0.0 km");
        CHECK_EQ(legend[2].text, "Mon 20 Jul");
    }
    screen->set_metric(Metric::Time);
    CHECK(screen->lines->mark == 200uz);
    auto const hours = screen->lines->legend();
    CHECK_EQ(hours.front().text, "2025 3:01");
}

// The 2024 line has a 29th of February, so it has 366 days; the 2026 chart's
// last x is still the 31st of December, not New Year's Day of 2027.
void test_year_to_date_mark_in_a_leap_year_before()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->toggle_lines();
    CHECK_EQ(screen->lines->x_count, 366uz);
    screen->mark_day(365);
    CHECK(screen->table->selection == 11uz); // December, not January
    CHECK(screen->lines->mark == 364uz);
    auto const legend = screen->lines->legend();
    CHECK_EQ(legend.back().text, "Thu 31 Dec");
}

// No hover over the power curve.
void test_no_mark_on_the_curve()
{
    Test::ScopedTestApp app;
    auto                screen = make_screen();
    screen->toggle_curve();
    CHECK(screen->lines->x_label == nullptr);
}

// The curve of a rider with a CP of `cp` and a W' of 20 kJ, up to `to`
// seconds.
std::vector<u16> modelled(double cp, u32 to)
{
    std::vector<u16> ret;
    for (auto const t : PowerDurations) {
        if (t > to) {
            break;
        }
        ret.push_back(static_cast<u16>(std::lround(cp + 20000.0 / t)));
    }
    return ret;
}

ActivitySummary power_ride(int year, unsigned month, unsigned day, double cp, u32 to)
{
    auto ret = ride(year, month, day);
    ret.source.file = std::format("{}/{:02}/{}.fit", year, month, ret.start);
    ret.power = modelled(cp, to);
    return ret;
}

std::shared_ptr<SummariesScreen> make_power_screen()
{
    auto screen = Widget::make<SummariesScreen>(nullptr);
    screen->viewport = Rect<float> { 0, 0, 1000, 800 };
    auto with_power_run = run(2026, 5, 2);
    with_power_run.power = { 999, 999, 999 };
    screen->set_summaries({
        power_ride(2025, 3, 1, 300, 7200), // The best ever
        ride(2025, 9, 1),
        power_ride(2026, 5, 1, 280, 3600),
        with_power_run,
    });
    screen->thresholds = ThresholdList { Thresholds { .from = std::chrono::year { 2020 } / 1 / 1, .ftp = 275 } };
    screen->ride_name = [](ActivitySummary const &summary) { return std::format("Ride of {}", summary.start); };
    screen->open(VolumeSport::Cycling, Today);
    return screen;
}

void test_power_heading()
{
    auto const                   end = std::chrono::year { 2026 } / std::chrono::October / 12;
    std::vector<PowerBest> const bests { PowerBest { .watts = 900 } };
    CHECK_EQ(power_heading(bests, CriticalPower { .cp = 287.6, .w_prime = 18400 }, 275.0, end),
        "Power · CP 288 W · W' 18 kJ · FTP 275 W · 90 days to 12 Oct 2026");
    CHECK_EQ(power_heading(bests, std::nullopt, 275.0, end), "Power · FTP 275 W · 90 days to 12 Oct 2026");
    CHECK_EQ(power_heading(bests, std::nullopt, std::nullopt, end), "Power · 90 days to 12 Oct 2026");
    CHECK_EQ(power_heading({ }, std::nullopt, 275.0, end), "Power · no rides with power · 90 days to 12 Oct 2026");
}

void test_format_duration()
{
    CHECK_EQ(format_duration(5), "5 s");
    CHECK_EQ(format_duration(60), "1 min");
    CHECK_EQ(format_duration(90), "1:30 min");
    CHECK_EQ(format_duration(1200), "20 min");
    CHECK_EQ(format_duration(7200), "2 h");
    CHECK_EQ(format_duration(9000), "2:30 h");
}

void test_power_view()
{
    Test::ScopedTestApp app;
    auto                screen = make_power_screen();
    screen->toggle_curve();
    CHECK(screen->view.graph == Graph::Curve);
    CHECK_EQ(screen->heading->text, "Power · CP 280 W · W' 20 kJ · FTP 275 W · 90 days to 15 Jun 2026");
    // The rows up to an hour, the window's longest ride: not 2 hours.
    CHECK_EQ(screen->table->rows.size(), 10uz);
    if (screen->table->rows.size() == 10) {
        auto const &ride = screen->summaries[2];
        CHECK(screen->table->rows[0] == (TableRow { "5 s", "4280 W", "1 May 2026", std::format("Ride of {}", ride.start) }));
        CHECK_EQ(screen->table->rows[9][0], "1 h");
        CHECK_EQ(screen->table->rows[9][1], "286 W");
    }
    // All time faint behind, to two hours; the window's to one.
    CHECK_EQ(screen->lines->series.size(), 2uz);
    if (screen->lines->series.size() == 2) {
        CHECK_EQ(screen->lines->series[0].values.size(), CurvePoints);
        CHECK(screen->lines->series[1].bold);
        CHECK(screen->lines->series[1].values.size() < CurvePoints);
    }
    screen->toggle_curve();
    CHECK(screen->view.graph == Graph::Bars);
}

void test_power_steps()
{
    Test::ScopedTestApp app;
    auto                screen = make_power_screen();
    screen->toggle_curve();
    // Right: no further than today.
    screen->step_year(1);
    CHECK(screen->view.curve_end == Today);
    screen->step_year(-1);
    CHECK(screen->view.curve_end == std::chrono::year { 2026 } / std::chrono::May / 18);
    // Back past the ride of May: the window has no ride, but the one of
    // March 2025 is still behind it.
    screen->step_year(-3);
    CHECK(screen->view.curve_end == std::chrono::year { 2026 } / std::chrono::February / 23);
    CHECK_EQ(screen->heading->text, "Power · no rides with power · 90 days to 23 Feb 2026");
    CHECK(screen->table->rows.empty());
    CHECK_EQ(screen->lines->series.size(), 1uz);
    // Back to the first ride with power, and no further.
    for (auto step = 0; step < 30; ++step) {
        screen->step_year(-1);
    }
    auto const end = std::chrono::sys_days { screen->view.curve_end };
    auto const first = std::chrono::sys_days { std::chrono::year { 2025 } / std::chrono::March / 1 };
    CHECK(end >= first);
    CHECK(end - first < std::chrono::days { CurveStepDays });
    CHECK(screen->heading->text.starts_with("Power · CP 300 W"));
    // P again starts from today.
    screen->toggle_curve();
    screen->toggle_curve();
    CHECK(screen->view.curve_end == Today);
}

void test_power_without_a_sound_cp()
{
    Test::ScopedTestApp app;
    auto                screen = make_power_screen();
    // Only a 10-minute ride in the window.
    screen->set_summaries({ power_ride(2026, 6, 1, 280, 600) });
    screen->toggle_curve();
    CHECK_EQ(screen->heading->text, "Power · FTP 275 W · 90 days to 15 Jun 2026");
    CHECK_EQ(screen->table->rows.size(), 7uz);
}

void test_leaving_the_power()
{
    Test::ScopedTestApp app;
    auto                screen = make_power_screen();
    screen->toggle_curve();
    // The metrics don't change it; R makes it the pace curve, and C the
    // power curve again.
    screen->set_metric(Metric::Time);
    CHECK(screen->view.graph == Graph::Curve);
    CHECK(screen->heading->text.starts_with("Power · CP 280 W"));
    screen->set_sport(VolumeSport::Running);
    CHECK(screen->view.graph == Graph::Curve);
    CHECK(screen->heading->text.starts_with("Pace"));
    screen->set_sport(VolumeSport::Cycling);
    CHECK(screen->heading->text.starts_with("Power · CP 280 W"));
    screen->set_sport(VolumeSport::Running);
    screen->toggle_fitness();
    CHECK(screen->view.graph == Graph::Fitness);
    screen->toggle_curve();
    screen->toggle_lines();
    CHECK(screen->view.graph == Graph::YearToDate);
    screen->toggle_curve();
    screen->set_period(Period::Month);
    CHECK(screen->view.graph == Graph::Bars);
    CHECK_EQ(screen->heading->text, "Running · time by month · 2026");
}

void test_enter_opens_the_ride()
{
    Test::ScopedTestApp            app;
    auto                           screen = make_power_screen();
    std::optional<ActivitySummary> opened { };
    screen->on_ride = [&opened](ActivitySummary const &summary) { opened = summary; };
    screen->toggle_curve();
    // Nothing selected.
    screen->drill();
    CHECK(!opened);
    screen->step_row(1);
    screen->drill();
    CHECK(opened && *opened == screen->summaries[2]);
    // A click on the chart isn't a row.
    opened.reset();
    screen->drill(0);
    CHECK(!opened);
}

void test_ride_names_are_kept()
{
    Test::ScopedTestApp app;
    auto                screen = make_power_screen();
    auto                calls = 0;
    screen->ride_name = [&calls](ActivitySummary const &) {
        ++calls;
        return std::string { "A ride" };
    };
    screen->toggle_curve();
    screen->step_year(-1);
    screen->step_year(1);
    // All ten rows are of the one ride.
    CHECK_EQ(calls, 1);
}

// Two legs of one file, a bike-run-bike, each set bests: each is named
// by its own.
void test_ride_names_by_leg()
{
    Test::ScopedTestApp app;
    auto                screen = Widget::make<SummariesScreen>(nullptr);
    screen->viewport = Rect<float> { 0, 0, 1000, 800 };
    auto first = power_ride(2026, 5, 1, 400, 60);
    first.leg = 0;
    auto second = power_ride(2026, 5, 1, 200, 7200);
    second.leg = 2;
    second.source = first.source;
    screen->set_summaries({ first, second });
    screen->thresholds = ThresholdList { Thresholds { .from = std::chrono::year { 2020 } / 1 / 1, .ftp = 275 } };
    auto calls = 0;
    screen->ride_name = [&calls](ActivitySummary const &summary) {
        ++calls;
        return std::format("Leg {}", summary.leg.value_or(99));
    };
    screen->open(VolumeSport::Cycling, Today);
    screen->toggle_curve();
    CHECK_EQ(calls, 2);
    auto const &rows = screen->table->rows;
    CHECK(std::ranges::any_of(rows, [](TableRow const &row) { return row.size() > 3 && row[3] == "Leg 0"; }));
    CHECK(std::ranges::any_of(rows, [](TableRow const &row) { return row.size() > 3 && row[3] == "Leg 2"; }));
}

void test_curve_line()
{
    std::vector<PowerBest> bests;
    for (auto const watts : modelled(280, 3600)) {
        bests.push_back(PowerBest { .watts = watts });
    }
    auto const line = curve_line(bests, 3600);
    CHECK_EQ(line.size(), CurvePoints);
    if (line.size() == CurvePoints) {
        CHECK(std::abs(line.front() - bests.front().watts) < 1e-6);
        CHECK(std::abs(line.back() - bests.back().watts) < 1e-6);
        CHECK(std::ranges::is_sorted(line, std::ranges::greater_equal { }));
    }
    // Half way along an hour's axis is a minute, as 60² is 3600: the
    // point just past it is between the minute's best and 90 s's.
    auto const just_past = line[CurvePoints / 2];
    CHECK(just_past < 280 + 20000.0 / 60);
    CHECK(just_past > 280 + 20000.0 / 90);
    // On an axis to two hours, an hour's curve stops partway.
    auto const shorter = curve_line(bests, 7200);
    CHECK(shorter.size() < CurvePoints);
    CHECK(shorter.size() > CurvePoints * 9 / 10);
    CHECK(curve_line({ }, 3600).empty());
    CHECK_EQ(curve_line({ PowerBest { .watts = 500 } }, 3600).size(), 1uz);
}

void test_curve_ticks()
{
    auto const ticks = curve_ticks(3600);
    CHECK_EQ(ticks.size(), 6uz);
    if (ticks.size() == 6) {
        CHECK_EQ(ticks[0].label, "1 s");
        CHECK(std::abs(ticks[0].x) < 1e-9);
        CHECK_EQ(ticks[5].label, "1 h");
        CHECK(std::abs(ticks[5].x - static_cast<double>(CurvePoints - 1)) < 1e-9);
    }
    CHECK(curve_ticks(1).empty());
}

// The window is 90 days, today among them.
void test_power_window_days()
{
    Test::ScopedTestApp app;
    auto                screen = make_power_screen();
    // Today, 15 June, less 89 days is 18 March.
    screen->set_summaries({ power_ride(2026, 3, 17, 400, 600), power_ride(2026, 3, 18, 250, 300) });
    screen->toggle_curve();
    CHECK_EQ(screen->table->rows.size(), 6uz);
    if (!screen->table->rows.empty()) {
        CHECK_EQ(screen->table->rows[0][2], "18 Mar 2026");
    }
}

// The FTP in force on the window's last day.
void test_power_heading_ftp_of_the_window()
{
    Test::ScopedTestApp app;
    auto                screen = make_power_screen();
    screen->thresholds = ThresholdList {
        Thresholds { .from = std::chrono::year { 2020 } / 1 / 1, .ftp = 250 },
        Thresholds { .from = std::chrono::year { 2026 } / 6 / 1, .ftp = 275 },
    };
    screen->toggle_curve();
    CHECK(screen->heading->text.contains("FTP 275 W"));
    screen->step_year(-1);
    CHECK(screen->heading->text.contains("FTP 250 W"));
}

// Back as far as a window that ends on the first ride with power, by
// whole steps, and not further; a run with power doesn't count.
void test_power_steps_to_the_first_ride()
{
    Test::ScopedTestApp app;
    auto                screen = make_power_screen();
    auto                early_run = run(2026, 1, 5);
    early_run.power = { 400, 390 };
    // 15 June less two steps of 28 days is 18 May.
    screen->set_summaries({ early_run, power_ride(2026, 5, 18, 280, 1200) });
    screen->toggle_curve();
    screen->step_year(-1);
    screen->step_year(-1);
    CHECK(screen->view.curve_end == std::chrono::year { 2026 } / std::chrono::May / 18);
    screen->step_year(-1);
    CHECK(screen->view.curve_end == std::chrono::year { 2026 } / std::chrono::May / 18);
    // Without any ride with power, Left and Right do nothing.
    screen->set_summaries({ ride(2026, 5, 1) });
    screen->toggle_curve();
    screen->toggle_curve();
    screen->step_year(-1);
    CHECK(screen->view.curve_end == Today);
    CHECK_EQ(screen->heading->text, "Power · no rides with power · 90 days to 15 Jun 2026");
    CHECK(screen->lines->series.empty());
}

// After each of the summary job's chunks: the selected row stays, and
// Enter opens its ride, also if a ride came in before it in the list.
void test_power_refreshed_in_place()
{
    Test::ScopedTestApp            app;
    auto                           screen = make_power_screen();
    std::optional<ActivitySummary> opened { };
    screen->on_ride = [&opened](ActivitySummary const &summary) { opened = summary; };
    screen->toggle_curve();
    screen->step_row(1);
    screen->step_row(1);
    screen->step_row(1);
    CHECK(screen->table->selection == std::optional<size_t> { 2 });
    auto const best = screen->summaries[2];
    auto       more = screen->summaries;
    more.insert(more.begin(), power_ride(2024, 6, 1, 200, 600));
    screen->set_summaries(more);
    CHECK(screen->view.graph == Graph::Curve);
    CHECK(screen->table->selection == std::optional<size_t> { 2 });
    CHECK_EQ(screen->table->rows.size(), 10uz);
    screen->drill();
    CHECK(opened && *opened == best);
}

// The names are read once a file while the screen is open, also as the
// job's chunks come in, and again after it's opened again.
void test_ride_names_kept_through_chunks()
{
    Test::ScopedTestApp app;
    auto                screen = make_power_screen();
    auto                calls = 0;
    screen->ride_name = [&calls](ActivitySummary const &) {
        ++calls;
        return std::string { "A ride" };
    };
    screen->toggle_curve();
    screen->set_summaries(screen->summaries);
    screen->set_summaries(screen->summaries);
    CHECK_EQ(calls, 1);
    screen->open(VolumeSport::Cycling, Today);
    screen->toggle_curve();
    CHECK_EQ(calls, 2);
}

// Each sample is the curve interpolated in the logarithm of the time,
// and a duration that a sample falls on has its own best.
void test_curve_line_samples()
{
    std::vector<PowerBest> bests;
    for (auto const watts : modelled(280, 3600)) {
        bests.push_back(PowerBest { .watts = watts });
    }
    auto const line = curve_line(bests, 3600);
    CHECK_EQ(line.size(), CurvePoints);
    for (auto ix = 0uz; ix < line.size(); ++ix) {
        auto const t = std::exp(std::log(3600.0) * static_cast<double>(ix) / static_cast<double>(CurvePoints - 1));
        auto       upper = 1uz;
        while (upper + 1 < bests.size() && PowerDurations[upper] < t) {
            ++upper;
        }
        auto const lo = static_cast<double>(PowerDurations[upper - 1]);
        auto const hi = static_cast<double>(PowerDurations[upper]);
        auto const fraction = std::clamp((std::log(t) - std::log(lo)) / (std::log(hi) - std::log(lo)), 0.0, 1.0);
        auto const expected = bests[upper - 1].watts + fraction * (bests[upper].watts - bests[upper - 1].watts);
        CHECK(std::abs(line[ix] - expected) < 1e-6);
    }
    // An axis whose samples fall on 1, 10, 100 and 1000 s, with bests at
    // the first two and the samples between on a straight line.
    std::vector<PowerBest> short_bests;
    for (auto d = 0uz; PowerDurations[d] <= 10; ++d) {
        short_bests.push_back(PowerBest { .watts = static_cast<u16>(1000 - 100 * d) });
    }
    auto const short_line = curve_line(short_bests, 10);
    CHECK_EQ(short_line.size(), CurvePoints);
    if (short_line.size() == CurvePoints) {
        CHECK(std::abs(short_line.front() - 1000) < 1e-6);
        CHECK(std::abs(short_line.back() - short_bests.back().watts) < 1e-6);
    }
    // Two-hour axis, an hour's curve: it ends at the last sample at or
    // before an hour.
    auto const shorter = curve_line(bests, 7200);
    auto const last_t = std::exp(std::log(7200.0) * static_cast<double>(shorter.size() - 1) / static_cast<double>(CurvePoints - 1));
    auto const next_t = std::exp(std::log(7200.0) * static_cast<double>(shorter.size()) / static_cast<double>(CurvePoints - 1));
    CHECK(last_t <= 3600 * (1 + 1e-9));
    CHECK(next_t > 3600);
}

// The keys line says what Left and Right do in the power curve.
void test_power_keys_line()
{
    Test::ScopedTestApp app;
    auto                screen = make_power_screen();
    CHECK(screen->keys->text.contains("Left Right: year"));
    screen->toggle_curve();
    CHECK(screen->keys->text.contains("Left Right: 4 weeks"));
    CHECK(!screen->keys->text.contains("Left Right: year"));
    screen->toggle_curve();
    CHECK(screen->keys->text.contains("Left Right: year"));
}
// The best times of a runner with a CS of `cs` m/s and a D' of 150 m, up
// to `to` metres.
std::vector<u32> modelled_times(double cs, u32 to)
{
    std::vector<u32> ret;
    for (auto const metres : PaceDistances) {
        if (metres > to) {
            break;
        }
        ret.push_back(static_cast<u32>(std::lround((metres - 150.0) / cs)));
    }
    return ret;
}

ActivitySummary paced_run(int year, unsigned month, unsigned day, double cs, u32 to)
{
    auto ret = run(year, month, day);
    ret.source.file = std::format("{}/{:02}/{}.fit", year, month, ret.start);
    ret.best_times = modelled_times(cs, to);
    return ret;
}

std::shared_ptr<SummariesScreen> make_pace_screen()
{
    auto screen = Widget::make<SummariesScreen>(nullptr);
    screen->viewport = Rect<float> { 0, 0, 1000, 800 };
    auto treadmill = paced_run(2026, 6, 1, 6, 10000);
    treadmill.sub_sport = FIT::sub_sport::treadmill;
    screen->set_summaries({
        paced_run(2025, 3, 1, 4, 21097), // The best ever
        power_ride(2025, 9, 1, 300, 7200),
        paced_run(2026, 5, 1, 3.5, 10000),
        treadmill,
    });
    screen->ride_name = [](ActivitySummary const &summary) { return std::format("Run of {}", summary.start); };
    screen->open(VolumeSport::Running, Today);
    return screen;
}

void test_pace_heading()
{
    auto const                  end = std::chrono::year { 2026 } / std::chrono::October / 12;
    std::vector<PaceBest> const bests { PaceBest { .seconds = 90 } };
    CHECK_EQ(pace_heading(bests, CriticalSpeed { .cs = 1000.0 / 252, .d_prime = 209.6 }, end),
        "Pace · CS 4:12 /km · D' 210 m · 90 days to 12 Oct 2026");
    CHECK_EQ(pace_heading(bests, std::nullopt, end), "Pace · 90 days to 12 Oct 2026");
    CHECK_EQ(pace_heading({ }, std::nullopt, end), "Pace · no runs · 90 days to 12 Oct 2026");
}

void test_format_race_distance()
{
    CHECK_EQ(format_race_distance(400), "400 m");
    CHECK_EQ(format_race_distance(1500), "1500 m");
    CHECK_EQ(format_race_distance(1000), "1 km");
    CHECK_EQ(format_race_distance(1609), "1 mile");
    CHECK_EQ(format_race_distance(10000), "10 km");
    CHECK_EQ(format_race_distance(21097), "Half marathon");
    CHECK_EQ(format_race_distance(42195), "Marathon");
}

void test_pace_view()
{
    Test::ScopedTestApp app;
    auto                screen = make_pace_screen();
    screen->toggle_curve();
    CHECK(screen->view.graph == Graph::Curve);
    // 1000 / 3.5 m/s is 4:46 a km; the treadmill run's faster times don't
    // count.
    CHECK(screen->heading->text.starts_with("Pace · CS 4:46 /km · D' 1"));
    CHECK(screen->heading->text.ends_with(" m · 90 days to 15 Jun 2026"));
    // Up to 10 km, the window's longest.
    CHECK_EQ(screen->table->rows.size(), 5uz);
    if (screen->table->rows.size() == 5) {
        auto const &run = screen->summaries[2];
        CHECK(screen->table->rows[1] == (TableRow { "1 km", "4:03", "4:03 /km", "1 May 2026", std::format("Run of {}", run.start) }));
        CHECK_EQ(screen->table->rows[4][0], "10 km");
        // (10000 - 150) / 3.5 s.
        CHECK_EQ(screen->table->rows[4][1], "46:54");
        CHECK_EQ(screen->table->rows[4][2], "4:41 /km");
    }
    // The all-time curve to the half marathon, the window's to 10 km, on
    // a scale in steps of time.
    CHECK_EQ(screen->lines->series.size(), 2uz);
    if (screen->lines->series.size() == 2) {
        CHECK_EQ(screen->lines->series[0].values.size(), CurvePoints);
        CHECK(screen->lines->series[1].values.size() < CurvePoints);
    }
    CHECK(!screen->lines->steps.empty());
    CHECK_EQ(screen->lines->format_value(252), "4:12");
    // C: the power curve, on a scale of watts.
    screen->set_sport(VolumeSport::Cycling);
    CHECK(screen->heading->text.starts_with("Power"));
    CHECK(screen->lines->steps.empty());
    CHECK_EQ(screen->lines->format_value(250), "250");
}

void test_pace_steps()
{
    Test::ScopedTestApp app;
    auto                screen = make_pace_screen();
    screen->toggle_curve();
    // Back to the first outdoor run, March 2025, and no further: not the
    // ride's September.
    for (auto step = 0; step < 30; ++step) {
        screen->step_year(-1);
    }
    auto const end = std::chrono::sys_days { screen->view.curve_end };
    auto const first = std::chrono::sys_days { std::chrono::year { 2025 } / std::chrono::March / 1 };
    CHECK(end >= first);
    CHECK(end - first < std::chrono::days { CurveStepDays });
    CHECK(screen->heading->text.starts_with("Pace · CS 4:10 /km"));
    // A window of no runs.
    screen->toggle_curve();
    screen->toggle_curve();
    screen->step_year(-4);
    CHECK(screen->heading->text.starts_with("Pace · no runs · "));
    CHECK(screen->table->rows.empty());
}

void test_pace_without_a_sound_cs()
{
    Test::ScopedTestApp app;
    auto                screen = make_pace_screen();
    // 3 km, the longest best 12 minutes: not enough.
    screen->set_summaries({ paced_run(2026, 6, 1, 4, 3000) });
    screen->toggle_curve();
    CHECK_EQ(screen->heading->text, "Pace · 90 days to 15 Jun 2026");
    CHECK_EQ(screen->table->rows.size(), 3uz);
}

void test_enter_opens_the_run()
{
    Test::ScopedTestApp            app;
    auto                           screen = make_pace_screen();
    std::optional<ActivitySummary> opened { };
    screen->on_ride = [&opened](ActivitySummary const &summary) { opened = summary; };
    screen->toggle_curve();
    screen->step_row(1);
    screen->drill();
    CHECK(opened && *opened == screen->summaries[2]);
}

void test_pace_line()
{
    std::vector<PaceBest> bests;
    for (auto const seconds : modelled_times(4, 10000)) {
        bests.push_back(PaceBest { .seconds = seconds });
    }
    auto const line = pace_line(bests, 10000);
    CHECK_EQ(line.size(), CurvePoints);
    if (line.size() == CurvePoints) {
        // 400 m in 63 s: 157.5 s a km; 10 km in 2463 s.
        CHECK(std::abs(line.front() - 157.5) < 1e-6);
        CHECK(std::abs(line.back() - 246.3) < 1e-6);
        CHECK(std::ranges::is_sorted(line));
    }
    CHECK(pace_line(bests, 21097).size() < CurvePoints);
    auto const ticks = pace_ticks(10000);
    CHECK_EQ(ticks.size(), 4uz);
    if (ticks.size() == 4) {
        CHECK_EQ(ticks[0].label, "400 m");
        CHECK(std::abs(ticks[0].x) < 1e-9);
        CHECK_EQ(ticks[3].label, "10 km");
        CHECK(std::abs(ticks[3].x - static_cast<double>(CurvePoints - 1)) < 1e-9);
    }
    auto const to_marathon = pace_ticks(42195);
    CHECK(!to_marathon.empty() && to_marathon.back().label == "Marathon");
    CHECK(pace_ticks(400).empty());
}

// Leaving the pace curve for the year to date or the fitness takes the
// scale back to 1, 2 or 5 times a power of ten, from 0, and its numbers.
void test_pace_steps_cleared_for_the_other_lines()
{
    Test::ScopedTestApp app;
    auto                screen = make_pace_screen();
    screen->toggle_curve();
    CHECK(!screen->lines->steps.empty());
    screen->toggle_lines();
    CHECK(screen->view.graph == Graph::YearToDate);
    CHECK(screen->lines->steps.empty());
    CHECK(screen->lines->scale().bottom == 0);
    CHECK(!screen->lines->format_value(252).contains(':'));
    screen->toggle_curve();
    CHECK(!screen->lines->steps.empty());
    screen->toggle_fitness();
    CHECK(screen->view.graph == Graph::Fitness);
    CHECK(screen->lines->steps.empty());
    CHECK_EQ(screen->lines->format_value(250), "250");
}

// Left stops at the first outdoor run, not at a treadmill run before it,
// nor at a run without distances.
void test_pace_steps_past_a_treadmill()
{
    Test::ScopedTestApp app;
    auto                screen = make_pace_screen();
    auto                treadmill = paced_run(2024, 3, 1, 5, 10000);
    treadmill.sub_sport = FIT::sub_sport::treadmill;
    auto more = screen->summaries;
    more.insert(more.begin(), { treadmill, run(2024, 6, 1) });
    screen->set_summaries(more);
    screen->toggle_curve();
    for (auto step = 0; step < 40; ++step) {
        screen->step_year(-1);
    }
    auto const end = std::chrono::sys_days { screen->view.curve_end };
    auto const first = std::chrono::sys_days { std::chrono::year { 2025 } / std::chrono::March / 1 };
    CHECK(end >= first);
    CHECK(end - first < std::chrono::days { CurveStepDays });
}

// Back in the power curve to before the first run, R shows a window of
// no runs: Right has to bring it forward to today, not stay stuck there.
void test_pace_steps_forward_after_r()
{
    Test::ScopedTestApp app;
    auto                screen = make_pace_screen();
    auto                more = screen->summaries;
    more.insert(more.begin(), power_ride(2023, 3, 1, 250, 3600));
    screen->set_summaries(more);
    screen->open(VolumeSport::Cycling, Today);
    screen->toggle_curve();
    for (auto step = 0; step < 40; ++step) {
        screen->step_year(-1);
    }
    CHECK(screen->view.curve_end < std::chrono::year { 2024 } / std::chrono::January / 1);
    screen->set_sport(VolumeSport::Running);
    CHECK(screen->heading->text.starts_with("Pace · no runs · "));
    auto const before = screen->view.curve_end;
    screen->step_year(1);
    CHECK(screen->view.curve_end != before);
    for (auto step = 0; step < 60; ++step) {
        screen->step_year(1);
    }
    CHECK(screen->view.curve_end == Today);
}

// A leg's best is named as `ride_name` names it; with no name, by the
// leg.
void test_rows_of_a_leg()
{
    auto bike = ride(2026, 5, 1);
    bike.leg = 2;
    bike.leg_name = "Bike";
    ActivitySummaries const     summaries { ride(2026, 5, 2), bike };
    std::vector<PowerRow> const rows {
        PowerRow { .seconds = 5, .best = PowerBest { .watts = 800, .summary = 0 } },
        PowerRow { .seconds = 60, .best = PowerBest { .watts = 400, .summary = 1 } },
    };
    auto const table = power_rows(rows, summaries, [](ActivitySummary const &summary) {
        return summary.leg ? "IM Ottawa Ride" : "IM Ottawa";
    });
    CHECK_EQ(table.size(), 2uz);
    if (table.size() == 2) {
        CHECK_EQ(table[0][3], "IM Ottawa");
        CHECK_EQ(table[1][3], "IM Ottawa Ride");
    }
    auto run_leg = run(2026, 5, 1);
    run_leg.leg = 4;
    run_leg.leg_name = "Run";
    auto const runs = pace_rows({ PaceRow { .metres = 400, .best = PaceBest { .seconds = 80, .summary = 0 } } }, { run_leg }, { });
    CHECK(runs.size() == 1 && runs[0][4] == "Run");
}

// A marathon's row, over an hour.
void test_pace_rows_over_an_hour()
{
    ActivitySummaries const    summaries { run(2026, 5, 1) };
    std::vector<PaceRow> const rows {
        PaceRow { .metres = 42195, .best = PaceBest { .seconds = 12600, .summary = 0 } },
        PaceRow { .metres = 400, .best = PaceBest { .seconds = 59, .summary = 0 } },
    };
    auto const table = pace_rows(rows, summaries, { });
    CHECK_EQ(table.size(), 2uz);
    if (table.size() == 2) {
        CHECK(table[0] == (TableRow { "Marathon", "3:30:00", "4:59 /km", "1 May 2026", "" }));
        // 59 s for 400 m is 147.5 s a km: 2:28.
        CHECK(table[1] == (TableRow { "400 m", "0:59", "2:28 /km", "1 May 2026", "" }));
    }
    // A table only for the distances the bests reach.
    std::vector<PaceBest> const bests(PaceDistances.size(), PaceBest { .seconds = 100 });
    CHECK_EQ(pace_table(bests).size(), PaceTableDistances.size());
    std::vector<PaceBest> const short_bests(3, PaceBest { .seconds = 100 });
    auto const                  short_table = pace_table(short_bests);
    CHECK_EQ(short_table.size(), 2uz);
}

// The job's chunks coming in keep the pace curve, its steps and the run
// that Enter opens.
void test_pace_refreshed_in_place()
{
    Test::ScopedTestApp            app;
    auto                           screen = make_pace_screen();
    std::optional<ActivitySummary> opened { };
    screen->on_ride = [&opened](ActivitySummary const &summary) { opened = summary; };
    screen->toggle_curve();
    screen->step_row(1);
    screen->step_row(1);
    auto const best = screen->summaries[2];
    auto       more = screen->summaries;
    more.insert(more.begin(), paced_run(2024, 6, 1, 3, 5000));
    screen->set_summaries(more);
    CHECK(screen->view.graph == Graph::Curve);
    CHECK(screen->heading->text.starts_with("Pace · CS 4:46 /km"));
    CHECK(!screen->lines->steps.empty());
    CHECK(screen->table->selection == std::optional<size_t> { 1 });
    screen->drill();
    CHECK(opened && *opened == best);
}

}

int main()
{
    test_view_years();
    test_heading();
    test_format_total_time();
    test_bars();
    test_rows();
    test_open();
    test_step_year();
    test_years_view();
    test_metric_keeps_the_selection();
    test_step_row();
    test_hover_selects_the_row();
    test_new_summaries();
    test_new_summaries_keep_the_scroll();
    test_new_summaries_keep_the_selected_year();
    test_hover_doesnt_undo_the_keys();
    test_empty_store();
    test_summaries_before_open();
    test_year_to_date_heading();
    test_year_to_date_rows();
    test_lines();
    test_line_stops_at_today();
    test_period_leaves_the_lines();
    test_drill_down_and_up();
    test_drill_from_weeks_and_months();
    test_nothing_to_drill();
    test_period_clears_the_trail();
    test_step_by_month();
    test_lines_step_by_year();
    test_new_summaries_in_the_lines();
    test_new_summaries_in_a_month();
    test_lines_in_a_leap_year();
    test_drill_into_a_week_across_months();
    test_empty_store_lines_and_drilling();
    test_metric_in_the_lines();
    test_year_to_date_this_month();
    test_up_after_changing_sport();
    test_up_after_stepping_months();
    test_step_by_month_stops_at_the_activities();
    test_no_year_before_the_first();
    test_fitness_last_week_into_the_new_year();
    test_fitness_heading();
    test_fitness_heading_after_a_long_rest();
    test_fitness_view();
    test_fitness_by_year();
    test_leaving_the_fitness();
    test_fitness_without_thresholds();
    test_fitness_heading_of_a_past_year();
    test_fitness_keys();
    test_power_heading();
    test_format_duration();
    test_power_view();
    test_power_steps();
    test_power_without_a_sound_cp();
    test_leaving_the_power();
    test_enter_opens_the_ride();
    test_ride_names_are_kept();
    test_ride_names_by_leg();
    test_curve_line();
    test_curve_ticks();
    test_power_window_days();
    test_power_heading_ftp_of_the_window();
    test_power_steps_to_the_first_ride();
    test_power_refreshed_in_place();
    test_ride_names_kept_through_chunks();
    test_curve_line_samples();
    test_new_summaries_in_the_fitness();
    test_power_keys_line();
    test_pace_heading();
    test_format_race_distance();
    test_pace_view();
    test_pace_steps();
    test_pace_without_a_sound_cs();
    test_enter_opens_the_run();
    test_pace_line();
    test_pace_steps_cleared_for_the_other_lines();
    test_pace_steps_past_a_treadmill();
    test_pace_steps_forward_after_r();
    test_pace_rows_over_an_hour();
    test_rows_of_a_leg();
    test_pace_refreshed_in_place();
    test_short_day();
    test_fitness_chart_days();
    test_fitness_extremes();
    test_fitness_extremes_spans();
    test_fitness_week_row();
    test_fitness_mark();
    test_fitness_extremes_line();
    test_fitness_extremes_without_thresholds();
    test_new_summaries_keep_the_mark();
    test_year_to_date_mark();
    test_year_to_date_mark_in_a_leap_year_before();
    test_no_mark_on_the_curve();
    test_go_to();
    test_go_to_the_top_of_the_bars();
    test_go_to_the_curves();
    test_shows();
    test_go_to_the_top_after_stepping();
    return Test::test_result();
}
