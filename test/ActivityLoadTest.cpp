/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests loading an activity from a FIT file, built byte by byte with
 * TestFit.h: there are no FIT files in the repository.
 */

#include <ctime>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include <FileIO.h>

#include <storage/Activity.h>
#include <storage/Storage.h>

#include <TestApp.h>
#include <TestFit.h>

using namespace ST;
using namespace ST::Test;

namespace fs = std::filesystem;

namespace {

void add_lap(FITBuilder &fit, u32 start, u32 count)
{
    fit.definition(1, 19,
        {
            { .num = 253, .size = 4, .base_type = Uint32 },
            { .num = 2, .size = 4, .base_type = Uint32 },
            { .num = 7, .size = 4, .base_type = Uint32 },
            { .num = 8, .size = 4, .base_type = Uint32 },
        });
    fit.message(1);
    fit.u32_le(Start + start + count);
    fit.u32_le(Start + start);
    fit.u32_le(count * 1000);
    fit.u32_le(count * 1000);
}

void add_record(FITBuilder &fit, u32 at, float32 altitude, u8 cadence)
{
    fit.definition(2, 20,
        {
            { .num = 253, .size = 4, .base_type = Uint32 },
            { .num = 2, .size = 2, .base_type = Uint16 },
            { .num = 4, .size = 1, .base_type = Uint8 },
        });
    fit.message(2);
    fit.u32_le(Start + at);
    // Altitude is in 1/5 m, from -500 m.
    fit.u16_le(static_cast<u16>((altitude + 500.0f) * 5.0f));
    fit.byte(cadence);
}

struct LoadedActivity {
    Storage  storage { };
    Activity activity { storage, ActivityID::dummy(ActivityFile::Fit) };
    bool     loaded { false };

