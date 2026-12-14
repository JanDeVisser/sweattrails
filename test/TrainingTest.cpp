/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests what Claude is told about the user's training for a weekly plan
 * (specs/77-weekly-plan.md).
 */

#include <chrono>
#include <ctime>
#include <string>

#include <storage/Training.h>

#include <TestApp.h>

using namespace ST;

namespace chrono = std::chrono;

namespace {

chrono::year_month_day date(int year, unsigned month, unsigned day)
{
    return chrono::year { year } / chrono::month { month } / chrono::day { day };
}

// Noon on a day, in the computer's time zone, as the store goes by.
i64 local_noon(chrono::year_month_day day)
{
    std::tm tm {
        .tm_sec = 0,
        .tm_min = 0,
        .tm_hour = 12,
        .tm_mday = static_cast<int>(static_cast<unsigned>(day.day())),
        .tm_mon = static_cast<int>(static_cast<unsigned>(day.month())) - 1,
        .tm_year = static_cast<int>(day.year()) - 1900,
        .tm_isdst = -1,
    };
    return static_cast<i64>(std::mktime(&tm));
}

// A Thursday.
auto const Today = date(2026, 12, 17);

ThresholdList const Thresholds { { .from = date(2026, 1, 1), .ftp = 250, .lthr_running = 170 } };

// An hour at an NP of 250 W, 30 km: TSS 100 at an FTP of 250.
ActivitySummary ride(chrono::year_month_day day)
{
    return ActivitySummary {
        .start = local_noon(day),
        .sport = FIT::sport::Cycling,
        .distance = 30000,
        .moving = 3600,
        .ascent = 300,
        .np = 250,
        .title = "Ride",
    };
}

// An hour at 170 bpm, 12 km: hrTSS 100 at an LTHR of 170.
ActivitySummary run(chrono::year_month_day day)
{
    return ActivitySummary {
        .start = local_noon(day),
        .sport = FIT::sport::Running,
        .distance = 12000,
        .moving = 3600,
        .hr_load = 170.0 * 170 * 3600,
        .title = "Run",
    };
}

ActivitySummaries summaries()
{
    auto treadmill = run(date(2026, 12, 9));
    treadmill.sub_sport = FIT::sub_sport::treadmill;
    treadmill.title = "Treadmill";
    // A triathlon's legs: the swim and the transition.
    ActivitySummary swim {
        .start = local_noon(date(2026, 12, 16)),
        .sport = FIT::sport::Swimming,
        .distance = 1500,
        .moving = 1800,
        .leg = 0,
        .title = "Swim",
    };
    ActivitySummary transition {
        .start = local_noon(date(2026, 12, 16)) + 1800,
        .sport = FIT::sport::Transition,
        .moving = 120,
        .leg = 1,
    };
    // A file that can't be read.
    ActivitySummary unreadable { .start = local_noon(date(2026, 12, 10)) };
    return {
        run(date(2026, 10, 26)), // Before the six weeks
        run(date(2026, 11, 2)),  // The first of them
        ride(date(2026, 12, 3)), // Not among the 14 days
        ride(date(2026, 12, 7)),
        run(date(2026, 12, 8)),
        treadmill,
        unreadable,
        ride(date(2026, 12, 15)),
        swim,
        transition,
        run(date(2026, 12, 18)), // After today: a clock that's off
    };
}

void test_thresholds_and_fitness()
{
    auto const snapshot = training_snapshot(summaries(), Thresholds, Today);
    CHECK(snapshot.today == Today);
    CHECK(snapshot.thresholds && snapshot.thresholds->ftp == 250.0);
    CHECK(snapshot.thresholds && !snapshot.thresholds->lthr_cycling);
    CHECK(snapshot.fitness.has_value());
    if (snapshot.fitness) {
        CHECK(snapshot.fitness->ctl > 0);
        CHECK(snapshot.fitness->atl > snapshot.fitness->ctl);
    }
    // No power or pace curves in these summaries.
    CHECK(!snapshot.cp);
    CHECK(!snapshot.cs);
}

void test_weeks()
{
    auto const snapshot = training_snapshot(summaries(), Thresholds, Today);
    CHECK_EQ(snapshot.weeks.size(), 6uz);
    if (snapshot.weeks.size() != 6) {
        return;
    }
    CHECK(snapshot.weeks[0].monday == date(2026, 11, 2));
    CHECK(snapshot.weeks[0].sports == (std::vector<SportTotal> { { .sport = "running", .count = 1, .distance = 12000, .moving = 3600, .tss = 100 } }));
    CHECK(snapshot.weeks[1].sports.empty());
    CHECK(snapshot.weeks[4].sports == (std::vector<SportTotal> { { .sport = "cycling", .count = 1, .distance = 30000, .moving = 3600, .tss = 100 } }));
    // The treadmill run is a run; the ride on Monday and the runs.
    CHECK(snapshot.weeks[5].monday == date(2026, 12, 7));
    CHECK(snapshot.weeks[5].sports == (std::vector<SportTotal> {
              { .sport = "running", .count = 2, .distance = 24000, .moving = 7200, .tss = 200 },
              { .sport = "cycling", .count = 1, .distance = 30000, .moving = 3600, .tss = 100 },
          }));
}

void test_recent()
{
    auto const               snapshot = training_snapshot(summaries(), Thresholds, Today);
    std::vector<std::string> titles;
    for (auto const &activity : snapshot.recent) {
        titles.push_back(activity.title);
    }
    // From 4 Dec to today: not the transition, nor the file that can't be
    // read, nor tomorrow's.
    CHECK_EQ(titles, (std::vector<std::string> { "Ride", "Run", "Treadmill", "Ride", "Swim" }));
    if (snapshot.recent.size() == 5) {
        CHECK(snapshot.recent[1].tss == (TrainingStress { .value = 100, .heart_rate = true }));
        CHECK(snapshot.recent[3].np == u16 { 250 });
        CHECK(!snapshot.recent[4].tss);
    }
}

// The windows' edges: the 14 days start 13 days before today, and the six
// weeks end on the Sunday before this week's Monday.
void test_window_edges()
{
    ActivitySummaries const edges {
        run(date(2026, 12, 3)),  // 14 days before today: out
        run(date(2026, 12, 4)),  // 13 days before: in
        run(date(2026, 12, 13)), // Sunday: the last week's
        run(date(2026, 12, 14)), // This week's Monday: not in the weeks
        run(date(2026, 12, 17)), // Today
    };
    auto const snapshot = training_snapshot(edges, Thresholds, Today);
    CHECK_EQ(snapshot.recent.size(), 4uz);
    if (snapshot.recent.size() == 4) {
        CHECK(snapshot.recent.front().day == date(2026, 12, 4));
        CHECK(snapshot.recent.back().day == date(2026, 12, 17));
    }
    CHECK_EQ(snapshot.weeks.size(), 6uz);
    if (snapshot.weeks.size() == 6) {
        CHECK(snapshot.weeks[5].monday == date(2026, 12, 7));
        CHECK_EQ(snapshot.weeks[5].sports.size(), 1uz);
        if (snapshot.weeks[5].sports.size() == 1) {
            CHECK_EQ(snapshot.weeks[5].sports[0].count, 1u);
        }
        // 3 Dec is in the week before, 4 Dec's Friday too.
        CHECK_EQ(snapshot.weeks[4].sports.size(), 1uz);
        if (snapshot.weeks[4].sports.size() == 1) {
            CHECK_EQ(snapshot.weeks[4].sports[0].count, 2u);
        }
    }
    // On a Monday, the week before is the last of the six, and nothing of
    // this week's is in them.
    auto const monday = training_snapshot(edges, Thresholds, date(2026, 12, 14));
    CHECK(monday.weeks.back().monday == date(2026, 12, 7));
    CHECK(monday.weeks.back().sports.size() == 1 && monday.weeks.back().sports[0].count == 1u);
    // On a Sunday, the week is still this one.
    auto const sunday = training_snapshot(edges, Thresholds, date(2026, 12, 20));
    CHECK(sunday.weeks.back().monday == date(2026, 12, 7));
}

// Without thresholds, there's no TSS and no fitness, and the rest is
// there.
void test_without_thresholds()
{
    auto const snapshot = training_snapshot(summaries(), { }, Today);
    CHECK(!snapshot.thresholds);
    CHECK(!snapshot.fitness);
    CHECK_EQ(snapshot.recent.size(), 5uz);
    CHECK(std::ranges::none_of(snapshot.recent, [](RecentActivity const &activity) { return activity.tss.has_value(); }));
    CHECK(snapshot.weeks.size() == 6 && snapshot.weeks[0].sports.size() == 1 && snapshot.weeks[0].sports[0].tss == 0);
}

void test_activity_text()
{
    CHECK_EQ(activity_text(RecentActivity {
                 .day = date(2026, 12, 8),
                 .sport = FIT::sport::Running,
                 .title = "Lunch run",
                 .distance = 10000,
                 .moving = 3000,
                 .ascent = 80,
                 .tss = TrainingStress { .value = 55.4, .heart_rate = true },
             }),
        "Tue 8 Dec 2026: running, \"Lunch run\", 10.0 km, 0:50, 5:00/km, 80 m up, TSS 55 (from heart rate)");
    CHECK_EQ(activity_text(RecentActivity {
                 .day = date(2026, 12, 9),
                 .sport = FIT::sport::Swimming,
                 .sub_sport = FIT::sub_sport::lap_swimming,
                 .distance = 1500,
                 .moving = 1800,
             }),
        "Wed 9 Dec 2026: swimming (lap_swimming), 1.5 km, 0:30, 2:00/100 m");
    CHECK_EQ(activity_text(RecentActivity {
                 .day = date(2026, 12, 10),
                 .sport = FIT::sport::Cycling,
                 .title = "Zwift",
                 .distance = 30000,
                 .moving = 3600,
                 .np = 240,
                 .tss = TrainingStress { .value = 92 },
             }),
        "Thu 10 Dec 2026: cycling, \"Zwift\", 30.0 km, 1:00, 30.0 km/h, NP 240 W, TSS 92");
    // Strength training: no distance, so no pace.
    CHECK_EQ(activity_text(RecentActivity { .day = date(2026, 12, 11), .sport = FIT::sport::Training, .moving = 2700 }),
        "Fri 11 Dec 2026: training, 0:45");
}

void test_snapshot_text()
{
    auto const text = snapshot_text(training_snapshot(summaries(), Thresholds, Today));
    CHECK(text.contains("- FTP: 250 W\n"));
    CHECK(text.contains("- Lactate threshold heart rate, running: 170 bpm\n"));
    CHECK(!text.contains("heart rate, cycling"));
    CHECK(text.contains("- Today: CTL "));
    CHECK(!text.contains("Critical power"));
    CHECK(text.contains("- Week of Mon 2 Nov 2026: running: 1 activity, 12.0 km, 1:00, TSS 100\n"));
    CHECK(text.contains("- Week of Mon 9 Nov 2026: no activities\n"));
    CHECK(text.contains("- Week of Mon 7 Dec 2026: running: 2 activities, 24.0 km, 2:00, TSS 200; cycling: 1 activity"));
    CHECK(text.contains("- Wed 16 Dec 2026: swimming, \"Swim\", 1.5 km, 0:30, 2:00/100 m"));

    auto const empty = snapshot_text(training_snapshot({ }, { }, Today));
    CHECK(empty.starts_with("Weekly totals of the 6 weeks before this one"));
    CHECK(empty.ends_with("today included:\n- None"));
}

void test_critical_power_and_speed_text()
{
    TrainingSnapshot snapshot {
        .today = Today,
        .cp = CriticalPower { .cp = 288.4, .w_prime = 18300 },
        .cs = CriticalSpeed { .cs = 1000.0 / 252, .d_prime = 210.2 },
    };
    auto const text = snapshot_text(snapshot);
    CHECK(text.contains("- Critical power over the last 90 days: CP 288 W, W' 18.3 kJ\n"));
    CHECK(text.contains("close to a threshold pace: 4:12/km, D' 210 m\n"));
}

}

int main()
{
    test_thresholds_and_fitness();
    test_weeks();
    test_recent();
    test_window_edges();
    test_without_thresholds();
    test_activity_text();
    test_snapshot_text();
    test_critical_power_and_speed_text();
    return ST::Test::test_result();
}
