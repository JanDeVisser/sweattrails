/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * A line of text in pieces, each in its own colour, some of which can be
 * clicked: the mouse turns into a pointing hand over those.
 */

#pragma once

#include <functional>
#include <string>
#include <vector>

#include <raylib.h>

#include <Widget.h>

namespace ST {

struct TextSpan {
    std::string           text { };
    Color                 color { RAYWHITE };
    std::function<void()> on_click { }; // None: it's just text
};

struct LinkLine : public Widget {
    std::vector<TextSpan> spans { };
    FontSize              size { FontSize::Medium };
    // Where draw() drew each span, in screen coordinates. Tests, which
    // have no fonts, set them themselves.
    std::vector<Rectangle> areas { };

    explicit LinkLine(pWidget const &parent);

    void set_spans(std::vector<TextSpan> new_spans);
    // The clickable span at `point`, in screen coordinates, if any.
    [[nodiscard]] TextSpan const *span_at(Vector2 point) const;

    void process_input() override;
    void draw() override;
};

}
