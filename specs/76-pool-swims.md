# Pool swims

Status: In review

## Goal

Jan can look at a pool swim as at a ride or a run: how fast
each length was, how the intervals went, where the rests were, and how
efficient the strokes were. Today a pool swim shows its totals and little
else, because what the watch knows about a pool swim is in its **lengths**,
and SweatTrails doesn't read them.

## Feature

### What there is now

- **Three kinds of pool swim files** are in Jan's store (sport 5 swimming,
  sub-sport 17 lap swimming):
  - **Forerunner 910XT, 2012–2017** (Garmin, product 1328). A `record`
    per length with the distance so far and the length's speed, but **no
    timestamp**. Since the fix of 2026-12-10, records that can't be read
    are left out (on `main`, a4aa18b), so these load as stubs
    (`Activity::is_stub()`): totals and laps, no graphs. Before it they didn't load at all. Two of them
    (2012-03-21, 2015-02) also have a second, "generic" session after the
    swim, the watch recording on with GPS, and load as two legs.
  - **Garmin product 2691, late 2017–2021**, most of them: 136 of the
    139 pool swims from 2016 on are from 2017–2021. A **timed** `record`
    per active length, with the distance so far, the length's speed and
    stroke cadence; none for a rest. These load, and already show a speed
    graph in km/h, a point per length.
  - **Newer Garmins, 2025** (product 4315, 6 swims). A `record` every second
    with the **heart rate only**: no distance, no speed. They load, and
    show a heart rate graph and nothing else per second. Their laps
    include the rests: the 2025-07-22 swim has 40 laps.
- **All three have `length` messages** (FIT message 101), which SweatTrails
  skips. Per length: the start time, elapsed and timer time, total
  strokes, average speed, stroke type (freestyle, backstroke,
  breaststroke, butterfly, drill, mixed), average stroke cadence, and the
  length type: **active**, or **idle** for a rest. The 2025 swim has 108
  lengths, 22 of them rests.
- **The pool length** is in the session (`pool_length`, field 44, and
  `pool_length_unit`, field 46), which isn't read yet. The 2012 swims are
  in a 20 m pool, the 2025 one in a 25 yd pool (22.86 m: its laps are
  multiples of it).
- **Laps** in a pool swim are the watch's intervals: the lengths swum
  between two presses of the lap button, or between rests.
- The app is metric throughout: km, km/h, min/km. There is no units
  setting.
- Open water swims have GPS records with timestamps and already work as
  any other activity. They're not part of this spec.

### Lengths

- A pool swim's **lengths** are read from its `length` messages, in the
  order they come, on every load (Jan, 2026-12-18: so that the summaries have the moving time without the rests). Each has its start, its duration, the
  distance (the pool length), active or rest, its stroke type, strokes and
  stroke rate when the watch wrote them.
- A length's **pace** is its time per 100 m, as swimmers count it:
  "1:52 /100m". A 25 yd pool's lengths are 22.86 m, and their pace is per
  100 m like any other: the app is metric throughout, and /100yd is
  deferred.

### Records made from the lengths

The graph's x is the *record*, not the time (`GraphData.h`): every
record is the same width, and a pause between two records takes no room.
Laps, ranges, zoom and the hover legend are record indices too. So the
product 2691's swims, a record per length, now draw every length the same
width whatever it took, and their rests take no room; the 910XT's have no
timed records at all.

- On a deep load, a pool swim gets **a record per second made from its
  lengths**, from the first length's start to the last one's end:
  - over an active length: its distance, going up through the length
    from the distance before it; the length's average speed; and its
    stroke rate as the cadence;
  - over a rest: a record without a speed, which breaks the line.
  - Heart rate comes from the file's own record at that second, where
    there is one (the 2025 swims).
- The file's own records are left out: the 2691's are the same data, a
  point per length; the 910XT's have no time; the 2025's only add the
  heart rate, which is taken over.
- One rule for all three kinds of file, and the graph, laps, ranges and
  zoom work as they do, with a length as wide as it took and a rest as a
  gap. Nothing is written back to the FIT file.
