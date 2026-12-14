/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <format>

#include <Date.h>
#include <Logging.h>
#include <StringUtil.h>

#include <Claude.h>

namespace ST {

namespace {

constexpr char const MessagesUrl[] = "https://api.anthropic.com/v1/messages";
constexpr char const ApiVersion[] = "2026-10-21";

// The setting `key` of `"anthropic"`, stripped, if it isn't empty.
std::optional<std::string> anthropic_setting(JSONValue const &settings, std::string_view key)
{
    auto const section = settings.is_object() ? settings.get("anthropic") : std::nullopt;
    if (!section || !section->is_object()) {
        return { };
    }
    auto const value = section->try_get<std::string>(key);
    if (!value || strip(*value).empty()) {
        return { };
    }
    return std::string { strip(*value) };
}

// `"anthropic": { "send_hotspots": ... }`: on when it's missing, and
// only `true` keeps it on.
bool sends_hotspots(JSONValue const &settings)
{
    auto const section = settings.is_object() ? settings.get("anthropic") : std::nullopt;
    if (!section || !section->is_object()) {
        return true;
    }
    auto const value = section->get("send_hotspots");
    if (!value) {
        return true;
    }
    return value->is_boolean() && section->try_get<bool>("send_hotspots") == true;
}

// "Friday 4 December 2026 (2026-12-04)", which Claude works out "last week" from.
std::string day_text(std::chrono::year_month_day const &day)
{
    std::chrono::weekday const weekday { std::chrono::sys_days { day } };
    return std::format("{:%A} {} {:%B} {} ({:%F})", weekday, static_cast<unsigned>(day.day()), day.month(), static_cast<int>(day.year()), std::chrono::sys_days { day });
}

// "running, running (trail), cycling".
std::string sports_text(std::vector<SportCondition> const &sports)
{
    return join(sports, ", ", [](SportCondition const &condition) {
        return condition.sub_sport
            ? std::format("{} (sub_sport {})", sport_name(condition.sport), sub_sport_name(*condition.sub_sport))
            : sport_name(condition.sport);
    });
}

// Where the user is active, most first, and how to use that to place a
// name. Empty without hotspots. Only the centres and radii: not how many
// activities each has.
std::string hotspots_text(std::vector<Hotspot> const &hotspots)
{
    if (hotspots.empty()) {
        return { };
    }
    auto const areas = join(hotspots, "\n", [](Hotspot const &hotspot) {
        return std::format("- {:.2f}, {:.2f}, within {} km", hotspot.centre.lat, hotspot.centre.lon, static_cast<int>(hotspot.radius_km));
    });
    return std::format(
        R"(

The user is active in these areas, the most active first, as latitude, longitude and radius:
{}

A place the question names without saying where it is, such as "Union St", is the one in the first of these areas that has a place by that name. If none of them has one, it is the best known place by that name. A place the user qualifies, such as "Union St in Aberdeen", is that one, whether it is in these areas or not.)",
        areas);
}

std::string system_prompt(SearchQuestion const &question)
{
    return std::format(
        R"(You turn a question about the user's sports activities into a search, which an app runs over the user's activities. You don't see the activities.

Today is {}. The user's activities have these sports: {}.{}

Give only the conditions the question asks for, and null or an empty list for the others. An activity matches when it meets all the conditions given.

- sports: the sports the question is about. A sport without a sub_sport covers all of its sub-sports: "runs" is running, whatever the sub_sport; "trail runs" is running with sub_sport trail.
- from, to: the first and last day, inclusive, worked out from today. "Last year" is the calendar year before this one; "the last three months" ends today.
- near: where the activity starts, for a question that says near, in or from a place: the place's latitude and longitude, and a radius in km that fits the place: a city's is larger than a park's. Name the place in the explanation with its town, such as "Union St, Kitchener", so that the user sees which one you chose.
- passes: a place the activity goes through or past, anywhere along the way, for a question that says through, past or via a place: its latitude and longitude, and a radius in km that fits the place, as for near. Name it in the explanation with its town or region, such as "Elora, Ontario". A question can have both: "rides from Waterloo through Elora" is near Waterloo and passes Elora.
- distance in km, moving time in minutes, climbing (ascent) in metres. For vague words such as "long" or "hilly", choose numbers that suit the sport.
- title_words: only words the user wants in the title, such as a name in quotes. Not words that are conditions already, such as the sport or the place.
- explanation: one short line saying how you read the question, with the numbers, places and dates you chose, such as "Runs of 18 km or more, since 4 Sep 2026". Write it in the language of the question.

If the question isn't a search for activities, give no conditions at all, and say in the explanation, in one short line, that you can only search the activities.)",
        day_text(question.today), sports_text(question.sports), hotspots_text(question.hotspots));
}

// The API's own message in an error response, else the status.
std::string api_error(HttpResponse const &response)
{
    if (auto const json = JSONValue::deserialize(response.body); json && json->is_object()) {
        if (auto const error = json->get("error"); error && error->is_object()) {
            if (auto const message = error->try_get<std::string>("message"); message) {
                return std::format("{} (HTTP {})", *message, response.status);
            }
        }
    }
    return std::format("HTTP {}", response.status);
}

// What `ant` said, for a message box: its first line, cut short. A Go
// program that panics says a lot. The whole of it goes to the log.
constexpr size_t AntMessageLength = 200;

std::string ant_message(std::string_view said)
{
    auto const line = strip(said.substr(0, said.find('\n')));
    if (line != said || line.size() > AntMessageLength) {
        warning(ST, "ant: {}", said);
    }
    if (line.size() <= AntMessageLength) {
        return std::string { line };
    }
    // Not in the middle of a character: UTF-8's continuation bytes are
    // 10xxxxxx.
    auto end = AntMessageLength;
    while (end > 0 && (static_cast<unsigned char>(line[end]) & 0xC0) == 0x80) {
        --end;
    }
    return std::format("{}…", strip(line.substr(0, end)));
}

// The text of the answer's text block: with thinking, there are
// thinking blocks before it.
std::optional<std::string> answer_text(JSONValue const &json)
{
    auto const content = json.get("content");
    if (!content || !content->is_array()) {
        return { };
    }
    for (auto ix = 0u; ix < content->size(); ++ix) {
        auto const &block = (*content)[ix];
        if (block.try_get<std::string>("type") == "text") {
            if (auto text = block.try_get<std::string>("text"); text) {
                return std::move(*text);
            }
        }
    }
    return { };
}

}

