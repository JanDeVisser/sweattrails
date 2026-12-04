/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests editing a line of text a character at a time, also outside ASCII,
 * and pasting, with a made-up clipboard.
 */

#include <string>
#include <string_view>

#include <Emoji.h>
#include <TextLine.h>

#include <TestApp.h>

using namespace ST;

namespace {

#ifdef __APPLE__
constexpr KeyboardModifier Paste = KModSuper;
#else
constexpr KeyboardModifier Paste = KModControl;
#endif

void type(TextLine &line, std::u32string_view text)
{
    for (auto ch : text) {
        line.insert(ch);
    }
}

void key(TextLine &line, int key, int times = 1)
{
    for (auto ix = 0; ix < times; ++ix) {
        line.handle_key(KModNone, key, { });
    }
}

void test_typing_outside_ascii()
{
    TextLine line;
    type(line, U"Café ride");
    CHECK_EQ(line.utf8(), "Café ride");
    CHECK_EQ(line.cursor, 9uz);
    // Back over " ride" and the é: one character each.
    key(line, KEY_LEFT, 5);
    key(line, KEY_BACKSPACE);
    CHECK_EQ(line.utf8(), "Caf ride");
    type(line, U"é");
    CHECK_EQ(line.utf8(), "Café ride");
}

void test_set_and_utf8()
{
    TextLine line;
    for (auto const *name : { "Rückweg", "Ålesund", "Ride 🚴 to work", "" }) {
        line.set(name);
        CHECK_EQ(line.utf8(), name);
        CHECK_EQ(line.cursor, line.text.length());
    }
    line.set("Ride 🚴");
    CHECK_EQ(line.text.length(), 6uz);
    key(line, KEY_BACKSPACE);
    CHECK_EQ(line.utf8(), "Ride ");
}

void test_moving_and_deleting()
{
    TextLine line;
    line.set("Rückweg");
    key(line, KEY_HOME);
    CHECK_EQ(line.cursor, 0uz);
    key(line, KEY_LEFT);
    CHECK_EQ(line.cursor, 0uz);
    key(line, KEY_BACKSPACE);
    CHECK_EQ(line.utf8(), "Rückweg");
    key(line, KEY_RIGHT);
    key(line, KEY_DELETE);
    CHECK_EQ(line.utf8(), "Rckweg");
    key(line, KEY_END);
    CHECK_EQ(line.cursor, 6uz);
    key(line, KEY_DELETE);
    key(line, KEY_RIGHT);
    CHECK_EQ(line.utf8(), "Rckweg");
    CHECK_EQ(line.cursor, 6uz);
}

void test_control_characters_are_not_typed()
{
    TextLine line;
    CHECK(!line.insert(U'\t'));
    CHECK(!line.insert(U'\n'));
    CHECK(!line.insert(0x7f));
    CHECK(line.insert(U'a'));
    CHECK_EQ(line.utf8(), "a");
}

// A surrogate, or past the last codepoint, isn't a character: typed in, it
// would make utf8() empty.
void test_runes_that_arent_characters_are_not_typed()
{
    TextLine line;
    line.set("Ride");
    CHECK(!line.insert(0xD800));
    CHECK(!line.insert(0xDFFF));
    CHECK(!line.insert(0x110000));
    CHECK(!line.insert(-1));
    CHECK(line.insert(0x10FFFF - 2));
    CHECK_EQ(line.utf8().substr(0, 4), "Ride");
}

void test_paste()
{
    TextLine line;
    line.set("Ride");
    key(line, KEY_HOME);
    auto const clipboard = []() { return std::string { "Morning\r\nzürich\t" }; };
    CHECK(line.handle_key(Paste, KEY_V, clipboard));
    CHECK_EQ(line.utf8(), "Morning zürich Ride");
    CHECK_EQ(line.cursor, 15uz);
    // Not UTF-8: nothing.
    line.paste("\xff\xfe");
    CHECK_EQ(line.utf8(), "Morning zürich Ride");
    // V with another modifier, or none, isn't a paste.
    auto const other = (Paste == KModSuper) ? KModControl : KModSuper;
    CHECK(!line.handle_key(other, KEY_V, clipboard));
    CHECK(!line.handle_key(KModNone, KEY_V, clipboard));
    CHECK_EQ(line.utf8(), "Morning zürich Ride");
}

void test_keys_it_leaves()
{
    TextLine line;
    CHECK(!line.handle_key(KModNone, KEY_ENTER, { }));
    CHECK(!line.handle_key(KModNone, KEY_ESCAPE, { }));
    CHECK(!line.handle_key(KModShift, KEY_LEFT, { }));
}

void test_scroll_keeps_cursor_in_view()
{
    TextLine line;
    // A box 100 wide, a text 200 wide: the cursor at 60 needs no scrolling.
    CHECK_EQ(line.scroll_for(60, 200, 100), 0.0f);
    // At 150, the text scrolls 50 to the left, and stays there while the
    // cursor is in view.
    CHECK_EQ(line.scroll_for(150, 200, 100), 50.0f);
    CHECK_EQ(line.scroll_for(120, 200, 100), 50.0f);
    // Before the box: back to the cursor.
    CHECK_EQ(line.scroll_for(20, 200, 100), 20.0f);
    CHECK_EQ(line.scroll_for(0, 200, 100), 0.0f);
}

// Backspace at the end of a long text: the text scrolls back, so that the
// box shows as much of it as fits, never the empty space after it.
void test_scroll_back_as_the_text_gets_shorter()
{
    TextLine line;
    CHECK_EQ(line.scroll_for(900, 900, 400), 500.0f);
    CHECK_EQ(line.scroll_for(600, 600, 400), 200.0f);
    CHECK_EQ(line.scroll_for(300, 300, 400), 0.0f);
}

// In the middle of the text, next to a character outside the BMP.
void test_editing_in_the_middle()
{
    TextLine line;
    line.set("a🚴b");
    key(line, KEY_LEFT);
    type(line, U"é");
    CHECK_EQ(line.utf8(), "a🚴éb");
    key(line, KEY_HOME);
    key(line, KEY_RIGHT);
    key(line, KEY_DELETE);
    CHECK_EQ(line.utf8(), "aéb");
    CHECK_EQ(line.cursor, 1uz);
}

// Other control characters in what's pasted are left out, a lone \r is a
// space, and an empty clipboard pastes nothing.
void test_paste_edge_cases()
{
    TextLine line;
    line.paste("a\x01"
               "b\x7f\r");
    CHECK_EQ(line.utf8(), "ab ");
    CHECK_EQ(line.cursor, 3uz);
    CHECK(line.handle_key(Paste, KEY_V, []() { return std::string { }; }));
    CHECK(line.handle_key(Paste, KEY_V, { }));
    CHECK_EQ(line.utf8(), "ab ");
}

// A new text starts unscrolled.
void test_set_resets_the_scroll()
{
    TextLine line;
    line.scroll_for(500, 500, 100);
    line.set("Ride");
    CHECK_EQ(line.scroll_x, 0.0f);
}
}

