/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <format>

#include <Date.h>

#include <DataDir.h>
#include <widget/DataFields.h>
#include <widget/SearchResults.h>
#include <widget/SportIcon.h>

namespace ST {

ActivityList::ListBoxEntry hit_entry(SearchHit const &hit)
{
    ActivityList::ListBoxEntry ret { hit.title, hit.id };
    // In local time, as Ctrl+M's list shows it.
    auto const start = DateTime::from_timestamp(static_cast<i32>(hit.start));
    ret.icon = (data_dir() / "icons" / sport_icon_file(hit.sport, hit.sub_sport)).string();
    ret.prefix = std::format("{} {:>2} {} {}  {:02}:{:02}", weekday_name(start.day_of_week).substr(0, 3), start.day_of_month,
        month_name(start.month).substr(0, 3), start.year, start.hour, start.minute);
    ret.columns = {
        (hit.distance > 0) ? format_distance(static_cast<float32>(hit.distance)) : std::string { },
        format_moving_time(Duration { hit.moving }),
    };
    return ret;
}

SearchResults::SearchResults(std::string_view prompt, std::vector<SearchHit> const &hits, Submit submit)
    : ListBox(prompt)
    , submit_fnc(std::move(submit))
{
    for (auto const &hit : hits) {
        entries.push_back(hit_entry(hit));
    }
    // The newest, at the top.
    selection = entries.empty() ? -1 : 0;
}

void SearchResults::submit()
{
    if (submit_fnc && selection >= 0 && selection < shown_count()) {
        submit_fnc(selected().payload);
    }
}

}
