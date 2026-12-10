# Activities through and along a place

Status: In review, on branch feature/75-through-and-along

<!--
Status is one of:
- Draft: the Analyst and Jan are working on it.
- Ready: no open questions left; the Developer can start.
- In progress: the Developer is working on it, on branch <branch>.
- In review: the Reviewer is reviewing the branch.
- Done: merged into main.
-->

## Goal

Asking for activities (spec 72) that go **through** or **along** a
place, not only those that start near it: "10km along union st in
waterloo, ontario". Spec 72 matches a place on the start position only,
as that's all the summaries have. Split off from
`73-ambiguous-places.md`, whose hotspots find which Union St is meant.

## Feature

### What there is now

- Spec 72's search has `near`: a point and a radius, matched on the
  summary's start position. The summaries have no track.
- `summaries.json` is 2.7 MB for Jan's ~6,000 activities, and is read
  on every start.
- Spec 73's hotspots tell Claude where the user is active, so "Union
  St" is Kitchener-Waterloo's, not Aberdeen's.

### First step: can Claude draw a street? (a spike)

The feature depends on Claude (Haiku, the default model) giving a
street as a few points, accurate enough that a track along it is
within a reasonable width of them. Claude knows where Toronto is; it
may not know the shape of a 2 km street in Waterloo to within 50-100 m.
If it's off by 300 m, "along Union St" matches the parallel street,
while the explanation still says Union St.

So the Developer **starts with a spike**, before building anything:

- Ask Haiku, with the hotspots as spec 73 sends them, for 4-5 streets
  and paths Jan knows (Union St and King St in Waterloo, a trail or
  two), as points.
- Lay them over Jan's tracks that go along them, and measure how far
  the tracks are from Claude's lines.
- **Report to Jan and stop**, whatever the outcome. If the points are
  good, the width follows from the measured error, and the feature is
  built as below. If they're rough, a wide enough width would make
  "along" little more than "somewhere near", and the alternative is
  geocoding, such as OSM's Overpass, which gets the street's name and
  nothing about the activities: a spec of its own.

The spike's script and its results go in the spec's Architecture
section; the script isn't part of the app.

### Passing a place: through, past and along

A search gets one new condition, **`passes`**, next to spec 72's `near`:

- **Through or past a place**: a point and a width. An activity matches
  when its track comes within the width of the point: "rides through
  Elora".
- *(Deferred)* **Along a street or path**: a line of a few points and
  a width. An activity matches when its track stays within the width of
  the line for **at least half the line's length, or 1 km, whichever is
  shorter**. Crossing Union St isn't going along it; running 1 km of
  the Iron Horse Trail is. The spike showed that Claude can't give a
  street's course (see Architecture), so the line has to come from
  geocoding, such as OSM's Overpass: a spec of its own.
- The width comes from the spike: wide enough for Claude's error on a
  town's position, about 1 km, no narrower.
- **"Near" and "in" stay on the start position**, as in spec 72: "runs
  in Toronto" means runs from Toronto, and that's easy to explain.
  Claude uses `passes` only when the question says through, past or
  via. A search can have both: "rides from Waterloo through
  Elora".
- As with `near`, an activity without a track, such as one indoors,
  never matches, and a multisport activity matches when one of its legs
  does.
- The explanation names the place as spec 73's does, with its town or
  region: "Rides through Elora, Ontario, of 50 km or more".

### The tracks

- Each activity's track (each leg's, for multisport) is kept **rough**:
  simplified by its shape, so that a straight road is two points and
  a winding trail keeps more, within a few tens of metres of the real
  track. The Developer picks the tolerance, well under the width.
- Matching uses the distance to the track's **segments**, not its
  points, so a rough track still catches a street it crosses between
  two of its points.
- The tracks go in a **file of their own**, next to `summaries.json`,
  built in the same pass as the summaries and kept in step with them.
  They're read only for a search with `passes`, so the app starts as
  fast as now. At a point every 300 m they'd have added 10-15 MB to the
  2.7 MB of summaries read on every start.
- Building them reads every FIT file once, as a new `SummariesVersion`
  does: about a minute for Jan's store, in the background. While
  they're being built, a search with `passes` runs over the tracks
  there are, and says it may be incomplete, as spec 72's does.
- The tracks stay on the machine: Claude still gets only the question
  and the hotspots (spec 73).

### Hotspots stay on the start positions

Spec 73's hotspots aren't worked out from the tracks: areas of about
10 km from the start positions are what they need to be, and tracks
would only blur them.

### Version 1 scope

