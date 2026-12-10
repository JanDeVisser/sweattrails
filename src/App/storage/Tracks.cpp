/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

#include <storage/Tracks.h>

namespace ST {

namespace {

constexpr float64 EarthRadius = 6'371'000; // m, as distance_between() has it

// A point on a plane, in metres from an origin.
struct Flat {
    float64 x { 0 };
    float64 y { 0 };
};

// Points on a plane touching the Earth at `origin`: east is x, north is
// y. Close enough for the distances between a track's nearby points.
struct Plane {
    Coordinates origin { };
    float64     metres_per_degree_lon { 0 };

    explicit Plane(Coordinates const &origin)
        : origin(origin)
        , metres_per_degree_lon(EarthRadius * std::numbers::pi / 180 * std::cos(origin.lat * std::numbers::pi / 180))
    {
    }

    [[nodiscard]] Flat operator()(Coordinates const &point) const
    {
        constexpr float64 MetresPerDegreeLat = EarthRadius * std::numbers::pi / 180;
        // The short way round: 179.999° is next to -179.999°, not 360° from it.
        auto const east = std::remainder(static_cast<float64>(point.lon) - origin.lon, 360.0);
        return Flat {
            .x = east * metres_per_degree_lon,
            .y = (point.lat - origin.lat) * MetresPerDegreeLat,
        };
    }
};

// How far `p` is from the segment from `a` to `b`.
float64 distance_to_segment(Flat const &p, Flat const &a, Flat const &b)
{
    auto const dx = b.x - a.x;
    auto const dy = b.y - a.y;
    auto const length_squared = dx * dx + dy * dy;
    // The nearest point on the segment, as a fraction of the way from a to b.
    auto const t = (length_squared == 0) ? 0.0 : std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length_squared, 0.0, 1.0);
    return std::hypot(p.x - (a.x + t * dx), p.y - (a.y + t * dy));
}

constexpr float64 PolylineScale = 1e5;

void encode_value(i64 value, std::string &out)
{
    // The sign goes in the lowest bit, then 5 bits at a time, lowest
    // first, with 0x20 saying more follow.
    auto bits = static_cast<u64>(value < 0 ? ~(value << 1) : (value << 1));
    while (bits >= 0x20) {
        out += static_cast<char>((0x20 | (bits & 0x1F)) + 63);
        bits >>= 5;
    }
    out += static_cast<char>(bits + 63);
}

std::optional<i64> decode_value(std::string_view text, size_t &ix)
{
    u64 bits = 0;
    for (auto shift = 0; shift < 64; shift += 5) {
        if (ix >= text.size()) {
            return { };
        }
        auto const chunk = static_cast<int>(static_cast<unsigned char>(text[ix++])) - 63;
        if (chunk < 0 || chunk > 0x3F) {
            return { };
        }
        bits |= static_cast<u64>(chunk & 0x1F) << shift;
        if ((chunk & 0x20) == 0) {
            auto const value = static_cast<i64>(bits >> 1);
            return (bits & 1) ? ~value : value;
        }
    }
    return { };
}

}

Track rough_track(std::span<Coordinates const> points, float64 tolerance)
{
    if (points.size() <= 2) {
        return Track { points.begin(), points.end() };
    }
    Plane const       plane { points.front() };
    std::vector<Flat> flat;
    for (auto const &point : points) {
        flat.push_back(plane(point));
    }
    // Keep the point furthest from the line between two kept ones, if
    // it's further than the tolerance, and look at both halves again.
    // A stack, not recursion: a day's ride has tens of thousands of points.
    std::vector<bool>                      keep(points.size(), false);
    std::vector<std::pair<size_t, size_t>> spans { { 0, points.size() - 1 } };
    keep.front() = keep.back() = true;
    while (!spans.empty()) {
        auto const [first, last] = spans.back();
        spans.pop_back();
        float64 furthest = 0;
        size_t  furthest_ix = first;
        for (auto ix = first + 1; ix < last; ++ix) {
            if (auto const d = distance_to_segment(flat[ix], flat[first], flat[last]); d > furthest) {
                furthest = d;
                furthest_ix = ix;
            }
        }
        if (furthest > tolerance) {
            keep[furthest_ix] = true;
            spans.emplace_back(first, furthest_ix);
            spans.emplace_back(furthest_ix, last);
        }
    }
    Track ret;
    for (auto ix = 0uz; ix < points.size(); ++ix) {
        if (keep[ix]) {
            ret.push_back(points[ix]);
        }
    }
    return ret;
}

float64 distance_to_track(Coordinates const &point, Track const &track)
{
    if (track.empty()) {
        return std::numeric_limits<float64>::infinity();
    }
    if (track.size() == 1) {
        return distance_between(point, track.front());
    }
    // A plane touching the Earth at the point itself, so that what's
    // near it is measured best.
    Plane const plane { point };
    Flat const  origin { };
    auto        ret = std::numeric_limits<float64>::infinity();
    auto        previous = plane(track.front());
    for (auto ix = 1uz; ix < track.size(); ++ix) {
        auto const current = plane(track[ix]);
        ret = std::min(ret, distance_to_segment(origin, previous, current));
        previous = current;
    }
    return ret;
}

std::string encode_track(Track const &track)
{
    std::string ret;
    i64         lat = 0;
    i64         lon = 0;
    // Each point is the difference from the one before.
    for (auto const &point : track) {
        auto const next_lat = static_cast<i64>(std::round(point.lat * PolylineScale));
        auto const next_lon = static_cast<i64>(std::round(point.lon * PolylineScale));
        encode_value(next_lat - lat, ret);
        encode_value(next_lon - lon, ret);
        lat = next_lat;
        lon = next_lon;
    }
    return ret;
}

std::optional<Track> decode_track(std::string_view text)
{
    Track  ret;
    i64    lat = 0;
    i64    lon = 0;
    size_t ix = 0;
    while (ix < text.size()) {
        auto const d_lat = decode_value(text, ix);
        if (!d_lat) {
            return { };
        }
        auto const d_lon = decode_value(text, ix);
        if (!d_lon) {
            return { };
        }
        // No step is longer than the way round the globe: a bigger one,
        // in a damaged file, could overflow the sum.
        constexpr i64 LongestStep = 360 * static_cast<i64>(PolylineScale);
        if (*d_lat < -LongestStep || *d_lat > LongestStep || *d_lon < -LongestStep || *d_lon > LongestStep) {
            return { };
        }
        lat += *d_lat;
        lon += *d_lon;
        if (std::abs(lat) > 90 * PolylineScale || std::abs(lon) > 180 * PolylineScale) {
            return { };
        }
        ret.push_back(Coordinates {
            .lat = static_cast<float32>(static_cast<float64>(lat) / PolylineScale),
            .lon = static_cast<float32>(static_cast<float64>(lon) / PolylineScale),
        });
    }
    return ret;
}

}
