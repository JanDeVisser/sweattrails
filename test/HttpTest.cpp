/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests the HTTP helpers that don't send anything, and a request's
 * timeout, to a server on this machine that never answers.
 */

#include <chrono>
#include <format>
#include <optional>
#include <thread>

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <Http.h>

#include <TestApp.h>

using namespace ST;

namespace {

void test_url_encode()
{
    CHECK_EQ(url_encode("abc-XYZ_0.9~"), "abc-XYZ_0.9~");
    CHECK_EQ(url_encode("https://localhost:8090/callback"), "https%3A%2F%2Flocalhost%3A8090%2Fcallback");
    CHECK_EQ(url_encode("workouts_read user_read"), "workouts_read%20user_read");
    CHECK_EQ(url_encode("\xC3\xA9"), "%C3%A9");
}

void test_form_encode()
{
    CHECK_EQ(form_encode({ }), "");
    CHECK_EQ(form_encode({ { "grant_type", "authorization_code" }, { "code", "a b&c" } }),
        "grant_type=authorization_code&code=a%20b%26c");
}

void test_multipart_encode()
{
    // A FIT file's header has NULs.
    std::string const fit { "\x0e\x10\0\x01", 4 };
    auto const        body = multipart_encode("XyZ", {
                                                         { .name = "data_type", .value = "fit" },
                                                         { .name = "file", .value = fit, .file_name = "1793275500.fit" },
                                                     });
    CHECK_EQ(body,
        std::string { "--XyZ\r\n"
                      "Content-Disposition: form-data; name=\"data_type\"\r\n\r\n"
                      "fit\r\n"
                      "--XyZ\r\n"
                      "Content-Disposition: form-data; name=\"file\"; filename=\"1793275500.fit\"\r\n"
                      "Content-Type: application/octet-stream\r\n\r\n" }
            + fit + "\r\n--XyZ--\r\n");
    CHECK_EQ(multipart_encode("XyZ", { }), "--XyZ--\r\n");
    CHECK_EQ(multipart_content_type("XyZ"), "Content-Type: multipart/form-data; boundary=XyZ");
}

void test_header_ignores_case()
{
    HttpResponse const response {
        .status = 429,
        .headers = { { "Content-Type", "application/json" }, { "X-RateLimit-Reset", "300" } },
    };
    CHECK_EQ(response.header("x-ratelimit-reset").value_or(""), "300");
    CHECK_EQ(response.header("X-RATELIMIT-RESET").value_or(""), "300");
    CHECK(!response.header("X-RateLimit-Limit").has_value());
}

#ifndef _WIN32
// A server that listens but never answers: the system accepts the
// connection, and the request waits for a response until its timeout.
void test_timeout()
{
    auto const  server = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address { };
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t length = sizeof(address);
    if (server < 0 || bind(server, reinterpret_cast<sockaddr *>(&address), length) != 0 || listen(server, 4) != 0
        || getsockname(server, reinterpret_cast<sockaddr *>(&address), &length) != 0) {
        CHECK(false);
        return;
    }
    auto const started = std::chrono::steady_clock::now();
    auto const response = http_fetch(HttpRequest { .url = std::format("http://127.0.0.1:{}/", ntohs(address.sin_port)), .timeout = 1 });
    auto const took = std::chrono::steady_clock::now() - started;
    CHECK(!response.has_value());
    CHECK(took < std::chrono::seconds { 10 });
    close(server);
}

// A request to a server that never answers gives up when a stop is
// requested, long before its timeout: the app is quitting.
void test_stop()
{
    auto const  server = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address { };
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t length = sizeof(address);
    if (server < 0 || bind(server, reinterpret_cast<sockaddr *>(&address), length) != 0 || listen(server, 4) != 0
        || getsockname(server, reinterpret_cast<sockaddr *>(&address), &length) != 0) {
        CHECK(false);
        return;
    }
    std::optional<bool> answered;
    auto const          started = std::chrono::steady_clock::now();
    {
        std::jthread asking { [&answered, port = ntohs(address.sin_port)](std::stop_token const &stop) {
            answered = http_fetch(HttpRequest { .url = std::format("http://127.0.0.1:{}/", port), .timeout = 30, .stop = stop }).has_value();
        } };
        std::this_thread::sleep_for(std::chrono::milliseconds { 200 });
    } // Requests the stop, and waits for the thread.
    CHECK(answered == false);
    CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds { 10 });
    close(server);
}
#endif

}

int main()
{
    test_url_encode();
    test_form_encode();
    test_multipart_encode();
    test_header_ignores_case();
#ifndef _WIN32
    test_timeout();
    test_stop();
#endif
    return ST::Test::test_result();
}
