/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests asking Claude for a search: the settings, the request, and
 * reading canned answers (specs/72-ask-for-activities.md), and sending
 * the hotspots (specs/73-ambiguous-places.md), and asking with `ant`'s
 * login (specs/74-claude-login.md).
 */

#include <algorithm>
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
    // Without a key, it's up to `ant`.
    CHECK(claude_settings(parse(R"({ "anthropic": { "api_key": "" } })"), { }) == (ClaudeSettings { }));
    CHECK(claude_settings(parse(R"({ "anthropic": { "model": "claude-sonnet-5-5" } })"), { }) == (ClaudeSettings { .model = "claude-sonnet-5-5" }));
    CHECK(claude_settings(parse(R"({ })"), { }) == (ClaudeSettings { }));
    CHECK(claude_settings(JSONValue { }, { }) == (ClaudeSettings { }));
}

// The plan has a model of its own, which the search's setting doesn't
// change (specs/77-weekly-plan.md).
void test_plan_model()
{
    CHECK_EQ(claude_settings(parse("{ }"), "sk").plan_model, "claude-sonnet-5-5");
    CHECK_EQ(claude_settings(parse(R"({ "anthropic": { "model": "claude-opus-5-5" } })"), "sk").plan_model, "claude-sonnet-5-5");
    auto const settings = claude_settings(parse(R"({ "anthropic": { "plan_model": " claude-opus-5-5 " } })"), "sk");
    CHECK_EQ(settings.plan_model, "claude-opus-5-5");
    CHECK_EQ(settings.model, "claude-haiku-5-5");
}

// Sending the hotspots is on when the setting is missing or `true`, and
// off for anything else.
void test_send_hotspots()
{
    auto const sends = [](std::string_view anthropic) {
        auto const settings = claude_settings(parse(std::format(R"({{ "anthropic": {{ "api_key": "sk"{} }} }})", anthropic)), { });
        return settings.send_hotspots;
    };
    CHECK(sends(""));
    CHECK(sends(R"(, "send_hotspots": true)"));
    CHECK(!sends(R"(, "send_hotspots": false)"));
    CHECK(!sends(R"(, "send_hotspots": "false")"));
    CHECK(!sends(R"(, "send_hotspots": "no")"));
    CHECK(!sends(R"(, "send_hotspots": 1)"));
    CHECK(!sends(R"(, "send_hotspots": null)"));
    CHECK(claude_settings(parse("{ }"), "sk-env").send_hotspots);
}

ClaudeAuth const KeyAuth { .kind = ClaudeAuth::Kind::ApiKey, .secret = "sk-test" };
ClaudeAuth const TokenAuth { .kind = ClaudeAuth::Kind::Token, .secret = "tok-test" };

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
    auto const request = search_request(ClaudeSettings { }, KeyAuth, asked);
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

// Near is where an activity starts, passes where it goes
// (specs/75-through-and-along.md): the prompt tells them apart, and the
// schema has both.
void test_request_near_and_passes()
{
    auto const system = system_of(question());
    CHECK(system.contains("- near: where the activity starts, for a question that says near, in or from a place"));
    CHECK(system.contains("- passes: a place the activity goes through or past, anywhere along the way, for a question that says through, past or via a place"));
    CHECK(system.contains("\"rides from Waterloo through Elora\" is near Waterloo and passes Elora"));
    auto const schema = search_schema(question().sports);
    auto const properties = schema.get("properties");
    CHECK(properties && properties->has("near") && properties->has("passes"));
}

