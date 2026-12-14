/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <algorithm>
#include <cmath>
#include <format>
#include <map>

#include <StringUtil.h>

#include <storage/Training.h>
#include <storage/Volume.h>

namespace ST {

namespace chrono = std::chrono;

namespace {

chrono::sys_days days_before(chrono::year_month_day day, int count)
{
    return chrono::sys_days { day } - chrono::days { count };
}

chrono::sys_days monday_before(chrono::year_month_day day)
{
    chrono::sys_days const days { day };
    return days - (chrono::weekday { days } - chrono::Monday);
}

// Multisport is in its legs, and a transition isn't training.
bool counts(ActivitySummary const &summary)
{
    return summary.sport && summary.sport != FIT::sport::Multisport && summary.sport != FIT::sport::Transition;
}

std::string sport_text(FIT::sport sport)
{
    return to_lower(FIT::tag(sport));
}

// "running (treadmill)"; without a sub-sport, or a generic one, "running".
std::string sport_text(std::optional<FIT::sport> sport, std::optional<FIT::sub_sport> sub_sport)
{
    if (!sport) {
        return "unknown sport";
    }
    if (!sub_sport || *sub_sport == FIT::sub_sport::generic) {
        return sport_text(*sport);
    }
    return std::format("{} ({})", sport_text(*sport), to_lower(FIT::tag(*sub_sport)));
}

// "1:05", hours and minutes.
std::string duration_text(u32 seconds)
{
    return std::format("{}:{:02}", seconds / 3600, (seconds % 3600) / 60);
}

std::string distance_text(float64 metres)
{
    return std::format("{:.1f} km", metres / 1000);
}

// "5:06", minutes and seconds.
std::string minutes_text(float64 seconds)
{
    auto const whole = static_cast<long>(std::lround(seconds));
    return std::format("{}:{:02}", whole / 60, whole % 60);
}

// A run's or a walk's pace per km, a swim's per 100 m, anything else's
// speed. None without a distance or a time.
std::optional<std::string> pace_text(std::optional<FIT::sport> sport, float64 distance, u32 moving)
{
    if (distance <= 0 || moving == 0) {
        return { };
    }
    switch (sport.value_or(FIT::sport::Generic)) {
    case FIT::sport::Running:
    case FIT::sport::Walking:
    case FIT::sport::Hiking:
        return std::format("{}/km", minutes_text(moving / (distance / 1000)));
    case FIT::sport::Swimming:
        return std::format("{}/100 m", minutes_text(moving / (distance / 100)));
    default:
        return std::format("{:.1f} km/h", distance / moving * 3.6);
    }
}

// "Tue 8 Dec 2026".
std::string day_text(chrono::year_month_day day)
{
    return std::format("{:%a} {} {:%b} {}", chrono::weekday { chrono::sys_days { day } }, static_cast<unsigned>(day.day()), day.month(), static_cast<int>(day.year()));
}

std::string total_text(SportTotal const &total)
{
    auto ret = std::format("{}: {} {}, {}, {}", total.sport, total.count, (total.count == 1) ? "activity" : "activities", distance_text(total.distance), duration_text(total.moving));
    if (total.tss > 0) {
        ret += std::format(", TSS {}", std::lround(total.tss));
    }
    return ret;
}

std::string week_text(WeekTotals const &week)
{
    auto const sports = week.sports.empty()
        ? std::string { "no activities" }
        : join(week.sports, "; ", [](SportTotal const &total) { return total_text(total); });
    return std::format("- Week of {}: {}", day_text(week.monday), sports);
}

std::vector<WeekTotals> week_totals(ActivitySummaries const &summaries, ThresholdList const &thresholds, chrono::year_month_day today)
{
    auto const              this_monday = monday_before(today);
    auto const              first = this_monday - chrono::weeks { SnapshotWeeks };
    std::vector<WeekTotals> ret;
    for (auto week = 0; week < SnapshotWeeks; ++week) {
        ret.push_back(WeekTotals { .monday = chrono::year_month_day { first + chrono::weeks { week } } });
    }
    std::vector<std::map<std::string, SportTotal>> by_sport(SnapshotWeeks);
    for (auto const &summary : summaries) {
        auto const day = chrono::sys_days { start_day(summary) };
        if (!counts(summary) || day < first || day >= this_monday) {
            continue;
        }
        auto const week = (day - first).count() / 7;
        auto const sport = sport_text(*summary.sport);
        auto      &total = by_sport[week].try_emplace(sport, SportTotal { .sport = sport }).first->second;
        ++total.count;
        total.distance += summary.distance;
        total.moving += summary.moving;
        if (auto const stress = summary_stress(summary, thresholds); stress) {
            total.tss += stress->value;
        }
    }
    for (auto week = 0; week < SnapshotWeeks; ++week) {
        for (auto const &[_, total] : by_sport[week]) {
            ret[week].sports.push_back(total);
        }
        std::ranges::stable_sort(ret[week].sports, std::ranges::greater { }, &SportTotal::moving);
    }
    return ret;
}

std::vector<RecentActivity> recent_activities(ActivitySummaries const &summaries, ThresholdList const &thresholds, chrono::year_month_day today)
{
    auto const                  first = days_before(today, SnapshotDays - 1);
    std::vector<RecentActivity> ret;
    for (auto const &summary : summaries) {
        auto const day = start_day(summary);
        if (!counts(summary) || chrono::sys_days { day } < first || chrono::sys_days { day } > chrono::sys_days { today }) {
            continue;
        }
        ret.push_back(RecentActivity {
            .day = day,
            .sport = summary.sport,
            .sub_sport = summary.sub_sport,
            .title = summary.title,
            .distance = summary.distance,
            .moving = summary.moving,
            .ascent = summary.ascent,
            .np = summary.np,
            .tss = summary_stress(summary, thresholds),
        });
    }
    return ret;
}

std::optional<FitnessToday> fitness_today(ActivitySummaries const &summaries, ThresholdList const &thresholds, chrono::year_month_day today)
{
    if (thresholds.empty()) {
        return { };
    }
    auto const days = fitness_days(summaries, thresholds, today);
    auto const ix = fitness_day_at(days, today);
    if (!ix) {
        return { };
    }
    auto const &day = days[*ix];
    return FitnessToday { .ctl = day.ctl, .atl = day.atl, .tsb = day.tsb, .ramp = ramp_rate(days, *ix) };
}

}

TrainingSnapshot training_snapshot(ActivitySummaries const &summaries, ThresholdList const &thresholds, chrono::year_month_day today)
{
    auto const first = chrono::year_month_day { days_before(today, SnapshotCurveDays - 1) };
    return TrainingSnapshot {
        .today = today,
        .thresholds = thresholds_on(thresholds, today),
        .fitness = fitness_today(summaries, thresholds, today),
        .cp = critical_power(best_curve(summaries, first, today)),
        .cs = critical_speed(best_pace_curve(summaries, first, today)),
        .weeks = week_totals(summaries, thresholds, today),
        .recent = recent_activities(summaries, thresholds, today),
    };
}

std::string activity_text(RecentActivity const &activity)
{
    std::vector<std::string> parts { sport_text(activity.sport, activity.sub_sport) };
    if (!activity.title.empty()) {
        parts.push_back(std::format("\"{}\"", activity.title));
    }
    if (activity.distance > 0) {
        parts.push_back(distance_text(activity.distance));
    }
    parts.push_back(duration_text(activity.moving));
    if (auto const pace = pace_text(activity.sport, activity.distance, activity.moving); pace) {
        parts.push_back(*pace);
    }
    if (activity.ascent > 0) {
        parts.push_back(std::format("{} m up", activity.ascent));
    }
    if (activity.np) {
        parts.push_back(std::format("NP {} W", *activity.np));
    }
    if (activity.tss) {
        parts.push_back(std::format("TSS {}{}", std::lround(activity.tss->value), activity.tss->heart_rate ? " (from heart rate)" : ""));
    }
    return std::format("{}: {}", day_text(activity.day), join(parts, ", "));
}

std::string snapshot_text(TrainingSnapshot const &snapshot)
{
    std::vector<std::string> lines;
    if (auto const &thresholds = snapshot.thresholds; thresholds) {
        if (thresholds->ftp) {
            lines.push_back(std::format("FTP: {} W", std::lround(*thresholds->ftp)));
        }
        if (thresholds->lthr_running) {
            lines.push_back(std::format("Lactate threshold heart rate, running: {} bpm", std::lround(*thresholds->lthr_running)));
        }
        if (thresholds->lthr_cycling) {
            lines.push_back(std::format("Lactate threshold heart rate, cycling: {} bpm", std::lround(*thresholds->lthr_cycling)));
        }
    }
    if (auto const &fitness = snapshot.fitness; fitness) {
        lines.push_back(std::format("Today: CTL {}, ATL {}, TSB {}; CTL changed by {:+.1f} over the last 7 days",
            std::lround(fitness->ctl), std::lround(fitness->atl), std::lround(fitness->tsb), fitness->ramp));
    }
    if (auto const &cp = snapshot.cp; cp) {
        lines.push_back(std::format("Critical power over the last {} days: CP {} W, W' {:.1f} kJ", SnapshotCurveDays, std::lround(cp->cp), cp->w_prime / 1000));
    }
    if (auto const &cs = snapshot.cs; cs) {
        lines.push_back(std::format("Critical speed over the last {} days of outdoor runs, close to a threshold pace: {}/km, D' {} m",
            SnapshotCurveDays, minutes_text(1000 / cs->cs), std::lround(cs->d_prime)));
    }
    std::string ret;
    if (!lines.empty()) {
        ret = join(lines, "\n", [](std::string const &line) { return std::format("- {}", line); }) + "\n\n";
    }
    ret += std::format("Weekly totals of the {} weeks before this one, Monday to Sunday:\n", SnapshotWeeks);
    ret += join(snapshot.weeks, "\n", [](WeekTotals const &week) { return week_text(week); });
    ret += std::format("\n\nActivities of the last {} days, today included:\n", SnapshotDays);
    ret += snapshot.recent.empty()
        ? std::string { "- None" }
        : join(snapshot.recent, "\n", [](RecentActivity const &activity) { return std::format("- {}", activity_text(activity)); });
    return ret;
}

}