// An emoji is one character, also a flag or a family of several
// codepoints (specs/42-emoji.md).
void test_emoji_are_one_character()
{
    set_emoji_set(EmojiSet::from_names({
        "1f44d.png",
        "1f44d-1f3fd.png",
        "1f1e8-1f1e6.png",
        "1f468.png",
        "1f469.png",
        "1f467.png",
        "1f468-200d-1f469-200d-1f467.png",
    }));
    TextLine line;
    // a🇨🇦b👨‍👩‍👧
    line.set("a\U0001F1E8\U0001F1E6b\U0001F468\u200D\U0001F469\u200D\U0001F467");
    key(line, KEY_LEFT);
    CHECK_EQ(line.cursor, 4uz);
    key(line, KEY_LEFT, 2);
    CHECK_EQ(line.cursor, 1uz);
    key(line, KEY_RIGHT);
    CHECK_EQ(line.cursor, 3uz);
    key(line, KEY_BACKSPACE);
    CHECK_EQ(line.utf8(), "ab\U0001F468\u200D\U0001F469\u200D\U0001F467");
    key(line, KEY_RIGHT);
    key(line, KEY_DELETE);
    CHECK_EQ(line.utf8(), "ab");
    set_emoji_set(EmojiSet { });
}

// Added in review: pasting keeps all of a sequence, also the joiners and
// tag characters, which aren't control characters; and Backspace at the
// start and Delete at the end leave the text alone.
void test_paste_emoji_and_the_ends()
{
    set_emoji_set(EmojiSet::from_names({
        "1f3f4.png",
        "1f3f4-e0067-e0062-e0065-e006e-e0067-e007f.png",
        "1f468-200d-1f469-200d-1f467.png",
    }));
    TextLine line;
    // 🏴󠁧󠁢󠁥󠁮󠁧󠁿👨‍👩‍👧
    std::string const both = "\U0001F3F4\U000E0067\U000E0062\U000E0065\U000E006E\U000E0067\U000E007F\U0001F468\u200D\U0001F469\u200D\U0001F467";
    line.paste(both);
    CHECK_EQ(line.utf8(), both);
    CHECK_EQ(line.cursor, 12uz);
    key(line, KEY_LEFT);
    CHECK_EQ(line.cursor, 7uz);
    key(line, KEY_LEFT);
    CHECK_EQ(line.cursor, 0uz);
    key(line, KEY_BACKSPACE);
    CHECK_EQ(line.utf8(), both);
    CHECK_EQ(line.cursor, 0uz);
    key(line, KEY_DELETE);
    CHECK_EQ(line.cursor, 0uz);
    CHECK_EQ(line.utf8(), "\U0001F468\u200D\U0001F469\u200D\U0001F467");
    line.end();
    key(line, KEY_DELETE);
    CHECK_EQ(line.utf8(), "\U0001F468\u200D\U0001F469\u200D\U0001F467");
    set_emoji_set(EmojiSet { });
}