// The question, today and the sports, and nothing else.
void test_request()
{
    auto const request = search_request(ClaudeSettings { .model = "claude-haiku-5-5" }, KeyAuth, question());
    CHECK_EQ(request.method, "POST");
    CHECK_EQ(request.url, "https://api.anthropic.com/v1/messages");
    CHECK_EQ(request.timeout, 30L);
    std::set<std::string> const headers { request.headers.begin(), request.headers.end() };
    CHECK(headers.contains("x-api-key: sk-test"));
    CHECK(std::ranges::none_of(headers, [](auto const &header) { return header.starts_with("Authorization"); }));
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

// A request carries what its call says.
void test_claude_request()
{
    auto const request = claude_request(KeyAuth,
        ClaudeCall {
            .model = "claude-sonnet-5-5",
            .system = "Plan a week",
            .message = "This week",
            .schema = parse(R"({ "type": "object" })"),
            .effort = "medium",
            .max_tokens = 16000,
            .timeout = 120,
        });
    CHECK_EQ(request.timeout, 120L);
    auto const body = parse(request.body);
    CHECK(body.try_get<std::string>("model") == "claude-sonnet-5-5");
    CHECK(body.try_get<std::string>("system") == "Plan a week");
    CHECK(body.try_get<int>("max_tokens") == 16000);
    auto const output_config = body.get("output_config");
    CHECK(output_config && output_config->try_get<std::string>("effort") == "medium");
    auto const messages = body.get("messages");
    CHECK(messages && messages->size() == 1 && (*messages)[0].try_get<std::string>("content") == "This week");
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

// Claude's answer through a place.
void test_answer_passes()
{
    auto const search = parse_search_answer(answer(R"({"explanation":"Rides through Elora, Ontario","from":null,"max_ascent_m":null,"max_distance_km":null,"max_moving_minutes":null,"min_ascent_m":null,"min_distance_km":null,"min_moving_minutes":null,"near":null,"passes":{"lat":43.6848,"lon":-80.4307,"radius_km":1.5},"sports":[{"sport":"cycling","sub_sport":null}],"title_words":[],"to":null})"));
    CHECK(search.has_value());
    if (search) {
        CHECK(!search->near);
        CHECK(search->passes && search->passes->radius_km == 1.5);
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

// A runner that must not run.
std::expected<ProgramOutput, LibCError> no_run(std::vector<std::string> const &command)
{
    CHECK(command.empty());
    return std::unexpected(LibCError { "ran" });
}

// A runner standing in for `ant`, which says `output`, and keeps the
// commands it was given.
struct FakeAnt {
    std::expected<ProgramOutput, LibCError> output { ProgramOutput { .out = "  tok-ant\n" } };
    std::vector<std::vector<std::string>>   commands { };

    ProgramRunner runner()
    {
        return [this](std::vector<std::string> const &command) {
            commands.push_back(command);
            return output;
        };
    }
};

// The request goes out once, as made, and its answer comes back.
void test_ask()
{
    std::vector<HttpRequest> sent;
    auto const               fetch = [&sent](HttpRequest const &request) -> std::expected<HttpResponse, LibCError> {
        sent.push_back(request);
        return answer(Search);
    };
    ClaudeSettings const settings { .api_key = "sk-test" };
    auto const           search = ask_claude(fetch, no_run, settings, question());
    CHECK(search.has_value());
    CHECK_EQ(sent.size(), 1uz);
    if (sent.size() == 1) {
        CHECK_EQ(sent[0].body, search_request(settings, KeyAuth, question()).body);
    }
}

// With a token, the request has it, and not a key.
void test_token_request()
{
    auto const            request = search_request(ClaudeSettings { }, TokenAuth, question());
    std::set<std::string> headers { request.headers.begin(), request.headers.end() };
    CHECK(headers.contains("Authorization: Bearer tok-test"));
    CHECK(headers.contains("anthropic-version: 2026-10-21"));
    CHECK(std::ranges::none_of(headers, [](auto const &header) { return header.starts_with("x-api-key") || header.starts_with("anthropic-beta"); }));
}

// A key wins, and then `ant` isn't run.
void test_auth_with_key()
{
    auto const auth = claude_auth(ClaudeSettings { .api_key = "sk", .ant = "/opt/homebrew/bin/ant" }, no_run);
    CHECK(auth.has_value());
    CHECK(auth.has_value() && auth->kind == ClaudeAuth::Kind::ApiKey && auth->secret == "sk");
}

void test_auth_with_ant()
{
    FakeAnt    ant;
    auto const auth = claude_auth(ClaudeSettings { .ant = "/opt/homebrew/bin/ant" }, ant.runner());
    CHECK(auth.has_value() && auth->kind == ClaudeAuth::Kind::Token && auth->secret == "tok-ant");
    CHECK(ant.commands == (std::vector<std::vector<std::string>> { { "/opt/homebrew/bin/ant", "auth", "print-credentials", "--access-token" } }));
}

// Each way `ant` gives no token is NotLoggedIn, with what it said.
void test_auth_fails()
{
    auto const said = [](std::expected<ProgramOutput, LibCError> output) {
        FakeAnt ant { .output = std::move(output) };
        auto    auth = claude_auth(ClaudeSettings { .ant = "ant" }, ant.runner());
        CHECK(!auth.has_value());
        if (auth) {
            return std::string { "a token" };
        }
        CHECK(auth.error().kind == AskError::Kind::NotLoggedIn);
        return auth.error().message;
    };
    CHECK_EQ(said(ProgramOutput { .exit_code = 1, .err = "Error: not logged in\n" }), "Error: not logged in");
    CHECK_EQ(said(ProgramOutput { .exit_code = 1, .out = "no profile\n" }), "no profile");
    CHECK_EQ(said(ProgramOutput { .exit_code = 2 }), "ant ended with exit code 2");
    CHECK_EQ(said(ProgramOutput { .exit_code = 0, .out = " \n" }), "ant gave no token");
    // A token with an error is no token.
    CHECK_EQ(said(ProgramOutput { .exit_code = 1, .out = "tok", .err = "refresh failed" }), "refresh failed");
    CHECK(said(std::unexpected(LibCError { "ant took longer than 5s" })).contains("took longer"));
    // A long story is cut to its first line, and that to 200 bytes, not in
    // the middle of a character.
    CHECK_EQ(said(ProgramOutput { .exit_code = 2, .err = "\npanic: nil map\n\ngoroutine 1 [running]:\nmain.main()\n" }), "panic: nil map");
    auto const long_line = said(ProgramOutput { .exit_code = 2, .err = std::string(199, 'x') + "éé and on" });
    CHECK_EQ(long_line, std::string(199, 'x') + "…");
    CHECK_EQ(said(ProgramOutput { .exit_code = 2, .err = std::string(200, 'x') }), std::string(200, 'x'));
}

// Asking with `ant` and no token doesn't fetch.
void test_ask_not_logged_in()
{
    FakeAnt ant { .output = ProgramOutput { .exit_code = 1, .err = "not logged in" } };
    auto    fetched = false;
    auto    fetch = [&fetched](HttpRequest const &) -> std::expected<HttpResponse, LibCError> {
        fetched = true;
        return answer(Search);
    };
    auto const result = ask_claude(fetch, ant.runner(), ClaudeSettings { .ant = "ant" }, question());
    CHECK(!result && result.error().kind == AskError::Kind::NotLoggedIn);
    CHECK(!fetched);
}

// A refused token suggests logging in again; a refused key doesn't.
void test_refused()
{
    auto const refused = [](HttpRequest const &) -> std::expected<HttpResponse, LibCError> {
        return HttpResponse { .status = 401, .body = R"({ "type": "error", "error": { "type": "authentication_error", "message": "invalid token" } })" };
    };
    FakeAnt    ant;
    auto const with_token = ask_claude(refused, ant.runner(), ClaudeSettings { .ant = "ant" }, question());
    CHECK(!with_token && with_token.error().kind == AskError::Kind::Unreachable);
    if (!with_token) {
        CHECK_EQ(with_token.error().message, "invalid token (HTTP 401). Log in again with `ant auth login`.");
    }
    auto const with_key = ask_claude(refused, no_run, ClaudeSettings { .api_key = "sk" }, question());
    CHECK(!with_key && with_key.error().kind == AskError::Kind::Unreachable);
    if (!with_key) {
        CHECK_EQ(with_key.error().message, "invalid token (HTTP 401)");
    }
}

void test_no_login_message()
{
    auto const none = no_login_message(AskingForActivities, { });
    auto const said = no_login_message(AskingForActivities, "Error: not logged in.");
    CHECK(none.contains("ANTHROPIC_API_KEY"));
    CHECK(said.contains("ANTHROPIC_API_KEY"));
#ifdef _WIN32
    CHECK(!none.contains("ant "));
    CHECK(!said.contains("not logged in"));
#else
    CHECK(none.contains("brew install anthropics/tap/ant"));
    CHECK(none.contains("`ant auth login`"));
    CHECK(said.contains("couldn't give one: Error: not logged in. Log in with `ant auth login`"));
#endif
    CHECK(none.starts_with("Asking for activities needs"));
    CHECK(no_login_message("A weekly plan", { }).starts_with("A weekly plan needs"));
}

}

int main()
{
    test_settings();
    test_plan_model();
    test_send_hotspots();
    test_request();
    test_claude_request();
    test_request_with_hotspots();
    test_request_without_hotspots();
    test_answer();
    test_answer_with_quotes();
    test_request_near_and_passes();
    test_answer_passes();
    test_unreachable();
    test_unreadable();
    test_ask();
    test_token_request();
    test_auth_with_key();
    test_auth_with_ant();
    test_auth_fails();
    test_ask_not_logged_in();
    test_refused();
    test_no_login_message();
    return Test::test_result();
}
