/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * The activities a question found (specs/72-ask-for-activities.md), as
 * Ctrl+M's list shows a month's, newest first.
 */

#pragma once

#include <functional>
#include <string_view>
#include <vector>

#include <storage/Search.h>
#include <widget/ActivitySelector.h>

namespace ST {

// A row: Ctrl+M's, with the year, as the results span years: "Sat  4 Oct
// 2025  10:00".
ActivityList::ListBoxEntry hit_entry(SearchHit const &hit);

// Enter shows the selected activity; typing filters the rows by title.
// The prompt is Claude's explanation, with the count.
struct SearchResults : public ActivityList {
    using Submit = std::function<void(ActivityID const &)>;
    Submit submit_fnc;

    SearchResults(std::string_view prompt, std::vector<SearchHit> const &hits, Submit submit);
    void submit() override;
};

}
