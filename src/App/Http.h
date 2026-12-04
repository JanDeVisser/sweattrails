/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <expected>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <Error.h>

namespace ST {

// OSM's tile policy blocks library defaults, and asks for a way to reach
// the app's makers.
constexpr char const UserAgent[] = "SweatTrails/1.0 (+https://github.com/JanDeVisser/sweattrails)";

struct HttpRequest {
    std::string              method { "GET" };
    std::string              url { };
    std::vector<std::string> headers { };    // As "Name: value"
    std::string              body { };       // For a POST
    long                     timeout { 60 }; // Seconds, for all of it
    // Gives up when a stop is requested: the app is quitting, and
    // shouldn't wait for the answer.
    std::stop_token stop { };
};

// Any status: a 404 or 500 is a response, not an error.
struct HttpResponse {
    long                                             status { 0 };
    std::string                                      body { };
    std::vector<std::pair<std::string, std::string>> headers { };

    // The value of the header `name`: HTTP header names ignore case.
    [[nodiscard]] std::optional<std::string> header(std::string_view name) const;
};

// Code that talks to a web service takes one of these, so that tests can
// give it canned responses.
using HttpFetch = std::function<std::expected<HttpResponse, LibCError>(HttpRequest const &)>;

// Sends the request with libcurl, and returns the response with its body
// in memory. An error is a request that got no response at all.
std::expected<HttpResponse, LibCError> http_fetch(HttpRequest const &request);

// `text` with everything but letters, digits and `-._~` percent-encoded,
// for a query string or a form.
std::string url_encode(std::string_view text);

// `name=value&...`, URL-encoded: a query string, or the body of a form.
std::string form_encode(std::vector<std::pair<std::string, std::string>> const &fields);

// A part of a multipart/form-data body: a text field, or a file.
struct FormPart {
    std::string name { };
    std::string value { };     // The text, or the file's bytes
    std::string file_name { }; // Empty for a text field
};

// A multipart/form-data body, with `boundary` between the parts, and the
// Content-Type header that goes with it. The boundary must not be in any
// of the parts: a random one won't be.
std::string multipart_encode(std::string_view boundary, std::vector<FormPart> const &parts);
std::string multipart_content_type(std::string_view boundary);

}