// A selected text goes with what's typed, pasted, or deleted.
void test_selection_is_replaced()
{
    TextLine line;
    line.set("runs in Toronto");
    line.select_all();
    CHECK(line.selected);
    type(line, U"rides");
    CHECK(!line.selected);
    CHECK_EQ(line.utf8(), "rides");
    CHECK_EQ(line.cursor, 5uz);

    line.select_all();
    line.paste("long runs");
    CHECK_EQ(line.utf8(), "long runs");
    line.select_all();
    key(line, KEY_BACKSPACE);
    CHECK_EQ(line.utf8(), "");
    line.set("hills");
    line.select_all();
    key(line, KEY_DELETE);
    CHECK_EQ(line.utf8(), "");
}

// Moving the cursor keeps the text: Left and Home go to its start,
// Right and End to its end.
void test_moving_drops_the_selection()
{
    TextLine line;
    line.set("runs in Toronto");
    line.select_all();
    key(line, KEY_LEFT);
    CHECK(!line.selected);
    CHECK_EQ(line.cursor, 0uz);
    line.select_all();
    key(line, KEY_RIGHT);
    CHECK(!line.selected);
    CHECK_EQ(line.cursor, 15uz);
    line.select_all();
    key(line, KEY_HOME);
    CHECK_EQ(line.cursor, 0uz);
    type(line, U"long ");
    CHECK_EQ(line.utf8(), "long runs in Toronto");
}

// Nothing to select in an empty line; a control character typed, or an
// empty paste, leaves the selection.
void test_selection_edge_cases()
{
    TextLine line;
    line.select_all();
    CHECK(!line.selected);
    line.set("runs");
    line.select_all();
    CHECK(!line.insert(U'\t'));
    line.paste("");
    line.paste("\xff\xfe");
    CHECK(line.selected);
    CHECK_EQ(line.utf8(), "runs");
    line.set("rides");
    CHECK(!line.selected);
}

int main()
{
    test_selection_is_replaced();
    test_moving_drops_the_selection();
    test_selection_edge_cases();
    test_emoji_are_one_character();
    test_typing_outside_ascii();
    test_set_and_utf8();
    test_moving_and_deleting();
    test_control_characters_are_not_typed();
    test_runes_that_arent_characters_are_not_typed();
    test_paste();
    test_keys_it_leaves();
    test_scroll_keeps_cursor_in_view();
    test_scroll_back_as_the_text_gets_shorter();
    test_editing_in_the_middle();
    test_paste_edge_cases();
    test_set_resets_the_scroll();
    test_paste_emoji_and_the_ends();
    return ST::Test::test_result();
}
