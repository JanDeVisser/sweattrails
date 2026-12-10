/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Finding programs, and running one for its output, with
 * test/FakeProgram.cpp as the program.
 */

#include <chrono>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

#include <FileIO.h>
#include <Program.h>

#include <TempDir.h>
#include <TestApp.h>

using namespace ST;
using namespace ST::Test;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

#ifdef _WIN32
// A program is a file that ends in .exe, and PATH is separated by
// semicolons.
void test_find_program()
{
    Test::TempDir first { "programs-first" };
    Test::TempDir second { "programs-second" };
    Test::TempDir extra { "programs-extra" };
    fs::create_directory(first.path / "ffmpeg.exe");
    MUST(write_file_by_name((first.path / "ffmpeg").string(), std::string_view { "not a program" }));
    MUST(write_file_by_name((second.path / "ffmpeg.exe").string(), std::string_view { "MZ" }));
    MUST(write_file_by_name((extra.path / "ffprobe.exe").string(), std::string_view { "MZ" }));
    auto const path = std::format("{};;{}", first.path.string(), second.path.string());
    CHECK(find_program("ffmpeg", path, { }) == second.path / "ffmpeg.exe");
    CHECK(find_program("ffprobe", path, { extra.path }) == extra.path / "ffprobe.exe");
    CHECK(!find_program("ffprobe", path, { }).has_value());
    CHECK(!find_program("ffmpeg", "", { first.path }).has_value());
}
#else
void test_find_program()
{
    Test::TempDir first { "programs-first" };
    Test::TempDir second { "programs-second" };
    Test::TempDir extra { "programs-extra" };
    MUST(write_file_by_name((first.path / "ffmpeg").string(), std::string_view { "not runnable" }));
    MUST(write_file_by_name((second.path / "ffmpeg").string(), std::string_view { "#!/bin/sh\n" }));
    fs::permissions(second.path / "ffmpeg", fs::perms::owner_all);
    MUST(write_file_by_name((extra.path / "ffprobe").string(), std::string_view { "#!/bin/sh\n" }));
    fs::permissions(extra.path / "ffprobe", fs::perms::owner_all);
    auto const path = std::format("{}::{}", first.path.string(), second.path.string());
    CHECK(find_program("ffmpeg", path, { }) == second.path / "ffmpeg");
    // Not on the PATH, as for an app opened from the Finder.
    CHECK(find_program("ffprobe", path, { extra.path }) == extra.path / "ffprobe");
    CHECK(!find_program("ffprobe", path, { }).has_value());
    CHECK(!find_program("ffmpeg", "", { first.path }).has_value());
}
#endif

std::vector<std::string> fake(std::vector<std::string> const &args)
{
    std::vector<std::string> ret { FAKE_PROGRAM };
    ret.append_range(args);
    return ret;
}

void test_output()
{
    auto const output = run_program(fake({ "stdout", "token\n", "stderr", "fine", "exit", "3" }), 5s);
    CHECK(output.has_value());
    if (!output) {
        return;
    }
    CHECK_EQ(output->exit_code, 3);
    CHECK_EQ(output->out, "token\n");
    CHECK_EQ(output->err, "fine");
}

// A program that waits for input gets none: its stdin is closed.
void test_stdin_closed()
{
    auto const output = run_program(fake({ "drain", "stdout", "drained" }), 5s);
    CHECK(output.has_value());
    CHECK_EQ(output.transform([](auto const &o) { return o.out; }).value_or(""), "drained");
}

void test_time_limit()
{
    auto const started = std::chrono::steady_clock::now();
    auto const output = run_program(fake({ "stdout", "early", "sleep", "30000" }), 500ms);
    auto const took = std::chrono::steady_clock::now() - started;
    CHECK(!output.has_value());
    if (!output) {
        CHECK(output.error().description.contains("took longer than"));
    }
    CHECK(took >= 500ms);
    CHECK(took < 10s);
}

void test_missing_program()
{
    CHECK(!run_program({ "sweattrails-no-such-program" }, 5s).has_value());
}

// Output far past a pipe's buffer, on both pipes at once, comes whole.
void test_big_output()
{
    auto const output = run_program(fake({ "bytes", "300000" }), 20s);
    CHECK(output.has_value());
    if (output) {
        CHECK_EQ(output->out.size(), 300000u);
        CHECK_EQ(output->err.size(), 300000u);
    }
}

// Neither a program that ran nor one that couldn't start leaks pipes:
// the process would run out of descriptors well before this many.
void test_no_descriptors_leak()
{
    for (int ix = 0; ix < 600; ++ix) {
        CHECK(run_program(fake({ "stdout", "x" }), 5s).has_value());
        CHECK(!run_program({ "sweattrails-no-such-program" }, 5s).has_value());
    }
}

}

int main()
{
    test_find_program();
    test_output();
    test_stdin_closed();
    test_time_limit();
    test_missing_program();
    test_big_output();
    test_no_descriptors_leak();
    return test_result();
}
