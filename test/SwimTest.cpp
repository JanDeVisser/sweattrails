/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests the lengths of a pool swim: the records and the stats made from
 * them. See specs/76-pool-swims.md.
 */

#include <cmath>
#include <vector>

#include <storage/Swim.h>

#include <TestApp.h>

using namespace ST;
using namespace ST::Test;

namespace {

constexpr u32 T0 = 1'700'000'000;

Length active(u32 start, float32 duration, u16 strokes = 15, FIT::swim_stroke stroke = FIT::swim_stroke::freestyle)
{
    return Length {
        .start = DateTime::from_timestamp(static_cast<i32>(T0 + start)),
        .duration = duration,
        .distance = 25,
        .active = true,
        .stroke = stroke,
        .strokes = strokes,
        .speed = 25 / duration,
        .stroke_rate = 30,
    };
}

Length rest(u32 start, float32 duration)
{
    return Length { .start = DateTime::from_timestamp(static_cast<i32>(T0 + start)), .duration = duration };
}

FIT::record file_record(u32 at, u8 heart_rate)
{
    return FIT::record { .timestamp = DateTime::from_timestamp(static_cast<i32>(T0 + at)), .heart_rate = heart_rate };
}

bool near(float32 a, float32 b)
{
    return std::abs(a - b) < 0.01f;
}

void test_length_of()
{
    FIT::length const swum {
        .start_time = DateTime::from_timestamp(static_cast<i32>(T0)),
        .total_elapsed_time = 30.5f,
        .total_timer_time = 30.0f,
        .total_strokes = 16,
        .avg_speed = 0.76f,
        .swim_stroke = FIT::swim_stroke::backstroke,
        .avg_swimming_cadence = 32,
        .length_type = FIT::length_type::active,
    };
    auto const length = length_of(swum, 22.86f);
    CHECK(length.active);
    CHECK(near(length.duration, 30.0f));
    CHECK(near(length.distance, 22.86f));
    CHECK(length.stroke == FIT::swim_stroke::backstroke);
    CHECK_EQ(length.strokes.value_or(0), 16);

    // A rest has no distance, whatever the watch wrote.
    auto idle = swum;
    idle.length_type = FIT::length_type::idle;
    auto const rested = length_of(idle, 22.86f);
    CHECK(!rested.active);
    CHECK_EQ(rested.distance, 0.0f);
    CHECK(!rested.speed);
}

void test_pool_length()
{
    std::vector<FIT::length> const lengths {
        { .length_type = FIT::length_type::active },
        { .length_type = FIT::length_type::idle },
        { .length_type = FIT::length_type::active },
    };
    CHECK(near(pool_length(20.0f, 100, lengths).value_or(0), 20.0f));
    // Without the session's, from its distance over the active lengths.
    CHECK(near(pool_length({ }, 50, lengths).value_or(0), 25.0f));
    CHECK(!pool_length({ }, 0, lengths));
}

void test_records_over_active_lengths()
{
    std::vector const lengths { active(0, 20), active(20, 25) };
    auto const        records = swim_records(lengths, { }, T0, T0 + 100);
    CHECK_EQ(records.size(), 45uz);
    CHECK_EQ(records.front().timestamp.timestamp, T0);
    CHECK(near(records[0].distance.value_or(-1), 0));
    CHECK(near(records[10].distance.value_or(-1), 12.5f));
    CHECK(near(records[10].speed.value_or(0), 1.25f));
    CHECK_EQ(records[10].cadence.value_or(0), 30);
    // The second length goes on from the first's distance, at its speed.
    CHECK(near(records[20].distance.value_or(-1), 25));
    CHECK(near(records[20].speed.value_or(0), 1.0f));
    CHECK(near(records.back().distance.value_or(-1), 25 + 25 * 24.0f / 25));
}

void test_rest_has_no_speed()
{
    std::vector const lengths { active(0, 20), rest(20, 10), active(30, 20) };
    auto const        records = swim_records(lengths, { }, T0, T0 + 100);
    CHECK_EQ(records.size(), 50uz);
    CHECK(!records[25].speed);
    CHECK(!records[25].cadence);
    CHECK(near(records[25].distance.value_or(-1), 25));
    CHECK(records[30].speed.has_value());
}

void test_gap_between_lengths()
{
    // The timer paused for 5 seconds after the first length.
    std::vector const lengths { active(0, 20), active(25, 20) };
    auto const        records = swim_records(lengths, { }, T0, T0 + 100);
    CHECK_EQ(records.size(), 45uz);
    CHECK(!records[22].speed);
    CHECK(near(records[22].distance.value_or(-1), 25));
    CHECK(records[25].speed.has_value());
}

void test_length_into_the_next()
{
    // Starts are whole seconds, times aren't: 20.4 s runs into second 20,
    // where the next length starts, and the next one has it.
    std::vector const lengths { active(0, 20.4f), active(20, 20) };
    auto const        records = swim_records(lengths, { }, T0, T0 + 100);
    CHECK_EQ(records.size(), 40uz);
    CHECK(near(records[20].distance.value_or(-1), 25));
    CHECK(near(records[20].speed.value_or(0), 1.25f));
}

// A length without a speed gets its own, from its time; one without a
// time either has none, rather than 0, an infinite pace.
void test_speed_without_the_watchs()
{
    auto timed = active(0, 20);
    timed.speed.reset();
    auto untimed = active(20, 0);
    untimed.speed.reset();
    std::vector const lengths { timed, untimed, active(21, 20) };
    auto const        records = swim_records(lengths, { }, T0, T0 + 100);
    CHECK(near(records[5].speed.value_or(0), 1.25f));
    CHECK(!records[20].speed);
}

void test_heart_rate_from_file_records()
{
    std::vector const lengths { active(0, 10) };
    std::vector const file { file_record(2, 120), file_record(3, 125), file_record(7, 130) };
    auto const        records = swim_records(lengths, file, T0, T0 + 10);
    CHECK_EQ(records.size(), 10uz);
    CHECK_EQ(records[3].heart_rate.value_or(0), 125);
    CHECK_EQ(records[7].heart_rate.value_or(0), 130);
    CHECK(!records[5].heart_rate);
}

void test_other_session_records_kept()
{
    // A second session after the swim, recording on with GPS.
    std::vector const lengths { active(0, 10) };
    std::vector const file { file_record(5, 100), file_record(20, 110), file_record(21, 111) };
    auto const        records = swim_records(lengths, file, T0, T0 + 15);
    CHECK_EQ(records.size(), 12uz);
    CHECK_EQ(records[10].timestamp.timestamp, T0 + 20);
    CHECK_EQ(records[10].heart_rate.value_or(0), 110);
    CHECK(!records[10].speed);
}

void test_stats()
{
    std::vector const lengths {
        active(0, 20, 15),
        active(20, 30, 0), // A kick length
        rest(50, 30),
        active(80, 24, 17, FIT::swim_stroke::breaststroke),
        active(104, 22, 15),
    };
    auto const stats = swim_stats(lengths, T0, T0 + 200);
    CHECK_EQ(stats.lengths, 4uz);
    CHECK(near(stats.distance, 100));
    CHECK_EQ(stats.moving.elapsed, 96u);
    // Without the kick length: (15 + 17 + 15) / 3 strokes, and seconds
    // (20 + 24 + 22) / 3 added.
    CHECK(near(stats.strokes_per_length.value_or(0), 47.0f / 3));
    CHECK(near(stats.swolf.value_or(0), (47.0f + 66.0f) / 3));
    CHECK(stats.main_stroke == FIT::swim_stroke::freestyle);
    CHECK(!stats.all_freestyle);
    CHECK(!stats.is_rest());
}

void test_stats_of_a_rest()
{
    std::vector const lengths { active(0, 20), rest(20, 30), active(50, 20) };
    auto const        stats = swim_stats(lengths, T0 + 20, T0 + 50);
    CHECK(stats.is_rest());
    CHECK_EQ(stats.moving.elapsed, 0u);
    CHECK(!stats.swolf);
    CHECK(stats.all_freestyle);
}

void test_stats_moving_clipped()
{
    // A range from halfway through the first length to halfway through
    // the second: half of each.
    std::vector const lengths { active(0, 20), active(20, 20) };
    auto const        stats = swim_stats(lengths, T0 + 10, T0 + 30);
    CHECK_EQ(stats.moving.elapsed, 20u);
    // Only the second starts in it.
    CHECK_EQ(stats.lengths, 1uz);
}

}

int main()
{
    test_length_of();
    test_pool_length();
    test_records_over_active_lengths();
    test_rest_has_no_speed();
    test_gap_between_lengths();
    test_length_into_the_next();
    test_speed_without_the_watchs();
    test_heart_rate_from_file_records();
    test_other_session_records_kept();
    test_stats();
    test_stats_of_a_rest();
    test_stats_moving_clipped();
    return test_result();
}
