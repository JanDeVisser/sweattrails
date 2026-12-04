/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests that LOGFILE gets the messages printed, with where they're from,
 * and that warnings are printed whatever TRACE turns on.
 * The logger reads it once, the first time it's used: so it's set before
 * that, in a test of its own.
 */

#include <Environment.h>
#include <FileIO.h>
#include <Logging.h>

#include <TempDir.h>
#include <TestApp.h>

using namespace ST;
using namespace ST::Test;

namespace {

void test_log_file()
{
    TempDir    dir { "logfile" };
    auto const path = dir.path / "sweattrails.log";
    set_environment("LOGFILE", path.string().c_str());
    set_environment("TRACE", "Shown");
    warning(Shown, "Claude's answer couldn't be read: {}", "`near` isn't a place");
    trace(Hidden, "Not in the file: {}", 1);
    info(Hidden, "Not in the file either: {}", 2);
    // Whatever TRACE says.
    warning(Hidden, "A warning: {}", 3);
    auto const contents = read_file_by_name(path.string());
    CHECK(contents.has_value());
    if (contents) {
        CHECK(contents->contains("Claude's answer couldn't be read: `near` isn't a place"));
        CHECK(contents->contains("Warning"));
        CHECK(contents->contains("LogFileTest.cpp"));
        CHECK(!contents->contains("Not in the file"));
        CHECK(contents->contains("A warning: 3"));
    }
}

}

int main()
{
    test_log_file();
    return ST::Test::test_result();
}
