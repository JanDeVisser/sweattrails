# Hovering over the fitness chart, and its highest and lowest CTL and TSB

Status: In review

<!--
Status is one of:
- Draft: the Analyst and Jan are working on it.
- Ready: no open questions left; the Developer can start.
- In progress: the Developer is working on it, on branch <branch>.
- In review: the Reviewer is reviewing the branch.
- Done: merged into main.
-->

## Goal

The user can read the fitness chart (`29-fitness.md`) day by day: hover
over it and see that day's CTL, ATL and TSB, as hovering over an
activity's graph shows the record's values (`37-graph-improvements.md`).
They can also see the year's highest and lowest CTL and TSB, and click
one to jump to the day it happened: the peak of a season, the low it was
built from, the most tired and the freshest days.

## Feature

### What there is now

- The fitness view of the summaries screen (Ctrl+T, then F) is a
  `LineChart` (`src/Lib/Widget/LineChart.*`) of CTL (bold), ATL and TSB,
  a day each across the year, with a heading of today's values (or the
  year's last day's), and a table of weeks below it.
- The `LineChart` has no hover or click: its legend is the lines' names,
  "CTL", "ATL", "TSB", top left in the plot. The same chart draws the
  year-to-date lines (G) and the best power and pace curves (P).
- The bar chart (`BarChart`) has hover and click: hovering a bar
  selects its row in the table, clicking opens it.
- The activity graph's hover: a vertical line at the mark, and the
  legend turns into the values at the mark, "Alt 45 m  Spd 32.4 km/h
  HR 145 bpm  Pwr 245 W  0:42:10  12.34 km". The mark stays when the
  mouse leaves. Clicking a maximum in the data panel puts the mark on
  the record where it happened.

### Hovering

The hover goes in `LineChart`, in the widget library, so that any line
chart can have it. The fitness view and the year-to-date lines (G) use
it. The best power and pace curves (P) don't *(deferred)*: their x axis
is logarithmic, and each would need its own label of the x, such as
"20 min".

- While the mouse is over the plot, a vertical line marks the x under
  it: the day, on both charts.
- The legend shows the values at that x instead of the lines' names,
  each in its line's colour, followed by the day in white, as the
  activity graph's legend does. A line without a value there is left
  out, such as this year's past today.
- The table selects the row the day is in, as hovering a bar selects
  its row.
- The mark stays when the mouse leaves the plot, as the activity graph's
  does. Going to another year (Left, Right) or leaving the view clears
  it. Up and Down move the table's selection, not the mark.

#### On the fitness chart

- The mark goes to the nearest day with values: not past today.
- The legend: "CTL 72  ATL 85  TSB -13  Tue 12 Mar", rounded as the
  heading's values are.
- The table selects the day's week.

#### On the year-to-date lines

- The lines are by day of the year, from January 1st, so the mark is at
  the same day of the year on each: the legend shows the shown year's
  date, "2026 1,234 km  2025 1,180 km  2024 1,302 km  Tue 12 Mar", each
  formatted as the chart's scale is.
- The mark can go past today, where only the earlier years have values.
- The table selects the day's month.

### Highest and lowest CTL and TSB

- A line under the fitness heading shows the year's highest and lowest
  CTL and TSB, each with the day it happened:
  "CTL high 85 Tue 12 Mar · low 40 Sun 5 Jan    TSB high 18 Mon 2 Jun ·
  low -32 Fri 7 Feb". The highest CTL is the peak of the season, the
  lowest TSB the most tired, and the highest TSB the freshest.
- They're over the days the chart shows: from New Year to New Year's
  Eve, or to today in this year.
- Each of the four is clickable, and looks so as the data panel's
  maxima do. Clicking one puts the mark on its day, as hovering there
  would, so the legend shows that day's values and the table selects
  its week.
- If a highest or lowest is reached on more than one day, the first
  counts.
- In the year of the first activity, the chart's days before it are at
  0, as they are drawn, so the lowest CTL there is 0 on New Year's Day.
- A year without values (no thresholds) has no such line. A year
  before the first activity doesn't come up: Left stops at its year.

### Version 1 scope

Everything above. Deferred:

- Hovering over the best power and pace curves *(deferred)*.
- Highest and lowest over a range dragged on the chart *(deferred)*.

## Open questions

None.

## Architecture

### `LineChart` gets a mark (`src/Lib/Widget/LineChart.*`)

- New members:
  - `std::optional<size_t> mark`: the x that is marked.
  - `std::function<std::string(size_t)> x_label`: the label of an x, such
    as "Tue 12 Mar". Hovering is only on when this is set, so the curve
    charts (P) leave it empty and get no hover.
  - `FormatValue legend_value`: how the legend shows a value at the
    mark. When it is empty, `format_value` is used.
  - `std::function<void(size_t)> on_mark`: called when hovering moves
    the mark.
  - `Color mark_color { GOLD }`: the activity graph's `MarkColor`.
- `x_under(float x) -> std::optional<size_t>`, like `BarChart::bar_at`:
  the x nearest the mouse, clamped to the last x that any line has a
  value for. So the fitness chart stops at today, and the year-to-date
  lines can go past it while the earlier years have values. It returns
  nothing outside the plot or without `x_label`.
- `legend() -> std::vector<ChartLabel>`. Without a mark it gives the
  lines' names. With a mark it gives each line's value there, in its
  colour, then `x_label(mark)` in white. A line that is too short to
  reach the mark is left out. `ChartLabel { text, color }` goes in
  `Chart.h`.
