# Summary screens in the menu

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

The totals screen has four views (the bars, year to date, fitness, and
best power or pace) but you only get to them by key: Ctrl+T, then G, F
or P, which only work on the totals screen. The hamburger menu
(`specs/61-top-bar.md`) has Gear and Quit. With the summary views in the
menu, you can go straight to, say, fitness from the activity screen with
the mouse, and see from the menu which views there are.

## Feature

### What there is now

- The menu is a `PopupMenu` under the hamburger, with **Gear**
  (`st-gear-list`, which toggles the Gear screen) and **Quit**
  (`st-quit`).
- Ctrl+T (`st-summaries`) toggles the totals screen. Opening it resets
  it to the bars by week, for the sport of the activity on display
  (running otherwise), this year.
- On the totals screen, G, F and P (`st-summaries-graph`, `-fitness`,
  `-curve`) toggle between the bars and year to date, fitness, and the
  best power (cycling) or pace (running) curve. They are `.when(on_summaries)`,
  so they do nothing elsewhere.
- `MenuItem` has a title, `enabled` and an action: no separators,
  submenus or check marks.

### The menu

```
Activities
Totals
Year to date
Fitness
Best power
Best pace
Gear
Quit
```

One item per screen or view, so the menu shows what there is.

- **The items go to their screen or view; they don't toggle** as the
  keys do. Choosing Fitness while fitness is shown leaves it shown. In a
  menu, an item named "Fitness" that sometimes shows the bars would
  surprise you. G, F, P and Ctrl+T keep toggling as they do now.
- **Activities** goes to the activity screen, from the totals or Gear.
  As the Gear item no longer toggles, the mouse needs it to get back.
  Esc does the same from the keyboard.
- **Totals** goes to the bars, **Year to date**, **Fitness**, **Best
  power** and **Best pace** to their views.
- **Best power and Best pace are separate items**, not one "Best power
  or pace" as P is. From the activity screen you couldn't tell which of
  the two you'd get. Best power sets the sport to cycling, Best pace to
  running, as C and R would.
- **Gear** goes to the Gear screen, and Quit is as before.

### What a view opens with

- **From the activity screen or Gear**, the totals open as Ctrl+T opens
  them: the sport of the activity on display (running otherwise), this
  year. Then the view chosen is shown.
- **From the totals screen**, the sport and year stay and only the view
  changes, as with G, F and P. Starting over would lose where you were.
  Like those keys, changing the view leaves a drill-down: Totals from a
  month's weeks goes to the top of the bars.

### Greyed items

An item is disabled (greyed, as `PopupMenu` draws a `MenuItem` with
`enabled` false) when choosing it would change nothing, so the menu
shows where you are:

- Activities on the activity screen, Gear on the Gear screen.
- On the totals screen, the item of the view shown, except **Totals
  while drilled down** into a period: it still goes up to the top of the
  bars then, and a greyed item should never be one that would do
  something.
- Best power while the power curve is shown, and Best pace while the
  pace curve is shown. Best pace stays enabled on the power curve, as it
  switches to running.
- Quit is always enabled.

The menu is built when the hamburger is clicked, so the items' states
are those of that moment.

### The command palette

The menu's items are commands with palette titles, without keys, and
work on every screen, not only on the totals screen as G, F and P do:

| Item         | Palette title          |
|--------------|------------------------|
| Activities   | Show the activity      |
| Totals       | Show totals            |
| Year to date | Show year to date      |
| Fitness      | Show fitness           |
| Best power   | Show best power        |
| Best pace    | Show best pace         |
| Gear         | Gear: list (as now)    |

From the activity screen, fitness is then one palette command away
rather than Ctrl+T and then F. The toggling "Totals: show …" commands
stay as they are, with their keys. A palette command for what's already
on screen does nothing.

`st-gear-list` ("Gear: list") has no key and is run only from the menu
and the palette, so it changes from toggling to going to the Gear
screen, rather than getting a second command next to it.

### README

The README's description of the menu lists the new items, and says that
they go to their view, where the keys toggle.

