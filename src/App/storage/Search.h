/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * A search for activities, as Claude makes it from a question in plain
 * words, and running it over the summaries, and for a search through a
 * place, over the tracks. See specs/72-ask-for-activities.md and
 * specs/75-through-and-along.md.
 */

#pragma once

#include <chrono>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <Error.h>
#include <JSON.h>

#include <Coordinates.h>
#include <fit/Profile.h>
#include <storage/Summaries.h>
#include <storage/Types.h>

namespace ST {

// A sport, and if it's given, only that sub-sport of it: running, or
// trail running.
struct SportCondition {
    FIT::sport                    sport { FIT::sport::Generic };
    std::optional<FIT::sub_sport> sub_sport { };

    bool operator==(SportCondition const &) const = default;
};

// A minimum, a maximum, both or neither, inclusive.
struct Bounds {
    std::optional<float64> min { };
    std::optional<float64> max { };

    [[nodiscard]] bool given() const { return min || max; }
    [[nodiscard]] bool contains(float64 value) const;
    bool               operator==(Bounds const &) const = default;
};

// Within `radius_km` of a place.
struct Near {
    Coordinates centre { };
    float64     radius_km { 0 };

    bool operator==(Near const &) const = default;
};

// The track comes within `radius_km` of a place: through or past it.
struct Passes {
    Coordinates point { };
    float64     radius_km { 0 };

    bool operator==(Passes const &) const = default;
};

// A search through a place is never narrower than this: Claude puts a
// town up to ~650 m from where it is.
constexpr float64 MinPassesRadius = 1; // km

// What to look for: an activity matches when it meets every condition
// that's given. The explanation says how Claude read the question.
struct ActivitySearch {
    std::vector<SportCondition>                sports { };
    std::optional<std::chrono::year_month_day> from { }; // Local days, inclusive
    std::optional<std::chrono::year_month_day> to { };
    std::optional<Near>                        near { };   // Where it starts
    std::optional<Passes>                      passes { }; // Where it goes
    Bounds                                     distance_km { };
    Bounds                                     moving_minutes { };
    Bounds                                     ascent_m { };
    std::vector<std::string>                   title_words { };
    std::string                                explanation { };

    // Without any, it isn't a search: the question was about something
    // else, and nothing is listed rather than everything.
    [[nodiscard]] bool has_conditions() const;
    bool               operator==(ActivitySearch const &) const = default;
};

// The name of a sport and of a sub-sport in a search: FIT's, in lower
// case, "running", "trail".
[[nodiscard]] std::string sport_name(FIT::sport sport);
[[nodiscard]] std::string sub_sport_name(FIT::sub_sport sub_sport);

// The sports and sub-sports there are in the summaries, for the question
// to Claude, in the order of FIT's numbers. Not multisport or
// transitions: a multisport activity's legs have their own sports.
[[nodiscard]] std::vector<SportCondition> summary_sports(ActivitySummaries const &summaries);

// The JSON schema of a search, as Claude answers with it: a sport is one
// of `sports`.
[[nodiscard]] JSONValue search_schema(std::span<SportCondition const> sports);

// A search from Claude's JSON, which search_schema() describes. An error
// says what's wrong with it, for the log.
[[nodiscard]] std::expected<ActivitySearch, LibCError> decode_search(JSONValue const &json);

// An activity a search found: the whole of a multisport one.
struct SearchHit {
    ActivityID                    id;
    i64                           start { 0 }; // Unix time
    FIT::sport                    sport { FIT::sport::Generic };
    std::optional<FIT::sub_sport> sub_sport { };
    std::string                   title { };
    float64                       distance { 0 }; // m
    u32                           moving { 0 };   // s

    bool operator==(SearchHit const &) const = default;
};

// The activities in the summaries that match, newest first. A multisport
// activity matches when one of its legs does, and is listed once. None
// for a search without conditions. `tracks` is only needed for `passes`:
// an activity without a track doesn't pass anywhere.
[[nodiscard]] std::vector<SearchHit> run_search(ActivitySummaries const &summaries, ActivitySearch const &search, ActivityTracks const &tracks = { });

// The results list's prompt: the explanation and the count. While the
// summaries are still being read, it says there may be more.
[[nodiscard]] std::string results_prompt(ActivitySearch const &search, size_t count, bool incomplete);

// What's said when nothing matches, and when the question isn't a search.
[[nodiscard]] std::string no_matches_message(ActivitySearch const &search, bool incomplete);
[[nodiscard]] std::string not_a_search_message(ActivitySearch const &search);

}