ClaudeSettings claude_settings(JSONValue const &settings, std::optional<std::string_view> variable)
{
    std::string key;
    if (variable && !strip(*variable).empty()) {
        key = std::string { strip(*variable) };
    } else {
        key = anthropic_setting(settings, "api_key").value_or("");
    }
    return ClaudeSettings {
        .api_key = std::move(key),
        .model = anthropic_setting(settings, "model").value_or(DefaultClaudeModel),
        .plan_model = anthropic_setting(settings, "plan_model").value_or(DefaultPlanModel),
        .send_hotspots = sends_hotspots(settings),
    };
}

HttpRequest claude_request(ClaudeAuth const &auth, ClaudeCall const &call)
{
    auto format = JSONValue::object();
    format.set("type", JSONValue { "json_schema" });
    format.set("schema", call.schema);
    auto output_config = JSONValue::object();
    output_config.set("format", format);
    output_config.set("effort", JSONValue { call.effort });

    auto message = JSONValue::object();
    message.set("role", JSONValue { "user" });
    message.set("content", JSONValue { call.message });
    auto messages = JSONValue::array();
    messages.append(message);

    auto body = JSONValue::object();
    body.set("model", JSONValue { call.model });
    body.set("max_tokens", JSONValue { call.max_tokens });
    body.set("system", JSONValue { call.system });
    body.set("messages", messages);
    body.set("output_config", output_config);
    return HttpRequest {
        .method = "POST",
        .url = MessagesUrl,
        .headers = {
            "Content-Type: application/json",
            (auth.kind == ClaudeAuth::Kind::ApiKey)
                ? std::format("x-api-key: {}", auth.secret)
                : std::format("Authorization: Bearer {}", auth.secret),
            std::format("anthropic-version: {}", ApiVersion),
        },
        .body = body.serialize(),
        .timeout = call.timeout,
    };
}

namespace {

// A small task: little thinking, and a quick answer.
ClaudeCall search_call(ClaudeSettings const &settings, SearchQuestion const &question)
{
    return ClaudeCall {
        .model = settings.model,
        .system = system_prompt(question),
        .message = question.question,
        .schema = search_schema(question.sports),
        .effort = "low",
    };
}

}

HttpRequest search_request(ClaudeSettings const &settings, ClaudeAuth const &auth, SearchQuestion const &question)
{
    return claude_request(auth, search_call(settings, question));
}

