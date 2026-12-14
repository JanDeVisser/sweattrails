# Weekly plan

Status: Done

<!--
Status is one of:
- Draft: the Analyst and Jan are working on it.
- Ready: no open questions left; the Developer can start.
- In progress: the Developer is working on it, on branch <branch>.
- In review: the Reviewer is reviewing the branch.
- Done: merged into main.
-->

## Goal

Jan asks Claude for a training plan for the week, Monday to Sunday, and
sees it in one line per day. Claude bases it on what Jan writes in
`PLAN.md` (upcoming races, injuries, special requests, how Jan likes a
week set up) and on Jan's current fitness and recent training, which the
app already knows. Once made, the week's plan is kept, so asking again
shows it rather than asking Claude again.

## Feature

### What there is now

- **Asking Claude** (specs 72, 74, `src/App/Claude.h`): one request with
  structured output, as a job, with an API key or `ant`'s login. The
  model is `claude-haiku-5-5` by default, `"anthropic": { "model" }` in
  the settings, and the time limit 30 s. Both are chosen for a small
  task: turning a question into a search.
- **Spec 72 sends nothing about the activities to Claude**, on purpose.
  This feature is the first to send Jan's training data. That's its
  point, and it only happens when Jan asks for a plan, but the README
  has to say what is sent.
