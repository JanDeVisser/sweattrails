/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <format>
#include <mutex>

#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <Child.h>

// The environment, for the programs the app starts: POSIX has no header
// that declares it.
extern char **environ;

namespace ST {

struct Child::State {
    pid_t      pid { -1 };
    int        stdin_fd { -1 };
    int        stdout_fd { -1 };
    int        stderr_fd { -1 };
    std::mutex mutex { };
    bool       reaped { false }; // After which the pid may be another process's
};

int process_id()
{
    return static_cast<int>(::getpid());
}

namespace {

// A pipe whose ends don't go to other programs the app starts, which would
// keep it open.
bool make_pipe(int (&fds)[2])
{
#ifdef __linux__
    return ::pipe2(fds, O_CLOEXEC) == 0;
#else
    if (::pipe(fds) != 0) {
        return false;
    }
    ::fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    ::fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    return true;
#endif
}

void close_fd(int &fd)
{
    if (fd >= 0) {
        ::close(fd);
        fd = -1;
    }
}

void close_pipe(int (&fds)[2])
{
    close_fd(fds[0]);
    close_fd(fds[1]);
}

}

std::expected<Child, LibCError> Child::start(std::vector<std::string> const &command, Options const &options)
{
    auto state = std::make_unique<State>();

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    int  in_fds[2] { -1, -1 };
    int  out_fds[2] { -1, -1 };
    int  err_fds[2] { -1, -1 };
    auto fail = [&](int error) {
        posix_spawn_file_actions_destroy(&actions);
        close_pipe(in_fds);
        close_pipe(out_fds);
        close_pipe(err_fds);
        return std::unexpected(LibCError { error });
    };
    if (options.pipe_stdin) {
        // Writing to a program that has gone is an error from write(), not
        // the end of the app.
        std::signal(SIGPIPE, SIG_IGN);
        if (!make_pipe(in_fds)) {
            return fail(errno);
        }
        posix_spawn_file_actions_adddup2(&actions, in_fds[0], STDIN_FILENO);
    }
    if (options.pipe_output) {
        if (!make_pipe(out_fds) || !make_pipe(err_fds)) {
            return fail(errno);
        }
        posix_spawn_file_actions_adddup2(&actions, out_fds[1], STDOUT_FILENO);
        posix_spawn_file_actions_adddup2(&actions, err_fds[1], STDERR_FILENO);
    } else {
        if (options.discard_stdout) {
            posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
        }
        if (options.stderr_file) {
            posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, options.stderr_file->c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        }
    }

    std::vector<char *> argv;
    for (auto const &argument : command) {
        argv.push_back(const_cast<char *>(argument.c_str()));
    }
    argv.push_back(nullptr);

    // The program gets its stdin, stdout and stderr, and none of the app's
    // other files, such as the Wahoo login's socket. Elsewhere it's up to
    // the app to open its files close-on-exec.
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
#ifdef POSIX_SPAWN_CLOEXEC_DEFAULT
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_CLOEXEC_DEFAULT);
#endif

    auto const spawned = ::posix_spawnp(&state->pid, argv[0], &actions, &attributes, argv.data(), environ);
    posix_spawnattr_destroy(&attributes);
    if (spawned != 0) {
        return fail(spawned);
    }
    posix_spawn_file_actions_destroy(&actions);
    // The program's ends are the program's now.
    close_fd(in_fds[0]);
    close_fd(out_fds[1]);
    close_fd(err_fds[1]);
    state->stdin_fd = in_fds[1];
    state->stdout_fd = out_fds[0];
    state->stderr_fd = err_fds[0];
    return Child { std::move(state) };
}

Child::Child(std::unique_ptr<State> state)
    : m_state(std::move(state))
{
}

Child::Child(Child &&) noexcept = default;
Child &Child::operator=(Child &&) noexcept = default;

Child::~Child()
{
    if (m_state) {
        close_stdin();
        close_fd(m_state->stdout_fd);
        close_fd(m_state->stderr_fd);
    }
}

bool Child::write(std::span<unsigned char const> bytes)
{
    while (!bytes.empty()) {
        auto const n = ::write(m_state->stdin_fd, bytes.data(), bytes.size());
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        bytes = bytes.subspan(static_cast<size_t>(n));
    }
    return true;
}

void Child::close_stdin()
{
    close_fd(m_state->stdin_fd);
}

// Both pipes at once: a program that fills one while the app waits on the
// other would wait forever.
std::expected<Child::Output, LibCError> Child::read_output()
{
    Output ret;
    struct Stream {
        int         &fd;
        std::string &text;
    };
    Stream streams[] { { m_state->stdout_fd, ret.out }, { m_state->stderr_fd, ret.err } };
    while (true) {
        std::vector<pollfd> fds;
        for (auto const &stream : streams) {
            if (stream.fd >= 0) {
                fds.push_back(pollfd { .fd = stream.fd, .events = POLLIN, .revents = 0 });
            }
        }
        if (fds.empty()) {
            return ret;
        }
        if (::poll(fds.data(), fds.size(), -1) < 0) {
            if (errno == EINTR) {
                continue;
            }
            return std::unexpected(LibCError { });
        }
        for (auto &stream : streams) {
            if (stream.fd < 0) {
                continue;
            }
            auto const polled = std::ranges::find(fds, stream.fd, &pollfd::fd);
            if (polled->revents == 0) {
                continue;
            }
            char       buffer[4096];
            auto const n = ::read(stream.fd, buffer, sizeof(buffer));
            if (n < 0 && errno == EINTR) {
                continue;
            }
            if (n < 0) {
                return std::unexpected(LibCError { });
            }
            if (n == 0) {
                close_fd(stream.fd);
                continue;
            }
            stream.text.append(buffer, static_cast<size_t>(n));
        }
    }
}

// The program is only reaped once kill() can't get at it, so that kill()
// never kills another process that got its pid.
std::expected<int, LibCError> Child::wait()
{
    close_stdin();
    siginfo_t info { };
    while (::waitid(P_PID, static_cast<id_t>(m_state->pid), &info, WEXITED | WNOWAIT) < 0) {
        if (errno != EINTR) {
            return std::unexpected(LibCError { });
        }
    }
    std::lock_guard lock { m_state->mutex };
    int             status { 0 };
    while (::waitpid(m_state->pid, &status, 0) < 0) {
        if (errno != EINTR) {
            return std::unexpected(LibCError { });
        }
    }
    m_state->reaped = true;
    if (!WIFEXITED(status)) {
        return std::unexpected(LibCError { std::format("ended with signal {}", WTERMSIG(status)) });
    }
    return WEXITSTATUS(status);
}

void Child::kill()
{
    std::lock_guard lock { m_state->mutex };
    if (!m_state->reaped) {
        ::kill(m_state->pid, SIGKILL);
    }
}

}
