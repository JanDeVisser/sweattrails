/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests loading a pool swim, built byte by byte with TestFit.h: its
 * lengths, the records made from them, its laps and moving time. See
 * specs/76-pool-swims.md.
 */

#include <ctime>
#include <filesystem>
#include <format>
#include <string>

#include <FileIO.h>

#include <storage/Activity.h>
#include <storage/Legs.h>
#include <storage/Storage.h>

#include <TestApp.h>
#include <TestFit.h>

using namespace ST;
using namespace ST::Test;

namespace {

constexpr u8  Swimming = 5;
constexpr u8  LapSwimming = 17;
constexpr u8  Invalid8 = 0xFF;
constexpr u16 Invalid16 = 0xFFFF;

struct PoolSession {
    u8                 sport { Swimming };
    u8                 sub_sport { LapSwimming };
    u32                start { 0 };
    u32                count { 90 };
    u32                distance { 75 }; // m
    std::optional<u16> pool_cm { 2500 };
};

void add_pool_session(FITBuilder &fit, PoolSession const &session)
{
    fit.definition(0, 18,
        {
            { .num = 253, .size = 4, .base_type = Uint32 },
            { .num = 2, .size = 4, .base_type = Uint32 },
            { .num = 5, .size = 1, .base_type = Enum },
            { .num = 6, .size = 1, .base_type = Enum },
            { .num = 7, .size = 4, .base_type = Uint32 },
            { .num = 8, .size = 4, .base_type = Uint32 },
            { .num = 9, .size = 4, .base_type = Uint32 },
            { .num = 44, .size = 2, .base_type = Uint16 },
        });
    fit.message(0);
    fit.u32_le(Start + session.start + session.count);
    fit.u32_le(Start + session.start);
    fit.byte(session.sport);
    fit.byte(session.sub_sport);
    // The timer runs through the rests, as the 2025 watch's does.
    fit.u32_le(session.count * 1000);
    fit.u32_le(session.count * 1000);
    fit.u32_le(session.distance * 100);
    fit.u16_le(session.pool_cm.value_or(Invalid16));
}

// An active length of `seconds` with 15 strokes at 30 a minute, or a rest
// without them.
void add_length(FITBuilder &fit, u32 start, u32 seconds, bool active = true)
{
    fit.definition(6, 101,
        {
            { .num = 2, .size = 4, .base_type = Uint32 },
            { .num = 3, .size = 4, .base_type = Uint32 },
            { .num = 4, .size = 4, .base_type = Uint32 },
            { .num = 5, .size = 2, .base_type = Uint16 },
            { .num = 6, .size = 2, .base_type = Uint16 },
            { .num = 7, .size = 1, .base_type = Enum },
            { .num = 9, .size = 1, .base_type = Uint8 },
            { .num = 12, .size = 1, .base_type = Enum },
        });
    fit.message(6);
    fit.u32_le(Start + start);
    fit.u32_le(seconds * 1000);
    fit.u32_le(seconds * 1000);
    fit.u16_le(active ? 15 : Invalid16);
    fit.u16_le(active ? static_cast<u16>(25'000 / seconds) : Invalid16);
    fit.byte(active ? 0 : Invalid8); // Freestyle
    fit.byte(active ? 30 : Invalid8);
    fit.byte(active ? 1 : 0);
}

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

// A record per length as the 910XT writes them: a distance and a speed,
// and no timestamp.
void add_untimed_record(FITBuilder &fit, u32 distance)
{
    fit.definition(2, 20,
        {
            { .num = 253, .size = 4, .base_type = Uint32 },
            { .num = 5, .size = 4, .base_type = Uint32 },
            { .num = 6, .size = 2, .base_type = Uint16 },
        });
    fit.message(2);
    fit.u32_le(0xFFFFFFFF);
    fit.u32_le(distance * 100);
    fit.u16_le(1250);
}

// Two intervals of two and one length, with a rest lap between them: as
// the 2025 watch makes them, with a heart rate a second.
std::string swim_fit(LoadingDepth depth = LoadingDepth::Deep)
{
    FITBuilder fit;
    add_file_id(fit, 1);
    if (depth == LoadingDepth::Deep) {
        add_records(fit, 90, 120, 0);
    }
    add_length(fit, 0, 20);
    add_length(fit, 20, 20);
    add_length(fit, 40, 30, false);
    add_length(fit, 70, 20);
    add_lap(fit, 0, 40);
    add_lap(fit, 40, 30);
    add_lap(fit, 70, 20);
    add_pool_session(fit, { });
    return fit.file();
}

struct Loaded {
    Storage  storage { };
    Activity activity { storage, ActivityID::dummy(ActivityFile::Fit) };
    bool     loaded { false };

    explicit Loaded(std::string const &file, LoadingDepth depth = LoadingDepth::Deep)
    {
        activity.depth = depth;
        auto const res = activity.load_from_slice(file);
        loaded = res.has_value() && *res;
    }
};

void test_lengths_are_read()
{
    Loaded      t { swim_fit() };
    auto const &a = t.activity;
    CHECK(t.loaded);
    CHECK(a.is_pool_swim());
    CHECK_EQ(a.lengths.size(), 4uz);
    CHECK_EQ(a.pool_length.value_or(0), 25.0f);
    CHECK(a.lengths[0].active);
    CHECK(!a.lengths[2].active);
    CHECK_EQ(a.lengths[0].strokes.value_or(0), 15);
}

void test_records_from_lengths()
{
    Loaded      t { swim_fit() };
    auto const &a = t.activity;
    CHECK(!a.is_stub());
    CHECK_EQ(a.recorded.size(), 90uz);
    CHECK_EQ(a.recorded[10].speed.value_or(0), 1.25f);
    CHECK_EQ(a.recorded[10].cadence.value_or(0), 30);
    // The heart rate is the file's, the power isn't.
    CHECK_EQ(a.recorded[10].heart_rate.value_or(0), 120);
    CHECK(!a.recorded[10].power);
    CHECK(!a.recorded[50].speed);
    CHECK_EQ(a.recorded[50].distance.value_or(0), 50.0f);
}

void test_moving_time_leaves_out_the_rests()
{
    Loaded      t { swim_fit() };
    auto const &a = t.activity;
    CHECK_EQ(a.segment.moving.elapsed, 60u);
    CHECK_EQ(a.segment.elapsed.elapsed, 90u);
    CHECK(a.segment.swim.has_value());
    CHECK_EQ(a.segment.swim->lengths, 3uz);
}

void test_moving_time_on_a_shallow_load()
{
    Loaded t { swim_fit(LoadingDepth::Shallow), LoadingDepth::Shallow };
    CHECK(t.loaded);
    CHECK_EQ(t.activity.segment.moving.elapsed, 60u);
    CHECK_EQ(t.activity.lengths.size(), 4uz);
    CHECK(t.activity.records.empty());
}

void test_rest_lap()
{
    Loaded      t { swim_fit() };
    auto const &laps = t.activity.laps;
    CHECK_EQ(laps.size(), 3uz);
    CHECK_EQ(laps[0].title, "");
    CHECK_EQ(laps[1].title, "Rest");
    CHECK_EQ(laps[0].segment.moving.elapsed, 40u);
    CHECK_EQ(laps[1].segment.moving.elapsed, 0u);
    CHECK_EQ(laps[2].segment.swim->lengths, 1uz);
    CHECK_EQ(laps[2].first_record, 70uz);
}

void test_range_moving_time()
{
    Loaded      t { swim_fit() };
    auto const &a = t.activity;
    // From 0:10, halfway through the first length, to 0:80, halfway
    // through the last, with the rest in between.
    auto const range = range_segment(a, 10, 80);
    CHECK(range.has_value());
    CHECK_EQ(range->moving.elapsed, 40u);
    CHECK_EQ(range->swim->lengths, 2uz);
}

void test_untimed_records()
{
    // The 910XT's: a record per length without a time, which made it a
    // stub. Its lengths give it records.
    FITBuilder fit;
    add_file_id(fit, 1);
    add_untimed_record(fit, 25);
    add_length(fit, 0, 20);
    add_untimed_record(fit, 50);
    add_length(fit, 20, 20);
    add_lap(fit, 0, 40);
    add_pool_session(fit, { .count = 40, .distance = 50, .pool_cm = { } });
    Loaded      t { fit.file() };
    auto const &a = t.activity;
    CHECK(t.loaded);
    CHECK(!a.is_stub());
    CHECK_EQ(a.recorded.size(), 40uz);
    // Without the session's pool length, from its distance.
    CHECK_EQ(a.pool_length.value_or(0), 25.0f);
}

void test_second_session_keeps_its_records()
{
    // The swim, then the watch recording on: a generic session with its
    // own records.
    FITBuilder fit;
    add_file_id(fit, 1);
    add_length(fit, 0, 20);
    add_length(fit, 20, 20);
    add_lap(fit, 0, 40);
    add_records(fit, 60, 100, 0, 40);
    add_lap(fit, 40, 60);
    add_pool_session(fit, { .count = 40, .distance = 50 });
    add_pool_session(fit, { .sport = 0, .sub_sport = 0, .start = 40, .count = 60, .distance = 0, .pool_cm = { } });
    Loaded      t { fit.file() };
    auto const &a = t.activity;
    CHECK(t.loaded);
    CHECK(a.is_multisport());
    CHECK(!a.is_pool_swim());
    CHECK_EQ(a.recorded.size(), 100uz);
    CHECK(a.recorded[10].speed.has_value());
    CHECK_EQ(a.recorded[40].timestamp.timestamp, a.recorded[0].timestamp.timestamp + 40);
    CHECK_EQ(a.recorded[40].heart_rate.value_or(0), 100);
    CHECK_EQ(a.legs[0].segment.moving.elapsed, 40u);
    CHECK(!a.legs[1].pool_length);

    auto const swim = leg_activity(a, 0);
    CHECK(swim.is_pool_swim());
    CHECK_EQ(swim.records.size(), 40uz);
    CHECK_EQ(swim.pool_length.value_or(0), 25.0f);
    CHECK(!leg_activity(a, 1).is_pool_swim());
}

// Laps the user made before, in the sidecar, would cut through lengths:
// a pool swim keeps the watch's.
void test_user_laps_ignored()
{
    namespace fs = std::filesystem;
    auto const dir = fs::temp_directory_path() / std::format("sweattrails-pool-swim-{}", std::time(nullptr));
    fs::create_directories(dir);
    auto const first = static_cast<i64>(Start) + DateTime::FIT_TIMESTAMP_OFFSET;
    MUST(write_file_by_name((dir / "dummy.fit").string(), swim_fit()));
    MUST(write_file_by_name((dir / "dummy.json").string(), std::format(R"({{"laps": [{}]}})", first + 10)));
    Storage  storage { };
    Activity a { storage, ActivityID::dummy(ActivityFile::Fit) };
    a.depth = LoadingDepth::Deep;
    CHECK(a.load_from_dir(dir).value_or(false));
    CHECK(!a.user_lap_starts);
    CHECK_EQ(a.laps.size(), 3uz);
    std::error_code ec { };
    fs::remove_all(dir, ec);
}

// A lap's timestamp can be a second after the next lap's start (product
// 2691): a length starting in that second belongs to the next lap only.
void test_laps_dont_share_lengths()
{
    FITBuilder fit;
    add_file_id(fit, 1);
    add_records(fit, 60, 120, 0);
    add_length(fit, 0, 20);
    add_length(fit, 20, 20);
    add_length(fit, 40, 20);
    for (auto const start : { 0u, 20u, 40u }) {
        fit.definition(1, 19,
            {
                { .num = 253, .size = 4, .base_type = Uint32 },
                { .num = 2, .size = 4, .base_type = Uint32 },
                { .num = 7, .size = 4, .base_type = Uint32 },
                { .num = 8, .size = 4, .base_type = Uint32 },
            });
        fit.message(1);
        fit.u32_le(Start + start + 21);
        fit.u32_le(Start + start);
        fit.u32_le(20'500);
        fit.u32_le(20'500);
    }
    add_pool_session(fit, { .count = 60, .distance = 75 });
    Loaded      t { fit.file() };
    auto const &laps = t.activity.laps;
    CHECK(t.loaded);
    CHECK_EQ(laps.size(), 3uz);
    size_t total { 0 };
    for (auto const &lap : laps) {
        total += lap.segment.swim ? lap.segment.swim->lengths : 0;
        CHECK_EQ(lap.segment.swim->lengths, 1uz);
    }
    CHECK_EQ(total, 3uz);
}

void test_not_a_pool_swim()
{
    // Open water has no lengths.
    FITBuilder fit;
    add_file_id(fit, 1);
    add_records(fit, 60, 100, 0);
    add_pool_session(fit, { .sub_sport = 18, .count = 60, .pool_cm = { } });
    Loaded t { fit.file() };
    CHECK(t.loaded);
    CHECK(!t.activity.is_pool_swim());
    CHECK_EQ(t.activity.recorded.size(), 60uz);
}

}

int main()
{
    test_lengths_are_read();
    test_records_from_lengths();
    test_moving_time_leaves_out_the_rests();
    test_moving_time_on_a_shallow_load();
    test_rest_lap();
    test_range_moving_time();
    test_untimed_records();
    test_second_session_keeps_its_records();
    test_user_laps_ignored();
    test_laps_dont_share_lengths();
    test_not_a_pool_swim();
    return test_result();
}
