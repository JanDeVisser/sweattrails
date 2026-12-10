/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Finding a program, and running one for what it prints.
 */

#pragma once

#include <chrono>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <Error.h>

namespace ST {

// The program in one of the `PATH`'s directories, or else in one of
// `extra`, if it's there and can be run. On Windows `name` gets .exe, and
// the `PATH`'s directories are separated by semicolons.
std::optional<std::filesystem::path> find_program(std::string_view name, std::string_view path, std::vector<std::filesystem::path> const &extra);

struct ProgramOutput {
    int         exit_code { 0 };
    std::string out { };
    std::string err { };
};

// Runs `command` to its end, and returns what it printed. Its stdin is
// closed, so it never waits for input. A program that takes longer than
// `time_limit` is killed, and is an error.
std::expected<ProgramOutput, LibCError> run_program(std::vector<std::string> const &command, std::chrono::milliseconds time_limit);

}
