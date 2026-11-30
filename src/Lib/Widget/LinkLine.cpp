/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <algorithm>

#include <App.h>
#include <LinkLine.h>

namespace ST {

LinkLine::LinkLine(pWidget const &parent)
    : Widget(parent, SizePolicy::Characters, 1.0f)
{
}

void LinkLine::set_spans(std::vector<TextSpan> new_spans)
{
    spans = std::move(new_spans);
    // Until the next draw() says where they are.
    areas.clear();
}

TextSpan const *LinkLine::span_at(Vector2 point) const
{
    for (auto ix = 0uz; ix < areas.size() && ix < spans.size(); ++ix) {
        if (spans[ix].on_click && CheckCollisionPointRec(point, areas[ix])) {
            return &spans[ix];
        }
    }
    return nullptr;
}

void LinkLine::process_input()
{
    if (auto const span = span_at(GetMousePosition()); span != nullptr) {
        App::the()->request_cursor(MOUSE_CURSOR_POINTING_HAND);
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            span->on_click();
        }
    }
}

void LinkLine::draw()
{
    areas.clear();
    // As a Label: centred for the font it draws with.
    auto const drawn_size = App::the()->font(size) ? size : FontSize::Medium;
    auto const y = std::max(0.0f, (viewport.height - App::the()->char_size(drawn_size).y) / 2);
    auto       x = static_cast<float>(PADDING);
    for (auto const &span : spans) {
        auto const drawn = render_text(x, y, span.text, size, span.color);
        areas.push_back(Rectangle { .x = viewport.x + x, .y = viewport.y + y, .width = drawn.x, .height = drawn.y });
        x += drawn.x;
    }
}

}
