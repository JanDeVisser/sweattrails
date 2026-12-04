/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Asking Claude, Anthropic's model, to turn a question about the user's
 * activities into a search, which the app runs itself. Claude gets the
 * question, today's date and the sports there are, nothing else. See
 * specs/72-ask-for-activities.md.
 */

#pragma once

#include <chrono>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <Error.h>
#include <JSON.h>

#include <Http.h>
#include <storage/Search.h>

namespace ST {

// The environment variable with the API key, which wins over the
// settings, as Anthropic's own tools look for it.
constexpr char const AnthropicKeyVariable[] = "ANTHROPIC_API_KEY";

// Small and fast: a search is a small task.
constexpr char const DefaultClaudeModel[] = "claude-haiku-5-5";

// How long the user waits for an answer.
constexpr long ClaudeTimeout = 30; // s

// The settings' `"anthropic": { "api_key": "...", "model": "..." }`.
struct ClaudeSettings {
    std::string api_key { };
    std::string model { DefaultClaudeModel };

    bool operator==(ClaudeSettings const &) const = default;
};

// From the settings, with the key from the environment variable's value
// if it has one. None without a key: Claude isn't set up.
[[nodiscard]] std::optional<ClaudeSettings> claude_settings(JSONValue const &settings, std::optional<std::string_view> variable);

// What Claude is told: the question, today's date, and the sports there
// are.
struct SearchQuestion {
    std::string                 question { };
    std::chrono::year_month_day today { };
    std::vector<SportCondition> sports { };
};

// The request for a search, for structured output: the answer is a JSON
// search, as search_schema() describes it.
[[nodiscard]] HttpRequest search_request(ClaudeSettings const &settings, SearchQuestion const &question);

// Why there's no search.
struct AskError {
    enum class Kind {
        Unreachable, // No answer, or an error from the API: `message` says which
        Unreadable,  // An answer that isn't a search, which is in `answer` for the log
    };
    Kind        kind { Kind::Unreachable };
    std::string message { };
    std::string answer { };
};

using AskResult = std::expected<ActivitySearch, AskError>;

// The search in Claude's answer to search_request().
[[nodiscard]] AskResult parse_search_answer(std::expected<HttpResponse, LibCError> const &response);

// Asks, and reads the answer.
[[nodiscard]] AskResult ask_claude(HttpFetch const &fetch, ClaudeSettings const &settings, SearchQuestion const &question);

}
