/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <format>
#include <set>
#include <system_error>

#include <FileIO.h>
#include <JSONSchema.h>
#include <Logging.h>

#include <storage/Plan.h>
#include <storage/Volume.h>

namespace ST {

namespace chrono = std::chrono;

namespace {

std::string day_text(chrono::year_month_day day)
{
    return std::format("{:%F}", chrono::sys_days { day });
}

std::expected<PlanDay, LibCError> decode_day(JSONValue const &json, chrono::year_month_day date)
{
    auto const plan = json.try_get<std::string>("plan");
    if (!plan) {
        return std::unexpected(LibCError { std::format("{} has no plan", day_text(date)) });
    }
    auto const sport = json.try_get<std::string>("sport");
    return PlanDay {
        .date = date,
        .sport = sport ? PlanSport_by_name(*sport) : PlanSport::Other,
        .plan = *plan,
    };
}

}

char const *PlanSport_name(PlanSport sport)
{
    switch (sport) {
#undef S
#define S(V, N)        \
    case PlanSport::V: \
        return N;
        PLANSPORTS(S)
#undef S
    }
    return "other";
}

PlanSport PlanSport_by_name(std::string_view name)
{
#undef S
#define S(V, N)              \
    if (name == N) {         \
        return PlanSport::V; \
    }
    PLANSPORTS(S)
#undef S
    return PlanSport::Other;
}

chrono::year_month_day monday_of(chrono::year_month_day day)
{
    chrono::sys_days const days { day };
    return chrono::year_month_day { days - (chrono::weekday { days } - chrono::Monday) };
}

std::string week_heading(chrono::year_month_day monday)
{
    return std::format("Week of {} {:%b} {}", static_cast<unsigned>(monday.day()), monday.month(), static_cast<int>(monday.year()));
}

JSONValue plan_schema()
{
    std::set<std::string> sports;
#undef S
#define S(V, N) sports.insert(N);
    PLANSPORTS(S)
#undef S
    auto date = string_schema();
    date.set("format", JSONValue { "date" });
    auto const day = object_schema({
        { "date", date },
        { "sport", enum_schema(sports) },
        { "plan", string_schema() },
    });
    return object_schema({
        { "week", date },
        { "days", array_schema(day) },
        { "notes", string_schema() },
    });
}

std::expected<WeekPlan, LibCError> decode_plan(JSONValue const &json, chrono::year_month_day monday)
{
    if (!json.is_object()) {
        return std::unexpected(LibCError { "The plan isn't a JSON object" });
    }
    auto const days = json.get("days");
    if (!days || !days->is_array()) {
        return std::unexpected(LibCError { "The plan has no days" });
    }
    WeekPlan ret { .monday = monday };
    if (days->size() != ret.days.size()) {
        return std::unexpected(LibCError { std::format("The plan has {} days, not 7", days->size()) });
    }
    for (auto ix = 0uz; ix < ret.days.size(); ++ix) {
        auto const date = chrono::year_month_day { chrono::sys_days { monday } + chrono::days { ix } };
        ret.days[ix] = TRY_EVAL(decode_day((*days)[ix], date));
    }
    ret.notes = json.try_get<std::string>("notes").value_or("");
    return ret;
}

JSONValue encode_plan(WeekPlan const &plan)
{
    auto days = JSONValue::array();
    for (auto const &day : plan.days) {
        auto json = JSONValue::object();
        json.set("date", JSONValue { day_text(day.date) });
        json.set("sport", JSONValue { PlanSport_name(day.sport) });
        json.set("plan", JSONValue { day.plan });
        days.append(json);
    }
    auto ret = JSONValue::object();
    ret.set("week", JSONValue { day_text(plan.monday) });
    ret.set("days", days);
    ret.set("notes", JSONValue { plan.notes });
    return ret;
}

WeekPlan merge_plan(std::optional<WeekPlan> const &old, WeekPlan answer, chrono::year_month_day today)
{
    if (!old || old->monday != answer.monday) {
        return answer;
    }
    for (auto ix = 0uz; ix < answer.days.size(); ++ix) {
        if (chrono::sys_days { answer.days[ix].date } < chrono::sys_days { today }) {
            answer.days[ix] = old->days[ix];
        }
    }
    return answer;
}

fs::path plans_dir(fs::path const &config_dir)
{
    return config_dir / "plans";
}

fs::path plan_md_path(fs::path const &config_dir)
{
    return config_dir / "PLAN.md";
}

fs::path plan_file(fs::path const &dir, chrono::year_month_day monday)
{
    return dir / std::format("{}.json", day_text(monday));
}

std::optional<WeekPlan> read_plan(fs::path const &dir, chrono::year_month_day monday)
{
    auto const      path = plan_file(dir, monday);
    std::error_code error;
    if (!fs::exists(path, error)) {
        return { };
    }
    auto const text = read_file_by_name(path.string());
    if (!text) {
        warning(Storage, "Can't read {}: {}", path.string(), text.error().to_string());
        return { };
    }
    auto const json = JSONValue::deserialize(*text);
    if (!json) {
        warning(Storage, "{} isn't JSON", path.string());
        return { };
    }
    auto plan = decode_plan(*json, monday);
    if (!plan) {
        warning(Storage, "{} isn't a plan: {}", path.string(), plan.error().to_string());
        return { };
    }
    return std::move(*plan);
}

std::expected<void, LibCError> write_plan(fs::path const &dir, WeekPlan const &plan)
{
    TRY(ensure_directory(dir));
    return write_file_atomically(plan_file(dir, plan.monday), encode_plan(plan).serialize());
}

std::optional<chrono::year_month_day> earliest_plan(fs::path const &dir)
{
    std::optional<chrono::year_month_day> ret;
    std::error_code                       error;
    // Not a range-for: its ++ throws on an error, as a file going while
    // it's read; increment() with an error code doesn't.
    for (fs::directory_iterator it { dir, error }; !error && it != fs::directory_iterator { }; it.increment(error)) {
        auto const &path = it->path();
        if (path.extension() != ".json") {
            continue;
        }
        auto const day = parse_day(path.stem().string());
        if (!day || monday_of(*day) != *day) {
            continue;
        }
        if (!ret || chrono::sys_days { *day } < chrono::sys_days { *ret }) {
            ret = day;
        }
    }
    return ret;
}

}
