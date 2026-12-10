/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * A program the app runs, such as ffmpeg. ChildPosix.cpp and ChildWin32.cpp
 * start it.
 */

#pragma once

#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <Error.h>

namespace ST {

// The app's own process ID.
int process_id();

// A program the app runs. It gets none of the app's open files, other than
// the ones asked for in its Options.
struct Child {
    struct Options {
        // A pipe to the program's stdin, for write(). Without it, the
        // program has the app's stdin.
        bool pipe_stdin { false };
        // Throws away what the program writes to stdout.
        bool discard_stdout { false };
        // The file the program's stderr goes to, instead of the app's.
        std::optional<std::filesystem::path> stderr_file { };
        // Pipes from the program's stdout and stderr, for read_output().
        // Wins over discard_stdout and stderr_file.
        bool pipe_output { false };
    };

    // What the program wrote, with pipe_output.
    struct Output {
        std::string out { };
        std::string err { };
    };

    // Starts `command`: the program, looked for on the PATH, and its
    // arguments.
    static std::expected<Child, LibCError> start(std::vector<std::string> const &command, Options const &options);

    Child(Child &&) noexcept;
    Child &operator=(Child &&) noexcept;
    ~Child(); // Doesn't wait for the program, or kill it.

    // Writes all of `bytes` to the program's stdin; false once the program
    // has gone.
    bool write(std::span<unsigned char const> bytes);
    void close_stdin();
    // Reads all the program writes to stdout and stderr, until it closes
    // both, which it does by ending, or by being killed.
    std::expected<Output, LibCError> read_output();
    // Waits for the program to end, and returns its exit code. A program
    // killed by a signal is an error. Windows has no signals: there a
    // killed program ends with exit code 1.
    std::expected<int, LibCError> wait();
    // Kills the program, unless wait() is done with it. Another thread may
    // be waiting for it meanwhile.
    void kill();

    struct State;

private:
    explicit Child(std::unique_ptr<State> state);

    std::unique_ptr<State> m_state;
};

}