### Version 1 scope

In: the menu's new items, going rather than toggling, the greyed item
for what's on screen, and the palette commands.

*(Deferred)*:

- Separators between groups of items (Activities; the totals' views;
  Gear and Quit). `PopupMenu` has none.
- Keys for the new commands. Ctrl+T and then G, F or P is short
  already.

## Open questions

None.

## Architecture

### TopBar builds its menu on a click

`TopBar::menu` changes from a `std::vector<MenuItem>` to a
`std::function<std::vector<MenuItem>()>`, called when the button is
clicked, so the items are greyed by the state of that moment. No menu
function, or an empty menu, opens nothing, as an empty vector does now.

### SummariesScreen goes to a view

Next to the toggles, in `src/App/widget/Summaries.h`:

- `void go_to(Graph graph, std::optional<VolumeSport> sport = { })`:
  shows `graph`, on `sport` if given (Best power and Best pace). Bars
  while drilled down backs up to the top as Backspace would, one level
  at a time with `up()`, so the year stays and the period drilled into is
  selected. Going to the curve from another graph sets the window to end
  today, as P does; from the other sport's curve, the window stays, as
  with R and C. Going to what is shown does nothing.
- `[[nodiscard]] bool shows(Graph graph, std::optional<VolumeSport> sport = { }) const`:
  whether `go_to()` with these would change nothing: the graph is
  shown, on that sport if given, and for the bars, not drilled down
  (`trail` is empty). This is the greying, apart from the screen.

### Commands and the menu, in SweatTrails

- `cmd_summaries`'s opening half becomes `open_summaries(sweattrails,
  sport)`, used by Ctrl+T and by the new commands when the totals aren't
  on screen. Best power and Best pace open on their sport.
- New tasks, titled, without keys and without `.when()`:
  `st-show-activity`, `st-show-totals`, `st-show-year-to-date`,
  `st-show-fitness`, `st-show-power`, `st-show-pace`. Each is a short
  handler calling `show_summary(sweattrails, graph, sport)`, which opens
  the totals if needed and then `go_to()`s.
- `st-gear-list` no longer toggles: on the Gear screen it does nothing.
- `menu_items(sweattrails)`, next to the commands, builds the eight items; each one's
  `enabled` is `!showing_activity()`, `!showing_gear()`, or
  `!(showing_summaries() && summaries_screen->shows(...))`. The actions
  submit the tasks above.

No new files, types or dependencies.

## Test plan

- `TopBarTest`: the menu function is called on a click, not before; a
  bar without one opens nothing on a click.
- `SummariesScreenTest`:
  - `go_to()` each graph from the bars, and from another graph: shown,
    sport and year kept.
  - `go_to(Graph::Bars)` drilled down from year to month to weeks: back
    at the top period (by year), same year, the period drilled into
    selected; then `shows(Bars)`.
  - `go_to(Curve, Running)` from the power curve: the pace curve, with
    the window where it was, as R would.
  - `shows()`: the graph shown, false for others, false for Bars while
    drilled down, false for the curve on the other sport.
  - `go_to()` what's shown leaves the view as it is (curve end not reset
    after stepping back with Left).
- The SweatTrails wiring (menu items, commands from other screens) has no
  window-free test harness; checked by running the app: each item from
  each screen, the greyed items, and the palette titles.

## Review notes

1. (Missing test, added) `shows()` had no test of its own: the sport
   argument, the curve on the other sport, drilled-down bars, and
   `go_to()` another graph while drilled down clearing the trail. Added
   `test_shows`.
2. (Missing test, added) Totals while drilled down after Left or Right
   moved the year: backs up with the year kept. Added
   `test_go_to_the_top_after_stepping`.
3. (Suggestion) The SweatTrails wiring (`menu_items` greying,
   `show_summary` from Gear or the activity, `st-gear-list` not
   toggling) is untested, as the spec says. I read it against the spec
   and found no discrepancy: the greyed states, the sport for Best power
   and Best pace, and opening as Ctrl+T does all match.

No bugs found. The full test run passes.
