/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <algorithm>
#include <cmath>
#include <map>
#include <ranges>

#include <storage/Swim.h>

namespace ST {

using FIT::record;

namespace {

bool is_active(FIT::length const &length)
{
    if (length.length_type) {
        return *length.length_type == FIT::length_type::active;
    }
    return length.avg_speed.has_value();
}

float64 start_of(Length const &length)
{
    return static_cast<float64>(length.start.timestamp);
}

float64 end_of(Length const &length)
{
    return start_of(length) + static_cast<float64>(length.duration);
}

// The seconds a length has records for: its start is a whole second,
// its time isn't, and it runs on to the second it ends in.
u32 record_end(Length const &length)
{
    return length.start.timestamp + static_cast<u32>(std::ceil(length.duration));
}

}

Length length_of(FIT::length const &length, float32 pool_length)
{
    Length ret {
        .start = length.start_time,
        .duration = length.total_timer_time.value_or(length.total_elapsed_time),
        .active = is_active(length),
    };
    if (ret.active) {
        ret.distance = pool_length;
        ret.stroke = length.swim_stroke;
        ret.strokes = length.total_strokes;
        ret.speed = length.avg_speed;
        ret.stroke_rate = length.avg_swimming_cadence;
    }
    return ret;
}

std::optional<float32> pool_length(std::optional<float32> session_pool_length, float32 session_distance, std::span<FIT::length const> lengths)
{
    if (session_pool_length && *session_pool_length > 0) {
        return session_pool_length;
    }
    auto const active = std::ranges::count_if(lengths, is_active);
    if (active == 0 || session_distance <= 0) {
        return { };
    }
    return session_distance / static_cast<float32>(active);
}

SwimStats swim_stats(std::span<Length const> lengths, u32 from, u32 to)
{
    SwimStats                          ret;
    float64                            moving { 0 };
    float64                            stroked_seconds { 0 };
    u32                                strokes { 0 };
    size_t                             stroked { 0 };
    std::map<FIT::swim_stroke, size_t> by_stroke;
    for (auto const &length : lengths) {
        if (!length.active) {
            continue;
        }
        auto const overlap = std::min(end_of(length), static_cast<float64>(to)) - std::max(start_of(length), static_cast<float64>(from));
        moving += std::max(0.0, overlap);
        if (length.start.timestamp < from || length.start.timestamp >= to) {
            continue;
        }
        ++ret.lengths;
        ret.distance += length.distance;
        if (length.strokes && *length.strokes > 0) {
            strokes += *length.strokes;
            stroked_seconds += length.duration;
            ++stroked;
        }
        if (length.stroke) {
            ++by_stroke[*length.stroke];
            ret.all_freestyle = ret.all_freestyle && *length.stroke == FIT::swim_stroke::freestyle;
        }
    }
    ret.moving = Duration { moving };
    if (stroked > 0) {
        auto const count = static_cast<float32>(stroked);
        ret.strokes_per_length = static_cast<float32>(strokes) / count;
        ret.swolf = (static_cast<float32>(stroked_seconds) + static_cast<float32>(strokes)) / count;
    }
    auto const most = std::ranges::max_element(by_stroke, { }, [](auto const &entry) { return entry.second; });
    if (most != by_stroke.end()) {
        ret.main_stroke = most->first;
    }
    return ret;
}

std::vector<record> swim_records(std::span<Length const> lengths, std::span<record const> file_records, u32 from, u32 to)
{
    std::vector<record> ret;
    for (auto const &rec : file_records) {
        if (rec.timestamp.timestamp < from || rec.timestamp.timestamp >= to) {
            ret.push_back(rec);
        }
    }
    if (lengths.empty()) {
        return ret;
    }
    auto const heart_rate_at = [&file_records](u32 t) -> std::optional<u8> {
        auto const at = std::ranges::lower_bound(file_records, t, { }, [](record const &rec) { return rec.timestamp.timestamp; });
        return at != file_records.end() && at->timestamp.timestamp == t ? at->heart_rate : std::nullopt;
    };
    auto const first = lengths.front().start.timestamp;
    auto const last = std::ranges::max(lengths | std::views::transform(record_end));
    size_t     current = 0; // The last length started at or before the second
    float32    before = 0;  // The distance of the active lengths before it
    for (auto t = first; t < last; ++t) {
        while (current + 1 < lengths.size() && lengths[current + 1].start.timestamp <= t) {
            before += lengths[current].distance;
            ++current;
        }
        auto const &length = lengths[current];
        record      rec { .timestamp = DateTime::from_timestamp(static_cast<i32>(t)), .heart_rate = heart_rate_at(t) };
        rec.distance = before;
        if (length.active && t < record_end(length)) {
            auto const into = length.duration > 0 ? std::min(1.0f, static_cast<float32>(t - length.start.timestamp) / length.duration) : 1.0f;
            rec.distance = before + length.distance * into;
            // Within a length, it has a time: one without has no records.
            rec.speed = length.speed.value_or(length.distance / length.duration);
            rec.cadence = length.stroke_rate;
        } else if (t >= record_end(length)) {
            // Between two lengths, this one is done.
            rec.distance = before + length.distance;
        }
        ret.push_back(rec);
    }
    std::ranges::stable_sort(ret, { }, [](record const &rec) { return rec.timestamp.timestamp; });
    return ret;
}

}