In: the spike, reported to Jan before anything else was built (done:
see Architecture). Then the tracks file, the `passes` condition through
or past a point, and the README's section on asking for activities
saying what can be asked.

*(Deferred)*: along a street or path. The spike showed Claude's points
are too rough for it, so it needs geocoding, such as OSM's Overpass:
a spec of its own, on top of this one's tracks.

## Open questions

None.

## Architecture

### The spike (10 December 2026)

**Outcome: Claude's points are good enough for a town or village, not
for a street or trail.** Nothing beyond the spike is built yet.

#### How it was done

- `TrackDump.cpp` (below) dumps the tracks of the 3,082 activities that
  start within 30 km of Waterloo, a point every 10 m or more: 4.1
  million points, read in 7 s.
- `spike.py` works out the hotspots as `Hotspots.cpp` does, and asks
  `claude-haiku-5-5` the questions below with `ant`'s login, a system
  prompt like the app's with a `passes` condition added (a point for a
  town, "its course as points ... a point at each bend" for a street or
  trail), and a schema with `passes: { points: [{ lat, lon }] }`. The
  hotspots it sent started with 43.46, -80.53 within 7 km.
- It then measured, every 20 m along each line, the distance to the
  nearest track point.
- `maps.py` draws each line over the app's cached OSM tiles, and
  headless Chrome made a PNG of each, to check the lines against the
  real streets by eye. The same questions went to `claude-opus-5-5` as
  well, to see whether a bigger model would change the outcome.

#### Distance to the tracks says nothing

With 3,000 activities in Kitchener-Waterloo, any line through town is
near some track. Haiku's lines were a median of 13-36 m from the nearest
track, but the same lines **shifted 150 m or 300 m** were just as close
(medians of 5-53 m). Haiku's Walter Bean Trail, 7 km from the Grand
River it follows, scored a median of 13 m. So the maps, not the numbers,
decided it. The same goes for the feature: a wrong line through town
still matches plenty of activities, so the user would get a confident
list that isn't what they asked for.

#### What the maps show

| Question | Haiku 5.5 | Opus 5.5 |
|---|---|---|
| runs along Union St | Wrong: a diagonal across blocks north of Uptown, on no street | Wrong: a diagonal across Westmount, on no street |
| runs along King St in Waterloo | Right: on King St from Uptown to Columbia, within ~50 m | South of Uptown roughly right; north of it ~250 m west, along Albert St |
| runs along Erb St | East half right; west half across the UW campus, ~500 m off | Right: along Erb St W and E, within ~50-100 m |
| rides along University Ave | Wrong: along Columbia St and Ring Road, ~400 m north | West half wrong, east half near University Ave E |
| runs on the Iron Horse Trail | Kitchener to Uptown roughly; then 6 km made up, into the fields north of Waterloo | Right course, ~50-100 m off it in places |
| runs on the Laurel Trail | Made up: a diagonal across UW and Beechwood | Uptown to UW roughly right, then off to the northwest |
| runs on the Walter Bean Trail | Made up: through Uptown Waterloo, 7 km from the Grand River | Along the river, cutting its bends by 1-2 km |
| rides through Elora | ~650 m from the centre | Within ~50 m of the centre |
| rides through St. Jacobs | Within ~300 m | Within ~50 m |

Both models always gave an answer, and the explanation always named
the street ("Union St, Waterloo"), whether the line was on it or not:
there's no sign in the answer of which lines are made up.

#### What follows

- **Along a street or trail, with Claude's points, doesn't work.** A
  width that would take in Haiku's errors (several hundred metres, and
  sometimes kilometres) makes "along" little more than "somewhere near",
  which is what the spec says not to build. Opus does better (Erb St,
  the Iron Horse Trail), but still misses Union St and University Ave
  entirely, and is off King St by 250 m.
- **Through or past a town or village does.** Both models place a town
  within a few hundred metres, and a width of about 1 km covers that
  and the town itself.

Jan chose to build through or past a place now, and to do "along"
properly, with geocoding, in a spec of its own.

### The design

Through or past a place: a point and a radius from Claude, matched
against each activity's rough track, which is kept in a file of its
own next to `summaries.json`.

#### Rough tracks (`storage/Tracks.{h,cpp}`, new)

