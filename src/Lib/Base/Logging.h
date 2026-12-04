/*
 * Copyright (c) 2021, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <concepts>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <iostream>
#include <mutex>
#include <set>
#include <string>

#include <config.h>

#define ENUMVALUE(V) V,
#define ENUMVALUE2(V, Dummy) V,
#define ENUMVALUE_INT(V, I) V = I,
#define ENUMPAYLOAD(V, Payload) Payload,

namespace ST {

template<class... Ts>
struct overloaded : Ts... {
    using Ts::operator()...;
};
template<class... Ts>
overloaded(Ts...) -> overloaded<Ts...>;

using i8 = int8_t;
using u8 = uint8_t;
using i16 = int16_t;
using u16 = uint16_t;
using i32 = int32_t;
using u32 = uint32_t;
using i64 = int64_t;
using u64 = uint64_t;
using float32 = float;
using f32 = float;
using float64 = double;
using f64 = double;

template<typename T>
concept Number = std::integral<T> || std::floating_point<T>;

#define ENUMERATE_LOG_LEVELS(S) \
    S(None, 0)                  \
    S(Trace, 1)                 \
    S(Info, 2)                  \
    S(Warning, 3)               \
    S(Error, 4)                 \
    S(Fatal, 5)

enum class LogLevel {
#undef S
#define S(level, cardinal) level = cardinal,
    ENUMERATE_LOG_LEVELS(S)
#undef S
};

char const             *LogLevel_name(LogLevel);
std::optional<LogLevel> LogLevel_by_name(std::string_view const &);

class Logger;
struct LogCategory;

template<typename T>
struct LogMessage {
    std::string_view file;
    size_t           line;
    std::string_view function;
    std::string_view category;
    LogLevel         level;
    T const         *message;
};

extern std::mutex g_logging_mutex;

template<typename T>
void print_message(std::basic_string<T> const &msg)
{
}

template<>
inline void print_message(std::string const &msg)
{
    std::cerr << msg << std::endl;
    std::cerr.flush();
}

class Logger {
public:
    template<typename T, typename... Args>
    void logmsg(LogMessage<T> const &msg, Args const &...args)
    {
        std::lock_guard<std::mutex> const lock(g_logging_mutex);
        // TRACE picks the categories whose traces and info are wanted:
        // warnings and worse are always wanted.
        if (msg.level < LogLevel::Warning && (msg.category.empty() || !enabled(msg.category))) {
            return;
        }
        if (msg.level >= m_level) {
            std::string_view f(msg.file);
            if (f.front() == '/') {
                auto ix = f.find_last_of('/');
                if (ix != std::string_view::npos) {
                    auto len = f.length() - ix - 1;
                    if (len > 19) {
                        len = 19;
                    }
                    f = f.substr(ix + 1, len);
                }
            }
            auto file_line = std::format("{}:{}", f, msg.line);
            auto prefix = std::format("{:<24}:{:<20}:{:<5}:", file_line, msg.function, LogLevel_name(msg.level));
            auto message = std::vformat(msg.message, std::make_format_args(args...));
            print_message(message);
            write_to_file(prefix, message);
        }
    }

    template<typename T, typename... Args>
    void error_msg(std::string_view const &file, size_t line, std::string_view const &function, T const *message, Args &&...args)
    {
        logmsg<T>({ file, line, function, "", LogLevel::Error, message }, std::forward<Args>(args)...);
        exit(1);
    }

    template<typename T, typename... Args>
    __attribute__((noreturn)) void fatal_msg(std::string_view const &file, size_t line, std::string_view const &function, T const *message, Args const &...args)
    {
        logmsg<T>(LogMessage<T> { file, line, function, "", LogLevel::Fatal, message }, std::forward<Args const &>(args)...);
        abort();
    }

    template<typename T, typename... Args>
    void assert_msg(std::string_view const &file, size_t line, std::string_view const &function, bool condition, T const *message, Args const &...args)
    {
        if (condition)
            return;
        logmsg<T>(LogMessage<T> { file, line, function, "", LogLevel::Fatal, message }, std::forward<Args const &>(args)...);
        abort();
    }
    static Logger &get_logger();

    // Whether trace() and friends print messages in `category`.
    [[nodiscard]] bool enabled(std::string_view category) const
    {
        return m_all_enabled || m_categories.contains(category);
    }

private:
    Logger();

    // To the file LOGFILE, or --logfile, names, if any: with the time and
    // where it's from, as an app started from the Finder has no stderr.
    void write_to_file(std::string_view prefix, std::string_view message);

    std::set<std::string_view> m_categories { };
    LogLevel                   m_level { LogLevel::Trace };
    std::string                m_logfile { };
    std::ofstream              m_log { };
    bool                       m_all_enabled { false };
};

struct LogCategory {
public:
    std::string name { };

    LogCategory(std::string_view name) noexcept;
    LogCategory(LogCategory const &) = default;

    template<typename T, typename... Args>
    void logmsg(LogMessage<T> const &msg, Args &&...args)
    {
        Logger::get_logger().logmsg(msg, std::forward<Args>(args)...);
    }

    template<typename T, typename... Args>
    void trace_msg(std::string_view const &file, size_t line, std::string_view const &function, T const *message, Args &&...args)
    {
        Logger::get_logger().logmsg<T>({ file, line, function, name, LogLevel::Trace, message }, std::forward<Args>(args)...);
    }

    template<typename T, typename... Args>
    void info_msg(std::string_view const &file, size_t line, std::string_view const &function, T const *message, Args &&...args)
    {
        Logger::get_logger().logmsg<T>({ file, line, function, name, LogLevel::Info, message }, std::forward<Args>(args)...);
    }

    template<typename T, typename... Args>
    void warning_msg(std::string_view const &file, size_t line, std::string_view const &function, T const *message, Args &&...args)
    {
        Logger::get_logger().logmsg(LogMessage<char> { file, line, function, name, LogLevel::Warning, message }, std::forward<Args>(args)...);
    }

    template<typename T, typename... Args>
    void error_msg(std::string_view const &file, size_t line, std::string_view const &function, T const *message, Args &&...args)
    {
        Logger::get_logger().logmsg({ file, line, function, name, LogLevel::Error, message }, std::forward<Args>(args)...);
    }

    static std::clock_t start();

    template<typename T, typename... Args>
    void log_duration(std::clock_t clock_start, std::string_view const &file, size_t line, std::string_view const &caller, T const *msg, Args &&...args)
    {
        auto clock_end = std::clock();
        auto duration_ms = (unsigned long) (1000.0 * ((float) clock_end - (float) clock_start) / CLOCKS_PER_SEC);

        auto       msg_with_timing = std::basic_string<T>(msg).append(" {d}.{03d} sec");
        LogMessage log_message {
            file,
            line,
            caller,
            name,
            LogLevel::Trace,
            msg_with_timing,
        };
        logmsg(log_message, std::forward<Args>(args)..., duration_ms / 1000, duration_ms % 1000);
    }
};

#define trace(module, fmt, args...) ST::LogCategory(#module).trace_msg(__FILE__, __LINE__, __func__, fmt, ##args)
#define info(module, fmt, args...) ST::LogCategory(#module).info_msg(__FILE__, __LINE__, __func__, fmt, ##args)
#define warning(module, fmt, args...) ST::LogCategory(#module).warning_msg(__FILE__, __LINE__, __func__, fmt, ##args)
#define log_timestamp_start(module) (ST::LogCategory(#module).start())
#define log_timestamp_end(module, ts, fmt, ...) ST::LogCategory(#module).log_duration(ts, __FILE__, __LINE__, __func__, fmt, ##args)

#define log_error(fmt, args...) ST::Logger::get_logger().error_msg(__FILE__, __LINE__, __func__, fmt, ##args)
#define fatal(fmt, args...) ST::Logger::get_logger().fatal_msg( \
    __FILE__, __LINE__, __func__,                               \
    fmt, ##args)
#ifdef assert
#undef assert
#endif
#define assert(condition) ST::Logger::get_logger().assert_msg(__FILE__, __LINE__, __func__, condition, "Assertion error: {}", #condition)
#define assert_with_msg(condition, fmt, args...) ST::Logger::get_logger().assert_msg(__FILE__, __LINE__, __func__, condition, "Assertion error: " #condition ": " fmt, ##args)

#define UNREACHABLE() fatal("Unreachable")

}