- A rest isn't moving time: the moving time of the activity, a lap or a
  range leaves the rests out.
- Rejected: a graph whose x is time, for swims alone. It means a second
  x-axis through the graph, its ticks, zoom and ranges, for one sport.

### On the activity screen

- **The graph** shows a **pace per 100 m** line made from the lengths: a
  step per length, each as wide as the length took, with a gap for a
  rest. This replaces the speed line. The heart rate line stays where
  the records have one, and the stroke rate is the cadence line.
- The pace line's scale is its own: in /100m, "Pace 1:38–2:45 /100m",
  going no slower than **4:00 /100m**. The running Pace's
  `SlowestGraphPace`, 20:00 min/km, is 2:00 /100m, about an easy swim:
  half of a swim would sit on the bottom edge. The hover legend has the
  length's pace, "Pace 1:52 /100m", and "Pace –" in a rest.
- **The laps table** for a pool swim has the swimmer's columns: lengths,
  distance, time, pace /100m, strokes per length, and SWOLF (a length's
  seconds plus its strokes, averaged; lower is better).
- The laps are **the watch's, as they are**. A lap that's all rest is a
  row "Rest", with only its time: the 2025 watch makes each rest a lap
  of its own (40 laps on 2025-07-22, 22 of them rests). A rest inside a
  lap, as the 910XT has them, counts towards the lap's time, but not its
  moving time, pace or SWOLF. Splitting the 910XT's laps around their
  rests would make up laps the watch didn't make.
- **Laps the user makes** (spec [26](26-after-the-fact-laps.md)) aren't offered on a pool swim:
  a lap cutting through a length makes lengths, strokes per length and
  SWOLF meaningless, and the watch's intervals are what a swimmer wants.
- **The data fields** for the activity and a selected lap: distance,
  moving time (rests left out), pace /100m, pool length, lengths, average
  strokes per length, SWOLF, and the main stroke when it isn't all
  freestyle.
- **The two 910XT swims with a second session** (2012-03-21, 2015-02),
  the watch recording on with GPS after the swim, stay two legs. The
  swim leg gets its records from the lengths like any other pool swim,
  and the other leg keeps its own; the legs share
  `Activity::records`, so the swim's go in by time before the other
  leg's. A rule to drop the second session for two files isn't worth it.
- The 910XT swims stop being **stubs**: their lengths give them a graph.
  (Stubs are about files without records, spec [50](50-stub-activities.md): a pool swim isn't one,
  and nothing should try to replace it.)

### Version 1 scope

In: reading lengths and the pool length; the pace graph; the swim laps
table; the swim data fields; for all three kinds of file, from the
lengths, so that they look the same whichever watch recorded them.

Deferred:

- *(deferred)* A table of every length, e.g. when a lap is opened.
- *(deferred)* Colouring lengths by stroke type in the graph.
- *(deferred)* Swim fitness: critical swim speed, swim TSS (spec
  [29](29-fitness.md)).
- *(deferred)* Pool swims in comparisons and in the "through and along"
  place search, which need a track.
- *(deferred)* Showing a yard pool's pace per 100 yd.
- *(deferred)* Laps the user makes on a pool swim, snapped to the
  lengths.

## Open questions

None.

## Architecture

What the files have, checked in the store (2012-03-21 910XT, 2019-01-08
product 2691, 2025-07-22 product 4315): every `length` has its start
time, elapsed and timer time, `length_type` (0 idle, 1 active), and
for an active one total strokes, average speed, stroke and cadence. The
910XT's have no timestamp, and the starts are whole seconds while the
times have milliseconds: a length's start plus its time runs a fraction
into the next one's. Some active lengths have 0 strokes (kick, drill).
There are seconds between lengths with no length at all, where the
timer was paused.

### Reading (`fit/Profile`)

