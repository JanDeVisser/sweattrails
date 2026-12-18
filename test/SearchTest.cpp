/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests a search for activities: reading Claude's JSON, and running it
 * over the summaries (specs/72-ask-for-activities.md), and through a
 * place, over the tracks (specs/75-through-and-along.md).
 */

#include <chrono>
#include <cmath>
#include <format>
#include <numbers>
#include <string>

#include <Date.h>
#include <JSON.h>

#include <storage/Search.h>

#include <TestApp.h>

using namespace ST;
using namespace std::chrono;

namespace {

// Noon on a day, local time, as a Unix time.
i64 noon(int year, unsigned month, unsigned day)
{
    std::tm tm { };
    tm.tm_year = year - 1900;
    tm.tm_mon = static_cast<int>(month) - 1;
    tm.tm_mday = static_cast<int>(day);
    tm.tm_hour = 12;
    tm.tm_isdst = -1;
    return static_cast<i64>(std::mktime(&tm));
}

// Toronto's city hall, and a point 10 km north of it.
constexpr Coordinates Toronto { .lat = 43.6534f, .lon = -79.3841f };
constexpr Coordinates North { .lat = 43.7433f, .lon = -79.3841f };

// A summary of an activity filed by its start, as the store files it.
ActivitySummary summary(i64 start, FIT::sport sport, std::string title = "Morning run")
{
    auto const date = DateTime::from_timestamp(static_cast<i32>(start));
    return ActivitySummary {
        .source = SummaryFile { .file = std::format("{:04}/{:02}/{}.fit", static_cast<u16>(date.year), static_cast<u8>(date.month) + 1, start) },
        .start = start,
        .sport = sport,
        .distance = 10000,
        .moving = 3000,
        .ascent = 100,
        .start_position = Toronto,
        .title = std::move(title),
    };
}

ActivitySearch runs()
{
    return ActivitySearch { .sports = { { .sport = FIT::sport::Running } }, .explanation = "Runs" };
}

// The starts of the hits, to compare.
std::vector<i64> starts(std::vector<SearchHit> const &hits)
{
    std::vector<i64> ret;
    for (auto const &hit : hits) {
        ret.push_back(hit.start);
    }
    return ret;
}

void test_sports()
{
    auto trail = summary(noon(2025, 5, 1), FIT::sport::Running);
    trail.sub_sport = FIT::sub_sport::trail;
    auto const              road = summary(noon(2025, 5, 2), FIT::sport::Running);
    auto const              ride = summary(noon(2025, 5, 3), FIT::sport::Cycling);
    ActivitySummaries const summaries { trail, road, ride };
    CHECK_EQ(starts(run_search(summaries, runs())), (std::vector { road.start, trail.start }));
    ActivitySearch trails { .sports = { { .sport = FIT::sport::Running, .sub_sport = FIT::sub_sport::trail } }, .explanation = "Trail runs" };
    CHECK_EQ(starts(run_search(summaries, trails)), (std::vector { trail.start }));
    ActivitySearch both { .sports = { { .sport = FIT::sport::Running }, { .sport = FIT::sport::Cycling } }, .explanation = "Runs and rides" };
    CHECK_EQ(run_search(summaries, both).size(), 3uz);
}

// From and to are inclusive, in local days: an activity at 23:30 on the
// last day is in.
void test_dates()
{
    auto const              before = summary(noon(2024, 12, 31), FIT::sport::Running);
    auto const              first = summary(noon(2025, 1, 1) - 11 * 3600, FIT::sport::Running);         // 01:00
    auto const              last = summary(noon(2025, 12, 31) + 11 * 3600 + 1800, FIT::sport::Running); // 23:30
    auto const              after = summary(noon(2026, 1, 1), FIT::sport::Running);
    ActivitySummaries const summaries { before, first, last, after };
    auto                    search = runs();
    search.from = year_month_day { year { 2025 }, January, day { 1 } };
    search.to = year_month_day { year { 2025 }, December, day { 31 } };
    CHECK_EQ(starts(run_search(summaries, search)), (std::vector { last.start, first.start }));
    search.to.reset();
    CHECK_EQ(run_search(summaries, search).size(), 3uz);
}

// Within the radius of the start, and not without a position.
void test_near()
{
    auto const here = summary(noon(2025, 5, 1), FIT::sport::Running);
    auto       there = summary(noon(2025, 5, 2), FIT::sport::Running);
    there.start_position = North;
    auto indoors = summary(noon(2025, 5, 3), FIT::sport::Running);
    indoors.start_position.reset();
    ActivitySummaries const summaries { here, there, indoors };
    ActivitySearch          search { .near = Near { .centre = Toronto, .radius_km = 9.9 }, .explanation = "Near Toronto" };
    CHECK_EQ(starts(run_search(summaries, search)), (std::vector { here.start }));
    search.near->radius_km = 10.1;
    CHECK_EQ(starts(run_search(summaries, search)), (std::vector { there.start, here.start }));
}

// `north` and `east` km from `place`, near enough on these scales.
Coordinates moved(Coordinates const &place, float64 north, float64 east)
{
    return Coordinates {
        .lat = static_cast<float32>(place.lat + north / 111.195),
        .lon = static_cast<float32>(place.lon + east / (111.195 * std::cos(place.lat * std::numbers::pi / 180))),
    };
}

// A track for each of the summaries, as its file's only leg.
ActivityTracks tracks_for(std::vector<std::pair<ActivitySummary, Track>> const &summaries)
{
    ActivityTracks ret;
    for (auto const &[summary, track] : summaries) {
        ret[summary.source.file] = FileTracks { .source = summary.source, .legs = { track } };
    }
    return ret;
}

// Through or past Toronto: the track comes within the radius of it,
// anywhere along it, not only at its points.
void test_passes()
{
    auto const              through = summary(noon(2025, 5, 1), FIT::sport::Cycling);
    auto const              wide = summary(noon(2025, 5, 2), FIT::sport::Cycling);
    auto const              between = summary(noon(2025, 5, 3), FIT::sport::Cycling);
    auto const              no_track = summary(noon(2025, 5, 4), FIT::sport::Cycling);
    auto const              indoors = summary(noon(2025, 5, 5), FIT::sport::Cycling);
    auto const              tracks = tracks_for({
        { through, Track { moved(Toronto, -20, 0), moved(Toronto, 0.5, 0), moved(Toronto, 20, 5) } },
        // Past it, 1.5 km to the east.
        { wide, Track { moved(Toronto, -20, 1.5), moved(Toronto, 20, 1.5) } },
        // Two points 40 km apart, the line between them through Toronto.
        { between, Track { moved(Toronto, -20, -0.2), moved(Toronto, 20, -0.2) } },
        { indoors, Track { } },
    });
    ActivitySummaries const summaries { through, wide, between, no_track, indoors };
    ActivitySearch          search { .passes = Passes { .point = Toronto, .radius_km = 1 }, .explanation = "Rides through Toronto" };
    CHECK(search.has_conditions());
    CHECK_EQ(starts(run_search(summaries, search, tracks)), (std::vector { between.start, through.start }));
    search.passes->radius_km = 1.6;
    CHECK_EQ(starts(run_search(summaries, search, tracks)), (std::vector { between.start, wide.start, through.start }));
    // Without the tracks, nothing passes anywhere.
    CHECK(run_search(summaries, search).empty());
}

// From one place through another: both. Each start is in Toronto, but
// only one goes north.
void test_near_and_passes()
{
    auto const north = summary(noon(2025, 5, 1), FIT::sport::Cycling);
    auto const south = summary(noon(2025, 5, 2), FIT::sport::Cycling);
    auto       elsewhere = summary(noon(2025, 5, 3), FIT::sport::Cycling);
    elsewhere.start_position = moved(North, 30, 0);
    auto const           tracks = tracks_for({
        { north, Track { Toronto, North } },
        { south, Track { Toronto, moved(Toronto, -10, 0) } },
        { elsewhere, Track { moved(North, 30, 0), North } },
    });
    ActivitySearch const search {
        .near = Near { .centre = Toronto, .radius_km = 5 },
        .passes = Passes { .point = North, .radius_km = 1 },
        .explanation = "Rides from Toronto through Richmond Hill",
    };
    CHECK_EQ(starts(run_search({ north, south, elsewhere }, search, tracks)), (std::vector { north.start }));
}

// A multisport activity passes when one of its legs does: its own track,
// not another leg's.
void test_passes_multisport()
{
    auto const start = noon(2025, 7, 6);
    auto       swim = summary(start, FIT::sport::Swimming, "Swim");
    auto       bike = summary(start + 1000, FIT::sport::Cycling, "Bike");
    for (auto ix = 0u; auto *leg : { &swim, &bike }) {
        leg->source.file = bike.source.file;
        leg->leg = ix++;
    }
    ActivityTracks tracks;
    tracks[bike.source.file] = FileTracks { .source = bike.source, .legs = { Track { Toronto }, Track { North, moved(North, 20, 0) } } };
    ActivitySearch search { .passes = Passes { .point = North, .radius_km = 1 }, .explanation = "Through Richmond Hill" };
    CHECK_EQ(starts(run_search({ swim, bike }, search, tracks)), (std::vector { start }));
    // Swims through Richmond Hill: the swim didn't go there, the ride did.
    search.sports = { { .sport = FIT::sport::Swimming } };
    CHECK(run_search({ swim, bike }, search, tracks).empty());
}

void test_bounds()
{
    auto short_run = summary(noon(2025, 5, 1), FIT::sport::Running);
    auto long_run = summary(noon(2025, 5, 2), FIT::sport::Running);
    long_run.distance = 21097.5;
    long_run.moving = 6600;
    long_run.ascent = 450;
    ActivitySummaries const summaries { short_run, long_run };
    auto                    search = runs();
    search.distance_km = Bounds { .min = 18 };
    CHECK_EQ(starts(run_search(summaries, search)), (std::vector { long_run.start }));
    search.distance_km = Bounds { .max = 10 }; // Inclusive
    CHECK_EQ(starts(run_search(summaries, search)), (std::vector { short_run.start }));
    search.distance_km = { };
    search.moving_minutes = Bounds { .min = 60, .max = 120 };
    CHECK_EQ(starts(run_search(summaries, search)), (std::vector { long_run.start }));
    search.moving_minutes = { };
    search.ascent_m = Bounds { .min = 100, .max = 100 };
    CHECK_EQ(starts(run_search(summaries, search)), (std::vector { short_run.start }));
}

// Every word, in any order and case, as the palette matches.
void test_title_words()
{
    auto const              loop = summary(noon(2025, 5, 1), FIT::sport::Running, "High Park loop");
    auto const              hills = summary(noon(2025, 5, 2), FIT::sport::Running, "Hill repeats");
    ActivitySummaries const summaries { loop, hills };
    ActivitySearch          search { .title_words = { "PARK", "high" }, .explanation = "High Park" };
    CHECK_EQ(starts(run_search(summaries, search)), (std::vector { loop.start }));
    search.title_words = { "high", "repeats" };
    CHECK(run_search(summaries, search).empty());
}

// A triathlon matches by any leg, its swim by the leg's own title, and
// is listed once, as the whole.
void test_multisport()
{
    auto const start = noon(2025, 7, 6);
    auto       swim = summary(start, FIT::sport::Swimming, "Lake swim");
    swim.distance = 750;
    swim.moving = 900;
    auto bike = summary(start + 1000, FIT::sport::Cycling, "Bike");
    bike.distance = 90000;
    bike.moving = 9000;
    auto run = summary(start + 10500, FIT::sport::Running, "Run");
    run.distance = 21100;
    run.moving = 6000;
    // Filed by its last leg's start.
    for (auto ix = 0u; auto *leg : { &swim, &bike, &run }) {
        leg->source.file = run.source.file;
        leg->leg = ix++;
        leg->activity_title = "Muskoka 70.3";
    }
    auto const              ride = summary(start + 86400, FIT::sport::Cycling, "Lake ride");
    ActivitySummaries const summaries { swim, bike, run, ride };

    ActivitySearch long_rides { .sports = { { .sport = FIT::sport::Cycling } }, .distance_km = { .min = 80 }, .explanation = "Rides over 80 km" };
    auto const     hits = run_search(summaries, long_rides);
    CHECK_EQ(hits.size(), 1uz);
    if (hits.size() == 1) {
        auto const &hit = hits.front();
        CHECK_EQ(hit.start, start);
        CHECK(hit.sport == FIT::sport::Multisport);
        CHECK_EQ(hit.title, "Muskoka 70.3");
        CHECK_EQ(hit.distance, 111850.0);
        CHECK_EQ(hit.moving, 15900u);
        CHECK_EQ(hit.id.name, std::to_string(start + 10500));
    }

    // The whole's title counts too, also with a word from a leg's.
    ActivitySearch muskoka { .title_words = { "muskoka" }, .explanation = "Muskoka" };
    CHECK_EQ(starts(run_search(summaries, muskoka)), (std::vector { start }));
    ActivitySearch muskoka_swim { .title_words = { "muskoka", "swim" }, .explanation = "Muskoka's swim" };
    CHECK_EQ(starts(run_search(summaries, muskoka_swim)), (std::vector { start }));

    ActivitySearch swims { .title_words = { "swim" }, .explanation = "Swims" };
    CHECK_EQ(starts(run_search(summaries, swims)), (std::vector { start }));
    // Two legs match: still once.
    ActivitySearch lake { .title_words = { "lake" }, .explanation = "Lake" };
    CHECK_EQ(starts(run_search(summaries, lake)), (std::vector { ride.start, start }));
}

// Files that can't be read, and a search without conditions, list
// nothing.
void test_nothing_listed()
{
    auto unreadable = summary(noon(2025, 5, 1), FIT::sport::Running);
    unreadable.sport.reset();
    ActivitySummaries const summaries { unreadable, summary(noon(2025, 5, 2), FIT::sport::Running) };
    CHECK_EQ(run_search(summaries, ActivitySearch { .title_words = { "morning" }, .explanation = "Mornings" }).size(), 1uz);
    ActivitySearch const weather { .explanation = "That's a question about the weather" };
    CHECK(!weather.has_conditions());
    CHECK(run_search(summaries, weather).empty());
}

JSONValue parse(std::string_view text)
{
    return MUST_EVAL(JSONValue::deserialize(text));
}

void test_decode()
{
    auto const search = decode_search(parse(R"({
        "sports": [ { "sport": "running", "sub_sport": null }, { "sport": "cycling", "sub_sport": "gravel_cycling" } ],
        "from": "2025-01-01", "to": "2025-12-31",
        "near": { "lat": 43.65, "lon": -79.38, "radius_km": 25 },
        "passes": { "lat": 43.74, "lon": -79.38, "radius_km": 2.5 },
        "min_distance_km": 18, "max_distance_km": null,
        "min_moving_minutes": null, "max_moving_minutes": 90.5,
        "min_ascent_m": null, "max_ascent_m": null,
        "title_words": [ "High Park", "loop" ],
        "explanation": "Runs and gravel rides near Toronto in 2025"
    })"));
    CHECK(search.has_value());
    if (!search) {
        return;
    }
    CHECK(search->sports == (std::vector<SportCondition> { { .sport = FIT::sport::Running }, { .sport = FIT::sport::Cycling, .sub_sport = FIT::sub_sport::gravel_cycling } }));
    CHECK((search->from == year_month_day { year { 2025 }, January, day { 1 } }));
    CHECK((search->to == year_month_day { year { 2025 }, December, day { 31 } }));
    CHECK(search->near.has_value());
    if (search->near) {
        CHECK(std::abs(search->near->centre.lat - 43.65f) < 0.0001f);
        CHECK(std::abs(search->near->centre.lon + 79.38f) < 0.0001f);
        CHECK_EQ(search->near->radius_km, 25.0);
    }
    CHECK(search->passes.has_value());
    if (search->passes) {
        CHECK(std::abs(search->passes->point.lat - 43.74f) < 0.0001f);
        CHECK(std::abs(search->passes->point.lon + 79.38f) < 0.0001f);
        CHECK_EQ(search->passes->radius_km, 2.5);
    }
    CHECK(search->distance_km == Bounds { .min = 18 });
    CHECK(search->moving_minutes == Bounds { .max = 90.5 });
    CHECK(!search->ascent_m.given());
    CHECK_EQ(search->title_words, (std::vector<std::string> { "High", "Park", "loop" }));
    CHECK_EQ(search->explanation, "Runs and gravel rides near Toronto in 2025");
}

// Claude's radius, but never less than MinPassesRadius: it may put a
// town hundreds of metres from where it is.
void test_decode_passes_radius()
{
    auto const search = decode_search(parse(R"({ "passes": { "lat": 43.68, "lon": -80.43, "radius_km": 0.3 }, "explanation": "Through Elora" })"));
    CHECK(search && search->passes && search->passes->radius_km == MinPassesRadius);
    CHECK(search && search->has_conditions());
}

// Members left out are no conditions; an explanation alone is no search.
void test_decode_explanation_only()
{
    auto const search = decode_search(parse(R"({ "explanation": "I can't tell the weather" })"));
    CHECK(search.has_value());
    if (search) {
        CHECK(!search->has_conditions());
    }
}

void test_decode_bad()
{
    CHECK(!decode_search(parse(R"([ 1 ])")));
    CHECK(!decode_search(parse(R"({ "sports": [] })")));
    CHECK(!decode_search(parse(R"({ "sports": [ { "sport": "quidditch" } ], "explanation": "" })")));
    CHECK(!decode_search(parse(R"({ "sports": [ { "sport": "running", "sub_sport": "moon" } ], "explanation": "" })")));
    CHECK(!decode_search(parse(R"({ "from": "last year", "explanation": "" })")));
    CHECK(!decode_search(parse(R"({ "to": "2025-02-30", "explanation": "" })")));
    CHECK(!decode_search(parse(R"({ "near": { "lat": 43 }, "explanation": "" })")));
    CHECK(!decode_search(parse(R"({ "near": { "lat": 43, "lon": -79, "radius_km": 0 }, "explanation": "" })")));
    CHECK(!decode_search(parse(R"({ "passes": { "lat": 43, "lon": -79 }, "explanation": "" })")));
    CHECK(!decode_search(parse(R"({ "passes": { "lat": 43, "lon": -79, "radius_km": -1 }, "explanation": "" })")));
    CHECK(!decode_search(parse(R"({ "passes": [ 43, -79 ], "explanation": "" })")));
    CHECK(!decode_search(parse(R"({ "min_distance_km": "far", "explanation": "" })")));
    CHECK(!decode_search(parse(R"({ "title_words": "loop", "explanation": "" })")));
}

// The store's sports, each once, by FIT's numbers, without multisport's
// own or transitions.
void test_summary_sports()
{
    auto trail = summary(1, FIT::sport::Running);
    trail.sub_sport = FIT::sub_sport::trail;
    ActivitySummaries const summaries {
        summary(1, FIT::sport::Cycling),
        trail,
        summary(2, FIT::sport::Running),
        summary(3, FIT::sport::Running),
        summary(4, FIT::sport::Transition),
        summary(5, FIT::sport::Multisport),
    };
    CHECK(summary_sports(summaries) == (std::vector<SportCondition> { { .sport = FIT::sport::Running }, { .sport = FIT::sport::Running, .sub_sport = FIT::sub_sport::trail }, { .sport = FIT::sport::Cycling } }));
    CHECK_EQ(sport_name(FIT::sport::Running), "running");
    CHECK_EQ(sub_sport_name(FIT::sub_sport::indoor_cycling), "indoor_cycling");
}

// The schema names the store's sports, and every member, so that Claude
// answers with all of them.
void test_schema()
{
    std::vector<SportCondition> const sports { { .sport = FIT::sport::Running }, { .sport = FIT::sport::Running, .sub_sport = FIT::sub_sport::trail } };
    auto const                        schema = search_schema(sports);
    auto const                        text = schema.serialize();
    CHECK(text.contains(R"("running")"));
    CHECK(text.contains(R"("trail")"));
    CHECK(!text.contains(R"("cycling")"));
    auto const required = schema.try_get_array<std::string>("required");
    CHECK(required.has_value());
    if (required) {
        CHECK_EQ(required->size(), 13uz);
    }
    CHECK(schema.try_get<bool>("additionalProperties") == false);
}

// The API refuses a schema with more than 16 nullable members, so the
// search has to stay under that, with a sub-sport in the store too.
void test_schema_unions()
{
    std::vector<SportCondition> const sports { { .sport = FIT::sport::Running, .sub_sport = FIT::sub_sport::trail } };
    auto const                        text = search_schema(sports).serialize();
    size_t                            count = 0;
    for (auto pos = text.find(R"("anyOf")"); pos != std::string::npos; pos = text.find(R"("anyOf")", pos + 1)) {
        ++count;
    }
    CHECK(count <= 16uz);
}

void test_texts()
{
    ActivitySearch const search { .explanation = "Runs of 18 km or more, since 4 Sep 2026" };
    CHECK_EQ(results_prompt(search, 87, false), "Runs of 18 km or more, since 4 Sep 2026 — 87 activities");
    CHECK_EQ(results_prompt(search, 1, false), "Runs of 18 km or more, since 4 Sep 2026 — 1 activity");
    CHECK_EQ(results_prompt(search, 1234, true), "Runs of 18 km or more, since 4 Sep 2026 — 1,234 activities so far: still reading the activities");
    CHECK_EQ(no_matches_message(search, false), "No activities found: Runs of 18 km or more, since 4 Sep 2026");
    CHECK(no_matches_message(search, true).contains("still being read"));
    CHECK(not_a_search_message(search).ends_with("I can search by sport, date, place, distance, time, climbing and title."));
}

}

int main()
{
    test_sports();
    test_dates();
    test_near();
    test_passes();
    test_near_and_passes();
    test_passes_multisport();
    test_bounds();
    test_title_words();
    test_multisport();
    test_nothing_listed();
    test_decode();
    test_decode_passes_radius();
    test_decode_explanation_only();
    test_decode_bad();
    test_summary_sports();
    test_schema();
    test_schema_unions();
    test_texts();
    return Test::test_result();
}
