/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests working out the user's hotspots from the summaries' start
 * positions (specs/73-ambiguous-places.md).
 */

#include <cmath>
#include <format>

#include <storage/Hotspots.h>

#include <TestApp.h>

using namespace ST;

namespace {

constexpr Coordinates Kitchener { .lat = 43.4516f, .lon = -80.4925f };
constexpr Coordinates Toronto { .lat = 43.6532f, .lon = -79.3832f };

// `km` north of `place`.
Coordinates north_of(Coordinates const &place, float64 km)
{
    return Coordinates { .lat = static_cast<float32>(place.lat + km / 111.2), .lon = place.lon };
}

size_t file_number { 0 };

// An activity in a file of its own, started at `start`.
ActivitySummary started_at(std::optional<Coordinates> start)
{
    return ActivitySummary {
        .source = SummaryFile { .file = std::format("2026/01/{}.fit", ++file_number) },
        .sport = FIT::sport::Running,
        .start_position = start,
    };
}

// `count` activities, spread over the first km north of `place`.
void add(ActivitySummaries &summaries, Coordinates const &place, size_t count)
{
    for (auto ix = 0uz; ix < count; ++ix) {
        summaries.push_back(started_at(north_of(place, static_cast<float64>(ix) / static_cast<float64>(count))));
    }
}

void test_none()
{
    CHECK(hotspots({ }).empty());
    ActivitySummaries summaries;
    add(summaries, Kitchener, MinHotspotActivities - 1);
    add(summaries, Toronto, MinHotspotActivities - 1);
    CHECK(hotspots(summaries).empty());
}

void test_ordered_by_activities()
{
    ActivitySummaries summaries;
    add(summaries, Toronto, 6);
    add(summaries, Kitchener, 20);
    auto const spots = hotspots(summaries);
    CHECK_EQ(spots.size(), 2uz);
    if (spots.size() == 2) {
        CHECK_EQ(spots[0].activities, 20uz);
        CHECK(distance_between(spots[0].centre, Kitchener) < 1500);
        CHECK_EQ(spots[1].activities, 6uz);
        CHECK(distance_between(spots[1].centre, Toronto) < 1500);
    }
}

void test_minimum()
{
    ActivitySummaries summaries;
    add(summaries, Kitchener, 20);
    add(summaries, Toronto, MinHotspotActivities);
    CHECK_EQ(hotspots(summaries).size(), 2uz);
    summaries.pop_back();
    CHECK_EQ(hotspots(summaries).size(), 1uz);
}

// Starts on either side of a cell's edge, 200 m apart, are one town.
void test_across_cell_boundary()
{
    ActivitySummaries summaries;
    for (auto ix = 0; ix < 3; ++ix) {
        summaries.push_back(started_at(Coordinates { .lat = 43.4991f, .lon = -80.5f }));
        summaries.push_back(started_at(Coordinates { .lat = 43.5009f, .lon = -80.5f }));
    }
    auto const spots = hotspots(summaries);
    CHECK_EQ(spots.size(), 1uz);
    if (!spots.empty()) {
        CHECK_EQ(spots[0].activities, 6uz);
    }
}

// The legs of a multisport file are one activity.
void test_multisport_once()
{
    ActivitySummaries summaries;
    add(summaries, Kitchener, MinHotspotActivities - 1);
    auto leg = started_at(Kitchener);
    for (auto ix = 0u; ix < 3; ++ix) {
        leg.leg = ix;
        summaries.push_back(leg);
    }
    auto const spots = hotspots(summaries);
    CHECK_EQ(spots.size(), 1uz);
    if (!spots.empty()) {
        CHECK_EQ(spots[0].activities, MinHotspotActivities);
    }

    // Its first leg with a position counts: a pool swim has none.
    summaries.clear();
    add(summaries, Toronto, MinHotspotActivities - 1);
    auto swim = started_at({ });
    swim.leg = 0;
    auto ride = swim;
    ride.leg = 1;
    ride.start_position = Toronto;
    summaries.push_back(swim);
    summaries.push_back(ride);
    CHECK_EQ(hotspots(summaries).size(), 1uz);
}

void test_without_position()
{
    ActivitySummaries summaries;
    add(summaries, Kitchener, MinHotspotActivities - 1);
    for (auto ix = 0; ix < 10; ++ix) {
        summaries.push_back(started_at({ }));
    }
    CHECK(hotspots(summaries).empty());
}

void test_at_most_ten()
{
    ActivitySummaries summaries;
    for (auto ix = 0; ix < 15; ++ix) {
        // 15 towns, 50 km apart, the further north, the fewer activities.
        add(summaries, north_of(Kitchener, 50.0 * ix), 30 - ix);
    }
    auto const spots = hotspots(summaries);
    CHECK_EQ(spots.size(), MaxHotspots);
    for (auto ix = 0uz; ix < spots.size(); ++ix) {
        CHECK_EQ(spots[ix].activities, 30 - ix);
    }
}

// The centre is rounded to 0.01°, and the radius, whole km, covers all
// the starts within HotspotRadius of the busiest.
void test_centre_and_radius()
{
    ActivitySummaries summaries;
    add(summaries, Kitchener, 10);
    summaries.push_back(started_at(north_of(Kitchener, 4)));
    auto const spots = hotspots(summaries);
    CHECK_EQ(spots.size(), 1uz);
    if (spots.empty()) {
        return;
    }
    auto const &spot = spots[0];
    CHECK_EQ(spot.activities, 11uz);
    CHECK(std::abs(spot.centre.lat * 100 - std::round(spot.centre.lat * 100)) < 1e-3);
    CHECK(std::abs(spot.centre.lon * 100 - std::round(spot.centre.lon * 100)) < 1e-3);
    CHECK_EQ(spot.radius_km, std::round(spot.radius_km));
    for (auto const &summary : summaries) {
        CHECK(distance_between(spot.centre, *summary.start_position) <= spot.radius_km * 1000);
    }
    CHECK(spot.radius_km <= 2 * HotspotRadius);
}

// The radius covers every start, not only the means of the cells they
// are in: two starts at the far edges of a cell, 1 km apart, are both in.
void test_radius_covers_spread_cell()
{
    ActivitySummaries summaries;
    for (auto ix = 0; ix < 10; ++ix) {
        summaries.push_back(started_at(Coordinates { .lat = 43.4005f, .lon = -80.495f }));
    }
    summaries.push_back(started_at(Coordinates { .lat = 43.4401f, .lon = -80.495f }));
    summaries.push_back(started_at(Coordinates { .lat = 43.4499f, .lon = -80.495f }));
    auto const spots = hotspots(summaries);
    CHECK_EQ(spots.size(), 1uz);
    if (spots.empty()) {
        return;
    }
    for (auto const &summary : summaries) {
        CHECK(distance_between(spots[0].centre, *summary.start_position) <= spots[0].radius_km * 1000);
    }
}

}

int main()
{
    test_none();
    test_ordered_by_activities();
    test_minimum();
    test_across_cell_boundary();
    test_multisport_once();
    test_without_position();
    test_at_most_ten();
    test_centre_and_radius();
    test_radius_covers_spread_cell();
    return Test::test_result();
}
