/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>

#include <storage/Hotspots.h>

namespace ST {

namespace {

// The starts are binned into cells of this many degrees, about 1 km, so
// that finding the hotspots compares a few hundred cells, not thousands
// of starts.
constexpr float64 CellSize = 0.01;

// A cell's starts: how many, where they are on average, and how far
// they spread, so that a hotspot's radius covers them all.
struct Cell {
    float64 lat_sum { 0 };
    float64 lon_sum { 0 };
    size_t  count { 0 };
    float32 south { 90 };
    float32 north { -90 };
    float32 west { 180 };
    float32 east { -180 };

    void add(Coordinates const &start)
    {
        lat_sum += start.lat;
        lon_sum += start.lon;
        ++count;
        south = std::min(south, start.lat);
        north = std::max(north, start.lat);
        west = std::min(west, start.lon);
        east = std::max(east, start.lon);
    }

    // The farthest of its starts from `point` is no farther than the
    // farthest corner of the box around them.
    [[nodiscard]] float64 farthest_from(Coordinates const &point) const
    {
        float64 ret = 0;
        for (auto const lat : { south, north }) {
            for (auto const lon : { west, east }) {
                ret = std::max(ret, distance_between(point, Coordinates { .lat = lat, .lon = lon }));
            }
        }
        return ret;
    }

    [[nodiscard]] Coordinates mean() const
    {
        return Coordinates {
            .lat = static_cast<float32>(lat_sum / static_cast<float64>(count)),
            .lon = static_cast<float32>(lon_sum / static_cast<float64>(count)),
        };
    }
};

// One start per activity: the first leg's with a position, for a
// multisport file.
std::vector<Cell> start_cells(ActivitySummaries const &summaries)
{
    std::set<std::string>               counted;
    std::map<std::pair<int, int>, Cell> cells;
    for (auto const &summary : summaries) {
        if (!summary.start_position || counted.contains(summary.source.file)) {
            continue;
        }
        counted.insert(summary.source.file);
        auto const &start = *summary.start_position;
        auto       &cell = cells[{ static_cast<int>(std::floor(start.lat / CellSize)), static_cast<int>(std::floor(start.lon / CellSize)) }];
        cell.add(start);
    }
    std::vector<Cell> ret;
    for (auto const &[_, cell] : cells) {
        ret.push_back(cell);
    }
    return ret;
}

// For each cell, the cells within HotspotRadius of it, itself included.
std::vector<std::vector<size_t>> neighbours(std::vector<Cell> const &cells)
{
    // A degree of latitude is 111 km everywhere: cells further apart
    // than that aren't measured.
    constexpr float64        MaxLatitudeApart = HotspotRadius / 111.0;
    std::vector<Coordinates> means;
    for (auto const &cell : cells) {
        means.push_back(cell.mean());
    }
    std::vector<std::vector<size_t>> ret(cells.size());
    for (auto ix = 0uz; ix < cells.size(); ++ix) {
        for (auto jx = 0uz; jx < cells.size(); ++jx) {
            if (std::abs(means[ix].lat - means[jx].lat) <= MaxLatitudeApart
                && distance_between(means[ix], means[jx]) <= HotspotRadius * 1000) {
                ret[ix].push_back(jx);
            }
        }
    }
    return ret;
}

float32 rounded(float32 degrees)
{
    return static_cast<float32>(std::round(degrees / CellSize) * CellSize);
}

// The hotspot of `members`: their weighted mean, rounded, and the
// radius that covers them, in whole km.
Hotspot hotspot_of(std::vector<Cell> const &cells, std::vector<size_t> const &members)
{
    Cell all;
    for (auto const member : members) {
        all.lat_sum += cells[member].lat_sum;
        all.lon_sum += cells[member].lon_sum;
        all.count += cells[member].count;
    }
    auto const        mean = all.mean();
    Coordinates const centre { .lat = rounded(mean.lat), .lon = rounded(mean.lon) };
    float64           farthest = 0;
    for (auto const member : members) {
        farthest = std::max(farthest, cells[member].farthest_from(centre));
    }
    return Hotspot {
        .centre = centre,
        .radius_km = std::max(1.0, std::ceil(farthest / 1000)),
        .activities = all.count,
    };
}

}

std::vector<Hotspot> hotspots(ActivitySummaries const &summaries)
{
    auto const cells = start_cells(summaries);
    auto const near = neighbours(cells);

    // The activities within HotspotRadius of each cell, of the cells not
    // in a hotspot yet.
    std::vector<size_t> around(cells.size(), 0);
    for (auto ix = 0uz; ix < cells.size(); ++ix) {
        for (auto const jx : near[ix]) {
            around[ix] += cells[jx].count;
        }
    }
    std::vector<bool> taken(cells.size(), false);

    std::vector<Hotspot> ret;
    while (ret.size() < MaxHotspots) {
        std::optional<size_t> best;
        for (auto ix = 0uz; ix < cells.size(); ++ix) {
            if (!taken[ix] && (!best || around[ix] > around[*best])) {
                best = ix;
            }
        }
        if (!best || around[*best] < MinHotspotActivities) {
            break;
        }
        auto const          seed = *best;
        std::vector<size_t> members;
        for (auto const jx : near[seed]) {
            if (!taken[jx]) {
                members.push_back(jx);
            }
        }
        ret.push_back(hotspot_of(cells, members));
        // The members' activities aren't around anything any more.
        for (auto const member : members) {
            taken[member] = true;
            for (auto const jx : near[member]) {
                around[jx] -= cells[member].count;
            }
        }
    }
    return ret;
}

}