- `FIT::length`, made with `make_from_rec` like `lap`: `start_time`
  (2), `total_elapsed_time` (3), `total_timer_time` (4), `total_strokes`
  (5), `avg_speed` (6), `swim_stroke` (7), `avg_swimming_cadence` (9),
  `length_type` (12). The timestamp isn't read: the 910XT has none.
- Two X-macro enums, `swim_stroke` (freestyle, backstroke, breaststroke,
  butterfly, drill, mixed, im) and `length_type` (idle, active).
- `session` gets `pool_length` (44, in m, scale 100). The unit (46) isn't
  read: it only says how to show it, and /100yd is deferred.

### Lengths (`storage/Swim.h`, new)

- `Length`: `start`, `duration` (the timer time, in s), `distance` (the
  pool length), `active`, and `stroke`, `strokes`, `speed`,
  `stroke_rate` where the watch wrote them.
- `Activity` gets `lengths`, read on every load, also a month's shallow
  one, so that the month list and the summaries have the moving time
  without the rests too; and `pool_length`, the session's; `Leg` gets `pool_length` too. Without a pool length in the
  session, it's the session's distance over its active lengths.
- `Activity::is_pool_swim()`: sport swimming, sub-sport lap swimming, and
  lengths. On a multisport activity's swim leg tab, `leg_activity()`
  gives it the leg's sport, so it is one; the whole isn't.
- `swim_records(lengths, file_records, from, to)`: the records of
  [from, to), a pool swim session, made from the lengths, a record a
  second from the first length's start to the last one's end. A second
  belongs to the last length started at or before it, if it's within
  that length's time, rounded up. Over an active length: distance
  interpolated through it, the length's speed, its stroke rate as
  cadence. Over a rest, or a second between lengths: the distance so
  far, and no speed and no cadence. Heart rate from a file record at
  that second. File records in [from, to) are left out, the others
  kept, all in time order: the 910XT's second session keeps its GPS
  records.
- `SwimStats`, in `Segment` as `std::optional<SwimStats> swim`: lengths
  (active ones), distance, moving time, strokes per length, SWOLF, main
  stroke and whether all of it is freestyle. `swim_stats(lengths, from,
  to)` makes it: a length is the segment's if it starts in [from, to);
  the moving time is the active lengths' time within [from, to), so
  that a range through half a length counts half of it. Strokes per
  length and SWOLF leave out lengths with no strokes, the kick and
  drill lengths, where they'd mean nothing.