```cpp
// A track simplified by its shape: no point of the real track is
// further than this from it.
constexpr float64 TrackTolerance = 25; // m

using Track = std::vector<Coordinates>;

// Douglas-Peucker: a straight road is two points, a winding trail keeps more.
[[nodiscard]] Track rough_track(std::span<Coordinates const> points, float64 tolerance = TrackTolerance);

// How far `point` is from the nearest of the track's segments, in
// metres. A track of one point is that point.
[[nodiscard]] float64 distance_to_track(Coordinates const &point, Track const &track);

// A file's tracks, one per leg, or one for an activity that isn't
// multisport: empty for one without positions. `source` is the file as
// it was read, to keep the tracks in step with the summaries.
struct FileTracks {
    SummaryFile        source { };
    std::vector<Track> legs { };
};
using ActivityTracks = std::map<std::string, FileTracks>; // By SummaryFile::file

[[nodiscard]] fs::path       tracks_path(Storage const &storage);
[[nodiscard]] ActivityTracks read_tracks(fs::path const &path);
std::expected<void, LibCError> write_tracks(fs::path const &path, ActivityTracks const &tracks);

// Google's encoded polyline, at 1e-5° (about 1 m).
[[nodiscard]] std::string encode_track(Track const &track);
[[nodiscard]] std::optional<Track> decode_track(std::string_view text);
```

- **Changed while building**: `FileTracks`, `ActivityTracks`,
  `tracks_path()`, `read_tracks()` and `write_tracks()` are in
  `storage/Summaries.{h,cpp}`, next to the summaries' own, not in
  `Tracks.h`: `plan_update()` in `Summaries.h` needs `ActivityTracks`,
  and `FileTracks` needs `SummaryFile`, so in `Tracks.h` they would make
  the headers include each other. `Tracks.h` has the geometry and the
  encoding only. `summary_track(tracks, summary)` gives a summary's own
  leg's track.
- **Tolerance 25 m**: well under the 1 km radius, and close enough for
  "along" later, whose streets will come from geocoding. Measured on
  the spike's 3,074 tracks around Waterloo: 44 points a track.
- **The file**, `tracks.json`:

  ```json
  { "version": 1, "tracks": [
    { "file": "2025/03/1741000000.fit", "size": 18319, "modified": 1781103993,
      "sidecar_size": 126, "sidecar_modified": 1794448910820111686,
      "legs": [ "_p~iF~ps|U_ulLnnqC_mqNvxq`@" ] } ] }
  ```

  The source's members are the summaries'. Each leg is an encoded
  polyline: about 1.5 MB for all of Jan's ~7,000 files, where pairs of
  JSON numbers would be about 7 MB. It is rewritten with each chunk of
  the summaries' update, as `summaries.json` is, so size matters. A file
  of another version, or one that can't be read, is built again.
- `distance_to_track` projects onto a plane at the point (equirectangular),
  accurate to well under a metre at these distances, and uses the
  segments, so a rough track still catches a point between two of its
  points.

#### Building them with the summaries (`storage/Summaries.{h,cpp}`)

- `read_file_summaries()` stays as it is, for `StravaTitles`, on top of
  a new `read_file()` that returns `FileRead { ActivitySummaries
  summaries; FileTracks tracks; }`. The track of each leg comes from
  `leg_activity()`'s records, the positions with a fix, through
  `rough_track()`.
- `plan_update(summaries, tracks, files)`: a file is kept only when its
  summaries and its track are both of the file as it is now. A file
  whose summaries are current but whose track is missing is read again,
  **and its summaries stay in `kept` until then**: when the tracks file
  is new, every file is read again (about a minute), and the activity
  list and the totals mustn't empty meanwhile. So `update_summaries()`
  drops the kept summaries of the files it has just read before
  merging.
- `update_summaries()` reads and writes `tracks.json` along with
  `summaries.json`, each chunk, and the tracks of files that are gone
  drop out. `SummaryChunkDone` doesn't carry the tracks: the UI never
  holds them.
- No new `SummariesVersion`: a missing `tracks.json` is enough to have
  every file read again.

#### The `passes` condition (`storage/Search.{h,cpp}`, `Claude.cpp`)

```cpp
// The track comes within `radius_km` of a place.
struct Passes {
    Coordinates point { };
    float64     radius_km { 0 };
};
// In ActivitySearch, next to `near`:
std::optional<Passes> passes { };

// Never narrower than this: Claude puts a town up to ~650 m from where it is.
constexpr float64 MinPassesRadius = 1; // km

[[nodiscard]] std::vector<SearchHit> run_search(ActivitySummaries const &summaries,
    ActivitySearch const &search, ActivityTracks const &tracks = { });
