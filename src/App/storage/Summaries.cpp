/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <algorithm>
#include <chrono>
#include <limits>
#include <map>
#include <ranges>
#include <set>

#include <Date.h>
#include <FileIO.h>
#include <JSON.h>
#include <Logging.h>
#include <StringUtil.h>

#include <storage/Activity.h>
#include <storage/Legs.h>
#include <storage/PaceCurve.h>
#include <storage/PowerCurve.h>
#include <storage/Storage.h>
#include <storage/Summaries.h>
#include <storage/Volume.h>
#include <storage/Weather.h>

namespace ST {

namespace {

// The file a summary or a track is of, as members of its object.
void encode_source(JSONValue &json, SummaryFile const &source)
{
    json.set("file", JSONValue { source.file });
    json.set("size", JSONValue { source.size });
    json.set("modified", JSONValue { source.modified });
    if (source.sidecar_size > 0) {
        json.set("sidecar_size", JSONValue { source.sidecar_size });
        json.set("sidecar_modified", JSONValue { source.sidecar_modified });
    }
}

Decoded<SummaryFile> decode_source(JSONValue const &json)
{
    SummaryFile ret {
        .file = TRY_EVAL(json.try_get<std::string>("file")),
        .size = TRY_EVAL(json.try_get<u64>("size")),
        .modified = TRY_EVAL(json.try_get<i64>("modified")),
    };
    if (json.has("sidecar_size")) {
        ret.sidecar_size = TRY_EVAL(json.try_get<u64>("sidecar_size"));
        ret.sidecar_modified = TRY_EVAL(json.try_get<i64>("sidecar_modified"));
    }
    return ret;
}

JSONValue encode(ActivitySummary const &summary)
{
    auto json = JSONValue::object();
    encode_source(json, summary.source);
    json.set("start", JSONValue { summary.start });
    if (summary.sport) {
        json.set("sport", JSONValue { static_cast<int>(*summary.sport) });
    }
    if (summary.sub_sport) {
        json.set("sub_sport", JSONValue { static_cast<int>(*summary.sub_sport) });
    }
    json.set("distance", JSONValue { summary.distance });
    json.set("moving", JSONValue { summary.moving });
    json.set("ascent", JSONValue { summary.ascent });
    if (summary.np) {
        json.set("np", JSONValue { *summary.np });
    }
    if (summary.hr_load) {
        json.set("hr_load", JSONValue { *summary.hr_load });
    }
    if (!summary.power.empty()) {
        auto power = JSONValue::array();
        for (auto const watts : summary.power) {
            power.append(JSONValue { watts });
        }
        json.set("power", power);
    }
    if (!summary.best_times.empty()) {
        auto best_times = JSONValue::array();
        for (auto const seconds : summary.best_times) {
            best_times.append(JSONValue { seconds });
        }
        json.set("best_times", best_times);
    }
    if (summary.leg) {
        json.set("leg", JSONValue { *summary.leg });
        json.set("leg_name", JSONValue { summary.leg_name });
        json.set("activity_title", JSONValue { summary.activity_title });
    }
    if (summary.start_position) {
        auto position = JSONValue::object();
        position.set("lat", JSONValue { summary.start_position->lat });
        position.set("lon", JSONValue { summary.start_position->lon });
        json.set("start_position", position);
    }
    json.set("title", JSONValue { summary.title });
    return json;
}

Decoded<ActivitySummary> decode(JSONValue const &json)
{
    ActivitySummary ret {
        .source = TRY_EVAL(decode_source(json)),
        .start = TRY_EVAL(json.try_get<i64>("start")),
        .distance = TRY_EVAL(json.try_get<float64>("distance")),
        .moving = TRY_EVAL(json.try_get<u32>("moving")),
        .ascent = TRY_EVAL(json.try_get<u32>("ascent")),
        .title = TRY_EVAL(json.try_get<std::string>("title")),
    };
    if (auto const position = json.get("start_position"); position) {
        ret.start_position = Coordinates {
            .lat = TRY_EVAL(position->try_get<float32>("lat")),
            .lon = TRY_EVAL(position->try_get<float32>("lon")),
        };
    }
    // FIT's own numbers for them, as there are no names to read back.
    if (json.has("sport")) {
        ret.sport = static_cast<FIT::sport>(TRY_EVAL(json.try_get<int>("sport")));
    }
    if (json.has("sub_sport")) {
        ret.sub_sport = static_cast<FIT::sub_sport>(TRY_EVAL(json.try_get<int>("sub_sport")));
    }
    if (json.has("np")) {
        ret.np = TRY_EVAL(json.try_get<u16>("np"));
    }
    if (json.has("hr_load")) {
        ret.hr_load = TRY_EVAL(json.try_get<float64>("hr_load"));
    }
    if (json.has("power")) {
        ret.power = TRY_EVAL(json.try_get_array<u16>("power"));
        // No more than there are durations, or distances below, which the
        // curves are indexed with: a file edited by hand could have more.
        ret.power.resize(std::min(ret.power.size(), PowerDurations.size()));
    }
    if (json.has("best_times")) {
        ret.best_times = TRY_EVAL(json.try_get_array<u32>("best_times"));
        ret.best_times.resize(std::min(ret.best_times.size(), PaceDistances.size()));
    }
    if (json.has("leg")) {
        ret.leg = TRY_EVAL(json.try_get<u32>("leg"));
        ret.leg_name = TRY_EVAL(json.try_get<std::string>("leg_name"));
        ret.activity_title = TRY_EVAL(json.try_get<std::string>("activity_title"));
    }
    return ret;
}

JSONValue encode(FileTracks const &tracks)
{
    auto json = JSONValue::object();
    encode_source(json, tracks.source);
    auto legs = JSONValue::array();
    for (auto const &track : tracks.legs) {
        legs.append(JSONValue { encode_track(track) });
    }
    json.set("legs", legs);
    return json;
}

Decoded<FileTracks> decode_tracks(JSONValue const &json)
{
    FileTracks ret { .source = TRY_EVAL(decode_source(json)) };
    for (auto const &text : TRY_EVAL(json.try_get_array<std::string>("legs"))) {
        auto track = decode_track(text);
        if (!track) {
            return std::unexpected(JSONError { JSONError::Code::UnexpectedValue, "A leg isn't an encoded track" });
        }
        ret.legs.push_back(std::move(*track));
    }
    return ret;
}

// The contents of a file that is built again when it can't be read,
// with its version checked: none if it's missing, broken, or of another
// version. `what` names it for the log.
std::optional<JSONValue> read_versioned(fs::path const &path, int version, std::string_view what)
{
    std::error_code ec { };
    if (!fs::exists(path, ec)) {
        return { };
    }
    // Not JSONValue::read_file(), which ends the app on a syntax error.
    auto const contents = read_file_by_name(path.string());
    if (!contents) {
        warning(Storage, "Building the {} again: `{}` can't be read: {}", what, path.string(), contents.error().to_string());
        return { };
    }
    auto json = JSONValue::deserialize(*contents);
    if (!json || !json->is_object()) {
        warning(Storage, "Building the {} again: `{}` can't be read", what, path.string());
        return { };
    }
    if (auto const found = json->try_get<int>("version"); !found || *found != version) {
        info(Storage, "Building the {} again: `{}` is of another version", what, path.string());
        return { };
    }
    return std::move(*json);
}

}

fs::path summaries_path(Storage const &storage)
{
    return storage.data_dir / "summaries.json";
}

ActivitySummaries read_summaries(fs::path const &path)
{
    auto const json = read_versioned(path, SummariesVersion, "summaries");
    if (!json) {
        return { };
    }
    auto const activities = json->get("activities");
    if (!activities || !activities->is_array()) {
        return { };
    }
    ActivitySummaries ret;
    for (auto ix = 0u; ix < activities->size(); ++ix) {
        auto summary = decode((*activities)[ix]);
        if (!summary) {
            warning(Storage, "Building the summaries again: `{}` has a bad activity: {}", path.string(), summary.error().to_string());
            return { };
        }
        ret.push_back(std::move(*summary));
    }
    std::ranges::sort(ret, { }, &ActivitySummary::start);
    return ret;
}

std::expected<void, LibCError> write_summaries(fs::path const &path, ActivitySummaries const &summaries)
{
    auto json = JSONValue::object();
    json.set("version", JSONValue { SummariesVersion });
    auto activities = JSONValue::array();
    for (auto const &summary : summaries) {
        activities.append(encode(summary));
    }
    json.set("activities", activities);
    return write_file_atomically(path, json.serialize());
}

fs::path tracks_path(Storage const &storage)
{
    return storage.data_dir / "tracks.json";
}

ActivityTracks read_tracks(fs::path const &path)
{
    auto const json = read_versioned(path, TracksVersion, "tracks");
    if (!json) {
        return { };
    }
    auto const tracks = json->get("tracks");
    if (!tracks || !tracks->is_array()) {
        return { };
    }
    ActivityTracks ret;
    for (auto ix = 0u; ix < tracks->size(); ++ix) {
        auto file_tracks = decode_tracks((*tracks)[ix]);
        if (!file_tracks) {
            warning(Storage, "Building the tracks again: `{}` has a bad activity: {}", path.string(), file_tracks.error().to_string());
            return { };
        }
        auto const file = file_tracks->source.file;
        ret.emplace(file, std::move(*file_tracks));
    }
    return ret;
}

std::expected<void, LibCError> write_tracks(fs::path const &path, ActivityTracks const &tracks)
{
    auto json = JSONValue::object();
    json.set("version", JSONValue { TracksVersion });
    auto list = JSONValue::array();
    for (auto const &[_, file_tracks] : tracks) {
        list.append(encode(file_tracks));
    }
    json.set("tracks", list);
    return write_file_atomically(path, json.serialize());
}

Track const *summary_track(ActivityTracks const &tracks, ActivitySummary const &summary)
{
    // Not a track of the file as it was: it's being read again.
    auto const found = tracks.find(summary.source.file);
    if (found == tracks.end() || found->second.source != summary.source) {
        return nullptr;
    }
    auto const leg = summary.leg.value_or(0);
    return (leg < found->second.legs.size()) ? &found->second.legs[leg] : nullptr;
}

SummaryWork plan_update(ActivitySummaries const &summaries, ActivityTracks const &tracks, std::vector<SummaryFile> const &files)
{
    // A multisport file has a summary per leg.
    std::map<std::string, std::vector<ActivitySummary const *>> by_file;
    for (auto const &summary : summaries) {
        by_file[summary.source.file].push_back(&summary);
    }
    SummaryWork ret;
    for (auto const &file : files) {
        auto const known = by_file.find(file.file);
        auto const summaries_current = known != by_file.end() && known->second.front()->source == file;
        auto const track = tracks.find(file.file);
        auto const track_current = track != tracks.end() && track->second.source == file;
        if (summaries_current) {
            for (auto const *summary : known->second) {
                ret.kept.push_back(*summary);
            }
        }
        if (!summaries_current || !track_current) {
            ret.to_read.push_back(file);
        }
    }
    return ret;
}

StorageResult<std::vector<SummaryFile>> summary_files(Storage const &storage)
{
    std::vector<SummaryFile> ret;
    for (auto const &stored : TRY_EVAL(storage.activity_starts(0, std::numeric_limits<i32>::max()))) {
        ret.push_back(TRY_EVAL(summary_file(storage, fs::path { stored.sidecar }.replace_extension(".fit"))));
    }
    return ret;
}

StorageResult<SummaryFile> summary_file(Storage const &storage, fs::path const &fit)
{
    std::error_code ec { };
    auto const      size = fs::file_size(fit, ec);
    if (ec) {
        return std::unexpected(LibCError { ec });
    }
    auto const modified = fs::last_write_time(fit, ec);
    if (ec) {
        return std::unexpected(LibCError { ec });
    }
    SummaryFile ret {
        .file = fs::relative(fit, storage.activity_dir).generic_string(),
        .size = size,
        .modified = std::chrono::duration_cast<std::chrono::seconds>(modified.time_since_epoch()).count(),
    };
    // No sidecar is 0, and one that can't be read is read with the file.
    auto const sidecar = fs::path { fit }.replace_extension(".json");
    if (auto const sidecar_size = fs::file_size(sidecar, ec); !ec) {
        ret.sidecar_size = sidecar_size;
        ret.sidecar_modified = fs::last_write_time(sidecar, ec).time_since_epoch().count();
    }
    return ret;
}

namespace {

// What the summaries need of an activity, or of a leg as an activity of
// its own: from its own records only.
ActivitySummary summarize(Activity const &activity, SummaryFile const &file)
{
    ActivitySummary ret {
        .source = file,
        .start = activity.segment.start_time.timestamp,
        .sport = activity.sport,
        .sub_sport = activity.sub_sport,
        .distance = activity.segment.distance,
        .moving = activity.segment.moving.elapsed,
        .ascent = activity.segment.total_ascent.value_or(0),
        .hr_load = activity.segment.hr_load,
        .power = power_curve(activity.recorded),
        .title = activity.title,
    };
    if (auto const points = weather_points(activity); points) {
        ret.start_position = points->start.position;
    }
    if (auto const &np = activity.segment.computed_normalized_range.range; np && np->normalized > 0) {
        ret.np = np->normalized;
    }
    // Treadmill runs too: which runs count is the pace curve's to say.
    if (volume_sport(ret.sport, ret.sub_sport) == VolumeSport::Running) {
        ret.best_times = pace_curve(activity.recorded);
    }
    return ret;
}

// The activity's rough track: none indoors, where the positions, if any,
// aren't where the athlete was, as for the start position.
Track track_of(Activity const &activity)
{
    if (!weather_points(activity)) {
        return { };
    }
    std::vector<Coordinates> positions;
    for (auto const &rec : activity.recorded) {
        if (rec.position && rec.position->has_fix()) {
            positions.push_back(*rec.position);
        }
    }
    return rough_track(positions);
}

}

ActivitySummaries read_file_summaries(Storage &storage, SummaryFile const &file)
{
    return read_file(storage, file).summaries;
}

FileRead read_file(Storage &storage, SummaryFile const &file)
{
    auto const path = storage.activity_dir / file.file;
    Activity   activity {
        storage,
        ActivityID {
            Month { 2020, DateTime::Month::January }, // Not used: the file is loaded by its path
            path.stem().string(),
            FileTypes::one(ActivityFile::Fit),
        },
    };
    activity.depth = LoadingDepth::Deep;
    auto const loaded = activity.load_from_file(path);
    if (!loaded || !*loaded) {
        warning(Storage, "No summary of `{}`: {}", path.string(), loaded ? "it isn't an activity" : loaded.error().to_string());
        ActivitySummary unreadable { .source = file };
        if (auto const start = string_to_integer<i64>(path.stem().string()); start) {
            unreadable.start = *start;
        }
        return FileRead { .summaries = { unreadable }, .tracks = FileTracks { .source = file } };
    }
    // The names, as loading it from its month does.
    activity.fit_title = activity.title;
    activity.activity_sidecar = fs::path { path }.replace_extension(".json");
    activity.read_names();
    if (!activity.is_multisport()) {
        return FileRead {
            .summaries = { summarize(activity, file) },
            .tracks = FileTracks { .source = file, .legs = { track_of(activity) } },
        };
    }
    FileRead ret { .tracks = FileTracks { .source = file } };
    for (auto ix = 0uz; ix < activity.legs.size(); ++ix) {
        auto const leg_whole = leg_activity(activity, ix);
        auto       leg = summarize(leg_whole, file);
        leg.leg = static_cast<u32>(ix);
        leg.leg_name = leg_name(activity, ix);
        leg.activity_title = activity.title;
        ret.summaries.push_back(std::move(leg));
        ret.tracks.legs.push_back(track_of(leg_whole));
    }
    return ret;
}

std::optional<ActivityID> summary_activity(ActivitySummary const &summary)
{
    return file_activity(summary.source.file);
}

std::optional<ActivityID> file_activity(std::string_view file_name)
{
    auto const file = fs::path { file_name };
    auto const month_dir = file.parent_path();
    auto const year = string_to_integer<size_t>(month_dir.parent_path().string(), 10);
    auto const month = string_to_integer<int>(month_dir.filename().string(), 10);
    if (!year || !month || *month < 1 || *month > 12 || month_dir.parent_path().has_parent_path()) {
        return { };
    }
    return ActivityID {
        Month { *year, static_cast<DateTime::Month>(*month - 1) },
        file.stem().string(),
        FileTypes::one(ActivityFile::Fit),
    };
}

std::string store_summary(ActivitySummaries const &summaries)
{
    auto const readable = [](ActivitySummary const &summary) { return summary.sport.has_value(); };
    // A multisport file's legs are one activity.
    std::set<std::string_view> files;
    for (auto const &summary : summaries | std::views::filter(readable)) {
        files.insert(summary.source.file);
    }
    auto const count = files.size();
    if (count == 0) {
        return "No activities yet";
    }
    auto const newest = std::ranges::max(summaries | std::views::filter(readable), { }, &ActivitySummary::start);
    // In local time, as the activity list shows it.
    auto const date = DateTime::from_timestamp(static_cast<i32>(newest.start));
    return std::format("{} {}, the newest on {} {} {} {}",
        integer_to_string(count, 10, ','), (count == 1) ? "activity" : "activities",
        weekday_name(date.day_of_week).substr(0, 3), date.day_of_month, month_name(date.month).substr(0, 3), date.year);
}

MonthCounts month_counts(ActivitySummaries const &summaries, std::vector<std::string> const &files)
{
    // A multisport file's legs are one activity. A file that can't be read
    // is in `seen` too, so that it isn't counted from `files`.
    std::set<std::string_view> seen;
    MonthCounts                ret;
    auto const                 count = [&ret, &seen](std::string_view file, bool readable) {
        if (!seen.insert(file).second) {
            return;
        }
        if (auto const id = file_activity(file); id && readable) {
            ++ret[id->month];
        }
    };
    for (auto const &summary : summaries) {
        count(summary.source.file, summary.sport.has_value());
    }
    for (auto const &file : files) {
        count(file, true);
    }
    return ret;
}

StorageResult<MonthCounts> month_counts(Storage const &storage, ActivitySummaries const &summaries)
{
    std::vector<std::string> files;
    for (auto const &stored : TRY_EVAL(storage.activity_starts(0, std::numeric_limits<i32>::max()))) {
        auto const fit = fs::path { stored.sidecar }.replace_extension(".fit");
        files.push_back(fs::relative(fit, storage.activity_dir).generic_string());
    }
    return month_counts(summaries, files);
}

std::optional<size_t> year_next_to(MonthCounts const &counts, size_t year, int step)
{
    if (step > 0) {
        // The first month of a year after `year`.
        auto const it = counts.lower_bound(Month { year + 1, DateTime::Month::January });
        return (it != counts.end()) ? std::optional { it->first.year } : std::nullopt;
    }
    auto const it = counts.lower_bound(Month { year, DateTime::Month::January });
    return (it != counts.begin()) ? std::optional { std::prev(it)->first.year } : std::nullopt;
}

std::optional<Month> month_to_select(MonthCounts const &counts, size_t year, std::optional<Month> const &shown)
{
    if (shown && shown->year == year && counts.contains(*shown)) {
        return shown;
    }
    auto const after = counts.lower_bound(Month { year + 1, DateTime::Month::January });
    if (after == counts.begin() || std::prev(after)->first.year != year) {
        return { };
    }
    return std::prev(after)->first;
}

void merge_summaries(ActivitySummaries &into, ActivitySummaries const &summaries)
{
    into.append_range(summaries);
    std::ranges::stable_sort(into, { }, &ActivitySummary::start);
}

namespace {

// The tracks of the files there are now: those just read, and those
// still of the file as it is. Tracks of files that are gone, or have
// changed and aren't read yet, drop out.
ActivityTracks next_tracks(ActivityTracks &&tracks, ActivityTracks &&read, std::vector<SummaryFile> const &files)
{
    ActivityTracks ret;
    for (auto const &file : files) {
        if (auto found = read.find(file.file); found != read.end()) {
            ret.emplace(file.file, std::move(found->second));
        } else if (auto kept = tracks.find(file.file); kept != tracks.end() && kept->second.source == file) {
            ret.emplace(file.file, std::move(kept->second));
        }
    }
    return ret;
}

}

SummaryChunkDone update_summaries(Storage &storage, size_t chunk)
{
    auto const path = summaries_path(storage);
    auto const summaries = read_summaries(path);
    auto       tracks = read_tracks(tracks_path(storage));
    auto const files = summary_files(storage);
    if (!files) {
        return SummaryChunkDone { .summaries = summaries, .error = std::format("Couldn't list the activities for the totals: {}", files.error().to_string()) };
    }
    auto              work = plan_update(summaries, tracks, *files);
    auto const        count = std::min(chunk, work.to_read.size());
    ActivitySummaries read;
    ActivityTracks    read_tracks;
    for (auto ix = 0uz; ix < count; ++ix) {
        auto file_read = read_file(storage, work.to_read[ix]);
        read.append_range(std::move(file_read.summaries));
        read_tracks.emplace(work.to_read[ix].file, std::move(file_read.tracks));
    }
    // A file read again for its track only had its summaries kept.
    std::erase_if(work.kept, [&read_tracks](ActivitySummary const &summary) { return read_tracks.contains(summary.source.file); });
    merge_summaries(work.kept, read);
    SummaryChunkDone ret { .read = count, .left = work.to_read.size() - count };
    if (work.kept != summaries) {
        if (auto const written = write_summaries(path, work.kept); !written) {
            // The next chunk would read the same files again.
            ret.error = std::format("Couldn't save the totals: {}", written.error().to_string());
        }
    }
    // Only when something changed: the file is rewritten whole.
    auto const tracks_before = tracks.size();
    auto const read_any = !read_tracks.empty();
    auto       next = next_tracks(std::move(tracks), std::move(read_tracks), *files);
    if (ret.error.empty() && (read_any || next.size() != tracks_before)) {
        if (auto const written = write_tracks(tracks_path(storage), next); !written) {
            ret.error = std::format("Couldn't save the tracks: {}", written.error().to_string());
        }
    }
    ret.summaries = std::move(work.kept);
    return ret;
}

}