- `Activity::load_fit_file()`, at any depth, gives each pool swim leg
  `swim` and takes its moving time as the leg's, before `take_legs()`
  makes the activity's segment from the legs: the session's timer time
  counts the rests (the 2025 watch's does).
- `Activity::analyze()`, for a pool swim on a deep load, first replaces
  `records` with `swim_records()` over the swim legs, then, as now,
  finds the laps' records by time. Each lap gets `swim` and its moving
  time, as the legs did. `range_segment()` does the same for a range.
- A lap that's all rest, without active lengths, gets the title
  "Rest", so that the table and the line under the title name it, as
  they name a leg.
- The user's laps in the sidecar are ignored on a pool swim, and the
  lap keys (Ctrl+L, split, device laps) say "Not on a pool swim: its
  laps are the watch's." in `activity_for_lap_keys()`.

### On the screen (`widget/GraphData`, `widget/DataFields`, `widget/Activity`)

- `GraphValue::SwimPace`: the speed, unsmoothed, so that each length is
  a step; none without a speed, which is a rest. Its scale goes from
  the fastest to the slowest, but none slower than `SlowestSwimPace`,
  240 s/100m. Legend "Pace 1:38–2:45 /100m"; hover "Pace 1:52 /100m",
  or "Pace –" in a rest. `format_swim_pace()` and `swim_pace()` next to
  `format_pace()`.
- `render_lines()` draws `SwimPace` in place of speed, and, for a pool
  swim, the cadence: today's graph draws no cadence line outside a
  comparison.
- `data_fields()` for a segment with `swim`: Elapsed Time, Avg Pace
  /100m, Pool Length, Lengths, Strokes/Length, SWOLF, Stroke when it
  isn't all freestyle, then HR. Distance and moving time stay in the
  line under the title, as for every sport.
- `lap_table()` for a pool swim: Lap, Lengths, Distance, Time (elapsed),
  Pace, Str/Len, SWOLF, and Avg HR if there's heart rate. Rest rows are
  "Rest" with only the time; the others are numbered among themselves.
  `lap_summary()` numbers them the same way: "Lap 3 of 18".

## Test plan

- `SwimTest` (new), on `Length`s made by hand: `swim_records()` for
  active lengths, a rest, a gap between lengths, a start plus time that
  runs into the next length, heart rate taken from file records, file
  records outside [from, to) kept in order; `swim_stats()` for lengths,
  distance, moving time clipped to a range, strokes per length and
  SWOLF without the 0-stroke lengths, main stroke.
- `ActivityLoadTest`: a pool swim built with `FITBuilder`, with
  `length` messages and a session pool length: lengths read, records
  made from them, not a stub, moving time without the rests, a rest lap
  titled "Rest", a range's moving time, the user's laps ignored. A
  910XT-like file, records without timestamps: not a stub. Two sessions,
  a swim and a GPS leg: the GPS records kept after the swim's.
- `GraphDataTest`: `SwimPace` series with gaps, its scale and the 4:00
  floor, legend range and hover values.
- `DataFieldsTest`: the swim fields, the stroke only when not all
  freestyle, the swim lap table with a rest row and its numbering,
  `lap_summary()` of a rest and of an interval.

## Review notes

1. **Bug: a length is counted in two laps when a lap's end is after the
   next lap's start.** `Activity::analyze()` (Activity.cpp, the
   `swim_stats(lengths, lap.segment.start_time, lap.segment.end_time)`
   call) uses the lap's `end_time()`, its timestamp, but the records are
   cut at the next lap's start. On the 2019-01-08 swim (product 2691) the
   laps' timestamps run 1 s into the next lap: lap 1 is 0..267, lap 2
   starts at 266, so the length starting at 266 is in both. The laps'
   lengths add up to 53, the swim has 50; two laps show "1 length, moving
   1 s". Fix: end a lap's lengths at the next lap's start (the last lap's
   at the activity's end), as the records are. Test
   `test_laps_dont_share_lengths` in `PoolSwimTest.cpp` fails (5 lengths
   in 3 laps, expected 3). The same applies to `take_lengths()` for legs
   if two sessions overlap by a second.
2. Suggestion: `range_segment()` for a range of the whole swim, first to
   last record, counts the moving time up to the last record's second, so
   it is 1 s short (59 s for 60 s of lengths), and a length starting in
   the last second isn't counted. Consistent with how the elapsed time of
   a range is taken, so only worth fixing if it shows.
3. Suggestion: `swim_records()` gives speed 0 to an active length with a
   0 duration and no speed; a 0 speed reaches the pace graph as an
   infinite pace (the 4:00 floor catches the scale, but the line goes to
   the bottom, and the hover says "Pace –"). Leaving the speed out would
   be a gap, like a rest. Not seen in real files.
4. Checked against the real files, no problem: the 910XT file loads as
   two legs (91 active lengths of 97 on the swim leg, 20 m pool, 3315
   records, the GPS records after them), the 2019 swim as a pool swim with
   1522 records, the 2025 swim with 108 lengths, 40 laps, 20 of them
   "Rest", 88 active lengths, moving 2822 s of 3167 s.

How the findings were resolved (Developer, with Jan):

1. Fixed: a lap's lengths end at the next lap's start, and a leg's at
   the next leg's, as their records do. The 2019-01-08 swim's laps add
   up to its 50 lengths, 5 of its 10 laps rests.
2. Left as it is: a range's moving time ends where its elapsed time
   does.
3. Can't happen: a length without a time has no records, since it ends
   in the second it starts, so the 0 speed was never given. The line now
   says so, and `test_speed_without_the_watchs` pins it.
