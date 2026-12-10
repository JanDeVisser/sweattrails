/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests rough tracks: simplifying them, how far a place is from one, and
 * their encoding (specs/75-through-and-along.md).
 */

#include <cmath>
#include <limits>
#include <numbers>

#include <storage/Tracks.h>

#include <TestApp.h>

using namespace ST;

namespace {

constexpr Coordinates Waterloo { .lat = 43.4643f, .lon = -80.5204f };

// `north` and `east` metres from `place`, near enough on these scales.
Coordinates moved(Coordinates const &place, float64 north, float64 east)
{
    constexpr float64 MetresPerDegree = 111'195;
    return Coordinates {
        .lat = static_cast<float32>(place.lat + north / MetresPerDegree),
        .lon = static_cast<float32>(place.lon + east / (MetresPerDegree * std::cos(place.lat * std::numbers::pi / 180))),
    };
}

// A point every 10 m from `from`, `metres` east.
Track east_from(Coordinates const &from, float64 metres)
{
    Track ret;
    for (auto m = 0.0; m <= metres; m += 10) {
        ret.push_back(moved(from, 0, m));
    }
    return ret;
}

void test_straight_line_is_two_points()
{
    auto const track = east_from(Waterloo, 2000);
    auto const rough = rough_track(track);
    CHECK_EQ(rough.size(), 2uz);
    CHECK(rough.front() == track.front());
    CHECK(rough.back() == track.back());
}

void test_corner_is_kept()
{
    auto       track = east_from(Waterloo, 1000);
    auto const corner = track.back();
    for (auto m = 10.0; m <= 1000; m += 10) {
        track.push_back(moved(corner, m, 0));
    }
    auto const rough = rough_track(track);
    CHECK_EQ(rough.size(), 3uz);
    CHECK(rough[1] == corner);
}

void test_small_zigzag_goes()
{
    Track track;
    for (auto ix = 0; ix <= 200; ++ix) {
        track.push_back(moved(Waterloo, (ix % 2) ? 10 : -10, ix * 10.0));
    }
    CHECK_EQ(rough_track(track).size(), 2uz);
}

// No point of a winding track is further than the tolerance from its rough one.
void test_within_tolerance()
{
    Track track;
    for (auto ix = 0; ix <= 2000; ++ix) {
        track.push_back(moved(Waterloo, 300 * std::sin(ix / 50.0), ix * 5.0));
    }
    auto const rough = rough_track(track);
    CHECK(rough.size() > 2);
    CHECK(rough.size() < track.size() / 10);
    auto furthest = 0.0;
    for (auto const &point : track) {
        furthest = std::max(furthest, distance_to_track(point, rough));
    }
    CHECK(furthest <= TrackTolerance + 0.5);
}

void test_short_tracks()
{
    CHECK(rough_track(Track { }).empty());
    CHECK_EQ(rough_track(Track { Waterloo }).size(), 1uz);
    CHECK_EQ(rough_track(Track { Waterloo, moved(Waterloo, 0, 100) }).size(), 2uz);
}

void test_distance_to_segment_not_points()
{
    // Two points 2 km apart: the middle of the segment is 100 m from a
    // place beside it, the points a kilometre.
    Track const track { Waterloo, moved(Waterloo, 0, 2000) };
    CHECK(std::abs(distance_to_track(moved(Waterloo, 100, 1000), track) - 100) < 1);
    // Beyond its end, the end is nearest.
    CHECK(std::abs(distance_to_track(moved(Waterloo, 0, 2300), track) - 300) < 1);
    CHECK(std::abs(distance_to_track(moved(Waterloo, 0, -400), track) - 400) < 1);
}

void test_distance_to_short_tracks()
{
    CHECK(std::abs(distance_to_track(moved(Waterloo, 500, 0), Track { Waterloo }) - 500) < 1);
    CHECK(std::isinf(distance_to_track(Waterloo, Track { })));
}

void test_google_example()
{
    // The example of Google's documentation of the format.
    Track const track {
        Coordinates { .lat = 38.5f, .lon = -120.2f },
        Coordinates { .lat = 40.7f, .lon = -120.95f },
        Coordinates { .lat = 43.252f, .lon = -126.453f },
    };
    CHECK_EQ(encode_track(track), "_p~iF~ps|U_ulLnnqC_mqNvxq`@");
    auto const decoded = decode_track("_p~iF~ps|U_ulLnnqC_mqNvxq`@");
    CHECK(decoded.has_value());
    if (decoded) {
        CHECK_EQ(decoded->size(), 3uz);
        for (auto ix = 0uz; ix < std::min(decoded->size(), track.size()); ++ix) {
            CHECK(distance_between((*decoded)[ix], track[ix]) < 1);
        }
    }
}

void test_round_trip()
{
    Track const track {
        Coordinates { .lat = -33.8568f, .lon = 151.2153f },
        Coordinates { .lat = 51.5072f, .lon = -0.1276f },
        Coordinates { .lat = 0, .lon = 0 },
        Coordinates { .lat = 89.99999f, .lon = -179.99999f },
        Waterloo,
    };
    auto const decoded = decode_track(encode_track(track));
    CHECK(decoded.has_value());
    if (decoded) {
        CHECK_EQ(decoded->size(), track.size());
        for (auto ix = 0uz; ix < std::min(decoded->size(), track.size()); ++ix) {
            CHECK(std::abs((*decoded)[ix].lat - track[ix].lat) < 1e-5);
            CHECK(std::abs((*decoded)[ix].lon - track[ix].lon) < 1e-5);
        }
    }
    CHECK(encode_track(Track { }).empty());
    CHECK(decode_track("").has_value() && decode_track("")->empty());
}

void test_bad_text()
{
    // A latitude without its longitude.
    CHECK(!decode_track("_p~iF").has_value());
    // A value cut off in the middle.
    CHECK(!decode_track("_p~iF~ps|").has_value());
    // Below the alphabet.
    CHECK(!decode_track("_p~iF~ps| U").has_value());
    // Above it.
    CHECK(!decode_track("_p~iF\x7f").has_value());
    // More than 90°: 100° north and 0° east.
    CHECK(!decode_track(encode_track(Track { Coordinates { .lat = 50, .lon = 0 } }) + encode_track(Track { Coordinates { .lat = 50, .lon = 0 } })).has_value());
}

}