```

- In the schema, `passes` is `{ lat, lon, radius_km }` or null, as
  `near` is. Claude gives a radius that fits the place, as for `near`
  (Toronto's is larger than Elora's), and the app uses it, but no less
  than `MinPassesRadius`.
- The prompt says `near` is where the activity starts ("near", "in",
  "from"), and `passes` is for "through", "past" or "via".
- `matches()` checks a summary against its own leg's track: the track
  at `tracks[file].legs[leg.value_or(0)]`. No track, or an empty one,
  doesn't match. A multisport activity matches when one leg meets all
  the conditions, as now.
- **Changed while building**: `tracks.json` is read only for a search
  with `passes`, by the thread that asks Claude, after the answer, not
  on the UI thread: on Jan's store, in the Debug build the bundle runs,
  it takes 340 ms. The tracks come with `ClaudeAnswered`, and `LastAsk`
  keeps them, so that Enter on the same question shows its results
  again without reading them. They're dropped when the summaries are
  updated, as they may be out of date then, and read on the UI thread
  if that question is shown again. While the summaries are being read,
  which includes building the tracks, the results say they may be
  incomplete, as spec 72's do.

#### Measured on Jan's store

With a throwaway program over a copy of the data directory whose
`activity` is a link to the real one (Debug build, as the bundle runs):

- Building `tracks.json` from scratch with the summaries current: 120
  chunks, 284 s, and the summaries never fewer than all 6,153 in any
  chunk. The tracks file adds about 0.4 s a chunk (339 ms to read, 73
  ms to write): about 50 s of the 284. The rest is reading the FIT
  files, and `summaries.json`'s 1.2 s a chunk that was there before.
- `tracks.json`: 1.7 MB, 5,962 files, 185,253 points.
- Through Elora (1 km): 42 activities, against 3 that start within 1 km
  of it. Through St. Jacobs: 49, against 5. Each search took 10 ms.
- The summaries built again came out the same, but for 2 whose power,
  NP and HR load had changed with code since they were summarized.

Nothing here belongs in `src/Lib/Widget`: there's no new GUI.

#### The scripts

These aren't part of the app.

<details><summary><code>TrackDump.cpp</code></summary>

```cpp
// Spike for spec 75: dumps the tracks of FIT files as "lat lon" lines,
// one point every 10 m or more, with a "# file" line before each.
#include <cmath>
#include <numbers>
#include <print>

#include <fit/FIT.h>
#include <fit/Profile.h>

using namespace ST;
using namespace ST::FIT;

double metres(Coordinates a, Coordinates b)
{
    auto const rad = std::numbers::pi / 180;
    auto const x = (b.lon - a.lon) * rad * std::cos((a.lat + b.lat) / 2 * rad);
    auto const y = (b.lat - a.lat) * rad;
    return std::sqrt(x * x + y * y) * 6371000;
}

int main(int argc, char const **argv)
{
    for (auto ix = 1; ix < argc; ++ix) {
        auto file = FITFile::read(argv[ix]);
        if (!file) {
            continue;
        }
        std::println("# {}", argv[ix]);
        std::optional<Coordinates> last;
        (void) file->read_until([&](FITDataRecord const &rec) {
            if (rec.mesg_num == mesg_num::record) {
                if (auto r = make_from_rec<ST::FIT::record>(rec); r && r->position) {
                    if (!last || metres(*last, *r->position) >= 10) {
                        std::println("{:.6f} {:.6f}", r->position->lat, r->position->lon);
                        last = r->position;
                    }
                }
            }
            return false;
        });
    }
}
```

</details>

<details><summary><code>spike.py</code></summary>

```python
"""Spike for spec 75: can Claude (Haiku) give a street as points?

Asks Haiku, with the hotspots as spec 73 sends them, for streets and paths
as points, and measures how far Jan's tracks (from TrackDump) are from
Claude's lines. Not part of the app.

    python3 -I spike.py <summaries.json> <tracks.txt> <out-dir>
"""

import json
import math
import os
import subprocess
import sys
import urllib.request
from collections import defaultdict

MODEL = "claude-haiku-5-5"
R = 6371000.0

QUESTIONS = [
    "runs along Union St",
    "runs along King St in Waterloo",
    "runs along Erb St",
    "rides along University Ave",
    "runs on the Iron Horse Trail",
    "runs on the Laurel Trail",
    "runs on the Walter Bean Trail",
    "rides through Elora",
    "rides through St. Jacobs",
]


# --- Hotspots, as storage/Hotspots.cpp works them out ---------------------

def dist(a, b):
    x = math.radians(b[1] - a[1]) * math.cos(math.radians((a[0] + b[0]) / 2))
    y = math.radians(b[0] - a[0])
    return math.hypot(x, y) * R


