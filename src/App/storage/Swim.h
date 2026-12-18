/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Pool swims, made from their lengths: see specs/76-pool-swims.md.
 */

#pragma once

#include <optional>
#include <span>
#include <vector>

#include <Date.h>

#include <fit/Profile.h>

namespace ST {

// A length of a pool swim, or a rest between two.
struct Length {
    DateTime                        start { };
    float32                         duration { 0 }; // Its timer time, s
    float32                         distance { 0 }; // The pool's length, m
    bool                            active { false };
    std::optional<FIT::swim_stroke> stroke { };
    std::optional<u16>              strokes { };
    std::optional<float32>          speed { };       // m/s
    std::optional<u8>               stroke_rate { }; // Strokes a minute
};

// The FIT file's length, in a pool `pool_length` meters long. A length
// without a type is active if the watch gave it a speed.
[[nodiscard]] Length length_of(FIT::length const &length, float32 pool_length);

// The pool's length: the session's, or else its distance over its active
// lengths. None without either.
[[nodiscard]] std::optional<float32> pool_length(std::optional<float32> session_pool_length, float32 session_distance, std::span<FIT::length const> lengths);

// A part of a pool swim, as its lengths have it: its active lengths, how
// far and how long they were, and how they were swum.
struct SwimStats {
    size_t   lengths { 0 };
    float32  distance { 0 };
    Duration moving { };
    // Over the active lengths with strokes: a kick or drill length has
    // none, or 0, which would make these mean nothing.
    std::optional<float32> strokes_per_length { };
    std::optional<float32> swolf { }; // A length's seconds plus its strokes
    // The stroke of most active lengths, and whether all are freestyle.
    std::optional<FIT::swim_stroke> main_stroke { };
    bool                            all_freestyle { true };

    // Without active lengths, a lap is a rest.
    [[nodiscard]] bool is_rest() const { return lengths == 0; }
};

// The stats of the lengths that start in [from, to), Unix times. The moving
// time is the active lengths' time within [from, to): a range through half
// a length has half its time.
[[nodiscard]] SwimStats swim_stats(std::span<Length const> lengths, u32 from, u32 to);

// The records of a pool swim, made from its lengths, in place of the
// file's: a record a second from the first length's start to the last
// one's end. Over an active length, the distance goes up through it, the
// speed is the length's, and the stroke rate is the cadence. Over a rest,
// or a second between lengths, a record has the distance so far, and no
// speed: a gap in the graph. A record takes the heart rate of the file's
// record at its second.
//
// The file's records in [from, to), the swim's session, are left out, and
// the others kept: the GPS records of a session after the swim. All of
// them in time order.
[[nodiscard]] std::vector<FIT::record> swim_records(std::span<Length const> lengths, std::span<FIT::record const> file_records, u32 from, u32 to);

}