void test_across_the_antimeridian()
{
    // A track along 66 N over 180 degrees, 20 m a point. A place 3 km
    // beside it is 3 km from it, not on the far side of the world.
    constexpr Coordinates Chukotka { .lat = 66, .lon = 179.99f };
    Track                 track;
    for (auto m = -2000.0; m <= 2000; m += 20) {
        auto point = moved(Chukotka, 0, m);
        if (point.lon > 180) {
            point.lon -= 360;
        }
        track.push_back(point);
    }
    auto place = moved(Chukotka, 3000, 0);
    CHECK(std::abs(distance_to_track(place, track) - 3000) < 50);
    // A place on the other side of 180 degrees is as near as on this.
    place = moved(Chukotka, 0, 1500);
    if (place.lon > 180) {
        place.lon -= 360;
    }
    CHECK(distance_to_track(place, track) < 50);
    // A place on the same parallel, on the other side of the world, is
    // nowhere near.
    CHECK(distance_to_track(Coordinates { .lat = 66, .lon = 100 }, track) > 1'000'000);
    // And simplifying it keeps it a line along the parallel.
    auto const rough = rough_track(track);
    CHECK(rough.size() < 10);
    CHECK(distance_to_track(place, rough) < 50);
}

void test_long_track_stays_within_tolerance()
{
    // 600 km north-east, a point every 100 m, with a gentle bend: no
    // point of the real track may be further from the rough one than the
    // tolerance, as the spec has it.
    Track track;
    for (auto m = 0.0; m <= 600'000; m += 100) {
        track.push_back(moved(Waterloo, m * 0.7, m * 0.7 + 20'000 * std::sin(m / 50'000)));
    }
    auto const rough = rough_track(track);
    CHECK(rough.size() < track.size());
    for (auto const &point : track) {
        CHECK(distance_to_track(point, rough) <= TrackTolerance * 1.5);
    }
}

// One value as the polyline encoding has it: the sign in the lowest bit,
// then 5 bits at a time, 0x20 saying more follow. For values that
// encode_track() can't make.
std::string encoded_value(i64 value)
{
    auto        bits = static_cast<u64>(value < 0 ? ~(value << 1) : (value << 1));
    std::string ret;
    while (bits >= 0x20) {
        ret += static_cast<char>((0x20 | (bits & 0x1F)) + 63);
        bits >>= 5;
    }
    ret += static_cast<char>(bits + 63);
    return ret;
}

void test_decode_runaway()
{
    // Steps that add up to far beyond the globe.
    CHECK(!decode_track("~~~~~~~~~~~?").has_value());
    // A value that goes on and on.
    CHECK(!decode_track(std::string(40, '~')).has_value());
    // After a point, a step of nearly 2^63, which would overflow the sum.
    // Without a sanitizer, the old code rejected it too, by luck.
    auto const first = encode_track(Track { Coordinates { .lat = 50, .lon = 0 } });
    auto const huge = encoded_value(std::numeric_limits<i64>::max() - 1);
    CHECK(!decode_track(first + huge + "?").has_value());
}

int main()
{
    test_straight_line_is_two_points();
    test_corner_is_kept();
    test_small_zigzag_goes();
    test_within_tolerance();
    test_short_tracks();
    test_distance_to_segment_not_points();
    test_distance_to_short_tracks();
    test_google_example();
    test_round_trip();
    test_bad_text();
    test_across_the_antimeridian();
    test_long_track_stays_within_tolerance();
    test_decode_runaway();
    return ST::Test::test_result();
}
