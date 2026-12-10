/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <algorithm>
#include <format>
#include <map>
#include <ranges>
#include <set>

#include <StringUtil.h>

#include <storage/Search.h>
#include <storage/Volume.h>

namespace ST {

namespace {

// Each sport and sub-sport by its name in a search.
std::optional<FIT::sport> sport_by_name(std::string_view name)
{
#undef S
#define S(V, I)                              \
    if (name == sport_name(FIT::sport::V)) { \
        return FIT::sport::V;                \
    }
    SPORT(S)
#undef S
    return { };
}

std::optional<FIT::sub_sport> sub_sport_by_name(std::string_view name)
{
#undef S
#define S(V, I)                                      \
    if (name == sub_sport_name(FIT::sub_sport::V)) { \
        return FIT::sub_sport::V;                    \
    }
    SUB_SPORT(S)
#undef S
    return { };
}

// "2025-03-14", as a day.
std::optional<std::chrono::year_month_day> parse_day(std::string_view text)
{
    auto const parts = text | std::views::split('-') | std::ranges::to<std::vector<std::string>>();
    if (parts.size() != 3) {
        return { };
    }
    auto const year = string_to_integer<int>(parts[0], 10);
    auto const month = string_to_integer<unsigned>(parts[1], 10);
    auto const day = string_to_integer<unsigned>(parts[2], 10);
    if (!year || !month || !day) {
        return { };
    }
    std::chrono::year_month_day const ret { std::chrono::year { *year }, std::chrono::month { *month }, std::chrono::day { *day } };
    return ret.ok() ? std::optional { ret } : std::nullopt;
}

// A member that may be null, as Claude answers with every member.
std::optional<JSONValue> present(JSONValue const &json, std::string_view key)
{
    auto value = json.get(key);
    if (!value || value->is_null()) {
        return { };
    }
    return value;
}

std::expected<std::optional<float64>, LibCError> optional_number(JSONValue const &json, std::string_view key)
{
    if (!present(json, key)) {
        return std::optional<float64> { };
    }
    auto const number = json.try_get<float64>(key);
    if (!number) {
        return std::unexpected(LibCError { "`{}` isn't a number", key });
    }
    return std::optional { *number };
}

std::expected<Bounds, LibCError> bounds(JSONValue const &json, std::string_view name)
{
    return Bounds {
        .min = TRY_EVAL(optional_number(json, std::format("min_{}", name))),
        .max = TRY_EVAL(optional_number(json, std::format("max_{}", name))),
    };
}

std::expected<std::optional<std::chrono::year_month_day>, LibCError> optional_day(JSONValue const &json, std::string_view key)
{
    if (!present(json, key)) {
        return std::optional<std::chrono::year_month_day> { };
    }
    auto const text = json.try_get<std::string>(key);
    auto const day = text ? parse_day(*text) : std::nullopt;
    if (!day) {
        return std::unexpected(LibCError { "`{}` isn't a date", key });
    }
    return day;
}

std::expected<std::vector<SportCondition>, LibCError> decode_sports(JSONValue const &json)
{
    std::vector<SportCondition> ret;
    auto const                  sports = present(json, "sports");
    if (!sports) {
        return ret;
    }
    if (!sports->is_array()) {
        return std::unexpected(LibCError { "`sports` isn't a list" });
    }
    for (auto ix = 0u; ix < sports->size(); ++ix) {
        auto const &entry = (*sports)[ix];
        auto const  name = entry.try_get<std::string>("sport");
        auto const  sport = name ? sport_by_name(*name) : std::nullopt;
        if (!sport) {
            return std::unexpected(LibCError { "`{}` isn't a sport", entry.serialize() });
        }
        SportCondition condition { .sport = *sport };
        if (present(entry, "sub_sport")) {
            auto const sub_name = entry.try_get<std::string>("sub_sport");
            condition.sub_sport = sub_name ? sub_sport_by_name(*sub_name) : std::nullopt;
            if (!condition.sub_sport) {
                return std::unexpected(LibCError { "`{}` isn't a sub-sport", entry.serialize() });
            }
        }
        ret.push_back(condition);
    }
    return ret;
}

std::expected<std::optional<Near>, LibCError> decode_near(JSONValue const &json)
{
    auto const near = present(json, "near");
    if (!near) {
        return std::optional<Near> { };
    }
    auto const lat = near->try_get<float64>("lat");
    auto const lon = near->try_get<float64>("lon");
    auto const radius = near->try_get<float64>("radius_km");
    if (!lat || !lon || !radius || *radius <= 0) {
        return std::unexpected(LibCError { "`near` isn't a place and a radius: `{}`", near->serialize() });
    }
    return Near {
        .centre = Coordinates { .lat = static_cast<float32>(*lat), .lon = static_cast<float32>(*lon) },
        .radius_km = *radius,
    };
}

std::expected<std::optional<Passes>, LibCError> decode_passes(JSONValue const &json)
{
    auto const passes = present(json, "passes");
    if (!passes) {
        return std::optional<Passes> { };
    }
    auto const lat = passes->try_get<float64>("lat");
    auto const lon = passes->try_get<float64>("lon");
    auto const radius = passes->try_get<float64>("radius_km");
    if (!lat || !lon || !radius || *radius <= 0) {
        return std::unexpected(LibCError { "`passes` isn't a place and a radius: `{}`", passes->serialize() });
    }
    return Passes {
        .point = Coordinates { .lat = static_cast<float32>(*lat), .lon = static_cast<float32>(*lon) },
        .radius_km = std::max(*radius, MinPassesRadius),
    };
}

std::expected<std::vector<std::string>, LibCError> decode_words(JSONValue const &json)
{
    if (!present(json, "title_words")) {
        return std::vector<std::string> { };
    }
    auto words = json.try_get_array<std::string>("title_words");
    if (!words) {
        return std::unexpected(LibCError { "`title_words` isn't a list of words" });
    }
    // A word with spaces is several words.
    std::vector<std::string> ret;
    for (auto const &word : *words) {
        for (auto const part : std::views::split(std::string_view { word }, ' ')) {
            if (!std::ranges::empty(part)) {
                ret.emplace_back(part.begin(), part.end());
            }
        }
    }
    return ret;
}

JSONValue string_schema()
{
    auto ret = JSONValue::object();
    ret.set("type", JSONValue { "string" });
    return ret;
}

// `schema`, or null.
JSONValue nullable(JSONValue const &schema)
{
    auto null = JSONValue::object();
    null.set("type", JSONValue { "null" });
    auto any_of = JSONValue::array();
    any_of.append(schema);
    any_of.append(null);
    auto ret = JSONValue::object();
    ret.set("anyOf", any_of);
    return ret;
}

JSONValue number_schema(std::string_view description)
{
    auto ret = JSONValue::object();
    ret.set("type", JSONValue { "number" });
    ret.set("description", JSONValue { std::string { description } });
    return nullable(ret);
}

JSONValue enum_schema(std::set<std::string> const &names)
{
    auto values = JSONValue::array();
    for (auto const &name : names) {
        values.append(JSONValue { name });
    }
    auto ret = string_schema();
    ret.set("enum", values);
    return ret;
}

// An object of `properties`, all of them required, as structured output
// wants it.
JSONValue object_schema(std::vector<std::pair<std::string, JSONValue>> const &properties)
{
    auto members = JSONValue::object();
    auto required = JSONValue::array();
    for (auto const &[name, schema] : properties) {
        members.set(name, schema);
        required.append(JSONValue { name });
    }
    auto ret = JSONValue::object();
    ret.set("type", JSONValue { "object" });
    ret.set("properties", members);
    ret.set("required", required);
    ret.set("additionalProperties", JSONValue { false });
    return ret;
}

JSONValue sports_schema(std::span<SportCondition const> sports)
{
    std::set<std::string> sport_names;
    std::set<std::string> sub_sport_names;
    for (auto const &condition : sports) {
        sport_names.insert(sport_name(condition.sport));
        if (condition.sub_sport) {
            sub_sport_names.insert(sub_sport_name(*condition.sub_sport));
        }
    }
    // An enum needs a value.
    if (sport_names.empty()) {
        sport_names.insert(sport_name(FIT::sport::Generic));
    }
    auto sub_sport = JSONValue::object();
    sub_sport.set("type", JSONValue { "null" });
    if (!sub_sport_names.empty()) {
        sub_sport = nullable(enum_schema(sub_sport_names));
    }
    auto items = object_schema({
        { "sport", enum_schema(sport_names) },
        { "sub_sport", sub_sport },
    });
    auto ret = JSONValue::object();
    ret.set("type", JSONValue { "array" });
    ret.set("items", items);
    return ret;
}

bool matches(ActivitySummary const &summary, ActivitySearch const &search, ActivityTracks const &tracks)
{
    if (!search.sports.empty()) {
        auto const sport_matches = [&summary](SportCondition const &condition) {
            return summary.sport == condition.sport && (!condition.sub_sport || summary.sub_sport == condition.sub_sport);
        };
        if (!std::ranges::any_of(search.sports, sport_matches)) {
            return false;
        }
    }
    if (search.from || search.to) {
        auto const day = start_day(summary);
        if ((search.from && day < *search.from) || (search.to && day > *search.to)) {
            return false;
        }
    }
    if (search.near) {
        if (!summary.start_position || distance_between(search.near->centre, *summary.start_position) > search.near->radius_km * 1000) {
            return false;
        }
    }
    if (search.passes) {
        auto const *track = summary_track(tracks, summary);
        if (!track || distance_to_track(search.passes->point, *track) > search.passes->radius_km * 1000) {
            return false;
        }
    }
    if (!search.distance_km.contains(summary.distance / 1000)
        || !search.moving_minutes.contains(summary.moving / 60.0)
        || !search.ascent_m.contains(summary.ascent)) {
        return false;
    }
    // A leg has its own title and the whole's, as the data panel shows
    // both: "Muskoka swim" finds the swim of "Muskoka 70.3".
    auto const titles = summary.activity_title.empty() ? summary.title : std::format("{} {}", summary.title, summary.activity_title);
    return search.title_words.empty() || matches_words(titles, join(search.title_words, ' '));
}

// The whole activity of the legs of a multisport file, or the one
// summary of any other.
SearchHit whole(std::span<ActivitySummary const *const> parts, ActivityID const &id)
{
    auto const &first = *parts.front();
    if (!first.leg) {
        return SearchHit {
            .id = id,
            .start = first.start,
            .sport = *first.sport,
            .sub_sport = first.sub_sport,
            .title = first.title,
            .distance = first.distance,
            .moving = first.moving,
        };
    }
    SearchHit ret { .id = id, .start = first.start, .sport = FIT::sport::Multisport, .title = first.activity_title };
    for (auto const *leg : parts) {
        ret.start = std::min(ret.start, leg->start);
        ret.distance += leg->distance;
        ret.moving += leg->moving;
    }
    return ret;
}

std::string count_text(size_t count)
{
    return std::format("{} {}", integer_to_string(count, 10, ','), (count == 1) ? "activity" : "activities");
}

}

bool Bounds::contains(float64 value) const
{
    return (!min || value >= *min) && (!max || value <= *max);
}

bool ActivitySearch::has_conditions() const
{
    return !sports.empty() || from || to || near || passes || distance_km.given() || moving_minutes.given() || ascent_m.given() || !title_words.empty();
}

std::string sport_name(FIT::sport sport)
{
    return to_lower(FIT::tag(sport));
}

std::string sub_sport_name(FIT::sub_sport sub_sport)
{
    return to_lower(FIT::tag(sub_sport));
}

std::vector<SportCondition> summary_sports(ActivitySummaries const &summaries)
{
    // By their numbers, so that the question is the same for the same
    // store.
    std::set<std::pair<int, int>> seen;
    std::vector<SportCondition>   ret;
    for (auto const &summary : summaries) {
        if (!summary.sport || summary.sport == FIT::sport::Multisport || summary.sport == FIT::sport::Transition) {
            continue;
        }
        auto const key = std::pair { static_cast<int>(*summary.sport), summary.sub_sport ? static_cast<int>(*summary.sub_sport) : -1 };
        if (seen.insert(key).second) {
            ret.push_back(SportCondition { .sport = *summary.sport, .sub_sport = summary.sub_sport });
        }
    }
    std::ranges::sort(ret, { }, [](SportCondition const &condition) {
        return std::pair { static_cast<int>(condition.sport), condition.sub_sport ? static_cast<int>(*condition.sub_sport) : -1 };
    });
    return ret;
}

JSONValue search_schema(std::span<SportCondition const> sports)
{
    auto words = JSONValue::object();
    words.set("type", JSONValue { "array" });
    words.set("items", string_schema());
    auto date = string_schema();
    date.set("format", JSONValue { "date" });
    auto near = object_schema({
        { "lat", number_schema("Latitude of the place, in degrees") },
        { "lon", number_schema("Longitude of the place, in degrees") },
        { "radius_km", number_schema("How far from the place the activity may start, in km") },
    });
    auto passes = object_schema({
        { "lat", number_schema("Latitude of the place, in degrees") },
        { "lon", number_schema("Longitude of the place, in degrees") },
        { "radius_km", number_schema("How close to the place the activity's track has to come, in km") },
    });
    return object_schema({
        { "sports", sports_schema(sports) },
        { "from", nullable(date) },
        { "to", nullable(date) },
        { "near", nullable(near) },
        { "passes", nullable(passes) },
        { "min_distance_km", number_schema("km") },
        { "max_distance_km", number_schema("km") },
        { "min_moving_minutes", number_schema("Moving time, in minutes") },
        { "max_moving_minutes", number_schema("Moving time, in minutes") },
        { "min_ascent_m", number_schema("Climbing, in metres") },
        { "max_ascent_m", number_schema("Climbing, in metres") },
        { "title_words", words },
        { "explanation", string_schema() },
    });
}

std::expected<ActivitySearch, LibCError> decode_search(JSONValue const &json)
{
    if (!json.is_object()) {
        return std::unexpected(LibCError { "The answer isn't a JSON object" });
    }
    auto const explanation = json.try_get<std::string>("explanation");
    if (!explanation) {
        return std::unexpected(LibCError { "The answer has no explanation" });
    }
    ActivitySearch ret {
        .sports = TRY_EVAL(decode_sports(json)),
        .from = TRY_EVAL(optional_day(json, "from")),
        .to = TRY_EVAL(optional_day(json, "to")),
        .near = TRY_EVAL(decode_near(json)),
        .passes = TRY_EVAL(decode_passes(json)),
        .distance_km = TRY_EVAL(bounds(json, "distance_km")),
        .moving_minutes = TRY_EVAL(bounds(json, "moving_minutes")),
        .ascent_m = TRY_EVAL(bounds(json, "ascent_m")),
        .title_words = TRY_EVAL(decode_words(json)),
        .explanation = *explanation,
    };
    return ret;
}

std::vector<SearchHit> run_search(ActivitySummaries const &summaries, ActivitySearch const &search, ActivityTracks const &tracks)
{
    if (!search.has_conditions()) {
        return { };
    }
    // A multisport file's legs, together, in the order of the summaries.
    std::map<std::string_view, std::vector<ActivitySummary const *>> by_file;
    std::set<std::string_view>                                       matched;
    for (auto const &summary : summaries) {
        if (!summary.sport) {
            continue;
        }
        by_file[summary.source.file].push_back(&summary);
        if (matches(summary, search, tracks)) {
            matched.insert(summary.source.file);
        }
    }
    std::vector<SearchHit> ret;
    for (auto const file : matched) {
        if (auto const id = file_activity(file); id) {
            ret.push_back(whole(by_file[file], *id));
        }
    }
    std::ranges::sort(ret, std::greater { }, &SearchHit::start);
    return ret;
}

std::string results_prompt(ActivitySearch const &search, size_t count, bool incomplete)
{
    return std::format("{} — {}{}", search.explanation, count_text(count), incomplete ? " so far: still reading the activities" : "");
}

std::string no_matches_message(ActivitySearch const &search, bool incomplete)
{
    return std::format("No activities found: {}{}", search.explanation,
        incomplete ? "\n\nThe activities are still being read, so there may be some later." : "");
}

std::string not_a_search_message(ActivitySearch const &search)
{
    return std::format("{}\n\nI can search by sport, date, place, distance, time, climbing and title.", search.explanation);
}

}