    explicit LoadedActivity(std::string const &file)
    {
        activity.depth = LoadingDepth::Deep;
        auto const res = activity.load_from_slice(file);
        loaded = res.has_value() && *res;
    }
};

void test_session_total_ascent_is_loaded()
{
    FITBuilder fit;
    add_session(fit, 3600, 345);
    LoadedActivity t { fit.file() };
    CHECK(t.loaded);
    CHECK(t.activity.segment.total_ascent.has_value());
    CHECK_EQ(t.activity.segment.total_ascent.value_or(0), 345);
    CHECK_EQ(t.activity.segment.climb(), 345.0f);
    // The session's other fields still load, after the new one.
    CHECK_EQ(t.activity.segment.moving.elapsed, 3600u);
}

void test_session_without_total_ascent()
{
    FITBuilder fit;
    add_session(fit, 3600, 0xFFFF);
    LoadedActivity t { fit.file() };
    CHECK(t.loaded);
    CHECK(!t.activity.segment.total_ascent.has_value());
}

void test_manufacturer_is_loaded()
{
    FITBuilder fit;
    add_file_id(fit, 260);
    add_session(fit, 3600, 345);
    LoadedActivity t { fit.file() };
    CHECK(t.loaded);
    CHECK(t.activity.manufacturer == FIT::manufacturer::zwift);
}

void test_another_manufacturer()
{
    FITBuilder fit;
    add_file_id(fit, 1); // Garmin
    add_session(fit, 3600, 345);
    LoadedActivity t { fit.file() };
    CHECK(t.loaded);
    CHECK(t.activity.manufacturer == FIT::manufacturer::garmin);
}

// 0xFFFF is FIT's invalid uint16: the file doesn't say who made it.
void test_invalid_manufacturer()
{
    FITBuilder fit;
    add_file_id(fit, 0xFFFF);
    add_session(fit, 3600, 345);
    LoadedActivity t { fit.file() };
    CHECK(t.loaded);
    CHECK(!t.activity.manufacturer.has_value());
}

void test_without_a_file_id()
{
    FITBuilder fit;
    add_session(fit, 3600, 345);
    LoadedActivity t { fit.file() };
    CHECK(t.loaded);
    CHECK(!t.activity.manufacturer.has_value());
}

// The error loading `file` gives, if it's a FIT error; else what loading
// did instead.
std::string load_error(std::string const &file)
{
    Storage  storage { };
    Activity activity { storage, ActivityID::dummy(ActivityFile::Fit) };
    // Deep, as the totals load activities: a shallow load skips records.
    activity.depth = LoadingDepth::Deep;
    auto const res = activity.load_from_slice(file);
    if (res) {
        return *res ? "loaded" : "not loaded";
    }
    auto const *fit_error = std::get_if<FIT::FITError>(&res.error().error);
    return fit_error ? FIT::tag(*fit_error) : res.error().to_string();
}

// A data message for a local message type that no definition came before
// is a broken file, which doesn't load, rather than one that crashes.
void test_message_without_a_definition()
{
    FITBuilder fit;
    add_file_id(fit, 1);
    fit.message(5);
    fit.u32_le(Start);
    CHECK_EQ(load_error(fit.file()), "UndefinedLocalMessage");
}

// The same, with a compressed timestamp header: local message type 3,
// 7 seconds on.
void test_compressed_timestamp_without_a_definition()
{
    FITBuilder fit;
    add_file_id(fit, 1);
    fit.byte(0x80 | (3 << 5) | 7);
    fit.u32_le(Start);
    CHECK_EQ(load_error(fit.file()), "UndefinedLocalMessage");
}

// `fit`'s file with a header of `size` bytes rather than 14: 12 is the
// older header, without its CRC.
std::string with_header_size(FITBuilder const &fit, u8 size)
{
    auto file = fit.file();
    file[0] = static_cast<char>(size);
    return file.substr(0, 12) + std::string(size > 12 ? size - 12 : 0, '\0') + file.substr(14);
}

// Older devices, and Garmin Connect's files of their activities, have a
// 12-byte header. Reading 14 took the first definition's first two bytes,
// and the file didn't load.
void test_twelve_byte_header()
{
    FITBuilder fit;
    add_file_id(fit, 260);
    add_session(fit, 3600, 345);
    CHECK_EQ(load_error(with_header_size(fit, 12)), "loaded");
    LoadedActivity t { with_header_size(fit, 12) };
    CHECK(t.activity.manufacturer == FIT::manufacturer::zwift);
    CHECK_EQ(t.activity.segment.total_ascent.value_or(0), 345);
}

void test_unsupported_header_size()
{
    FITBuilder fit;
    add_file_id(fit, 1);
    add_session(fit, 3600, 345);
    CHECK_EQ(load_error(with_header_size(fit, 13)), "HeaderSizeUnsupported");
}

// A session and a lap with only the elapsed time, and not the timer time,
// as Garmin Connect's files of older activities have: they load, moving for
// as long as they took. They used to be rejected, which left the file in
// the inbox.
void test_session_without_timer_time()
{
    FITBuilder fit;
    add_file_id(fit, 1);
    fit.definition(3, 19,
        {
            { .num = 253, .size = 4, .base_type = Uint32 },
            { .num = 2, .size = 4, .base_type = Uint32 },
            { .num = 7, .size = 4, .base_type = Uint32 },
        });
    fit.message(3);
    fit.u32_le(Start + 1800);
    fit.u32_le(Start);
    fit.u32_le(1800 * 1000);
    fit.definition(0, 18,
        {
            { .num = 253, .size = 4, .base_type = Uint32 },
            { .num = 2, .size = 4, .base_type = Uint32 },
            { .num = 7, .size = 4, .base_type = Uint32 },
        });
    fit.message(0);
    fit.u32_le(Start + 1800);
    fit.u32_le(Start);
    fit.u32_le(1800 * 1000);
    LoadedActivity t { fit.file() };
    CHECK(t.loaded);
    CHECK_EQ(t.activity.segment.moving.elapsed, 1800u);
    CHECK_EQ(t.activity.segment.elapsed.elapsed, 1800u);
    CHECK_EQ(t.activity.laps.size(), 1uz);
    if (!t.activity.laps.empty()) {
        CHECK_EQ(t.activity.laps[0].segment.moving.elapsed, 1800u);
    }
}

// A FIT file as Strava makes it itself (maker 265): a lap starting
// `lap_start` seconds after Start, and a session of 1800 s, both without a
// timestamp; an activity message without a number of sessions; and
// device_info messages without a device index.
std::string strava_fit(u32 lap_start)
{
    FITBuilder fit;
    add_file_id(fit, 265);
    fit.definition(2, 23,
        {
            { .num = 2, .size = 2, .base_type = Uint16 },
            { .num = 4, .size = 2, .base_type = Uint16 },
        });
    fit.message(2);
    fit.u16_le(265);
    fit.u16_le(101);
    fit.definition(3, 19,
        {
            { .num = 2, .size = 4, .base_type = Uint32 },
            { .num = 7, .size = 4, .base_type = Uint32 },
            { .num = 8, .size = 4, .base_type = Uint32 },
        });
    fit.message(3);
    fit.u32_le(Start + lap_start);
    fit.u32_le(1800 * 1000);
    fit.u32_le(1500 * 1000);
    fit.definition(0, 18,
        {
            { .num = 2, .size = 4, .base_type = Uint32 },
            { .num = 5, .size = 1, .base_type = Enum },
            { .num = 7, .size = 4, .base_type = Uint32 },
            { .num = 8, .size = 4, .base_type = Uint32 },
        });
    fit.message(0);
    fit.u32_le(Start);
    fit.byte(2); // Cycling
    fit.u32_le(1800 * 1000);
    fit.u32_le(1500 * 1000);
    // Its activity message has no number of sessions either, which is no
    // reason to lose the time zone: an hour ahead of UTC.
    fit.definition(1, 34,
        {
            { .num = 253, .size = 4, .base_type = Uint32 },
            { .num = 5, .size = 4, .base_type = Uint32 },
        });
    fit.message(1);
    fit.u32_le(Start + 1800);
    fit.u32_le(Start + 1800 + 3600);
    return fit.file();
}

// Strava's lap and session end at their start plus the elapsed time,
// rather than not loading.
void test_session_and_lap_without_timestamp()
{
    LoadedActivity t { strava_fit(0) };
    CHECK(t.loaded);
    CHECK_EQ(t.activity.utc_offset.value_or(0), 3600);
    auto const start = static_cast<i64>(Start) + DateTime::FIT_TIMESTAMP_OFFSET;
    CHECK_EQ(static_cast<i64>(t.activity.segment.start_time.timestamp), start);
    CHECK_EQ(static_cast<i64>(t.activity.segment.end_time.timestamp), start + 1800);
    CHECK_EQ(t.activity.segment.moving.elapsed, 1500u);
    CHECK_EQ(t.activity.laps.size(), 1uz);
    if (!t.activity.laps.empty()) {
        CHECK_EQ(static_cast<i64>(t.activity.laps[0].segment.end_time.timestamp), start + 1800);
    }
    // Strava's device_info messages aren't sensors.
    CHECK(t.activity.sensors.empty());
}

// Strava starts its lap when it made the file, at the activity's end:
// a lap without records, which is left out.
void test_lap_from_the_end_is_left_out()
{
    LoadedActivity t { strava_fit(1800) };
    CHECK(t.loaded);
    CHECK(t.activity.laps.empty());
    CHECK_EQ(static_cast<i64>(t.activity.segment.end_time.timestamp), static_cast<i64>(Start) + DateTime::FIT_TIMESTAMP_OFFSET + 1800);
}

// Zwift ends some rides with empty laps: no start time, a timestamp of
// 0, a second long. The ride loads, without them; these used to make it
// "not an activity".
void test_lap_without_a_start_time_is_left_out()
{
    FITBuilder fit;
    add_file_id(fit, 260);
    add_record(fit, 0, 100.0f, 80);
    add_record(fit, 60, 100.0f, 80);
    add_lap(fit, 0, 60);
    fit.message(1);
    fit.u32_le(0);
    fit.u32_le(0xFFFFFFFF); // Invalid: no start time
    fit.u32_le(1000);
    fit.u32_le(0);
    add_session(fit, 60, 0);
    LoadedActivity t { fit.file() };
    CHECK(t.loaded);
    CHECK_EQ(t.activity.laps.size(), 1uz);
    CHECK_EQ(t.activity.records.size(), 2uz);
}

// The 2025 Garmin writes its session and laps at the start of a pool swim,
// with the file's start as their timestamps: their ends are the start
// plus the elapsed time, and the laps aren't left out as after the end.
void test_timestamps_at_the_start()
{
    FITBuilder fit;
    add_file_id(fit, 1);
    fit.definition(0, 18,
        {
            { .num = 253, .size = 4, .base_type = Uint32 },
            { .num = 2, .size = 4, .base_type = Uint32 },
            { .num = 7, .size = 4, .base_type = Uint32 },
        });
    fit.message(0);
    fit.u32_le(Start);
    fit.u32_le(Start);
    fit.u32_le(120 * 1000);
    for (u32 start : { 0u, 60u }) {
        fit.definition(1, 19,
            {
                { .num = 253, .size = 4, .base_type = Uint32 },
                { .num = 2, .size = 4, .base_type = Uint32 },
                { .num = 7, .size = 4, .base_type = Uint32 },
            });
        fit.message(1);
        fit.u32_le(Start);
        fit.u32_le(Start + start);
        fit.u32_le(60 * 1000);
    }
    add_record(fit, 0, 100.0f, 80);
    add_record(fit, 90, 100.0f, 80);
    LoadedActivity t { fit.file() };
    CHECK(t.loaded);
    CHECK_EQ(t.activity.segment.end_time.timestamp, t.activity.segment.start_time.timestamp + 120);
    CHECK_EQ(t.activity.laps.size(), 2uz);
    if (t.activity.laps.size() == 2) {
        CHECK_EQ(t.activity.laps[1].segment.end_time.timestamp, t.activity.segment.start_time.timestamp + 120);
    }
}

// A pool swim has a record per length, with its distance and speed but no
// timestamp. The swim loads, as a stub when no record has a timestamp.
void test_records_without_a_timestamp_are_left_out()
{
    FITBuilder fit;
    add_file_id(fit, 1);
    fit.definition(2, 20,
        {
            { .num = 253, .size = 4, .base_type = Uint32 },
            { .num = 5, .size = 4, .base_type = Uint32 },
        });
    for (u32 length = 1; length <= 3; ++length) {
        fit.message(2);
        fit.u32_le(0xFFFFFFFF); // Invalid: no timestamp
        fit.u32_le(length * 2500);
    }
    add_lap(fit, 0, 120);
    add_session(fit, 120, 0);
    LoadedActivity t { fit.file() };
    CHECK(t.loaded);
    CHECK(t.activity.records.empty());
    CHECK(t.activity.is_stub());
    CHECK_EQ(t.activity.laps.size(), 1uz);
}

// A record with compressed speed and distance (field 8) of base type
// `base_type`, three bytes.
std::string compressed_speed_record(u8 base_type, u8 b0, u8 b1, u8 b2)
{
    FITBuilder fit;
    add_file_id(fit, 1);
    fit.definition(2, 20,
        {
            { .num = 253, .size = 4, .base_type = Uint32 },
            { .num = 8, .size = 3, .base_type = base_type },
        });
    fit.message(2);
    fit.u32_le(Start);
    fit.byte(b0);
    fit.byte(b1);
    fit.byte(b2);
    add_session(fit, 1, 0);
    return fit.file();
}

// Compressed speed and distance written as an array of uint8 rather than
// bytes, as an older device did, loads without its speed: it used to fail
// an assert.
void test_compressed_speed_of_another_type()
{
    CHECK_EQ(load_error(compressed_speed_record(Uint8, 0x01, 0x23, 0x45)), "loaded");
}

// Bytes the reader cuts short at a 0xFF are too short to decode, and load
// without the speed.
void test_compressed_speed_cut_short()
{
    CHECK_EQ(load_error(compressed_speed_record(0x0D, 0x01, 0xFF, 0x45)), "loaded");
}

void test_session_sub_sport_is_loaded()
{
    FITBuilder fit;
    add_session(fit, 3600, 345, 8); // Mountain
    LoadedActivity t { fit.file() };
    CHECK(t.loaded);
    CHECK(t.activity.sport == sport::Cycling);
    CHECK(t.activity.sub_sport == FIT::sub_sport::mountain);
}

void test_session_without_sub_sport()
{
    FITBuilder fit;
    add_session(fit, 3600, 345);
    LoadedActivity t { fit.file() };
    CHECK(t.loaded);
    CHECK(!t.activity.sub_sport.has_value());
}

// A file with two sessions shows the sport of the last one, so the
// sub-sport has to come from that one too, even when it has none.
void test_sub_sport_is_from_the_last_session()
{
    FITBuilder fit;
    add_session(fit, 3600, 345, 8); // Mountain
    add_session(fit, 1800, 100);
    LoadedActivity t { fit.file() };
    CHECK(t.loaded);
    CHECK(!t.activity.sub_sport.has_value());
}

// Generic is a sub-sport, not the lack of one.
void test_generic_sub_sport_is_kept()
{
    FITBuilder fit;
    add_session(fit, 3600, 345, 0); // Generic
    LoadedActivity t { fit.file() };
    CHECK(t.loaded);
    CHECK(t.activity.sub_sport == FIT::sub_sport::generic);
}

// Two laps of 20 records. Lap 1 jitters by 1 m and has a stop at record
// 5; lap 2 climbs from 100 m to 110 m in 1 m steps. The session has the
// device's climb, the laps work out their own, with the hysteresis.
std::string two_laps()
{
    FITBuilder fit;
    add_lap(fit, 0, 20);
    add_lap(fit, 20, 20);
    for (u32 ix = 0; ix < 40; ++ix) {
        auto altitude = (ix < 20) ? 100.0f + static_cast<float32>(ix % 2) : 100.0f + static_cast<float32>(std::min(ix - 20, 10u));
        add_record(fit, ix, altitude, (ix == 5) ? 0 : 90);
    }
    add_session(fit, 40, 345);
    return fit.file();
}

void test_laps_work_out_their_own_climb()
{
    LoadedActivity t { two_laps() };
    CHECK(t.loaded);
    CHECK_EQ(t.activity.records.size(), 40uz);
    CHECK_EQ(t.activity.laps.size(), 2uz);
    if (t.activity.laps.size() != 2) {
        return;
    }
    CHECK_EQ(t.activity.segment.climb(), 345.0f);
    auto const &lap1 = t.activity.laps[0].segment;
    auto const &lap2 = t.activity.laps[1].segment;
    CHECK(!lap1.total_ascent.has_value());
    CHECK_EQ(lap1.climb(), 0.0f);
    CHECK_EQ(lap2.climb(), 9.0f);
}

// The session's cadence leaves out the stop at record 5: the average is
// 90, and so is the minimum, over the 30 records after the stop. A lap's
// cadence should be worked out from the same, recorded, cadence: smoothed,
// the records after the stop would be pedaling at 60, and pull the
// average down. A lap of 20 records has no minimum.
void test_lap_cadence_is_from_the_recorded_cadence()
{
    LoadedActivity t { two_laps() };
    CHECK(t.loaded);
    auto const &session = t.activity.segment.cadence;
    CHECK(session.has_value());
    if (session) {
        CHECK_EQ(session->average, 90.0f);
        CHECK_EQ(session->min.value_or(0), 90.0f);
        CHECK_EQ(session->min_at, 35uz);
    }
    if (t.activity.laps.empty()) {
        CHECK(!t.activity.laps.empty());
        return;
    }
    auto const &lap = t.activity.laps[0].segment.cadence;
    CHECK(lap.has_value());
    if (lap) {
        CHECK_EQ(lap->average, 90.0f);
        CHECK(!lap->min.has_value());
    }
}

// The graph's records are smoothed; `recorded` keeps them as they were,
// for a range's stats. Record 5's cadence of 0 is smoothed away in
// `records`.
void test_records_as_recorded()
{
    LoadedActivity t { two_laps() };
    CHECK(t.loaded);
    CHECK_EQ(t.activity.recorded.size(), t.activity.records.size());
    if (t.activity.recorded.size() != 40) {
        return;
    }
    CHECK_EQ(t.activity.recorded[5].cadence.value_or(255), 0);
    CHECK(t.activity.records[5].cadence.value_or(0) != 0);
}

// A range over exactly a lap has the lap's stats, worked out from the
// same records as recorded.
void test_range_over_a_lap()
{
    LoadedActivity t { two_laps() };
    if (t.activity.laps.size() != 2) {
        CHECK_EQ(t.activity.laps.size(), 2uz);
        return;
    }
    auto const &lap = t.activity.laps[1];
    auto const  range = range_segment(t.activity, lap.first_record, lap.end_record - 1);
    CHECK(range.has_value());
    if (!range) {
        return;
    }
    CHECK_EQ(range->climb(), lap.segment.climb());
    CHECK_EQ(range->cadence->average, lap.segment.cadence->average);
    CHECK_EQ(range->computed_elevation_range.range->max, lap.segment.computed_elevation_range.range->max);
    // 20 records, a second apart.
    CHECK_EQ(range->elapsed.elapsed, 19u);
    CHECK_EQ(range->moving.elapsed, 19u);
    auto const first = range_segment(t.activity, 0, 19);
    CHECK(first.has_value() && first->cadence->average == t.activity.laps[0].segment.cadence->average);
}

record record_at(u32 at, std::optional<f32> distance, std::optional<f32> speed)
{
    return record { .timestamp = DateTime { .timestamp = 1'000'000 + at }, .distance = distance, .speed = speed };
}

// The distance is from the first record to the last; the moving time
// leaves out a pause, a gap of more than 10 s, and records standing still.
void test_range_distance_and_moving_time()
{
    Storage  storage { };
    Activity activity { storage, ActivityID::dummy(ActivityFile::Fit) };
    activity.recorded = {
        record_at(0, 1000, 5),
        record_at(1, 1005, 5),
        record_at(2, 1010, 5),
        // Auto-paused for a minute.
        record_at(62, 1010, 5),
        record_at(63, 1015, 5),
        // Standing still at a light.
        record_at(64, 1015, 0),
        record_at(65, 1015, 0.2f),
        record_at(66, 1020, 5),
        record_at(76, 1070, 5),
    };
    auto const range = range_segment(activity, 0, 8);
    CHECK(range.has_value());
    if (!range) {
        return;
    }
    CHECK_EQ(range->distance, 70.0f);
    CHECK_EQ(range->elapsed.elapsed, 76u);
    // 1 + 1, then 1, then 1 at 66, and 10 at 76.
    CHECK_EQ(range->moving.elapsed, 14u);
    CHECK_EQ(range->start_time.timestamp, 1'000'000u);
    CHECK_EQ(range->end_time.timestamp, 1'000'076u);
    // Part of it.
    CHECK_EQ(range_segment(activity, 3, 4)->distance, 5.0f);
    // The clock set back during a range: no negative times.
    auto backwards = activity;
    backwards.recorded[4].timestamp.timestamp = 1'000'000;
    auto const back = range_segment(backwards, 3, 4);
    CHECK(back.has_value() && back->elapsed.elapsed == 0u && back->moving.elapsed == 0u);
    // Out of bounds.
    CHECK(!range_segment(activity, 0, 9).has_value());
    CHECK(!range_segment(activity, 4, 3).has_value());
}

// Without distance or speed, as indoors without a sensor: no distance, and
// every gap of 10 s or less moving.
void test_range_without_distance()
{
    Storage  storage { };
    Activity activity { storage, ActivityID::dummy(ActivityFile::Fit) };
    activity.recorded = { record_at(0, { }, { }), record_at(5, { }, { }), record_at(30, { }, { }), record_at(31, { }, { }) };
    auto const range = range_segment(activity, 0, 3);
    CHECK(range.has_value() && range->distance == 0.0f);
    CHECK(range.has_value() && range->moving.elapsed == 6u);
}

// A record with power and heart rate, which the graph smooths.
void add_power_record(FITBuilder &fit, u32 at, u16 power, u8 heart_rate)
{
    fit.definition(4, 20,
        {
            { .num = 253, .size = 4, .base_type = Uint32 },
            { .num = 3, .size = 1, .base_type = Uint8 },
            { .num = 7, .size = 2, .base_type = Uint16 },
        });
    fit.message(4);
    fit.u32_le(Start + at);
    fit.byte(heart_rate);
    fit.u16_le(power);
}

// Two laps of 40 records with spiky power and heart rate: smoothing for
// the graph moves the maxima, so a range over a lap only has the lap's
// maxima, NP and averages if it's worked out from the records as recorded.
void test_range_over_a_lap_has_its_power_and_heart_rate()
{
    FITBuilder fit;
    add_lap(fit, 0, 40);
    add_lap(fit, 40, 40);
    for (u32 ix = 0; ix < 80; ++ix) {
        auto const power = static_cast<u16>((ix % 7 == 3) ? 600 : 150 + 10 * (ix % 5));
        auto const hr = static_cast<u8>((ix == 57) ? 185 : 130 + ix % 11);
        add_power_record(fit, ix, power, hr);
    }
    add_session(fit, 80, 0xFFFF);
    LoadedActivity t { fit.file() };
    CHECK(t.loaded);
    if (t.activity.laps.size() != 2 || t.activity.recorded.size() != 80) {
        CHECK_EQ(t.activity.laps.size(), 2uz);
        CHECK_EQ(t.activity.recorded.size(), 80uz);
        return;
    }
    auto const &lap = t.activity.laps[1];
    auto const  range = range_segment(t.activity, lap.first_record, lap.end_record - 1);
    if (!range) {
        CHECK(range.has_value());
        return;
    }
    auto const &lp = lap.segment.computed_power_range.range;
    auto const &rp = range->computed_power_range.range;
    CHECK(lp.has_value() && rp.has_value());
    if (lp && rp) {
        CHECK_EQ(rp->max, lp->max);
        CHECK_EQ(rp->max_at, lp->max_at);
        CHECK_EQ(rp->average, lp->average);
    }
    auto const &lnp = lap.segment.computed_normalized_range.range;
    auto const &rnp = range->computed_normalized_range.range;
    CHECK(lnp.has_value() && rnp.has_value());
    if (lnp && rnp) {
        CHECK_EQ(rnp->normalized, lnp->normalized);
    }
    auto const &lhr = lap.segment.computed_hr_range.range;
    auto const &rhr = range->computed_hr_range.range;
    CHECK(lhr.has_value() && rhr.has_value());
    if (lhr && rhr) {
        CHECK_EQ(rhr->max, lhr->max);
        CHECK_EQ(rhr->max_at, lhr->max_at);
        CHECK_EQ(rhr->average, lhr->average);
    }
}

// TSS is over the moving time: a range with a pause in it has the moving
// time of the same records without one, and an NP.
void test_range_tss_is_over_the_moving_time()
{
    Storage  storage { };
    Activity steady { storage, ActivityID::dummy(ActivityFile::Fit) };
    Activity paused { storage, ActivityID::dummy(ActivityFile::Fit) };
    for (u32 ix = 0; ix < 120; ++ix) {
        auto const power = static_cast<u16>(200 + 20 * (ix % 3));
        steady.recorded.push_back(record { .timestamp = DateTime { .timestamp = 1'000'000 + ix }, .power = power });
        paused.recorded.push_back(record { .timestamp = DateTime { .timestamp = 1'000'000 + ix + ((ix >= 60) ? 600 : 0) }, .power = power });
    }
    auto const a = range_segment(steady, 0, 119);
    auto const b = range_segment(paused, 0, 119);
    if (!a || !b) {
        CHECK(a.has_value() && b.has_value());
        return;
    }
    CHECK_EQ(a->moving.elapsed, 119u);
    CHECK_EQ(b->moving.elapsed, 118u);
    CHECK_EQ(b->elapsed.elapsed, 719u);
    // The TSS is worked out from the moving time and the NP.
    CHECK(a->computed_normalized_range.range.has_value() && b->computed_normalized_range.range.has_value());
}

// An activity in a directory of its own, as `dummy.fit` and, if
// `sidecar` isn't empty, `dummy.json`, loaded as the store loads it. The
// counter keeps the directories of a test's activities apart.
int activities_in_dirs { 0 };

struct ActivityInDir {
    fs::path dir { fs::temp_directory_path() / std::format("sweattrails-sidecar-{}-{}", std::time(nullptr), ++activities_in_dirs) };
    Storage  storage { };
    Activity activity { storage, ActivityID::dummy(ActivityFile::Fit) };
    bool     loaded { false };