- `process_input()`: when the mouse is over the plot, it sets `mark` to
  `x_under()` and calls `on_mark` if the mark changed. Nothing clears the
  mark when the mouse leaves; whoever owns the chart does that.
- `draw()` draws a vertical line at the mark. While there is a mark, the
  legend is the values on one line, as the activity graph's is. Without
  one, it stays the names, one per line, as now.

### A line of clickable text: `LinkLine` (`src/Lib/Widget/LinkLine.*`, new)

This is a line of `TextSpan { text, color, on_click }`, drawn one after
another. A span that has an `on_click` gets the pointing hand when the
mouse is over it, and a click calls it. That is how the data panel's
maxima look. `draw()` records where the clickable spans are, and
`process_input()` hit-tests against that, as `ActivityDataDisplay` does.
Logic that needs fonts stays out of it. `LinkLine` is added to the Widget
group in `.clang-format`.

### Summaries (`src/App/widget/Summaries.*`)

Pure functions, which tests can reach:

- `fitness_chart_days(days, year, until) -> std::vector<FitnessDay>`:
  the chart's days from New Year to `until`, at 0 before the first
  activity, with their dates. `refresh_fitness()` builds the series from
  this, so the lines and the highs and lows use the same days.
- `fitness_extremes(chart_days) -> std::optional<FitnessExtremes>`:
  the index, which is the x on the chart, of the highest and lowest CTL
  and TSB, using `max_element` and `min_element`. Those return the first
  on a tie. It returns nothing when there are no days.
- `fitness_extremes_spans(chart_days, extremes) -> std::vector<TextSpan>`
  builds "CTL high 85 Tue 12 Mar · low 40 Sun 5 Jan    TSB high 18 Mon 2
  Jun · low -32 Fri 7 Feb". "CTL" and "TSB" are in their lines'
  colours. Each "high 85 Tue 12 Mar" and "low …" is a clickable span; the
  screen fills in its `on_click`.
- `short_day(ymd)` gives "Tue 12 Mar". It is factored out of
  `period_name()`, which already formats a week that way.
- `fitness_week_row(weeks, day)` says which week row a marked day is
  in. Days before the year's first Monday have no week row: for those
  the selection is cleared, so the table doesn't point at a different
  period. The year-to-date table always has the twelve months, so its
  row is the month's, past today too.

`SummariesScreen`:

- `extremes` is a `LinkLine`, shown only in the fitness view when there
  are values. It sits between the heading and the keys.
- `mark_day(size_t x)` sets `lines->mark` and selects the day's row.
  Hovering (`lines->on_mark`) and clicking a high or low both call it.
- `lines->x_label` is set for the fitness and year-to-date views and
  cleared for the curves. The year-to-date view's x is a day of the shown
  year, so a mark is at the same day on each line.
- `refresh()` clears the mark, the x label and the extremes, and
  decides at its end which of the bars, the lines and the extremes line
  are shown, now that it's known whether there are extremes. The old
  body is `refresh_graph()`. Going to another year, switching views or
  switching sport all go through `refresh()`. `refresh_in_place()`, which
  runs after each chunk of the summaries job and on D/T/N/A, keeps the
  mark, as it keeps the table's selection.
- On the year-to-date lines, the legend uses the table's formats:
  "1234.5 km", "312:10", "12", "4100 m". The scale's `{:g}` would show
  "1234.57 km".

## Test plan

- `LineChartTest`:
  - `x_under`: the left and right edges and the middle; clamping to the
    longest line; nothing outside the plot; nothing without `x_label`.
  - `legend`: the names without a mark; with a mark, the values and the
    day; a line too short to reach the mark is left out; `legend_value`
    is used when it is set, and `format_value` when it isn't.
- `SummariesScreenTest`:
  - `fitness_chart_days`: zeros before the first activity, and the days
    up to today in this year.
  - `fitness_extremes`: a low CTL of 0 on New Year's Day in the first
    year; the first day counts on a tie; no days gives nothing.
  - `fitness_extremes_spans`: the text, and which spans are clickable.
  - The screen in the fitness view:
    - `mark_day` selects the week, and a day before the first Monday
      clears the selection.
    - Clicking a span (calling its `on_click`) marks its day.
    - Left and Right clear the mark, and so does toggling F.
    - The extremes line is hidden without thresholds, and in other views.
  - The screen in the year-to-date view:
    - `mark_day` selects the month, past today too.
    - The legend at the mark has every year's value and the date.
  - In the curve view, `x_label` is empty, so there is no hover.

## Review notes

1. **Bug**: on the year-to-date lines, the x past the shown year's last day
   maps to the next year. `x_count` is the longest line, and an earlier leap
   year (2024 against 2026) has 366 values, so hovering the right edge gives
   x = 365. `mark_day()` (`Summaries.cpp`, `day_of_year(view.year, x)`) then
   gives 1 Jan of the next year: the legend's date is "Thu 1 Jan" and the
   table selects January instead of December. `x_label` has the same
   problem. Fix: clamp x to the shown year's days in `mark_day` and the
   label, or have `x_under` stop there. Test
   `test_year_to_date_mark_in_a_leap_year_before` fails on this.
   *Resolved*: `mark_day()` keeps the mark within the shown year's days,
   which covers hovering too, and so the label. At the right edge the
   legend shows each line's value on the shown year's last day of the
   year; 2024's line still draws all 366 days. The test now also checks
   the mark and the legend's date.
2. Everything else in Version 1 scope checks out: x_under clamping, legend,
   extremes (first of ties), week/month selection, mark kept through
   `refresh_in_place()` and cleared by `refresh()`, no hover on curves.
   LineChart, LinkLine and Summaries tests cover the Test plan.

