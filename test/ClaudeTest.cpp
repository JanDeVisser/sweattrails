/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests asking Claude for a search: the settings, the request, and
 * reading canned answers (specs/72-ask-for-activities.md), and sending
 * the hotspots (specs/73-ambiguous-places.md).
 */

#include <chrono>
#include <format>
#include <set>
#include <string>

#include <JSON.h>

#include <Claude.h>

#include <TestApp.h>

using namespace ST;
using namespace std::chrono;

namespace {

JSONValue parse(std::string_view text)
{
    return MUST_EVAL(JSONValue::deserialize(text));
}

void test_settings()
{
    auto const settings = parse(R"({ "anthropic": { "api_key": " sk-settings ", "model": "claude-sonnet-5-5" } })");
    // The environment wins, as for Garmin's key.
    CHECK(claude_settings(settings, "sk-env") == (ClaudeSettings { .api_key = "sk-env", .model = "claude-sonnet-5-5" }));
    CHECK(claude_settings(settings, { }) == (ClaudeSettings { .api_key = "sk-settings", .model = "claude-sonnet-5-5" }));
    CHECK(claude_settings(settings, "  ") == (ClaudeSettings { .api_key = "sk-settings", .model = "claude-sonnet-5-5" }));
    CHECK(claude_settings(parse(R"({ "anthropic": { "api_key": "sk" } })"), { }) == (ClaudeSettings { .api_key = "sk", .model = "claude-haiku-5-5" }));
    CHECK(claude_settings(parse(R"({ "anthropic": { "model": "claude-sonnet-5-5" } })"), "sk-env") == (ClaudeSettings { .api_key = "sk-env", .model = "claude-sonnet-5-5" }));
    // Without a key, Claude isn't set up.
    CHECK(!claude_settings(parse(R"({ "anthropic": { "api_key": "" } })"), { }));
    CHECK(!claude_settings(parse(R"({ })"), { }));
    CHECK(!claude_settings(JSONValue { }, { }));
}

// Sending the hotspots is on when the setting is missing or `true`, and
// off for anything else.
void test_send_hotspots()
{
    auto const sends = [](std::string_view anthropic) {
        auto const settings = claude_settings(parse(std::format(R"({{ "anthropic": {{ "api_key": "sk"{} }} }})", anthropic)), { });
        return settings && settings->send_hotspots;
    };
    CHECK(sends(""));
    CHECK(sends(R"(, "send_hotspots": true)"));
    CHECK(!sends(R"(, "send_hotspots": false)"));
    CHECK(!sends(R"(, "send_hotspots": "false")"));
    CHECK(!sends(R"(, "send_hotspots": "no")"));
    CHECK(!sends(R"(, "send_hotspots": 1)"));
    CHECK(!sends(R"(, "send_hotspots": null)"));
    CHECK(claude_settings(parse("{ }"), "sk-env")->send_hotspots);
}

SearchQuestion question()
{
    return SearchQuestion {
        .question = "runs in Toronto last year",
        .today = year_month_day { year { 2026 }, December, day { 4 } },
        .sports = { { .sport = FIT::sport::Running }, { .sport = FIT::sport::Running, .sub_sport = FIT::sub_sport::trail }, { .sport = FIT::sport::Cycling } },
    };
}

// The system prompt of the request for `asked`.
std::string system_of(SearchQuestion const &asked)
{
    auto const request = search_request(ClaudeSettings { .api_key = "sk-test" }, asked);
    return parse(request.body).try_get<std::string>("system").value_or("");
}

// The hotspots, in order, without the number of activities.
void test_request_with_hotspots()
{
    auto asked = question();
    asked.hotspots = {
        { .centre = { .lat = 43.45f, .lon = -80.49f }, .radius_km = 6, .activities = 3127 },
        { .centre = { .lat = 43.65f, .lon = -79.38f }, .radius_km = 9, .activities = 412 },
    };
    auto const system = system_of(asked);
    auto const kitchener = system.find("- 43.45, -80.49, within 6 km");
    auto const toronto = system.find("- 43.65, -79.38, within 9 km");
    CHECK(kitchener != std::string::npos);
    CHECK(toronto != std::string::npos);
    CHECK(kitchener < toronto);
    CHECK(system.contains("the first of these areas"));
    CHECK(!system.contains("3127"));
    CHECK(!system.contains("412"));
}

void test_request_without_hotspots()
{
    auto const system = system_of(question());
    CHECK(!system.contains("active in these areas"));
    CHECK(!system.contains("within 6 km"));
    // Either way, the explanation names the place chosen, with its town.
    CHECK(system.contains("\"Union St, Kitchener\""));
}

// The question, today and the sports, and nothing else.
void test_request()
{
    auto const request = search_request(ClaudeSettings { .api_key = "sk-test", .model = "claude-haiku-5-5" }, question());
    CHECK_EQ(request.method, "POST");
    CHECK_EQ(request.url, "https://api.anthropic.com/v1/messages");
    CHECK_EQ(request.timeout, 30L);
    std::set<std::string> const headers { request.headers.begin(), request.headers.end() };
    CHECK(headers.contains("x-api-key: sk-test"));
    CHECK(headers.contains("anthropic-version: 2026-10-21"));
    CHECK(headers.contains("Content-Type: application/json"));

    auto const            body = parse(request.body);
    std::set<std::string> keys;
    for (auto it = body.obj_begin(); it != body.obj_end(); ++it) {
        keys.insert(it->first);
    }
    CHECK(keys == (std::set<std::string> { "model", "max_tokens", "system", "messages", "output_config" }));
    CHECK(body.try_get<std::string>("model") == "claude-haiku-5-5");
    auto const system = body.try_get<std::string>("system").value_or("");
    CHECK(system.contains("Friday 4 December 2026 (2026-12-04)"));
    CHECK(system.contains("running, running (sub_sport trail), cycling"));
    auto const messages = body.get("messages");
    CHECK(messages && messages->size() == 1);
    if (messages && messages->size() == 1) {
        CHECK((*messages)[0].try_get<std::string>("role") == "user");
        CHECK((*messages)[0].try_get<std::string>("content") == "runs in Toronto last year");
    }
    auto const output_config = body.get("output_config");
    CHECK(output_config.has_value());
    if (output_config) {
        CHECK(output_config->try_get<std::string>("effort") == "low");
        auto const format = output_config->get("format");
        CHECK(format && format->try_get<std::string>("type") == "json_schema");
        auto const schema = format ? format->get("schema") : std::nullopt;
        CHECK(schema && schema->serialize() == search_schema(question().sports).serialize());
    }
}

// The API's answer, with `text` as its text block, after a thinking
// block.
HttpResponse answer(std::string_view text, std::string_view stop_reason = "end_turn")
{
    auto thinking = JSONValue::object();
    thinking.set("type", JSONValue { "thinking" });
    thinking.set("thinking", JSONValue { "" });
    auto block = JSONValue::object();
    block.set("type", JSONValue { "text" });
    block.set("text", JSONValue { std::string { text } });
    auto content = JSONValue::array();
    content.append(thinking);
    content.append(block);
    auto json = JSONValue::object();
    json.set("type", JSONValue { "message" });
    json.set("role", JSONValue { "assistant" });
    json.set("content", content);
    json.set("stop_reason", JSONValue { std::string { stop_reason } });
    return HttpResponse { .status = 200, .body = json.serialize() };
}

constexpr char const Search[] = R"({ "sports": [ { "sport": "running", "sub_sport": null } ], "from": "2025-01-01", "to": "2025-12-31",
    "near": { "lat": 43.65, "lon": -79.38, "radius_km": 25 }, "min_distance_km": null, "max_distance_km": null,
    "min_moving_minutes": null, "max_moving_minutes": null, "min_ascent_m": null, "max_ascent_m": null,
    "title_words": [], "explanation": "Runs within 25 km of Toronto, in 2025" })";

