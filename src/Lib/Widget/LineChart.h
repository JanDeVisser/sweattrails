/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * A line chart: lines of values at x = 0, 1, 2, ..., with a scale up the
 * side, labels along the bottom, and a legend of the lines. If the chart
 * has a label for an x, hovering marks the x under the mouse, and the
 * legend shows the lines' values there.
 */

#pragma once

#include <format>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <raylib.h>

#include <Chart.h>
#include <Widget.h>

namespace ST {

struct ChartSeries {
    std::string         label { };
    Color               color { SKYBLUE };
    bool                bold { false };
    std::vector<double> values { }; // At x = 0, 1, 2, ...
};

// A label along the bottom, at an x of the values.
struct ChartTick {
    double      x { 0 };
    std::string label { };
};

struct LineChart : public Widget {
    static constexpr int   Ticks = 5;
    static constexpr float LineWidth = 1.5f;
    static constexpr float BoldWidth = 3.0f;

    std::vector<ChartSeries> series { };
    // How many values wide the x axis is, so that a line with fewer, such
    // as this year's up to today, stops partway.
    size_t                 x_count { 0 };
    std::vector<ChartTick> ticks { };
    FormatValue            format_value { [](double v) { return std::format("{:g}", v); } };
    double                 min_step { 0 };
    // The steps the scale can take, smallest first, if not 1, 2 or 5
    // times a power of ten: the scale is then around the lines' values,
    // not from 0.
    std::vector<double> steps { };

    // The x marked by hovering, or by whoever owns the chart. It stays when
    // the mouse leaves: the owner clears it.
    std::optional<size_t> mark { };
    // An x's label in the legend, "Tue 12 Mar". Without it there's no hover.
    std::function<std::string(size_t)> x_label { };
    // A value at the mark in the legend; format_value if not set.
    FormatValue                 legend_value { };
    std::function<void(size_t)> on_mark { }; // When hovering moves the mark
    Color                       mark_color { GOLD };

    // Room for the scale on the left and the labels at the bottom, which
    // draw() measures. Tests, which have no fonts, set them themselves.
    float scale_width { 0 };
    float label_height { 0 };

    explicit LineChart(pWidget const &parent);

    // Where the lines go, in the widget's coordinates.
    [[nodiscard]] Rectangle  plot_area() const;
    [[nodiscard]] ChartScale scale() const;
    // Where a value's x and y are, in the widget's coordinates.
    [[nodiscard]] float x_at(double x) const;
    [[nodiscard]] float y_at(double value, ChartScale const &scale) const;
    // The x nearest to `x`, in the widget's coordinates, up to the last
    // that a line has a value for; none outside the plot or without
    // `x_label`.
    [[nodiscard]] std::optional<size_t> x_under(float x) const;
    // The lines' names; at the mark, the values of the lines that reach
    // it, followed by its x's label.
    [[nodiscard]] std::vector<ChartLabel> legend() const;

    void process_input() override;
    void draw() override;

private:
    void draw_ticks() const;
    void draw_legend() const;
};

}
