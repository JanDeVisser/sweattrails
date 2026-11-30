/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests which of a LinkLine's spans the mouse is over. draw() needs
 * fonts, so the tests say where the spans are themselves.
 */

#include <memory>

#include <LinkLine.h>

#include <TestApp.h>

using namespace ST;

namespace {

void test_span_at()
{
    Test::ScopedTestApp app;
    auto                line = std::make_shared<LinkLine>(nullptr);
    auto                clicked = 0;
    line->set_spans({
        { .text = "CTL " },
        { .text = "high 85", .on_click = [&clicked] { ++clicked; } },
    });
    // Not drawn yet: nowhere.
    CHECK(line->span_at(Vector2 { 50, 5 }) == nullptr);
    line->areas = { Rectangle { 0, 0, 40, 20 }, Rectangle { 40, 0, 70, 20 } };
    // Text without a click isn't a link.
    CHECK(line->span_at(Vector2 { 10, 5 }) == nullptr);
    auto const span = line->span_at(Vector2 { 50, 5 });
    CHECK(span == &line->spans[1]);
    span->on_click();
    CHECK_EQ(clicked, 1);
    CHECK(line->span_at(Vector2 { 50, 25 }) == nullptr);
    CHECK(line->span_at(Vector2 { 120, 5 }) == nullptr);
    // New spans aren't where the old ones were drawn.
    line->set_spans({ { .text = "other", .on_click = [] { } } });
    CHECK(line->span_at(Vector2 { 10, 5 }) == nullptr);
}

}

int main()
{
    test_span_at();
    return Test::test_result();
}