def hotspots(summaries):
    cells = {}
    seen = set()
    for s in summaries:
        p = s.get("start_position")
        if not p or s["file"] in seen:
            continue
        seen.add(s["file"])
        key = (math.floor(p["lat"] / 0.01), math.floor(p["lon"] / 0.01))
        c = cells.setdefault(key, {"lat": 0, "lon": 0, "n": 0, "pts": []})
        c["lat"] += p["lat"]
        c["lon"] += p["lon"]
        c["n"] += 1
        c["pts"].append((p["lat"], p["lon"]))
    cells = list(cells.values())
    means = [(c["lat"] / c["n"], c["lon"] / c["n"]) for c in cells]
    near = [[j for j in range(len(cells)) if abs(means[i][0] - means[j][0]) <= 5 / 111
             and dist(means[i], means[j]) <= 5000] for i in range(len(cells))]
    around = [sum(cells[j]["n"] for j in near[i]) for i in range(len(cells))]
    taken = [False] * len(cells)
    ret = []
    while len(ret) < 10:
        best = max((i for i in range(len(cells)) if not taken[i]), key=lambda i: around[i], default=None)
        if best is None or around[best] < 5:
            break
        members = [j for j in near[best] if not taken[j]]
        n = sum(cells[m]["n"] for m in members)
        lat = sum(cells[m]["lat"] for m in members) / n
        lon = sum(cells[m]["lon"] for m in members) / n
        centre = (round(lat / 0.01) * 0.01, round(lon / 0.01) * 0.01)
        far = max(dist(centre, p) for m in members for p in cells[m]["pts"])
        ret.append((centre, max(1, math.ceil(far / 1000))))
        for m in members:
            taken[m] = True
            for j in near[m]:
                around[j] -= cells[m]["n"]
    return ret


# --- Asking Claude ------------------------------------------------------

def system_prompt(spots):
    areas = "\n".join(f"- {c[0]:.2f}, {c[1]:.2f}, within {r} km" for c, r in spots)
    return f"""You turn a question about the user's sports activities into a search, which an app runs over the user's activities. You don't see the activities.

Today is Thursday 10 December 2026 (2026-12-10). The user's activities have these sports: running, cycling, walking, swimming.

The user is active in these areas, the most active first, as latitude, longitude and radius:
{areas}

A place the question names without saying where it is, such as "Union St", is the one in the first of these areas that has a place by that name. If none of them has one, it is the best known place by that name. A place the user qualifies, such as "Union St in Aberdeen", is that one, whether it is in these areas or not.

Give only the conditions the question asks for, and null or an empty list for the others. An activity matches when it meets all the conditions given.

- sports: the sports the question is about.
- near: where the activity starts: a place's latitude and longitude, and a radius in km that fits the place. Only for "near", "in" or "from".
- passes: a place the activity's track goes through, past or along, for questions that say through, past, along, via or on a street or trail. For a town or a point, one point. For a street, road or trail, its course as points in order from one end to the other, a point at each bend, as accurately as you can: the app matches tracks that stay within tens of metres of the line. Name the place in the explanation with its town, such as "Union St, Waterloo".
- explanation: one short line saying how you read the question."""


def number(desc):
    return {"type": "number", "description": desc}


SCHEMA = {
    "type": "object",
    "additionalProperties": False,
    "required": ["sports", "near", "passes", "explanation"],
    "properties": {
        "sports": {"type": "array", "items": {"type": "string"}},
        "near": {"anyOf": [{"type": "null"}, {
            "type": "object", "additionalProperties": False, "required": ["lat", "lon", "radius_km"],
            "properties": {"lat": number("deg"), "lon": number("deg"), "radius_km": number("km")}}]},
        "passes": {"anyOf": [{"type": "null"}, {
            "type": "object", "additionalProperties": False, "required": ["points"],
            "properties": {"points": {"type": "array", "items": {
                "type": "object", "additionalProperties": False, "required": ["lat", "lon"],
                "properties": {"lat": number("Latitude, in degrees"), "lon": number("Longitude, in degrees")}}}}}]},
        "explanation": {"type": "string"},
    },
}


def token():
    out = subprocess.run(["ant", "auth", "print-credentials", "--access-token"], capture_output=True, text=True, check=True)
    return out.stdout.strip()


def ask(question, spots, tok):
    body = {
        "model": MODEL,
        "max_tokens": 4096,
        "system": system_prompt(spots),
        "messages": [{"role": "user", "content": question}],
        "output_config": {"format": {"type": "json_schema", "schema": SCHEMA}, "effort": "low"},
    }
    req = urllib.request.Request("https://api.anthropic.com/v1/messages", data=json.dumps(body).encode(), headers={
        "Content-Type": "application/json", "Authorization": f"Bearer {tok}", "anthropic-version": "2026-10-21"})
    with urllib.request.urlopen(req, timeout=60) as resp:
        answer = json.load(resp)
    text = next(b["text"] for b in answer["content"] if b["type"] == "text")
    return json.loads(text)