    explicit ActivityInDir(std::string_view sidecar, std::string_view strava_file = "", std::string fit_file = "")
    {
        fs::create_directories(dir);
        if (fit_file.empty()) {
            FITBuilder fit;
            add_workout(fit, "Tempo intervals");
            add_session(fit, 3600, 345);
            fit_file = fit.file();
        }
        MUST(write_file_by_name((dir / "dummy.fit").string(), fit_file));
        if (!sidecar.empty()) {
            MUST(write_file_by_name((dir / "dummy.json").string(), sidecar));
        }
        if (!strava_file.empty()) {
            MUST(write_file_by_name((dir / "dummy.strava").string(), strava_file));
        }
        activity.depth = LoadingDepth::Deep;
        auto const res = activity.load_from_dir(dir);
        loaded = res.has_value() && *res;
    }

    ~ActivityInDir()
    {
        std::error_code ec { };
        fs::remove_all(dir, ec);
    }
};

// The name on Garmin Connect wins over the FIT file's workout name.
void test_title_from_the_sidecar()
{
    ActivityInDir t { R"({"activityId": 24790584050, "activityName": "Zwift - Pacer Group Ride with Maria"})" };
    CHECK(t.loaded);
    CHECK_EQ(t.activity.title, "Zwift - Pacer Group Ride with Maria");
}

// Wahoo calls it `name`.
void test_title_from_a_wahoo_sidecar()
{
    ActivityInDir t { R"({"id": 2, "starts": "2026-10-20T12:00:00.000Z", "name": "Morning ride"})" };
    CHECK(t.loaded);
    CHECK_EQ(t.activity.title, "Morning ride");
}

// Without a name in the sidecar, such as the Rungap webhook's, or without
// a valid one, the title is the workout's name.
void test_sidecar_without_a_title()
{
    for (auto const *sidecar : { "", R"({"start_time": 1767536377})", "not JSON", R"({"activityName": ""})", R"({"name": ""})", R"({"name": 12})", "[1, 2]" }) {
        ActivityInDir t { sidecar };
        CHECK(t.loaded);
        CHECK_EQ(t.activity.title, "Tempo intervals");
    }
}

std::string read_json(fs::path const &file)
{
    return read_file_by_name(file.string()).value_or("<none>");
}

// The user's name wins over the service's, which stays as it came.
void test_own_title_wins()
{
    ActivityInDir t { R"({"activityName": "Morning Ride", "title": "Ride to Niagara"})" };
    CHECK(t.loaded);
    CHECK_EQ(t.activity.title, "Ride to Niagara");
    CHECK_EQ(t.activity.original_title, "Morning Ride");
    ActivityInDir empty { R"({"name": "Morning Ride", "title": ""})" };
    CHECK_EQ(empty.activity.title, "Morning Ride");
}

void test_save_keeps_the_rest_of_the_sidecar()
{
    ActivityInDir t { R"({"activityId": 24790584050, "activityName": "Morning Ride", "distance": 30123.5})" };
    auto const    sidecar = t.dir / "dummy.json";
    CHECK(save_sidecar_title(sidecar, "Café ride").has_value());
    auto const json = JSONValue::deserialize(read_json(sidecar));
    CHECK(json.has_value());
    if (json) {
        CHECK_EQ(json->try_get<std::string>("title").value_or(""), "Café ride");
        CHECK_EQ(json->try_get<std::string>("activityName").value_or(""), "Morning Ride");
        CHECK_EQ(json->try_get<double>("distance").value_or(0), 30123.5);
        CHECK_EQ(json->size(), 4uz);
    }
    CHECK_EQ(sidecar_own_title(sidecar).value_or(""), "Café ride");
    // An empty name takes the user's out again.
    CHECK(save_sidecar_title(sidecar, "").has_value());
    CHECK(!sidecar_own_title(sidecar).has_value());
    CHECK_EQ(sidecar_title(sidecar).value_or(""), "Morning Ride");
}

// A FIT file copied in by hand has no sidecar: renaming makes one, and
// taking the name out again removes it.
void test_save_without_a_sidecar()
{
    ActivityInDir t { "" };
    auto const    sidecar = t.dir / "dummy.json";
    CHECK(save_sidecar_title(sidecar, "Ålesund loop").has_value());
    auto const json = JSONValue::deserialize(read_json(sidecar));
    CHECK(json.has_value() && json->size() == 1);
    CHECK_EQ(sidecar_own_title(sidecar).value_or(""), "Ålesund loop");
    CHECK(save_sidecar_title(sidecar, "").has_value());
    CHECK(!fs::exists(sidecar));
    // Nothing to take out, and nothing there: still nothing.
    CHECK(save_sidecar_title(sidecar, "").has_value());
    CHECK(!fs::exists(sidecar));
}

void test_save_refuses_a_sidecar_that_isnt_an_object()
{
    for (auto const *contents : { "not JSON", "[1, 2]", "12" }) {
        ActivityInDir t { contents };
        auto const    sidecar = t.dir / "dummy.json";
        CHECK(!save_sidecar_title(sidecar, "Ride").has_value());
        CHECK_EQ(read_json(sidecar), contents);
    }
}

// The user's description is "notes" in the sidecar, next to the rest,
// and empty notes take it out again.
void test_save_sidecar_notes()
{
    ActivityInDir t { R"({"activityName": "Morning Ride", "title": "Ride to Niagara"})" };
    auto const    sidecar = t.dir / "dummy.json";
    CHECK(save_sidecar_notes(sidecar, "Windy.\nCoffee in Lincoln.").has_value());
    auto const json = JSONValue::deserialize(read_json(sidecar));
    CHECK(json.has_value());
    if (json) {
        CHECK_EQ(json->try_get<std::string>("notes").value_or(""), "Windy.\nCoffee in Lincoln.");
        CHECK_EQ(json->try_get<std::string>("title").value_or(""), "Ride to Niagara");
        CHECK_EQ(json->size(), 3uz);
    }
    CHECK_EQ(sidecar_titles(sidecar).own_notes.value_or(""), "Windy.\nCoffee in Lincoln.");
    CHECK(save_sidecar_notes(sidecar, "").has_value());
    CHECK(!sidecar_titles(sidecar).own_notes.has_value());
    CHECK_EQ(sidecar_own_title(sidecar).value_or(""), "Ride to Niagara");
}

// The user's description wins over Strava's, which comes back once the
// user's is gone.
void test_own_notes_win()
{
    ActivityInDir t { R"({"strava": {"id": 1, "name": "Ride", "description": "Strava's"}, "notes": "Mine"})" };
    CHECK(t.loaded);
    CHECK_EQ(t.activity.notes, "Mine");
    CHECK_EQ(t.activity.original_notes, "Strava's");
    CHECK(save_sidecar_notes(t.activity.sidecar, "").has_value());
    t.activity.read_names();
    CHECK_EQ(t.activity.notes, "Strava's");
}

void test_set_notes()
{
    ActivityInDir t { R"({"strava": {"id": 1, "name": "Ride", "description": "Strava's"}})" };
    // Strava's, saved as it was, stays Strava's.
    CHECK(t.activity.set_notes("Strava's").has_value());
    CHECK(!sidecar_titles(t.activity.sidecar).own_notes.has_value());
    CHECK(t.activity.set_notes("  Headwind.\n\nTailwind back.\n ").has_value());
    CHECK_EQ(t.activity.notes, "Headwind.\n\nTailwind back.");
    CHECK_EQ(sidecar_titles(t.activity.sidecar).own_notes.value_or(""), "Headwind.\n\nTailwind back.");
    // Loaded again, it has the description.
    Activity again { t.storage, ActivityID::dummy(ActivityFile::Fit) };
    again.depth = LoadingDepth::Deep;
    CHECK(again.load_from_dir(t.dir).value_or(false));
    CHECK_EQ(again.notes, "Headwind.\n\nTailwind back.");
    // Only white space: Strava's again, and the user's gone.
    CHECK(t.activity.set_notes(" \n ").has_value());
    CHECK_EQ(t.activity.notes, "Strava's");
    CHECK(!sidecar_titles(t.activity.sidecar).own_notes.has_value());
    // Typing Strava's in again takes the user's out too.
    CHECK(t.activity.set_notes("Mine").has_value());
    CHECK(t.activity.set_notes("Strava's").has_value());
    CHECK(!sidecar_titles(t.activity.sidecar).own_notes.has_value());
}

// Added by the Reviewer: Strava's description as it came, with a line
// break or spaces at its end, saved unchanged from the editor, is still
// Strava's: no "notes" are saved for it.
void test_set_notes_on_stravas_untrimmed_description()
{
    ActivityInDir t { R"({"strava": {"id": 1, "name": "Ride", "description": "Windy.\n"}})" };
    CHECK_EQ(t.activity.notes, "Windy.\n");
    CHECK(t.activity.set_notes("Windy.\n").has_value());
    CHECK(!sidecar_titles(t.activity.sidecar).own_notes.has_value());
}

// Added by the Reviewer: the old app's `.strava` description is what an
// empty description goes back to, as Strava's in the sidecar is.
void test_set_notes_over_a_strava_file()
{
    ActivityInDir t { R"({"activityName": "Morning Ride"})", R"({"id": 3, "name": "Old ride", "description": "From the old app"})" };
    CHECK_EQ(t.activity.original_notes, "From the old app");
    CHECK(t.activity.set_notes("Mine").has_value());
    CHECK_EQ(t.activity.notes, "Mine");
    t.activity.read_names();
    CHECK_EQ(t.activity.notes, "Mine");
    CHECK(t.activity.set_notes("").has_value());
    CHECK_EQ(t.activity.notes, "From the old app");
    CHECK(!sidecar_titles(t.activity.sidecar).own_notes.has_value());
}

// Added by the Reviewer: an activity without a sidecar gets one for its
// description, which goes again with the description, as for a name.
void test_set_notes_without_a_sidecar()
{
    ActivityInDir t { "" };
    CHECK(!fs::exists(t.activity.sidecar));
    CHECK(t.activity.set_notes("Windy").has_value());
    CHECK_EQ(sidecar_titles(t.activity.sidecar).own_notes.value_or(""), "Windy");
    CHECK(t.activity.set_notes("").has_value());
    CHECK_EQ(t.activity.notes, "");
    CHECK(!fs::exists(t.activity.sidecar));
}

// Added by the Reviewer: a sidecar that isn't JSON isn't overwritten, and
// the description stays as it was. Nor can an activity that wasn't loaded
// from the store save one.
void test_set_notes_that_fails()
{
    ActivityInDir t { "not JSON" };
    CHECK(!t.activity.set_notes("Windy").has_value());
    CHECK_EQ(t.activity.notes, "");
    CHECK_EQ(read_json(t.activity.sidecar), "not JSON");

    Storage  storage { };
    Activity activity { storage, ActivityID::dummy(ActivityFile::Fit) };
    CHECK(!activity.set_notes("Windy").has_value());
    CHECK_EQ(activity.notes, "");
}

// Added by the Reviewer: Strava's name and description, saved after the
// user wrote a description, leave it alone, and come under it.
void test_strava_after_the_users_notes()
{
    ActivityInDir t { R"({"activityName": "Morning Ride"})" };
    CHECK(t.activity.set_notes("Mine").has_value());
    CHECK(save_sidecar_strava(t.activity.sidecar, StravaTitle { .id = 17, .name = "Ride to Niagara", .description = "Strava's" }).has_value());
    CHECK_EQ(sidecar_titles(t.activity.sidecar).own_notes.value_or(""), "Mine");
    t.activity.read_names();
    CHECK_EQ(t.activity.notes, "Mine");
    CHECK_EQ(t.activity.original_notes, "Strava's");
    CHECK(t.activity.set_notes(" ").has_value());
    CHECK_EQ(t.activity.notes, "Strava's");
}

void test_rename()
{
    ActivityInDir t { R"({"name": "Morning ride"})" };
    CHECK(t.activity.rename("  Rückweg  ").has_value());
    CHECK_EQ(t.activity.title, "Rückweg");
    CHECK_EQ(sidecar_own_title(t.activity.sidecar).value_or(""), "Rückweg");
    // Loaded again, it has the name.
    Activity again { t.storage, ActivityID::dummy(ActivityFile::Fit) };
    again.depth = LoadingDepth::Deep;
    CHECK(again.load_from_dir(t.dir).value_or(false));
    CHECK_EQ(again.title, "Rückweg");
    // Only spaces: the original name again.
    CHECK(t.activity.rename("   ").has_value());
    CHECK_EQ(t.activity.title, "Morning ride");
    CHECK(!sidecar_own_title(t.activity.sidecar).has_value());
}

// Without a sidecar or a service's name, the original is the workout's.
void test_rename_back_to_the_workouts_name()
{
    ActivityInDir t { "" };
    CHECK(t.activity.rename("Hill repeats").has_value());
    // The rename made a sidecar, and the name is there after a reload.
    CHECK(fs::exists(t.dir / "dummy.json"));
    Activity again { t.storage, ActivityID::dummy(ActivityFile::Fit) };
    again.depth = LoadingDepth::Deep;
    CHECK(again.load_from_dir(t.dir).value_or(false));
    CHECK_EQ(again.title, "Hill repeats");
    CHECK(t.activity.rename("").has_value());
    CHECK_EQ(t.activity.title, "Tempo intervals");
    CHECK(!fs::exists(t.activity.sidecar));
}

// A sidecar that can't be written leaves the title as it was.
void test_rename_that_fails()
{
    ActivityInDir t { "not JSON" };
    CHECK(!t.activity.rename("Ride").has_value());
    CHECK_EQ(t.activity.title, "Tempo intervals");
}
// A name that's the same as before, also with spaces around it, isn't
// saved: no sidecar is made for it.
void test_rename_to_the_same_name()
{
    ActivityInDir t { "" };
    CHECK(t.activity.rename("Tempo intervals").has_value());
    CHECK(t.activity.rename("  Tempo intervals ").has_value());
    CHECK(t.activity.rename("").has_value());
    CHECK(!fs::exists(t.activity.sidecar));
}
// Strava's name wins over the service's, and the user's over Strava's.
// The original title is Strava's, and the notes are its description.
void test_strava_title_from_the_sidecar()
{
    ActivityInDir t { R"({"activityName": "Morning Ride", "strava": {"id": 17, "name": "Ride to Niagara", "description": "With Anna"}})" };
    CHECK(t.loaded);
    CHECK_EQ(t.activity.title, "Ride to Niagara");
    CHECK_EQ(t.activity.original_title, "Ride to Niagara");
    CHECK_EQ(t.activity.notes, "With Anna");
    ActivityInDir own { R"({"activityName": "Morning Ride", "title": "Niagara", "strava": {"id": 17, "name": "Ride to Niagara"}})" };
    CHECK_EQ(own.activity.title, "Niagara");
    CHECK_EQ(own.activity.original_title, "Ride to Niagara");
    CHECK_EQ(own.activity.notes, "");
}

// A `"strava"` that can't be read, or has an empty name, leaves the
// service's name.
void test_strava_in_the_sidecar_that_isnt_valid()
{
    for (auto const *sidecar : { R"({"name": "Morning Ride", "strava": 12})", R"({"name": "Morning Ride", "strava": {"name": "Ride"}})",
             R"({"name": "Morning Ride", "strava": {"id": 17, "name": ""}})" }) {
        ActivityInDir t { sidecar };
        CHECK(t.loaded);
        CHECK_EQ(t.activity.title, "Morning Ride");
    }
}

// The old app's `.strava` file wins over the service's name, and the
// sidecar's Strava over it. Its description is the notes until Strava's
// description has been fetched.
void test_title_from_a_strava_file()
{
    auto const    strava_file = R"({"id": 3, "name": "Old ride", "description": "From the old app"})";
    ActivityInDir t { R"({"activityName": "Morning Ride"})", strava_file };
    CHECK_EQ(t.activity.title, "Old ride");
    CHECK_EQ(t.activity.notes, "From the old app");
    ActivityInDir newer { R"({"strava": {"id": 3, "name": "New ride"}})", strava_file };
    CHECK_EQ(newer.activity.title, "New ride");
    CHECK_EQ(newer.activity.notes, "From the old app");
    ActivityInDir fetched { R"({"strava": {"id": 3, "name": "New ride", "description": ""}})", strava_file };
    CHECK_EQ(fetched.activity.notes, "");
    ActivityInDir broken { "", "not JSON" };
    CHECK(broken.loaded);
    CHECK_EQ(broken.activity.title, "Tempo intervals");
}

// Strava's name saved after the activity was loaded shows when its names
// are read again, and goes when it does.
void test_read_names_again()
{
    ActivityInDir t { R"({"activityName": "Morning Ride"})" };
    CHECK(save_sidecar_strava(t.activity.sidecar, StravaTitle { .id = 17, .name = "Ride to Niagara", .description = "With Anna" }).has_value());
    t.activity.read_names();
    CHECK_EQ(t.activity.title, "Ride to Niagara");
    CHECK_EQ(t.activity.original_title, "Ride to Niagara");
    CHECK_EQ(t.activity.notes, "With Anna");
    MUST(write_file_by_name(t.activity.sidecar.string(), std::string_view { "{}" }));
    t.activity.read_names();
    CHECK_EQ(t.activity.title, "Tempo intervals");
    CHECK_EQ(t.activity.notes, "");
}

// Saving Strava's name keeps the user's and the service's, and replaces
// what Strava had before.
void test_save_sidecar_strava()
{
    ActivityInDir t { R"({"activityName": "Morning Ride", "title": "Niagara"})" };
    auto const    sidecar = t.dir / "dummy.json";
    CHECK(save_sidecar_strava(sidecar, StravaTitle { .id = 17, .name = "Ride to Niagara" }).has_value());
    StravaTitle const described { .id = 17, .name = "Ride to Niagara", .description = "With Anna" };
    CHECK(save_sidecar_strava(sidecar, described).has_value());
    auto const names = sidecar_titles(sidecar);
    CHECK_EQ(names.service.value_or(""), "Morning Ride");
    CHECK_EQ(names.own.value_or(""), "Niagara");
    CHECK(names.strava == described);
    ActivityInDir none { "" };
    CHECK(save_sidecar_strava(none.dir / "dummy.json", described).has_value());
    CHECK(sidecar_titles(none.dir / "dummy.json").strava == described);
    ActivityInDir array { "[1, 2]" };
    CHECK(!save_sidecar_strava(array.dir / "dummy.json", described).has_value());
    CHECK_EQ(read_json(array.dir / "dummy.json"), "[1, 2]");
}

// A leg's names go in its object in "legs", by its index; a leg's Strava
// title takes the place of the activity's, and legs left without names
// drop off the end.
void test_save_leg_names()
{
    ActivityInDir     t { R"({"activityName": "Morning Multisport", "strava": {"id": 5, "name": "Morning Workout"}})" };
    auto const        sidecar = t.dir / "dummy.json";
    StravaTitle const run { .id = 17, .name = "Welland Sprint Du | Run 2" };
    CHECK(save_sidecar_strava(sidecar, run, 4).has_value());
    CHECK(save_sidecar_title(sidecar, "Run 1", 0).has_value());
    CHECK(save_sidecar_notes(sidecar, "Fast start", 0).has_value());
    auto names = sidecar_titles(sidecar);
    CHECK(!names.strava.has_value());
    CHECK_EQ(names.service.value_or(""), "Morning Multisport");
    CHECK_EQ(names.legs.size(), 5uz);
    CHECK(names.legs[4].strava == run);
    CHECK_EQ(names.legs[0].own.value_or(""), "Run 1");
    CHECK_EQ(names.legs[0].own_notes.value_or(""), "Fast start");
    CHECK(!names.legs[2].strava.has_value() && !names.legs[2].own.has_value());
    auto const stravas = sidecar_stravas(names);
    CHECK_EQ(stravas.size(), 1uz);
    CHECK(!stravas.empty() && stravas[0].leg == std::optional<size_t> { 4 } && stravas[0].title == run);

    CHECK(reject_sidecar_strava(sidecar, 17).has_value());
    names = sidecar_titles(sidecar);
    CHECK_EQ(names.legs.size(), 1uz);
    CHECK(names.strava_rejected == std::vector<u64> { 17 });
    CHECK(save_sidecar_title(sidecar, "", 0).has_value());
    CHECK(save_sidecar_notes(sidecar, "", 0).has_value());
    auto const json = JSONValue::deserialize(read_json(sidecar));
    CHECK(json.has_value() && !json->has("legs"));
}

// A "legs" that isn't a list, or a leg that isn't an object, has no names.
void test_leg_names_that_arent_valid()
{
    ActivityInDir t { R"({"legs": 12})" };
    CHECK(sidecar_titles(t.dir / "dummy.json").legs.empty());
    ActivityInDir u { R"({"legs": [12, {"title": "Swim in the bay"}]})" };
    auto const    legs = sidecar_titles(u.dir / "dummy.json").legs;
    CHECK_EQ(legs.size(), 2uz);
    CHECK(legs.size() == 2 && !legs[0].own && legs[1].own == "Swim in the bay");
    CHECK(save_sidecar_title(u.dir / "dummy.json", "Bike", 0).has_value());
    CHECK_EQ(sidecar_titles(u.dir / "dummy.json").legs[0].own.value_or(""), "Bike");
}

// A pick of gear is its name under "gear", null for no gear, and none
// without the key; anything else in the key is no pick.
void test_gear_pick_in_the_sidecar()
{
    ActivityInDir t { R"({"name": "Morning ride", "gear": "Canyon"})" };
    CHECK(t.activity.gear_pick == std::optional { GearPick { .name = "Canyon" } });
    ActivityInDir none { R"({"gear": null})" };
    CHECK(none.activity.gear_pick == std::optional { GearPick { } });
    ActivityInDir no_key { R"({"name": "Morning ride"})" };
    CHECK(!no_key.activity.gear_pick.has_value());
    for (auto const *contents : { R"({"gear": 12})", R"({"gear": ""})", R"({"gear": ["Canyon"]})" }) {
        ActivityInDir bad { contents };
        CHECK(!bad.activity.gear_pick.has_value());
    }
}

// Picking saves the name, null for no gear, and back to the default
// takes the key out, and the sidecar with it if nothing else is there.
void test_set_gear()
{
    ActivityInDir t { "" };
    auto const    sidecar = t.dir / "dummy.json";
    CHECK(t.activity.set_gear(GearPick { .name = "Pegasus blue" }).has_value());
    CHECK(sidecar_titles(sidecar).gear == std::optional { GearPick { .name = "Pegasus blue" } });
    Activity again { t.storage, ActivityID::dummy(ActivityFile::Fit) };
    again.depth = LoadingDepth::Deep;
    CHECK(again.load_from_dir(t.dir).value_or(false));
    CHECK(again.gear_pick == std::optional { GearPick { .name = "Pegasus blue" } });

    CHECK(t.activity.set_gear(GearPick { }).has_value());
    auto const json = JSONValue::deserialize(read_json(sidecar));
    CHECK(json.has_value() && json->has("gear") && json->get("gear")->is_null());
    CHECK(sidecar_titles(sidecar).gear == std::optional { GearPick { } });

    CHECK(t.activity.set_gear(std::nullopt).has_value());
    CHECK(!t.activity.gear_pick.has_value());
    CHECK(!fs::exists(sidecar));
}

// A sidecar that can't be written leaves the pick as it was.
void test_set_gear_that_fails()
{
    ActivityInDir t { "not JSON" };
    CHECK(!t.activity.set_gear(GearPick { .name = "Canyon" }).has_value());
    CHECK(!t.activity.gear_pick.has_value());
}

// A leg's pick goes in its object in "legs", and comes back with its
// names.
void test_save_leg_gear()
{
    ActivityInDir t { R"({"activityName": "Morning Multisport"})" };
    auto const    sidecar = t.dir / "dummy.json";
    CHECK(save_sidecar_gear(sidecar, GearPick { .name = "Canyon" }, 2).has_value());
    CHECK(save_sidecar_gear(sidecar, GearPick { }, 0).has_value());
    auto const names = sidecar_titles(sidecar);
    CHECK(!names.gear.has_value());
    CHECK_EQ(names.legs.size(), 3uz);
    if (names.legs.size() == 3) {
        CHECK(names.legs[0].gear == std::optional { GearPick { } });
        CHECK(!names.legs[1].gear.has_value());
        CHECK(names.legs[2].gear == std::optional { GearPick { .name = "Canyon" } });
    }
    CHECK(save_sidecar_gear(sidecar, std::nullopt, 0).has_value());
    CHECK(save_sidecar_gear(sidecar, std::nullopt, 2).has_value());
    auto const json = JSONValue::deserialize(read_json(sidecar));
    CHECK(json.has_value() && !json->has("legs"));
}

// The time of record `ix` of the two-lap activity, as the sidecar has it.
i64 two_laps_time(u32 ix)
{
    return static_cast<i64>(Start) + DateTime::FIT_TIMESTAMP_OFFSET + ix;
}

// The sidecar's laps replace the device's: two laps become three. An
// empty list is one lap.
void test_laps_from_the_sidecar()
{
    ActivityInDir t { std::format(R"({{"activityName": "Intervals", "laps": [{}, {}]}})", two_laps_time(10), two_laps_time(30)), "", two_laps() };
    CHECK(t.loaded);
    CHECK_EQ(t.activity.records.size(), 40uz);
    CHECK_EQ(t.activity.recorded.front().timestamp.timestamp, static_cast<u32>(two_laps_time(0)));
    CHECK_EQ(t.activity.laps.size(), 3uz);
    if (t.activity.laps.size() == 3) {
        CHECK_EQ(t.activity.laps[1].first_record, 10uz);
        CHECK_EQ(t.activity.laps[1].end_record, 30uz);
        CHECK_EQ(t.activity.laps[1].segment.elapsed.elapsed, 20u);
    }
    CHECK_EQ(t.activity.device_laps.size(), 2uz);
    CHECK((t.activity.lap_starts() == std::vector<i64> { two_laps_time(10), two_laps_time(30) }));
    ActivityInDir one { R"({"laps": []})", "", two_laps() };
    CHECK_EQ(one.activity.laps.size(), 1uz);
    CHECK(one.activity.user_lap_starts.has_value());
}

// Laps that aren't a list of times leave the device's.
void test_bad_laps_in_the_sidecar()
{
    for (auto const *sidecar : { R"({"laps": "1 km"})", R"({"laps": ["a"]})", R"({"laps": {}})", R"({"title": "Intervals"})" }) {
        ActivityInDir t { sidecar, "", two_laps() };
        CHECK(t.loaded);
        CHECK_EQ(t.activity.laps.size(), 2uz);
        CHECK(!t.activity.user_lap_starts.has_value());
        CHECK((t.activity.lap_starts() == std::vector<i64> { two_laps_time(20) }));
    }
}

// Setting laps saves them, keeping the rest of the sidecar, and a reload
// has them; going back to the device's removes them, and the sidecar if
// nothing else is in it.
void test_set_lap_starts()
{
    ActivityInDir t { R"({"activityName": "Intervals"})", "", two_laps() };
    CHECK(t.activity.set_lap_starts(std::vector<i64> { two_laps_time(30), two_laps_time(5) }).has_value());
    CHECK_EQ(t.activity.laps.size(), 3uz);
    CHECK_EQ(sidecar_title(t.activity.sidecar).value_or(""), "Intervals");
    CHECK((sidecar_laps(t.activity.sidecar).value_or(std::vector<i64> { }) == std::vector<i64> { two_laps_time(5), two_laps_time(30) }));
    Activity again { t.storage, ActivityID::dummy(ActivityFile::Fit) };
    again.depth = LoadingDepth::Deep;
    CHECK(again.load_from_dir(t.dir).value_or(false));
    CHECK_EQ(again.laps.size(), 3uz);

    CHECK(t.activity.set_lap_starts(std::nullopt).has_value());
    CHECK_EQ(t.activity.laps.size(), 2uz);
    CHECK_EQ(t.activity.laps[1].first_record, 20uz);
    CHECK(!sidecar_laps(t.activity.sidecar).has_value());
    CHECK_EQ(sidecar_title(t.activity.sidecar).value_or(""), "Intervals");

    ActivityInDir bare { "", "", two_laps() };
    CHECK(bare.activity.set_lap_starts(std::vector<i64> { }).has_value());
    CHECK(fs::exists(bare.activity.sidecar));
    CHECK_EQ(bare.activity.laps.size(), 1uz);
    CHECK(bare.activity.set_lap_starts(std::nullopt).has_value());
    CHECK(!fs::exists(bare.activity.sidecar));
}

// A sidecar that can't be written, and an activity without one, leave the
// laps as they were.
void test_set_lap_starts_that_fails()
{
    ActivityInDir t { "[1, 2]", "", two_laps() };
    CHECK(!t.activity.set_lap_starts(std::vector<i64> { two_laps_time(10) }).has_value());
    CHECK_EQ(t.activity.laps.size(), 2uz);
    CHECK(!t.activity.user_lap_starts.has_value());
    LoadedActivity loose { two_laps() };
    CHECK(!loose.activity.set_lap_starts(std::vector<i64> { two_laps_time(10) }).has_value());
    CHECK_EQ(loose.activity.laps.size(), 2uz);
}

// The reviewer's: laps out of order in the sidecar, and one before the
// activity, which makes no lap, still give the laps in order; and
// lap_starts() is the user's then.
void test_laps_out_of_order_in_the_sidecar()
{
    ActivityInDir t { std::format(R"({{"laps": [{}, {}, {}]}})", two_laps_time(30), two_laps_time(0) - 100, two_laps_time(10)), "", two_laps() };
    CHECK(t.loaded);
    CHECK_EQ(t.activity.laps.size(), 3uz);
    if (t.activity.laps.size() == 3) {
        CHECK_EQ(t.activity.laps[0].first_record, 0uz);
        CHECK_EQ(t.activity.laps[1].first_record, 10uz);
        CHECK_EQ(t.activity.laps[2].first_record, 30uz);
        CHECK_EQ(t.activity.laps[2].end_record, 40uz);
    }
    CHECK((t.activity.lap_starts() == std::vector<i64> { two_laps_time(0) - 100, two_laps_time(10), two_laps_time(30) }));
}

// The reviewer's: going back to the device's laps keeps the rest of the
// sidecar, here Strava's, and the sidecar with it.
void test_device_laps_keep_strava()
{
    ActivityInDir t { std::format(R"({{"laps": [{}], "strava": {{"id": 12, "name": "Ride"}}}})", two_laps_time(10)), "", two_laps() };
    CHECK_EQ(t.activity.laps.size(), 2uz);
    CHECK(t.activity.set_lap_starts(std::nullopt).has_value());
    CHECK(fs::exists(t.activity.sidecar));
    auto const json = JSONValue::deserialize(read_json(t.activity.sidecar));
    CHECK(json.has_value() && json->get("strava").has_value() && !json->get("laps").has_value());
    CHECK_EQ(t.activity.laps.size(), 2uz);
    if (t.activity.laps.size() == 2) {
        CHECK_EQ(t.activity.laps[1].first_record, 20uz);
    }
}

// An activity that wasn't loaded from a directory has nowhere to save its
// name, and keeps the one it has.
void test_rename_without_a_sidecar_path()
{
    Storage  storage { };
    Activity activity { storage, ActivityID::dummy(ActivityFile::Fit) };
    activity.title = "Morning Ride";
    activity.original_title = "Morning Ride";
    CHECK(!activity.rename("Evening Ride").has_value());
    CHECK_EQ(activity.title, "Morning Ride");
}

// The sidecar is written through a .part file, which doesn't stay behind.
void test_save_leaves_no_part_file()
{
    ActivityInDir t { R"({"activityName": "Morning Ride"})" };
    CHECK(t.activity.rename("Ride to Niagara with Anna").has_value());
    CHECK(fs::exists(t.activity.sidecar));
    CHECK(!fs::exists(t.dir / "dummy.json.part"));
}

// In a directory that can't be written, the name isn't saved, the title
// stays, and the sidecar is as it was.
void test_rename_in_a_read_only_directory()
{
    ActivityInDir   t { R"({"activityName": "Morning Ride"})" };
    std::error_code ec { };
    fs::permissions(t.dir, fs::perms::owner_read | fs::perms::owner_exec, ec);
    CHECK(!ec);
    // Root can write anyway: nothing to check then.
    if (!write_file_by_name((t.dir / "probe").string(), std::string_view { "x" })) {
        CHECK(!t.activity.rename("Rückweg").has_value());
        CHECK_EQ(t.activity.title, "Morning Ride");
        CHECK_EQ(read_json(t.activity.sidecar), R"({"activityName": "Morning Ride"})");
        CHECK(!fs::exists(t.dir / "dummy.json.part"));
    }
    fs::permissions(t.dir, fs::perms::owner_all, ec);
}

// The user's name, renamed again to the service's: that is a name of the
// user's too, and loading it again gives the same title.
void test_rename_back_to_the_services_name_by_typing_it()
{
    ActivityInDir t { R"({"activityName": "Morning Ride", "title": "Ride to Niagara"})" };
    CHECK(t.activity.rename("Morning Ride").has_value());
    CHECK_EQ(t.activity.title, "Morning Ride");
    Activity again { t.storage, ActivityID::dummy(ActivityFile::Fit) };
    CHECK(again.load_from_dir(t.dir).value_or(false));
    CHECK_EQ(again.title, "Morning Ride");
}
}

// Added by the Reviewer: a rename wins over Strava's name, and taking it
// out brings Strava's back, also when Strava's came after the rename.
void test_rename_over_stravas_title()
{
    ActivityInDir t { R"({"activityName": "Morning Ride", "strava": {"id": 17, "name": "Ride to Niagara"}})" };
    CHECK(t.activity.rename("Niagara").has_value());
    CHECK_EQ(t.activity.title, "Niagara");
    CHECK(t.activity.rename("").has_value());
    CHECK_EQ(t.activity.title, "Ride to Niagara");
    CHECK(!sidecar_own_title(t.activity.sidecar).has_value());
    CHECK(sidecar_titles(t.activity.sidecar).strava.has_value());

    ActivityInDir later { R"({"activityName": "Morning Ride"})" };
    CHECK(later.activity.rename("Niagara").has_value());
    CHECK(save_sidecar_strava(later.activity.sidecar, StravaTitle { .id = 17, .name = "Ride to Niagara" }).has_value());
    later.activity.read_names();
    CHECK_EQ(later.activity.title, "Niagara");
    CHECK(later.activity.rename("").has_value());
    CHECK_EQ(later.activity.title, "Ride to Niagara");
}

int main()
{
    test_manufacturer_is_loaded();
    test_another_manufacturer();
    test_invalid_manufacturer();
    test_without_a_file_id();
    test_message_without_a_definition();
    test_compressed_timestamp_without_a_definition();
    test_compressed_speed_of_another_type();
    test_twelve_byte_header();
    test_session_without_timer_time();
    test_session_and_lap_without_timestamp();
    test_lap_from_the_end_is_left_out();
    test_lap_without_a_start_time_is_left_out();
    test_timestamps_at_the_start();
    test_records_without_a_timestamp_are_left_out();
    test_unsupported_header_size();
    test_compressed_speed_cut_short();
    test_session_total_ascent_is_loaded();
    test_session_without_total_ascent();
    test_session_sub_sport_is_loaded();
    test_session_without_sub_sport();
    test_sub_sport_is_from_the_last_session();
    test_generic_sub_sport_is_kept();
    test_laps_work_out_their_own_climb();
    test_lap_cadence_is_from_the_recorded_cadence();
    test_records_as_recorded();
    test_range_over_a_lap();
    test_range_distance_and_moving_time();
    test_range_without_distance();
    test_range_over_a_lap_has_its_power_and_heart_rate();
    test_range_tss_is_over_the_moving_time();
    test_title_from_the_sidecar();
    test_title_from_a_wahoo_sidecar();
    test_sidecar_without_a_title();
    test_own_title_wins();
    test_strava_title_from_the_sidecar();
    test_strava_in_the_sidecar_that_isnt_valid();
    test_title_from_a_strava_file();
    test_read_names_again();
    test_laps_from_the_sidecar();
    test_bad_laps_in_the_sidecar();
    test_set_lap_starts();
    test_set_lap_starts_that_fails();
    test_laps_out_of_order_in_the_sidecar();
    test_device_laps_keep_strava();
    test_save_sidecar_strava();
    test_save_leg_names();
    test_leg_names_that_arent_valid();
    test_gear_pick_in_the_sidecar();
    test_set_gear();
    test_set_gear_that_fails();
    test_save_leg_gear();
    test_rename_over_stravas_title();
    test_save_keeps_the_rest_of_the_sidecar();
    test_save_without_a_sidecar();
    test_save_refuses_a_sidecar_that_isnt_an_object();
    test_save_sidecar_notes();
    test_own_notes_win();
    test_set_notes();
    test_set_notes_on_stravas_untrimmed_description();
    test_set_notes_over_a_strava_file();
    test_set_notes_without_a_sidecar();
    test_set_notes_that_fails();
    test_strava_after_the_users_notes();
    test_rename();
    test_rename_back_to_the_workouts_name();
    test_rename_that_fails();
    test_rename_to_the_same_name();
    test_rename_without_a_sidecar_path();
    test_save_leaves_no_part_file();
    test_rename_in_a_read_only_directory();
    test_rename_back_to_the_services_name_by_typing_it();
    return ST::Test::test_result();
}