void test_answer()
{
    auto const search = parse_search_answer(answer(Search));
    CHECK(search.has_value());
    if (search) {
        CHECK_EQ(search->explanation, "Runs within 25 km of Toronto, in 2025");
        CHECK(search->near.has_value());
        CHECK(search->has_conditions());
    }
}

// Quotes in the explanation are escaped in Claude's JSON, which is
// escaped again in the API's: Jan's "Union St" question.
void test_answer_with_quotes()
{
    auto const search = parse_search_answer(answer(R"({"explanation":"Searching activity titles for \"Union St\", since the city is unknown and I can't place the street on a map.","from":null,"max_ascent_m":null,"max_distance_km":null,"max_moving_minutes":null,"min_ascent_m":null,"min_distance_km":null,"min_moving_minutes":null,"near":null,"sports":[],"title_words":["Union St"],"to":null})"));
    CHECK(search.has_value());
    if (search) {
        CHECK(search->explanation.starts_with(R"(Searching activity titles for "Union St", since)"));
        CHECK_EQ(search->title_words, (std::vector<std::string> { "Union", "St" }));
    }
}

void test_unreachable()
{
    auto const offline = parse_search_answer(std::unexpected(LibCError { std::string { "Couldn't resolve host name" } }));
    CHECK(!offline && offline.error().kind == AskError::Kind::Unreachable);
    if (!offline) {
        CHECK(offline.error().message.contains("Couldn't resolve host name"));
    }
    auto const bad_key = parse_search_answer(HttpResponse {
        .status = 401,
        .body = R"({ "type": "error", "error": { "type": "authentication_error", "message": "invalid x-api-key" } })",
    });
    CHECK(!bad_key && bad_key.error().kind == AskError::Kind::Unreachable);
    if (!bad_key) {
        CHECK_EQ(bad_key.error().message, "invalid x-api-key (HTTP 401)");
    }
    auto const overloaded = parse_search_answer(HttpResponse { .status = 529, .body = "<html>" });
    CHECK(!overloaded && overloaded.error().kind == AskError::Kind::Unreachable);
    if (!overloaded) {
        CHECK_EQ(overloaded.error().message, "HTTP 529");
    }
}

