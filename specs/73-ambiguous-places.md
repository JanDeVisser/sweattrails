# Ambiguous places when asking for activities: hotspots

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

Asking for activities (spec 72) near a place whose name is ambiguous
finds the place the user means. Jan asked for runs on "Union St", and
Claude placed it in Aberdeen, where Jan has never been; Jan lives 100 m
from Union St in Kitchener, Ontario. Claude gets nothing about the
user's activities (spec 72's privacy rule), so it can only guess the
best known place by that name.

The fix: the app works out the user's **hotspots**, the areas where
their activities are, and Claude places a name in the first hotspot,
most activities first, that has a place by that name.

Activities that go **through** or **along** a place, not only start
near it, were part of this spec at first. They're in
`75-through-and-along.md` now, to keep this one small.

## Feature

### Hotspots

- A hotspot is an **area of about 10 km** where activities start:
  Kitchener-Waterloo is one, Toronto another. City-sized, so that it
  tells Union St in Kitchener from the one in Aberdeen, without giving
  away more (home, work) than that.
- The app works them out from the summaries' start positions (spec 72),
  when a question is asked: there's nothing to set up, and they follow
  the activities as they come in. A multisport activity counts once,
  not once per leg.
- They're **ordered by the number of activities** in them, most first.
- Only the **top 10** go with a question, and only those with **at
  least 5 activities**: a single holiday ride isn't a hotspot, and the
  prompt stays short. A place visited only a few times falls back to the
  best known place by that name, unless the user names the town.

### Asking

- The question goes to Claude with the hotspots, most activities first:
  each as a rough centre and a radius, without the number of activities.
  The order says enough.
- Claude places a name the question gives in the **first hotspot that
  has a place by that name**: "runs on Union St" is Union St in
  Kitchener, when Kitchener is a hotspot. A name that's in none of them
  is the best known place by that name, as now.
- A name the user qualifies is taken as given: "runs on Union St in
  Aberdeen" is Aberdeen's, hotspot or not.
- The explanation names the place Claude chose, with its town: "Runs on
  Union St, Kitchener". If that's not the one the user meant, they ask
  again with the town.
- Everything else is as in spec 72: Claude gives a point and a radius,
  and the app matches them on the start position.

### Privacy

This changes spec 72's rule that nothing about the activities leaves the
machine. Claude now also gets where the user is active: areas of about
10 km, not activities, routes or times. Jan chose this over the
alternative, Claude listing candidates for a name and the app picking
the one in a hotspot, which sends nothing but fails in exactly Jan's
case: of the hundreds of Union Streets, Claude would hardly list
Kitchener's.

The README and the settings description, which say what's sent to
Anthropic (spec 72), say this too.

Sending them can be turned off in the settings, next to the key and the
model:

```json
"anthropic": { "send_hotspots": false }
```

It's on when it's missing. Off, the question goes without hotspots, and
an ambiguous name is the best known place by that name, as in spec 72.

### Version 1 scope

Hotspots from the start positions, the top 10 with at least 5
activities sent with the question, the `send_hotspots` setting, and the
explanation naming the place chosen. Through and along a place:
`75-through-and-along.md`.

## Open questions

None.

## Architecture

### Hotspots (`storage/Hotspots.{h,cpp}`, new, pure)

```cpp
struct Hotspot {
    Coordinates centre { };  // Rounded to 0.01°, about 1 km
    float64     radius_km { 0 };
    size_t      activities { 0 }; // For the order and the minimum; not sent
};
constexpr float64 HotspotRadius = 5;       // km: an area of about 10 km
constexpr size_t  MinHotspotActivities = 5;
constexpr size_t  MaxHotspots = 10;
std::vector<Hotspot> hotspots(ActivitySummaries const &summaries);
```

- **One start per activity**: the summaries are per leg, so a file's
  first leg with a start position counts, and its other legs don't.
  Summaries without a position (indoors, unreadable) don't count.
- **Cells first**: the starts are binned into cells of 0.01° (about
  1 km), each with its count and the mean of its starts. Jan's ~6,000
  activities are a few hundred cells, which keeps the next step cheap
  enough for the UI thread, when a question is asked.
- **Greedy**: the cell with the most activities within `HotspotRadius`
  of it seeds a hotspot of those cells. Its centre is their weighted
  mean, rounded; its radius the farthest of them from the centre,
  rounded up to whole km. Those cells are taken out, and it repeats
  until there are `MaxHotspots`, or the best has fewer than
  `MinHotspotActivities`. So they come out most activities first, and
  a town split over a cell boundary is still one hotspot.
