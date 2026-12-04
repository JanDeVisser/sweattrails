/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Tests the list of activities a question found
 * (specs/72-ask-for-activities.md): its rows, its prompt, and that Enter
 * shows the selected one, also after typing to filter the rows.
 */

#include <ctime>
#include <memory>
#include <optional>
#include <string>

#include <widget/SearchResults.h>

#include <TestApp.h>

using namespace ST;

namespace {

// A time on a day, local time, as a Unix time.
i64 local(int year, int month, int day, int hour, int minute)
{
    std::tm tm { };
    tm.tm_year = year - 1900;
    tm.tm_mon = month - 1;
    tm.tm_mday = day;
    tm.tm_hour = hour;
    tm.tm_min = minute;
    tm.tm_isdst = -1;
    return static_cast<i64>(std::mktime(&tm));
}

SearchHit hit(std::string title, i64 start, FIT::sport sport = FIT::sport::Running, float64 distance = 10000, u32 moving = 3000)
{
    auto const date = DateTime::from_timestamp(static_cast<i32>(start));
    return SearchHit {
        .id = ActivityID { Month { static_cast<size_t>(date.year), date.month }, std::to_string(start), FileTypes::one(ActivityFile::Fit) },
        .start = start,
        .sport = sport,
        .title = std::move(title),
        .distance = distance,
        .moving = moving,
    };
}

void test_row()
{
    auto const row = hit_entry(hit("Don Valley", local(2025, 10, 4, 10, 5), FIT::sport::Running, 18200, 5530));
    CHECK_EQ(row.text, "Don Valley");
    CHECK_EQ(row.prefix, "Sat  4 Oct 2025  10:05");
    CHECK_EQ(row.columns, (std::vector<std::string> { "18.20 km", "1:32:10" }));
    CHECK(row.icon.ends_with(".png"));
    // Indoors, without a distance: none.
    auto const treadmill = hit_entry(hit("Treadmill", local(2026, 1, 14, 6, 30), FIT::sport::Running, 0, 1800));
    CHECK_EQ(treadmill.prefix, "Wed 14 Jan 2026  06:30");
    CHECK_EQ(treadmill.columns, (std::vector<std::string> { "", "30:00" }));
}

struct Fixture {
    Test::ScopedTestApp            app;
    std::optional<ActivityID>      submitted { };
    std::shared_ptr<SearchResults> results { };

    Fixture()
    {
        results = std::make_shared<SearchResults>("Runs near Toronto — 3 activities",
            std::vector {
                hit("High Park loop", local(2025, 11, 2, 9, 0)),
                hit("Don Valley", local(2025, 10, 4, 10, 5)),
                hit("Beaches", local(2025, 3, 1, 8, 0)),
            },
            [this](ActivityID const &id) { submitted = id; });
        results->scroll.lines = 20;
        results->status = ModalStatus::Active;
    }

    void key(int key)
    {
        results->status = ModalStatus::Active;
        results->process_key(KModNone, key);
    }
};

// In the order given, newest first, with the explanation as the prompt.
void test_enter_shows_the_selected()
{
    Fixture f;
    CHECK_EQ(f.results->prompt, "Runs near Toronto — 3 activities");
    CHECK_EQ(f.results->entries.size(), 3uz);
    f.key(KEY_DOWN);
    f.key(KEY_ENTER);
    CHECK(f.submitted.has_value());
    if (f.submitted) {
        CHECK_EQ(f.submitted->name, std::to_string(local(2025, 10, 4, 10, 5)));
    }
}

void test_typing_filters()
{
    Fixture f;
    for (auto ch : std::string_view { "beach" }) {
        f.results->character(ch);
    }
    CHECK_EQ(f.results->shown_count(), 1);
    f.key(KEY_ENTER);
    if (f.submitted) {
        CHECK_EQ(f.submitted->name, std::to_string(local(2025, 3, 1, 8, 0)));
    } else {
        CHECK(f.submitted.has_value());
    }
}

// Nothing to show when typing filters out every row.
void test_enter_without_rows()
{
    Fixture f;
    for (auto ch : std::string_view { "zzz" }) {
        f.results->character(ch);
    }
    CHECK_EQ(f.results->shown_count(), 0);
    f.key(KEY_ENTER);
    CHECK(!f.submitted.has_value());
}

}

int main()
{
    test_row();
    test_enter_shows_the_selected();
    test_typing_filters();
    test_enter_without_rows();
    return Test::test_result();
}
