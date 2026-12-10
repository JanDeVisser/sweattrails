/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Rough tracks: an activity's track simplified by its shape, small
 * enough to keep for every activity, so that a search can ask whether it
 * went through a place. See specs/75-through-and-along.md.
 */

#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <Coordinates.h>

namespace ST {

using Track = std::vector<Coordinates>;

// No point of the real track is further than about this from its rough
// track: well under a search's radius. About, because it's measured on a
// plane touching the Earth at the track's start, whose east-west scale is
// off by a few percent a few hundred kilometres north or south of it.
constexpr float64 TrackTolerance = 25; // m

// The track simplified by its shape (Douglas-Peucker): a straight road
// is two points, a winding trail keeps more.
[[nodiscard]] Track rough_track(std::span<Coordinates const> points, float64 tolerance = TrackTolerance);

// How far `point` is from the nearest of the track's segments, in metres,
// so that a rough track still comes near a place between two of its
// points. A track of one point is that point; an empty one is infinitely
// far.
[[nodiscard]] float64 distance_to_track(Coordinates const &point, Track const &track);

// Google's encoded polyline, at 1e-5° (about 1 m): a few bytes a point,
// where a pair of JSON numbers takes twenty.
[[nodiscard]] std::string          encode_track(Track const &track);
[[nodiscard]] std::optional<Track> decode_track(std::string_view text);

}