- Considered: fixed 10 km grid cells (a city on a boundary is split in
  two), and clustering the raw starts (6,000² distances on the UI
  thread).

### Asking (`Claude.{h,cpp}`)

- `ClaudeSettings` gets `bool send_hotspots { true }`, from
  `"anthropic": { "send_hotspots": ... }`. Missing or `true` is on;
  any other value is off, as the safe reading of a setting about
  privacy (`"no"`, `"false"`).
- `SearchQuestion` gets `std::vector<Hotspot> hotspots`. The app fills
  it with `hotspots(summaries)` in `ask_for_activities()` only when
  `send_hotspots` is on.
- The system prompt, with hotspots, gets a paragraph listing them, most
  active first, as `43.45, -80.49, within 6 km`: no counts. It says a
  place the question names without saying where is the one in the
  first area that has a place by that name, else the best known one,
  and a place the user qualifies ("in Aberdeen") is that one. Without
  hotspots there's no paragraph, and the prompt is spec 72's.
- In both cases, the `near` and `explanation` bullets ask for the
  place chosen with its town: "Runs on Union St, Kitchener".
- The request is otherwise as in spec 72: the schema doesn't change,
  and nothing new comes back.

### README

"Asking for activities" says that the areas you're most active in, of
about 10 km, go with the question, why, and `send_hotspots`.

### Files

New: `storage/Hotspots.{h,cpp}`, `test/HotspotsTest.cpp`. Changed:
`Claude.{h,cpp}`, `SweatTrails.cpp`, `CMakeLists.txt`s, README.

## Test plan

- `hotspots_test` (new): none for no summaries, or fewer than 5 starts
  in an area; two towns 50 km apart, ordered by count; a town spread
  over a cell boundary is one hotspot; a multisport file counts once;
  summaries without a position don't count; at most 10; the centre is
  rounded and the radius covers the starts.
- `claude_test`: `send_hotspots` missing, `true`, `false`, and not a
  boolean; the request with hotspots lists them in order, without
  counts; without them, there's no hotspot paragraph; the prompt asks
  for the town in the explanation.
- By hand: "runs on Union St" with Jan's store gives Kitchener's;
  "runs on Union St in Aberdeen" Aberdeen's; with `send_hotspots`
  false, "runs on Union St" is Aberdeen's again. The request itself
  is checked by `claude_test`: the app doesn't log it.

## Review notes

1. **Bug**, `src/App/storage/Hotspots.cpp`, `hotspot_of()` (radius): the
   radius is the farthest *cell mean* from the centre, not the farthest
   start, so starts at a cell's far edge can lie outside it, by up to
   about 1 km. With 10 starts at 43.4005, -80.495 and two at 43.4401 and
   43.4499 (one cell), the centre is 43.41, the radius 4 km, and the
   start at 43.4499 is 4.4 km away. The spec says the radius covers the
   starts and Claude is told "within N km". Fix: keep each cell's
   farthest extent (or its min/max lat/lon) and add it to the distance,
   or add one cell's diagonal (about 1.4 km) before rounding up. Test
   `test_radius_covers_spread_cell` in `test/HotspotsTest.cpp` fails
   until then.
2. **Suggestion**, `test/ClaudeTest.cpp`: the comment "The question,
   today and the sports, and nothing else." now sits above `system_of()`
   instead of `test_request()`; move it back.
3. **Suggestion**, `src/App/SweatTrails.cpp`: `hotspots()` runs on the UI
   thread for each question; fine for a few hundred cells (the
   neighbour step is O(cells²)), but a store with thousands of cells
   (a traveller) would be slower. No change needed now.

Checked and fine: `send_hotspots` reading (missing or `true` on; `false`,
strings, numbers, `null` off, tested); multisport counted once by file;
no position not counted; the unsigned `around` bookkeeping can't
underflow; the prompt has the hotspots in order without counts, and the
town in the explanation with and without them; README matches the spec.

Tests added: `test_radius_covers_spread_cell` (fails, finding 1). The rest
of the test run passes (96 of 97; `hotspots_test` fails on that test).

How each was resolved, with Jan:

1. Fixed in 80bfd43: each cell keeps the box around its starts, and the
   radius goes to the farthest corner. `test_radius_covers_spread_cell`
   passes.
2. Fixed in d0eea01.
3. Kept: Jan's store is 370 cells. If a large store makes asking slow,
   `hotspots()` can move to the asking thread.

Jan tried the three questions by hand on their store, and they give the
places the test plan expects.