# --- Measuring ----------------------------------------------------------

GRID = 0.0005  # degrees, about 50 m


def load_tracks(path):
    grid = defaultdict(list)
    tracks = []
    current = None
    with open(path) as f:
        for line in f:
            if line.startswith("#"):
                current = []
                tracks.append(current)
                continue
            lat, lon = map(float, line.split())
            current.append((lat, lon))
            grid[(int(lat // GRID), int(lon // GRID))].append((lat, lon))
    return grid, tracks


def nearest(grid, p, reach=8):
    """Distance from p to the nearest track point, up to reach cells (~400 m) away."""
    ci, cj = int(p[0] // GRID), int(p[1] // GRID)
    best = None
    for ring in range(reach + 1):
        for i in range(ci - ring, ci + ring + 1):
            for j in range(cj - ring, cj + ring + 1):
                if max(abs(i - ci), abs(j - cj)) != ring:
                    continue
                for q in grid.get((i, j), ()):
                    d = dist(p, q)
                    if best is None or d < best:
                        best = d
        # A ring further out is at least ring * 50 m away.
        if best is not None and best < ring * 0.0005 * 111000 * 0.7:
            break
    return best


def sample(points, step=20):
    out = []
    for a, b in zip(points, points[1:]):
        n = max(1, int(dist(a, b) // step))
        out += [(a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n) for k in range(n)]
    return out + [points[-1]]


def length(points):
    return sum(dist(a, b) for a, b in zip(points, points[1:]))


def pct(values, q):
    v = sorted(values)
    return v[min(len(v) - 1, int(q * len(v)))]


def main():
    summaries = json.load(open(sys.argv[1]))["activities"]
    grid, tracks = load_tracks(sys.argv[2])
    out_dir = sys.argv[3]
    spots = hotspots(summaries)
    print("Hotspots:", spots)
    tok = token()
    results = []
    for q in QUESTIONS:
        answer = ask(q, spots, tok)
        points = [(p["lat"], p["lon"]) for p in (answer.get("passes") or {}).get("points", [])]
        row = {"question": q, "explanation": answer["explanation"], "points": points}
        if points:
            samples = sample(points)
            ds = [nearest(grid, p) for p in samples]
            far = sum(1 for d in ds if d is None)
            ds = [d if d is not None else 400 for d in ds]
            row.update(length_m=round(length(points)), median_m=round(pct(ds, 0.5)), p90_m=round(pct(ds, 0.9)),
                       within50=round(sum(d <= 50 for d in ds) / len(ds), 2),
                       within100=round(sum(d <= 100 for d in ds) / len(ds), 2), beyond400=far)
        results.append(row)
        print(json.dumps({k: v for k, v in row.items() if k != "points"}))
    json.dump(results, open(os.path.join(out_dir, "results.json"), "w"), indent=1)
    write_svg(results, tracks, os.path.join(out_dir, "overlay.html"))


def write_svg(results, tracks, path):
    """Each line over the tracks around it, for Jan to look at."""
    parts = ["<html><body style='background:#fff;font-family:sans-serif'>"]
    for row in results:
        if not row["points"]:
            continue
        lats = [p[0] for p in row["points"]]
        lons = [p[1] for p in row["points"]]
        pad = 0.01
        s, n, w, e = min(lats) - pad, max(lats) + pad, min(lons) - pad, max(lons) + pad
        k = math.cos(math.radians((s + n) / 2))
        width = 900
        scale = width / ((e - w) * k)
        height = int((n - s) * scale)

        def xy(p):
            return f"{(p[1] - w) * k * scale:.1f},{(n - p[0]) * scale:.1f}"

        lines = []
        for t in tracks:
            inside = [p for p in t if s <= p[0] <= n and w <= p[1] <= e]
            if len(inside) > 1:
                lines.append(f"<polyline points='{' '.join(xy(p) for p in t[::2])}' fill='none' stroke='#999' stroke-opacity='0.25' stroke-width='1'/>")
        marks = "".join(f"<circle cx='{xy(p).split(',')[0]}' cy='{xy(p).split(',')[1]}' r='4' fill='red'/>" for p in row["points"])
        parts.append(f"<h3>{row['question']} — {row['explanation']}</h3>")
        parts.append(f"<p>median {row.get('median_m')} m, p90 {row.get('p90_m')} m from the nearest track</p>")
        parts.append(f"<svg width='{width}' height='{height}' viewBox='0 0 {width} {height}' style='border:1px solid #ccc'>"
                     f"{''.join(lines)}<polyline points='{' '.join(xy(p) for p in row['points'])}' fill='none' stroke='red' stroke-width='2'/>{marks}</svg>")
    parts.append("</body></html>")
    open(path, "w").write("\n".join(parts))


if __name__ == "__main__":
    main()
```

</details>

<details><summary><code>maps.py</code></summary>

```python
"""Spike for spec 75: Claude's lines (red) over the app's cached map tiles,
one HTML page per question, for checking them against the real streets.

    python3 -I maps.py <results.json> <tiles-dir> <out-dir>
"""
import json, math, os, sys

res = json.load(open(sys.argv[1]))
tiles = sys.argv[2]
out = sys.argv[3]


def world(lat, lon, z):
    n = 256 * 2 ** z
    x = (lon + 180) / 360 * n
    y = (1 - math.asinh(math.tan(math.radians(lat))) / math.pi) / 2 * n
    return x, y


for ix, r in enumerate(res):
    pts = r["points"]
    if not pts:
        continue
    lats = [p[0] for p in pts]; lons = [p[1] for p in pts]
    pad = 0.006
    for z in (16, 15, 14, 13, 12):
        x0, y0 = world(max(lats) + pad, min(lons) - pad, z)
        x1, y1 = world(min(lats) - pad, max(lons) + pad, z)
        if x1 - x0 <= 1400 and y1 - y0 <= 1400:
            break
    w, h = int(x1 - x0), int(y1 - y0)
    imgs = []
    for tx in range(int(x0 // 256), int(x1 // 256) + 1):
        for ty in range(int(y0 // 256), int(y1 // 256) + 1):
            f = os.path.join(tiles, str(z), str(tx), f"{ty}.png")
            if os.path.exists(f):
                imgs.append(f"<img src='file://{f}' style='position:absolute;left:{tx*256-x0:.0f}px;top:{ty*256-y0:.0f}px;width:256px;height:256px'>")
    xy = [world(a, b, z) for a, b in pts]
    poly = " ".join(f"{x-x0:.1f},{y-y0:.1f}" for x, y in xy)
    marks = "".join(f"<circle cx='{x-x0:.1f}' cy='{y-y0:.1f}' r='5' fill='red'/>" for x, y in xy)
    html = f"""<html><body style='margin:0;font-family:sans-serif'>
<div style='padding:4px;background:#fff'><b>{r['question']}</b>: {r['explanation']}</div>
<div style='position:relative;width:{w}px;height:{h}px;overflow:hidden'>{''.join(imgs)}
<svg style='position:absolute;left:0;top:0' width='{w}' height='{h}'><polyline points='{poly}' fill='none' stroke='red' stroke-width='3' stroke-opacity='0.8'/>{marks}</svg></div></body></html>"""
    name = os.path.join(out, f"map{ix}.html")
    open(name, "w").write(html)
    print(name, w, h + 30, z)
```

</details>

## Test plan

- `test/TracksTest.cpp` (new):
  - `rough_track()`: a straight line of many points is two; a right
    angle keeps its corner; a zigzag smaller than the tolerance goes;
    no point of the input is further than the tolerance from the
    result; empty and one-point tracks.
  - `distance_to_track()`: a point beside a segment's middle is its
    distance to the segment, not to the ends; beyond an end, to the
    end; a one-point track.
  - `encode_track()`/`decode_track()`: Google's documented example
    (`_p~iF~ps|U_ulLnnqC_mqNvxq`@`), a round trip of negative and
    positive coordinates, and bad text.
  - `write_tracks()`/`read_tracks()`: a round trip; another version, and
    a file that isn't JSON, read as none.
- `test/SummariesTest.cpp`:
  - `plan_update()` with tracks: a file with summaries and track kept; a
    file without a track read again with its summaries still kept; a
    changed file read again and not kept; a track of a file that's gone
    is dropped.
  - `read_file()` of a test FIT file gives a track whose points are
    all within the tolerance of the records' positions, and an indoor
    file an empty one. A multisport file gives a track per leg.
  - `update_summaries()` on a store without `tracks.json` keeps all the
    summaries in each chunk while the tracks are built.
- `test/SearchTest.cpp`:
  - `decode_search()` of `passes`, its radius raised to
    `MinPassesRadius`, and a bad one.
  - `run_search()` with `passes`: a track through the place matches, one
    that passes 1.5 km away doesn't, one that crosses between two of its
    points matches, a summary without a track doesn't, a multisport
    activity matches by its leg, and `passes` with `near` needs both.
- `test/ClaudeTest.cpp`: the schema has `passes`, and the prompt tells
  `near` from `passes`.
- Not automated: whether Claude uses `passes` for "through" and `near`
  for "in", which the spike's script checks by hand against the real
  API, and the results list, which is spec 72's.

## Review notes

Build and `ctest`: all 99 tests pass before the Reviewer's tests; with them, `tracks_test` fails on finding 1.

1. **Bug: a track across the antimeridian matches a place on the other side of the world.** `Plane::operator()` (`src/App/storage/Tracks.cpp`) takes `point.lon - origin.lon` without wrapping. Two consecutive points at 179.999 and -179.999 (Fiji, Chukotka, Taveuni) are a segment 360 degrees long in `distance_to_track()`, and the search "through" any place on the same parallel, at any longitude, matches that activity (`rough_track()` keeps those two points, so it is in the file). Wrap the longitude difference into [-180, 180) in `Plane::operator()`. Test: `test_across_the_antimeridian` in `test/TracksTest.cpp`, failing now.
2. **Suggestion: a track is matched by file name, not checked against the summary's source.** `summary_track()` finds `tracks[file]` without comparing `source` to `summary.source`. When a file has changed, the ask thread's tracks (read before a later `SummariesUpdated`) or the file's old tracks (until the file's chunk is read) can be of the previous version of the file. It heals once the file is read and the tracks are dropped from `LastAsk`, so the effect is a briefly wrong result while the "may be incomplete" note is showing. Comparing `source` would close it cheaply.
3. **Suggestion: rough_track's tolerance isn't strictly kept on very long tracks.** The plane touches the Earth at the first point, so for a track 500+ km long the east-west scale is off by 10% or more at the far end, and Douglas-Peucker measures in that distorted plane. The 25 m is far under the 1 km radius, so matching isn't affected; the comment in `Tracks.h` ("no point further than this") is only true to within that. `test_long_track_stays_within_tolerance` (600 km) passes with a 1.5 x margin.
4. **Suggestion: `decode_track()` can overflow `lat`/`lon`** (`lat += *d_lat`, `i64`) on a hand-damaged `tracks.json` with huge steps: signed overflow is undefined behaviour before the range check. Check each step against the range, or accumulate in `float64`/saturate. Not reachable from the app's own writes.
5. **Suggestion: `update_summaries()` writes `tracks.json` only when `summaries.json` was written without error** (`ret.error.empty()`). If the summaries write fails, the chunk's tracks are lost with it and the files are read again: consistent, and the job stops on the error, so no loop. If the tracks write fails after a good summaries write, the job stops with the error and the next start reads those files again for their tracks: also consistent. No change needed; noted since it was asked about.
6. **Suggestion: each chunk reads `tracks.json` whole (about 340 ms in Debug) and rewrites it.** Known and measured in the Architecture section (50 s of 284 s). If it ever matters, keep the tracks in memory across the chunks of one pass.

Checked and fine: summaries are never emptied by a missing or old `tracks.json` (`plan_update()` keeps them, `update_summaries()` drops only the ones just read); deleted and changed files drop out of the tracks through `next_tracks()`; unreadable files get an empty `FileTracks` with their source, so they aren't read each chunk; multisport legs use their own leg's track via `summary_track()`; Zwift and indoor files have empty tracks through `weather_points()`; the ask thread only reads `tracks.json` (written atomically) and hands it over in `ClaudeAnswered`; `SummariesUpdated` resets `LastAsk::tracks`, and `show_search_results()` reads them again on the UI thread if need be.

### How the findings were resolved

Jan chose to fix findings 1 to 4, each in a commit of its own:

1. Fixed in `b6f1c25`: `Plane` takes the longitude difference the short
   way round, with `std::remainder(…, 360)`.
   `test_across_the_antimeridian` failed before, and passes now.
2. Fixed in `ba5773a`: `summary_track()` also compares the track's
   source with the summary's, so a changed file has no track until it's
   read again. The new check in `test_summary_track` fails against the
   old code.
3. Fixed in `6417c39`: `TrackTolerance`'s comment says the tolerance is
   approximate on tracks hundreds of kilometres long, and why. The
   tolerance is still worked out on one plane: matching doesn't notice.
4. Fixed in `616a4f4`: `decode_track()` rejects a step longer than 360°
   before adding it. `test_decode_runaway` has such a step after a
   point. It passed against the old code too, because the overflow
   happened to give a value off the globe; only a sanitizer would show
   the difference.
5. No change: the reviewer found the files stay in step.
6. No change: measured and accepted in the Architecture section.
