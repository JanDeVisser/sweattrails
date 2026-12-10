/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <atomic>
#include <condition_variable>
#include <format>
#include <mutex>
#include <system_error>
#include <thread>

#ifndef _WIN32
#include <unistd.h>
#endif

#include <Child.h>
#include <Expected.h>
#include <Program.h>
#include <StringUtil.h>

namespace ST {

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
constexpr char PathSeparator = ';';
#else
constexpr char PathSeparator = ':';
#endif

// Windows has no permission to run a file: a program is a file whose name
// ends in .exe.
bool is_program(fs::path const &file)
{
    std::error_code ec { };
    if (!fs::is_regular_file(file, ec)) {
        return false;
    }
#ifdef _WIN32
    return true;
#else
    return ::access(file.c_str(), X_OK) == 0;
#endif
}

}

std::optional<fs::path> find_program(std::string_view name, std::string_view path, std::vector<fs::path> const &extra)
{
#ifdef _WIN32
    auto const file_name = std::format("{}.exe", name);
#else
    auto const file_name = std::string { name };
#endif
    std::vector<fs::path> dirs;
    for (auto const &dir : split(path, PathSeparator)) {
        if (!dir.empty()) {
            dirs.emplace_back(dir);
        }
    }
    dirs.insert(dirs.end(), extra.begin(), extra.end());
    for (auto const &dir : dirs) {
        if (auto const program = dir / file_name; is_program(program)) {
            return program;
        }
    }
    return { };
}

std::expected<ProgramOutput, LibCError> run_program(std::vector<std::string> const &command, std::chrono::milliseconds time_limit)
{
    auto started = Child::start(command, Child::Options { .pipe_stdin = true, .pipe_output = true });
    if (!started) {
        return std::unexpected(started.error());
    }
    auto &child = *started;
    child.close_stdin();

    // Killing the program closes its pipes, which ends read_output().
    std::atomic<bool>           too_long { false };
    std::mutex                  mutex;
    std::condition_variable_any done;
    std::jthread                watchdog { [&](std::stop_token const &stop) {
        std::unique_lock lock { mutex };
        done.wait_for(lock, stop, time_limit, [] { return false; });
        if (!stop.stop_requested()) {
            too_long = true;
            child.kill();
        }
    } };
    auto output = child.read_output();
    auto exit_code = child.wait();
    watchdog.request_stop();
    watchdog.join();

    if (too_long) {
        return std::unexpected(LibCError { std::format("{} took longer than {}", command.front(), std::chrono::duration<double> { time_limit }) });
    }
    TRY(output);
    TRY(exit_code);
    return ProgramOutput { .exit_code = *exit_code, .out = std::move(output->out), .err = std::move(output->err) };
}

}
