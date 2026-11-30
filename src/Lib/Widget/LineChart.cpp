/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <algorithm>
#include <cmath>
#include <optional>

#include <App.h>
#include <LineChart.h>

namespace ST {

LineChart::LineChart(pWidget const &parent)
    : Widget(parent, SizePolicy::Stretch, 0)
{
}

Rectangle LineChart::plot_area() const
{
    return Rectangle {
        .x = scale_width,
        .y = ChartMargin,
        .width = std::max(0.0f, viewport.width - scale_width - ChartMargin),
        .height = std::max(0.0f, viewport.height - label_height - 2 * ChartMargin),
    };
}

ChartScale LineChart::scale() const
{
    std::optional<double> min { };
    std::optional<double> max { };
    for (auto const &line : series) {
        if (!line.values.empty()) {
            auto const [lowest, highest] = std::ranges::minmax(line.values);
            min = std::min(min.value_or(lowest), lowest);
            max = std::max(max.value_or(highest), highest);
        }
    }
    if (!steps.empty() && min) {
        return nice_span(*min, *max, Ticks, steps);
    }
    return nice_range(std::min(min.value_or(0), 0.0), std::max(max.value_or(0), 0.0), Ticks, min_step);
}

// The first value at the plot's left edge, the last of `x_count` at its
// right.
float LineChart::x_at(double x) const
{
    auto const plot = plot_area();
    if (x_count < 2) {
        return plot.x;
    }
    return plot.x + static_cast<float>(x / static_cast<double>(x_count - 1)) * plot.width;
}

float LineChart::y_at(double value, ChartScale const &s) const
{
    auto const plot = plot_area();
    return plot.y + plot.height - static_cast<float>((value - s.bottom) / (s.top - s.bottom)) * plot.height;
}

std::optional<size_t> LineChart::x_under(float x) const
{
    auto const plot = plot_area();
    if (!x_label || x_count == 0 || plot.width <= 0 || x < plot.x || x > plot.x + plot.width) {
        return { };
    }
    auto longest = 0uz;
    for (auto const &line : series) {
        longest = std::max(longest, line.values.size());
    }
    if (longest == 0) {
        return { };
    }
    auto const fraction = (x - plot.x) / plot.width;
    auto const nearest = static_cast<size_t>(std::lround(fraction * static_cast<float>(x_count - 1)));
    return std::min(nearest, longest - 1);
}

std::vector<ChartLabel> LineChart::legend() const
{
    std::vector<ChartLabel> ret;
    if (!mark || !x_label) {
        for (auto const &line : series) {
            ret.push_back(ChartLabel { .text = line.label, .color = line.color });
        }
        return ret;
    }
    auto const &format = legend_value ? legend_value : format_value;
    for (auto const &line : series) {
        if (*mark < line.values.size()) {
            ret.push_back(ChartLabel { .text = std::format("{} {}", line.label, format(line.values[*mark])), .color = line.color });
        }
    }
    ret.push_back(ChartLabel { .text = x_label(*mark), .color = RAYWHITE });
    return ret;
}

// Moving over the plot marks the x under the mouse; the labels below it
// don't.
void LineChart::process_input()
{
    auto const mouse = GetMousePosition();
    if (!contains(mouse)) {
        return;
    }
    auto const plot = plot_area();
    auto const y = mouse.y - viewport.y;
    if (y < plot.y || y > plot.y + plot.height) {
        return;
    }
    auto const x = x_under(mouse.x - viewport.x);
    if (x && x != mark) {
        mark = x;
        if (on_mark) {
            on_mark(*x);
        }
    }
}

void LineChart::draw()
{
    auto const s = scale();
    scale_width = chart_scale_width(s, format_value);
    label_height = App::the()->char_size(FontSize::Small).y + ChartMargin;
    draw_chart_scale(*this, plot_area(), s, format_value);
    draw_ticks();
    // The bold line last, on top of the others.
    auto ordered = series;
    std::ranges::stable_partition(ordered, [](ChartSeries const &line) { return !line.bold; });
    for (auto const &line : ordered) {
        auto const width = line.bold ? BoldWidth : LineWidth;
        for (auto ix = 1uz; ix < line.values.size(); ++ix) {
            auto const from = Vector2 { viewport.x + x_at(static_cast<double>(ix - 1)), viewport.y + y_at(line.values[ix - 1], s) };
            auto const to = Vector2 { viewport.x + x_at(static_cast<double>(ix)), viewport.y + y_at(line.values[ix], s) };
            DrawLineEx(from, to, width, line.color);
        }
        // A line of one value, such as this year's on New Year's Day, has
        // no segment to draw: a dot shows where it is.
        if (line.values.size() == 1) {
            DrawCircleV(Vector2 { viewport.x + x_at(0), viewport.y + y_at(line.values[0], s) }, width, line.color);
        }
    }
    if (mark && x_label) {
        auto const plot = plot_area();
        auto const x = x_at(static_cast<double>(*mark));
        draw_line_no_normalize(x, plot.y, x, plot.y + plot.height, mark_color);
    }
    draw_legend();
}

void LineChart::draw_ticks() const
{
    std::vector<float> centres;
    std::vector<float> widths;
    for (auto const &tick : ticks) {
        centres.push_back(x_at(tick.x));
        widths.push_back(App::measure_text(tick.label.c_str(), FontSize::Small).x);
    }
    auto const plot = plot_area();
    auto const y = plot.y + plot.height + ChartMargin / 2;
    for (auto const ix : visible_labels(centres, widths, App::the()->char_size(FontSize::Small).x)) {
        render_text(centres[ix] - widths[ix] / 2, y, ticks[ix].label, FontSize::Small, ChartLabelColor);
    }
}

// The lines' labels in their colours, top left in the plot, or, at the
// mark, its values on one line, as the activity graph has them.
void LineChart::draw_legend() const
{
    auto const plot = plot_area();
    auto const line_height = App::the()->char_size(FontSize::Small).y;
    auto       y = plot.y + ChartMargin;
    if (mark && x_label) {
        auto x = plot.x + ChartMargin;
        for (auto const &label : legend()) {
            x += render_text(x, y, label.text, FontSize::Small, label.color).x + 2 * ChartMargin;
        }
        return;
    }
    for (auto const &line : series) {
        auto const x = plot.x + ChartMargin;
        draw_rectangle(x, y + line_height / 2 - 1, 2 * ChartMargin, line.bold ? BoldWidth : LineWidth, line.color);
        render_text(x + 3 * ChartMargin, y, line.label, FontSize::Small, line.color);
        y += line_height * 1.2f;
    }
}

}
