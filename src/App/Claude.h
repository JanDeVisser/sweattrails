/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Asking Claude, Anthropic's model, for an answer in JSON, with an API
 * key, or else with the login of `ant`, Anthropic's command line tool
 * (specs/74-claude-login.md). And the first thing asked: to turn a
 * question about the user's activities into a search, which the app runs
 * itself. Claude gets the question, today's date, the sports there are
 * and, unless the settings say not to, the user's hotspots, nothing
 * else. See specs/72-ask-for-activities.md and
 * specs/73-ambiguous-places.md. The weekly plan is in WeeklyPlan.h.
 */

#pragma once

#include <chrono>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <Error.h>
#include <JSON.h>
#include <Program.h>

#include <Http.h>
#include <storage/Hotspots.h>
#include <storage/Search.h>

namespace ST {

// The environment variable with the API key, which wins over the
// settings, as Anthropic's own tools look for it.
constexpr char const AnthropicKeyVariable[] = "ANTHROPIC_API_KEY";

// Small and fast: a search is a small task.
constexpr char const DefaultClaudeModel[] = "claude-haiku-5-5";

// A weekly plan takes more thought (specs/77-weekly-plan.md).
constexpr char const DefaultPlanModel[] = "claude-sonnet-5-5";

// How long the user waits for an answer.
constexpr long ClaudeTimeout = 30; // s

// How long `ant` gets to give a token: it may have to refresh it first.
constexpr std::chrono::seconds AntTimeLimit { 5 };

// The settings' `"anthropic": { "api_key": "...", "model": "...",
// "plan_model": "...", "send_hotspots": false }`.
struct ClaudeSettings {
    // Empty: ask with `ant`'s login.
    std::string api_key { };
    // `ant`, when there's no key.
    std::filesystem::path ant { };
    std::string           model { DefaultClaudeModel };
    std::string           plan_model { DefaultPlanModel };
    // On when missing; anything but `true` turns it off, as a setting
    // about privacy is safest read.
    bool send_hotspots { true };

    bool operator==(ClaudeSettings const &) const = default;
};

// From the settings, with the key from the environment variable's value
// if it has one. Without a key, the caller looks for `ant`.
[[nodiscard]] ClaudeSettings claude_settings(JSONValue const &settings, std::optional<std::string_view> variable);

// What a request is sent with: the API key, or a token from `ant`.
struct ClaudeAuth {
    enum class Kind {
        ApiKey,
        Token,
    };
    Kind        kind { Kind::ApiKey };
    std::string secret { };
};

// One request: Claude's instructions, the user's message, and the
// schema the answer follows, with what suits the task.
struct ClaudeCall {
    std::string model { DefaultClaudeModel };
    std::string system { };
    std::string message { };
    JSONValue   schema { };
    std::string effort { "low" };
    int         max_tokens { 4096 };
    long        timeout { ClaudeTimeout }; // s
};

// The request for structured output: the answer is JSON, as
// `call.schema` describes it.
[[nodiscard]] HttpRequest claude_request(ClaudeAuth const &auth, ClaudeCall const &call);

// What Claude is told: the question, today's date, the sports there
// are, and where the user is active, so that it places an ambiguous name
// there. No hotspots when the settings say not to send them.
struct SearchQuestion {
    std::string                 question { };
    std::chrono::year_month_day today { };
    std::vector<SportCondition> sports { };
    std::vector<Hotspot>        hotspots { };
};

// The request for a search, for structured output: the answer is a JSON
// search, as search_schema() describes it.
[[nodiscard]] HttpRequest search_request(ClaudeSettings const &settings, ClaudeAuth const &auth, SearchQuestion const &question);

// Why there's no search.
struct AskError {
    enum class Kind {
        Unreachable, // No answer, or an error from the API: `message` says which
        Unreadable,  // An answer that isn't a search, which is in `answer` for the log
        NotLoggedIn, // `ant` gave no token: `message` is what it said
    };
    Kind        kind { Kind::Unreachable };
    std::string message { };
    std::string answer { };
};

// An answer that is JSON: as Claude wrote it, for the log, and read.
struct ClaudeAnswer {
    std::string text { };
    JSONValue   json { };
};

// The JSON in Claude's answer to a claude_request(), or why there's
// none.
[[nodiscard]] std::expected<ClaudeAnswer, AskError> claude_answer(std::expected<HttpResponse, LibCError> const &response);

// An Unreadable error, logged with the answer.
[[nodiscard]] AskError unreadable_answer(std::string message, std::string answer);

// What `decode`, from the JSON to a T or an error, makes of `answer`.
// An answer it can't decode is unreadable.
template<typename T, typename Decode>
std::expected<T, AskError> decode_answer(std::expected<ClaudeAnswer, AskError> const &answer, Decode const &decode)
{
    if (!answer) {
        return std::unexpected(answer.error());
    }
    auto ret = decode(answer->json);
    if (!ret) {
        return std::unexpected(unreadable_answer(ret.error().to_string(), answer->text));
    }
    return std::move(*ret);
}

using AskResult = std::expected<ActivitySearch, AskError>;

// The search in Claude's answer to search_request().
[[nodiscard]] AskResult parse_search_answer(std::expected<HttpResponse, LibCError> const &response);

// Runs a program, such as `ant`, for its output: run_program() in the
// app, a fake in the tests.
using ProgramRunner = std::function<std::expected<ProgramOutput, LibCError>(std::vector<std::string> const &command)>;

// The key, or a token from `ant auth print-credentials`, which `ant`
// refreshes when it needs to. Never kept: asked for each question.
[[nodiscard]] std::expected<ClaudeAuth, AskError> claude_auth(ClaudeSettings const &settings, ProgramRunner const &run);

// Logs in, asks, and reads the JSON in the answer.
[[nodiscard]] std::expected<ClaudeAnswer, AskError> ask_claude_json(HttpFetch const &fetch, ProgramRunner const &run, ClaudeSettings const &settings, ClaudeCall const &call);

// Asks for a search, and reads it.
[[nodiscard]] AskResult ask_claude(HttpFetch const &fetch, ProgramRunner const &run, ClaudeSettings const &settings, SearchQuestion const &question);

// What needs Claude, to start a sentence: "Asking for activities", "A
// weekly plan".
constexpr char const AskingForActivities[] = "Asking for activities";

// How to log in, or to set a key, when there's neither, for `what`, with
// what `ant` said when it gave no token. Windows has no `ant`: there
// it's only about the key.
[[nodiscard]] std::string no_login_message(std::string_view what, std::optional<std::string_view> ant_said);

}
