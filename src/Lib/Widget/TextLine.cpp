/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <algorithm>

#include <raylib.h>

#include <Utf8.h>

#include <App.h>
#include <Emoji.h>
#include <TextLine.h>

namespace ST {

namespace {

#ifdef __APPLE__
constexpr KeyboardModifier PasteModifier = KModSuper;
#else
constexpr KeyboardModifier PasteModifier = KModControl;
#endif

}

void TextLine::set(std::string_view const &utf8)
{
    text = to_utf32(utf8).value_or(rune_string { });
    cursor = text.length();
    scroll_x = 0;
    selected = false;
}

void TextLine::select_all()
{
    selected = !text.empty();
    cursor = text.length();
}

// What a selection does before a change: it goes, with the text in it.
void TextLine::replace_selection()
{
    if (selected) {
        text.clear();
        cursor = 0;
        selected = false;
    }
}

std::string TextLine::utf8() const
{
    return to_utf8(text).value_or(std::string { });
}

bool TextLine::insert(rune ch)
{
    if (!is_code_point(ch) || is_control(ch)) {
        return false;
    }
    replace_selection();
    text.insert(cursor, 1, ch);
    ++cursor;
    return true;
}

void TextLine::paste(std::string_view const &utf8)
{
    auto const pasted = to_utf32(utf8);
    if (!pasted || pasted->empty()) {
        return;
    }
    replace_selection();
    for (auto ix = 0uz; ix < pasted->length(); ++ix) {
        auto ch = (*pasted)[ix];
        // A line break of \r\n is one space.
        if (ch == U'\r' && ix + 1 < pasted->length() && (*pasted)[ix + 1] == U'\n') {
            continue;
        }
        if (ch == U'\n' || ch == U'\r' || ch == U'\t') {
            ch = U' ';
        }
        insert(ch);
    }
}

// An emoji goes as one character, also one of several codepoints, such
// as a flag (specs/42-emoji.md).
void TextLine::backspace()
{
    if (selected) {
        replace_selection();
        return;
    }
    auto const start = previous_character(text, cursor, emoji_set(), App::font_has);
    text.erase(start, cursor - start);
    cursor = start;
}

void TextLine::del()
{
    if (selected) {
        replace_selection();
        return;
    }
    text.erase(cursor, next_character(text, cursor, emoji_set(), App::font_has) - cursor);
}

// Left and Right go to the start or the end of a selection, as text
// fields do.
void TextLine::left()
{
    if (selected) {
        selected = false;
        cursor = 0;
        return;
    }
    cursor = previous_character(text, cursor, emoji_set(), App::font_has);
}

void TextLine::right()
{
    if (selected) {
        selected = false;
        cursor = text.length();
        return;
    }
    cursor = next_character(text, cursor, emoji_set(), App::font_has);
}

void TextLine::home()
{
    selected = false;
    cursor = 0;
}

void TextLine::end()
{
    selected = false;
    cursor = text.length();
}

bool TextLine::handle_key(KeyboardModifier modifier, int key, Clipboard const &clipboard)
{
    if (modifier == PasteModifier && key == KEY_V) {
        if (clipboard) {
            paste(clipboard());
        }
        return true;
    }
    if (modifier != KModNone) {
        return false;
    }
    switch (key) {
    case KEY_LEFT:
        left();
        return true;
    case KEY_RIGHT:
        right();
        return true;
    case KEY_HOME:
        home();
        return true;
    case KEY_END:
        end();
        return true;
    case KEY_BACKSPACE:
        backspace();
        return true;
    case KEY_DELETE:
        del();
        return true;
    default:
        return false;
    }
}

float TextLine::scroll_for(float cursor_x, float text_width, float width)
{
    if (cursor_x < scroll_x) {
        scroll_x = cursor_x;
    } else if (cursor_x > scroll_x + width) {
        scroll_x = cursor_x - width;
    }
    scroll_x = std::clamp(scroll_x, 0.0f, std::max(0.0f, text_width - width));
    return scroll_x;
}

}
