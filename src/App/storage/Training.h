/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * What Claude is told about the user's training for a weekly plan
 * (specs/77-weekly-plan.md): thresholds and fitness as of today, the
 * weeks before this one, and each activity of the last two weeks. All
 * from what the app already has: the summaries and the thresholds.
 */

#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include <storage/Fitness.h>
#include <storage/PaceCurve.h>
#include <storage/PowerCurve.h>
#include <storage/Summaries.h>
#include <storage/Thresholds.h>

namespace ST {

// How many weeks of totals, and days of activities, Claude gets.
constexpr int SnapshotWeeks = 6;
constexpr int SnapshotDays = 14;
// CP and critical speed are fitted over these days, as on the summaries
// screen.
constexpr int SnapshotCurveDays = 90;

// One sport's totals in a week.
struct SportTotal {
    std::string sport { }; // "running"
    size_t      count { 0 };
    float64     distance { 0 }; // m
    u32         moving { 0 };   // s
    float64     tss { 0 };

    bool operator==(SportTotal const &) const = default;
};

struct WeekTotals {
    std::chrono::year_month_day monday { };
    std::vector<SportTotal>     sports { }; // In order of moving time, most first

    bool operator==(WeekTotals const &) const = default;
};

// An activity, or a leg of a multisport one.
struct RecentActivity {
    std::chrono::year_month_day   day { };
    std::optional<FIT::sport>     sport { };
    std::optional<FIT::sub_sport> sub_sport { };
    std::string                   title { };
    float64                       distance { 0 }; // m
    u32                           moving { 0 };   // s
    u32                           ascent { 0 };   // m
    std::optional<u16>            np { };
    std::optional<TrainingStress> tss { };

    bool operator==(RecentActivity const &) const = default;
};

struct FitnessToday {
    float64 ctl { 0 };
    float64 atl { 0 };
    float64 tsb { 0 };
    float64 ramp { 0 }; // CTL gained over the last week

    bool operator==(FitnessToday const &) const = default;
};

// Each figure is none when the app doesn't have it.
struct TrainingSnapshot {
    std::chrono::year_month_day  today { };
    std::optional<Thresholds>    thresholds { };
    std::optional<FitnessToday>  fitness { };
    std::optional<CriticalPower> cp { };
    std::optional<CriticalSpeed> cs { };
    std::vector<WeekTotals>      weeks { };  // The SnapshotWeeks before this one, earliest first
    std::vector<RecentActivity>  recent { }; // The last SnapshotDays, today among them, earliest first
};

[[nodiscard]] TrainingSnapshot training_snapshot(ActivitySummaries const &summaries, ThresholdList const &thresholds, std::chrono::year_month_day today);

// An activity in a line: "Tue 8 Dec 2026: running, "Lunch run", 10.0 km,
// 0:50, 5:00/km, 80 m up, TSS 55 (from heart rate)".
[[nodiscard]] std::string activity_text(RecentActivity const &activity);

// The snapshot as Claude reads it, in km, hours and minutes, a pace per
// km for runs and walks, per 100 m for swims, and km/h for the rest.
[[nodiscard]] std::string snapshot_text(TrainingSnapshot const &snapshot);

}