// Each is unreadable, with the answer for the log.
void test_unreadable()
{
    auto const check = [](HttpResponse const &response, std::string_view in_answer) {
        auto const result = parse_search_answer(response);
        CHECK(!result && result.error().kind == AskError::Kind::Unreadable);
        if (!result) {
            CHECK(result.error().answer.contains(in_answer));
        }
    };
    check(answer(Search, "refusal"), "refusal");
    check(answer(R"({ "sports": [)", "max_tokens"), "max_tokens");
    check(answer("Here are your runs"), "Here are your runs");
    check(answer(R"({ "sports": [ { "sport": "quidditch" } ], "explanation": "" })"), "quidditch");
    check(HttpResponse { .status = 200, .body = "not json" }, "not json");
    check(HttpResponse { .status = 200, .body = R"({ "content": [], "stop_reason": "end_turn" })" }, "content");
}

// The request goes out once, as made, and its answer comes back.
void test_ask()
{
    std::vector<HttpRequest> sent;
    auto const               fetch = [&sent](HttpRequest const &request) -> std::expected<HttpResponse, LibCError> {
        sent.push_back(request);
        return answer(Search);
    };
    ClaudeSettings const settings { .api_key = "sk-test" };
    auto const           search = ask_claude(fetch, settings, question());
    CHECK(search.has_value());
    CHECK_EQ(sent.size(), 1uz);
    if (sent.size() == 1) {
        CHECK_EQ(sent[0].body, search_request(settings, question()).body);
    }
}

}

int main()
{
    test_settings();
    test_send_hotspots();
    test_request();
    test_request_with_hotspots();
    test_request_without_hotspots();
    test_answer();
    test_answer_with_quotes();
    test_unreachable();
    test_unreadable();
    test_ask();
    return Test::test_result();
}
