/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * The user's hotspots: the areas, of about 10 km, where most of their
 * activities start. They go with a question to Claude, so that it places
 * an ambiguous name, such as "Union St", where the user is. See
 * specs/73-ambiguous-places.md.
 */

#pragma once

#include <vector>

#include <Coordinates.h>
#include <storage/Summaries.h>

namespace ST {

// An area where activities start.
struct Hotspot {
    Coordinates centre { }; // Rounded to 0.01°, about 1 km
    float64     radius_km { 0 };
    // How many start in it: for the order and the minimum, not for Claude.
    size_t activities { 0 };

    bool operator==(Hotspot const &) const = default;
};

// A hotspot is the starts within this of where most start: city-sized.
constexpr float64 HotspotRadius = 5; // km
// Fewer isn't a hotspot: a holiday ride isn't.
constexpr size_t MinHotspotActivities = 5;
// At most this many, to keep the question short.
constexpr size_t MaxHotspots = 10;

// The hotspots of the activities in the summaries, most activities first.
// A multisport activity counts once, by its first leg with a position.
[[nodiscard]] std::vector<Hotspot> hotspots(ActivitySummaries const &summaries);

}