- **Thresholds** (`storage/Thresholds.h`, the settings' `thresholds`):
  FTP, and LTHR for running and for cycling, dated. There's **no
  threshold pace** in the settings, for running or swimming.
- **Computed by the app**: CTL, ATL, TSB and the ramp rate
  (`storage/Fitness.h`, spec 29); CP and W' over 90 days (spec 34);
  critical speed (as a pace) and D' over 90 days (spec 35). Critical
  pace is close to a threshold pace, so it stands in for one.
- **The summaries** have, per activity (per leg): start, sport and
  sub-sport, distance, moving time, ascent, NP, HR load and the title.
  **No average HR or average power**: only NP, and the HR load from
  which an hrTSS comes. An average pace or speed follows from distance
  and moving time.
- **Settings** are read from `settings.json` in the user's config
  directory (`user_config_dir`), on top of the system's. `PLAN.md` sits
  next to the user's.
- **Modals**: `Modal` and `ListBox` (`src/Lib/Widget/Modal.h`); the
  search results (`widget/SearchResults.*`) are a `ListBox` of rows.

### Asking for the plan

- A task, `st-weekly-plan`, "Weekly plan", on **Ctrl+P** (P for plan;
  only Ctrl+Shift+P, the palette off macOS, was taken), in the command
  palette and the ☰ menu. It doesn't open while a modal is open.
- **Without `PLAN.md`** Claude is asked anyway, and the modal has a line
  under the days: "No PLAN.md: put your races, injuries and how you like
  your week in <path>". A plan without it is still useful, and the line
  says how to make it better.
- **The week** it opens on is the one, Monday to Sunday, that today is
  in.
- **If the week has a plan**, it shows at once, without asking Claude.
- **If not**, the status bar says "Asking Claude for a plan…" and the app
  keeps working; the plan shows in the modal when it arrives. Errors are
  as for Ctrl+F (no login, unreachable, an answer that can't be read),
  in a message box.

### Model and time

- A plan takes more thought than turning a question into a search, so it
  has a model of its own: `claude-sonnet-5-5` by default, and the
  setting `"anthropic": { "plan_model": "..." }`. The search keeps
  `model` and Haiku.
- The time limit is 120 s, not the search's 30: a plan is a longer
  answer from a slower model.

### Other weeks

- **Left and Right** in the modal go a week back or forward: back as far
  as the earliest saved plan, forward to next week, not further. This
  covers Sunday evening, when next week's plan is the one wanted, and
  looking back at earlier plans.
- A week without a plan shows its heading and "No plan for this week".
  For this week and next, it adds "R asks Claude for one". Plans aren't
  made for weeks gone.

### Asking again

- **R** in the modal asks Claude again for the week on display, after an
  injury mid-week or a change to `PLAN.md`. Only for this week and next.
- For **this week**, the days gone keep the plan they had; the new plan
  replaces today on. Claude is told the old plan as well as what was
  done, so that the new one follows on from it.
- For **next week**, the whole plan is replaced.
- While Claude is asked, the modal stays open with the old plan, and the
  status bar says "Asking Claude for a plan…".

### What Claude is told

- **Today's date and the week's dates.**
- **`PLAN.md`**, as it is. Free text, Jan's to write.
- **Thresholds and fitness**, as of today: FTP, LTHR running and
  cycling, CTL, ATL, TSB, ramp rate, CP and W', critical pace and D'.
  Each is left out when the app doesn't have it.
- **Recent training**:
  - Per sport, per week, for the last 6 weeks: count, distance, moving
    time, TSS.
  - Each activity of the last 14 days: date, sport, title, distance,
    moving time, average pace or speed, NP, TSS, ascent.
  - No average HR: the summaries don't have it, and adding it means
    rebuilding them. HR is in the TSS already, as hrTSS where there's no
    power. Can be added later if Claude's plans miss it.
- **The days of this week already gone**, with what was done on them, so
  that a plan made on a Wednesday plans from Wednesday on and knows what
  Monday and Tuesday held. When asking again, the plan there was.

### The plan

Claude answers with structured output:

```json
{ "week": "2026-12-14",
  "days": [
    { "date": "2026-12-14", "sport": "rest", "plan": "Rest day" },
    { "date": "2026-12-15", "sport": "running",
      "plan": "8 km easy, Z2, 5:30–5:45/km, 6 × 20 s strides" },
    ...
  ],
  "notes": "Recovery week before the Boxing Day 10 km: volume down 30%." }
```

- Seven days, Monday to Sunday. A day can have more than one session, a
  swim in the morning and a run at night: the day's `plan` is then the
  sessions joined with " · ", and `sport` the first's. Claude is asked
  to keep a day's line short.
- **`notes`**: a line or two on the week as a whole, why it's set up this
  way.

### The modal

- A box in the middle of the window, as the search results are, headed
  "Week of 14 Dec 2026".
- **One row per day**: the day ("Mon 14"), the sport's icon, and the
  plan's line. Today's row is marked. A line too long for the box
  **wraps** onto more lines, under the plan's column: it isn't cut,
  since the line is all there is of the plan.
- Claude's notes under the days.
- **Left / Right** go to other weeks, **R** asks again (see above).
- **Escape** closes it.

### Keeping the plan

- Each week's plan is saved as JSON, Claude's answer as it came, in
  `plans/<monday>.json` (`plans/2026-12-14.json`) in the user's config
  directory, next to `settings.json` and `PLAN.md`. They're Jan's
  history, not a cache, and the backups (spec 71) take the config
  directory.
- Showing the plan reads the file; asking Claude writes it.

### README

A section on the weekly plan: `PLAN.md`, where it goes and what to put
in it, and exactly what is sent to Claude.

### Version 1 scope

In: asking for this week's or next week's plan, asking again, what
Claude is told, the modal with Left and Right through the weeks, keeping
the plans.

*(Deferred)*, each a spec of its own:

- **Zwift workouts**: a `.zwo` file for each ride (and run) with
  intervals, written to Zwift's `Workouts/<id>` folder, so they show in
  Zwift's workout list. Needs Claude to give the sessions as steps
  (warm-up, intervals at % FTP, cool-down) rather than a line of text.
- **Garmin workouts**: a structured workout sent to Garmin Connect, and
  from there to the watch. Garmin's Personal API (spec 07) is for
  downloading; sending workouts is Garmin's Training API, which needs a
  separate approval from Garmin, if it's offered to a personal app at
  all. To be looked into before it's specced. Writing a workout `.fit`
  file to copy to the watch by hand is a cheaper alternative.
- A day's detail: Enter on a day to see the whole session.
- Comparing the plan with what was done.

## Open questions

None.

## Architecture

Four parts, each testable on its own: the plan and its files, what the
app knows about Jan's training, the question to Claude, and the modal.
Everything but the modal's drawing and the thread is plain functions.

### Shared with the search

- **JSON schema helpers** move out of `Search.cpp`'s anonymous namespace
  into `src/Lib/Base/JSONSchema.h`: `string_schema()`, `nullable()`,
  `number_schema()`, `enum_schema()`, `object_schema()`, plus
  `array_schema()`. The search and the plan both build schemas with them.
- **`Claude.h`** gets the generic half of a request, which
  `search_request()` and `parse_search_answer()` are rebuilt on:
  - `ClaudeCall { model, system, message, schema, effort, max_tokens,
    timeout }` and `claude_request(ClaudeAuth, ClaudeCall)`.
  - `claude_answer(response) -> expected<ClaudeAnswer, AskError>`: the
    status, `stop_reason`, the text block, as written and parsed as
    JSON. What's in it is left to the caller: `decode_answer<T>()` turns
    it into a T, and a JSON it can't decode into an Unreadable error
    with Claude's text, for the log.
  - `ClaudeSettings::plan_model`, default `DefaultPlanModel` =
    `claude-sonnet-5-5`, from `"anthropic": { "plan_model" }`.
  - `no_login_message(what, ant_said)`: "Asking for activities needs…"
    becomes "<what> needs…", so the plan says "A weekly plan needs…".
  - `ask_claude()`'s auth-then-fetch-then-401-hint moves into a generic
    `ask_claude_json(fetch, run, settings, make_call)`, used by both.

### The plan: `storage/Plan.h`

- `PlanDay { date, sport, plan }`, `WeekPlan { monday, days (7), notes }`.
- `PlanSports`: the sports Claude may give, an X-macro: rest, running,
  cycling, swimming, strength, walking, hiking, other. `plan_schema()`
  uses it as an enum.
- `decode_plan(JSONValue) -> expected<WeekPlan, LibCError>`: seven days,
  Monday to Sunday. The dates are the week's own, whatever Claude wrote
  in them, so that a date off by one doesn't lose a plan. Fewer or more
  than seven days is an error. `encode_plan()` writes the same format.
- Files: `plans_dir(config_dir)`, `plan_file(dir, monday)`,
  `read_plan(dir, monday) -> optional<WeekPlan>` (none if missing or
  unreadable, which is logged), `write_plan(dir, plan)` (atomically,
  making the directory), `earliest_plan(dir) -> optional<monday>` from
  the file names.
- `merge_plan(old, answer, today)`: for this week, the old plan's days
  before today, the answer's from today on; the answer's notes.
- Weeks: `monday_of(day)`, and `week_heading(monday)` "Week of 14 Dec
  2026".

The saved file is the merged plan, in Claude's format: for a first ask,
that's Claude's answer as it came (apart from the dates).

### What Claude is told: `storage/Training.h`

`training_snapshot(summaries, thresholds, today) -> TrainingSnapshot`,
all from what the app has, each figure optional:

- `ftp`, `lthr_running`, `lthr_cycling` from `thresholds_on(today)`.
- `ctl`, `atl`, `tsb`, `ramp` from `fitness_days(..., today)`'s last day.
- `CriticalPower` over `best_curve()` and `CriticalSpeed` over
  `best_pace_curve()`, 90 days to today, as the summaries screen does.
- `weeks`: for each of the 6 weeks before this one, per sport
  (`sport_name()`, so treadmill runs are running), count, distance,
  moving time, TSS.
- `recent`: each activity (leg) of the last 14 days, today included:
  day, sport, title, distance, moving time, NP, TSS, ascent. The average
  pace or speed is worked out from distance and moving time in the
  text.

`snapshot_text(TrainingSnapshot)` turns it into the plain text Claude
reads, in km, h:mm, min/km for runs and walks, min/100 m for swims,
km/h for the rest.

### Asking: `src/App/WeeklyPlan.h`

- `PlanQuestion { today, monday, plan_md (optional), snapshot,
  old_plan (optional) }`.
- `plan_system_prompt()` and `plan_message(question)`: the dates, the
  week's days gone, `PLAN.md` as it is, the snapshot, and when asking
  again, the plan there was. Claude is told to give the days gone what
  was done on them, to plan from today on, and to keep each day's line
  short, joining sessions with " · ".
- `plan_call(settings, question)`: `plan_model`, effort medium,
  `PlanTimeout` = 120 s, `max_tokens` 16000.
- `ask_for_plan(fetch, run, settings, question) ->
  expected<WeekPlan, AskError>`.

### The modal: `widget/WeekPlan.h`

`PlanBox : public Modal`, in the app. It has the plans' directory, the
week on show, today, and callbacks to ask again; `show_week(monday)`
reads the file.

- Pure and tested: `plan_lines(plan, today) -> vector<PlanLine>` (the
  day "Mon 14", the sport's icon file or none for rest, the plan's text,
  whether it's today), `plan_hint(monday, today, asking)`, `can_go_back`
  / `can_go_forward`, and `layout_plan(lines, notes, width, measure)`,
  which wraps each plan under its column with `wrap_words()` and gives
  each row's height in lines.
- `process_key()`: Left, Right, R, Escape. `draw()` only draws the
  layout.
- `plan_sport_icon(sport)` maps the plan's sports to the existing
  icons; rest has none, strength and other the generic one.

I looked for a Widget library piece. `InfoBox` is close (title, rows,
hint, Esc), but it has no icon column and doesn't wrap, and giving it
both would change the info and weather boxes. `wrap_words()` is already
in Base. So the box stays in the app; if a second box wants wrapping
rows with an icon, that's when to lift it into `InfoBox`.

### The app

- `st-weekly-plan` on Ctrl+P, in the palette and the ☰ menu, not under
  a modal: `cmd_weekly_plan()` opens the box on this week if it has a
  plan, or a plan is on its way, and else `request_plan()` asks.
- A thread of its own, as the search's: `plan_thread`, `planning`, and a
  `PlanAnswered { monday, old_plan, result }` notification. One plan at
  a time: R or Ctrl+P while one is on its way only says so on the status
  line.
- On the UI thread, when the answer comes: merge, write, and show it in
  the open `PlanBox`, or open one on that week. Errors in a message
  box, worded as for Ctrl+F; trying again is R, or Ctrl+P.
- The snapshot is built on the UI thread from `summaries` and
  `storage.thresholds` (milliseconds), `PLAN.md` read there too.

## Test plan

- `JSONSchemaTest`: the helpers' output (moved, so the search's schema
  tests in `ClaudeTest`/`SearchTest` keep checking it too).
- `ClaudeTest` (extended): `plan_model` from the settings and its
  default; `claude_request()` carries model, timeout and schema;
  `no_login_message()` with the plan's wording; the search's tests
  unchanged, as a check on the refactoring.
- `PlanTest`: `decode_plan()` (good, six days, eight, an unknown sport,
  dates overridden, missing notes), `encode_plan()` round trip,
  `merge_plan()` on Monday, mid-week and for next week, the files in a
  temp directory (write, read, earliest, a damaged file), `monday_of()`
  across a year end, `week_heading()`.
- `TrainingTest`: a snapshot from hand-made summaries and thresholds:
  thresholds as of today, the six weeks' totals per sport, the 14 days'
  activities, a leg of a multisport file, what's left out without
  thresholds or power; `snapshot_text()`'s units.
- `WeeklyPlanTest`: `plan_message()` with and without `PLAN.md`, with
  an old plan, the days gone; `ask_for_plan()` with a fake fetch: a
  good answer, a refusal, an HTTP error, a 401 with `ant`.
- `WeekPlanTest` (widget, with `TestApp`): `plan_lines()`, the hint for
  this week, next week, an earlier one and while asking; Left and Right
  stopping at the earliest plan and next week; R only for this week and
  next; `layout_plan()` wrapping with a fake measure.
- By hand: drawing the box (needs fonts), Ctrl+P end to end against
  Claude, the status line while asking.

Not tested automatically: drawing, and Claude's actual plans.

## Review notes

1. **Suggestion** (`SweatTrails.cpp`, `notif_plan_answered`): `merge_plan()` is given `today()` at the time the answer arrives, not the day Claude was asked. A plan asked on a Sunday for this week and answered after midnight merges against Monday's date, and the old plan was read when asked. Put `today` in `PlanAnswered` (or `PlanQuestion`) and use that.
2. **Suggestion** (`SweatTrails.cpp`, `notif_plan_answered`): if the box is open on another week when the answer arrives, `plan_arrived()` saves it silently and nothing shows it. Fine for the spec, but the status line could say "Plan for the week of ... is ready".
3. **Suggestion** (`WeekPlan.cpp`, `no_plan_lines`): while asking, a week without a plan still says "R asks Claude for one". Leave the line out when `asking`, as the hint already does for R.
4. **Suggestion** (`SweatTrails.cpp`, before `notif_plan_answered`): the new function was put between the comment of `notif_weather_arrived` ("Keeps the weather in the sidecar...") and that function, so the weather comment now sits on the plan's. Move it back.
5. **Suggestion** (`SweatTrails.cpp`): `today()` is a fourth copy of `day_of(DateTime::from_timestamp(...))` (lines 1709, 1805, 2635); the others could use it.
6. **Suggestion** (`WeekPlan.cpp`, `resize()`): a box taller than the screen is cut off (`min(height, screen.height)`) with no scrolling, so a long plan on a small window loses the notes and the hint (and Esc is then undiscoverable). Rare; note for later.
7. **Suggestion** (`Plan.cpp`, `earliest_plan`): a range-for over `directory_iterator` can throw on `++`, against "no exceptions". Use the `error_code` overload of `increment()`.

Checked and found right: the merge (days before today from the old plan, only for the old plan's own week); Left/Right bounds (earliest plan or this week, to next week); local-time week and day boundaries (`today()` and `start_day()` both use local time); the snapshot's windows (6 weeks before this one, 14 days from today-13, 90 days from today-89 as `refresh_power()` does); the search after the `Claude.cpp` refactoring (same request body, same errors, same logging, same 401 hint); the planning flag, status line, errors and the box open or closed on arrival; the box's layout and drawing agree between `resize()` and `draw()`; the README matches what is sent.

How they were resolved, with Jan:

1. Fixed: `PlanAnswered` carries `asked_on`, the day Claude was asked, and the merge uses it (e6b1655).
2. Fixed: the status line says "The plan for the week of … is ready: Left and Right go to it", `plan_ready_line()` (3cf91fb).
3. Fixed: `no_plan_lines()` takes `asking`, and the box resizes when asking starts (0306166).
4. Fixed: the comment is back on `notif_weather_arrived` (675ba15).
5. Fixed: one `local_today()` for the plan, the totals, the gear screen and the search (091f864).
6. Skipped: seven rows rarely need scrolling. If it comes up, lift the box's rows into `InfoBox` and scroll there.
7. Fixed: `earliest_plan()` increments with an error code (e6139f3).

Tests added: `PlanTest` (days that aren't objects, merging on a Sunday and for another week's old plan) and `TrainingTest` (the windows' edges, on a Monday and a Sunday). They pass; the full run passes (104 of 104).