std::expected<ClaudeAnswer, AskError> claude_answer(std::expected<HttpResponse, LibCError> const &response)
{
    auto const unreadable = [](std::string message, std::string answer) {
        return std::unexpected(unreadable_answer(std::move(message), std::move(answer)));
    };
    if (!response) {
        return std::unexpected(AskError { .message = response.error().to_string() });
    }
    if (response->status != 200) {
        return std::unexpected(AskError { .message = api_error(*response) });
    }
    auto const json = JSONValue::deserialize(response->body);
    if (!json || !json->is_object()) {
        return unreadable("The response isn't JSON", response->body);
    }
    // A refusal or a cut-off answer may not be the schema's.
    if (auto const stop = json->try_get<std::string>("stop_reason"); stop != "end_turn") {
        return unreadable(std::format("It stopped for `{}`", stop.value_or("?")), response->body);
    }
    auto text = answer_text(*json);
    if (!text) {
        return unreadable("There's no text in the answer", response->body);
    }
    auto answer = JSONValue::deserialize(*text);
    if (!answer) {
        return unreadable("The answer isn't JSON", *text);
    }
    return ClaudeAnswer { .text = std::move(*text), .json = std::move(*answer) };
}

AskError unreadable_answer(std::string message, std::string answer)
{
    warning(ST, "Claude's answer couldn't be read: {}: {}", message, answer);
    return AskError { .kind = AskError::Kind::Unreadable, .message = std::move(message), .answer = std::move(answer) };
}

AskResult parse_search_answer(std::expected<HttpResponse, LibCError> const &response)
{
    return decode_answer<ActivitySearch>(claude_answer(response), decode_search);
}

std::expected<ClaudeAuth, AskError> claude_auth(ClaudeSettings const &settings, ProgramRunner const &run)
{
    if (!settings.api_key.empty()) {
        return ClaudeAuth { .kind = ClaudeAuth::Kind::ApiKey, .secret = settings.api_key };
    }
    auto const not_logged_in = [](std::string_view message) {
        return std::unexpected(AskError { .kind = AskError::Kind::NotLoggedIn, .message = ant_message(message) });
    };
    auto const output = run({ settings.ant.string(), "auth", "print-credentials", "--access-token" });
    if (!output) {
        return not_logged_in(output.error().to_string());
    }
    auto const token = strip(output->out);
    if (output->exit_code == 0 && !token.empty()) {
        return ClaudeAuth { .kind = ClaudeAuth::Kind::Token, .secret = std::string { token } };
    }
    // Whatever it said: that it has no login, or why it can't refresh it.
    if (auto const said = strip(output->err); !said.empty()) {
        return not_logged_in(said);
    }
    if (output->exit_code != 0 && !token.empty()) {
        return not_logged_in(token);
    }
    if (output->exit_code != 0) {
        return not_logged_in(std::format("ant ended with exit code {}", output->exit_code));
    }
    return not_logged_in("ant gave no token");
}

std::expected<ClaudeAnswer, AskError> ask_claude_json(HttpFetch const &fetch, ProgramRunner const &run, ClaudeSettings const &settings, ClaudeCall const &call)
{
    auto const auth = claude_auth(settings, run);
    if (!auth) {
        return std::unexpected(auth.error());
    }
    auto const response = fetch(claude_request(*auth, call));
    auto       ret = claude_answer(response);
    // A login that's gone, or that the API no longer takes: a new one may do.
    if (!ret && auth->kind == ClaudeAuth::Kind::Token && response && response->status == 401) {
        ret.error().message += ". Log in again with `ant auth login`.";
    }
    return ret;
}

AskResult ask_claude(HttpFetch const &fetch, ProgramRunner const &run, ClaudeSettings const &settings, SearchQuestion const &question)
{
    return decode_answer<ActivitySearch>(ask_claude_json(fetch, run, settings, search_call(settings, question)), decode_search);
}

std::string no_login_message(std::string_view what, std::optional<std::string_view> ant_said)
{
    constexpr char const KeyText[] = "put an API key in the settings, as \"anthropic\": { \"api_key\": \"...\" }, "
                                     "or in the environment variable ANTHROPIC_API_KEY. The README says how.";
#ifdef _WIN32
    (void) ant_said;
    return std::format("{} needs an Anthropic API key: {}", what, KeyText);
#else
    if (ant_said) {
        // It goes in a sentence of ours.
        auto said = strip(*ant_said);
        while (said.ends_with('.')) {
            said.remove_suffix(1);
        }
        return std::format("{} needs a login to Anthropic, and `ant` couldn't give one: {}. "
                           "Log in with `ant auth login`, or {}",
            what, said, KeyText);
    }
    return std::format("{} needs a login to Anthropic. Install Anthropic's command line tool, ant "
                       "(brew install anthropics/tap/ant), and log in once with `ant auth login`. Or {}",
        what, KeyText);
#endif
}

}
