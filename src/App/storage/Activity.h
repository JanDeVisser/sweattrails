/*
 * Copyright (c) 2025, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * C++ translation of zig/storage/activity.zig. See Types.h for the assumptions
 * made about the modules that have not been translated yet.
 */

#pragma once

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <Date.h>
#include <Format.h>
#include <JSON.h>

#include <Map.h>
#include <Range.h>
#include <fit/FIT.h>
#include <fit/Profile.h>
#include <storage/Devices.h>
#include <storage/Swim.h>
#include <storage/Types.h>

namespace ST {

using namespace ST::FIT;

struct Storage;

// A rise in altitude only counts as climbing once it's this many meters,
// so that noise in the altitude doesn't add to the climb.
constexpr float32 ClimbHysteresis = 3.0f;

// A record counts as pedaling, or running, with at least this cadence, as
// in the FIT file, and, if it has power, at least this power. Coasting
// doesn't just read as zero: the cadence decays over a few seconds, is
// held at its last reading, or lags behind when pedaling again.
constexpr u8  PedalingCadence = 20;
constexpr u16 PedalingPower = 20;

// Min Cadence is the lowest average over this many consecutive records,
// all pedaling.
constexpr size_t MinCadenceRecords = 30;

struct CadenceSample {
    size_t             at { 0 };      // The record's index
    u8                 cadence { 0 }; // As in the FIT file: rpm, or strides per minute
    std::optional<u16> power { };     // The record's power, if it has one
};

struct CadenceStats {
    float32                average { 0 }; // While pedaling
    std::optional<float32> min { };       // Over MinCadenceRecords of pedaling
    size_t                 min_at { 0 };
};

// The average cadence while pedaling, and the lowest average over
// MinCadenceRecords consecutive records that are all pedaling. A record
// without a sample breaks the run. min_at is the last record of the
// lowest run. Nothing when no sample is pedaling.
std::optional<CadenceStats> cadence_stats(std::span<CadenceSample const> samples);

// The activity's name in its sidecar, `<name>.json` next to its FIT file,
// which the Garmin Connect and Wahoo downloads write. Nothing if there's no sidecar,
// or it has no name, such as those of the Rungap webhook SweatTrails used
// before.
std::optional<std::string> sidecar_title(fs::path const &sidecar);

// The name the user gave the activity, under SweatTrails' own key in the
// sidecar, `"title"`. It wins over the service's name.
std::optional<std::string> sidecar_own_title(fs::path const &sidecar);

// What Strava has for an activity, under SweatTrails' key `"strava"` in its
// sidecar: see specs/24-strava-titles.md. The description is fetched with a
// request of its own: until it is, it isn't there, and a description
// fetched empty is "".
struct StravaTitle {
    u64                        id { 0 };
    std::string                name { };
    std::optional<std::string> description { };

    static Decoded<StravaTitle> decode(JSONValue const &json);
    [[nodiscard]] JSONValue     encode() const;
    bool                        operator==(StravaTitle const &) const = default;
};

// The gear picked for an activity, or a leg, under SweatTrails' key
// `"gear"` in its sidecar: a piece of gear's name, or none, `"gear":
// null`, for no gear. No GearPick at all is no key: the default applies.
// See specs/67-gear.md.
struct GearPick {
    std::optional<std::string> name { };

    bool operator==(GearPick const &) const = default;
};

// The pick in a part of a sidecar, the activity's or a leg's.
std::optional<GearPick> sidecar_gear(JSONValue const &part);

// The names of a leg of a multisport activity, under `"legs"` in its
// sidecar, by the leg's index: see specs/58-multisport-leg-titles.md.
struct LegTitles {
    std::optional<StravaTitle> strava { };
    std::optional<std::string> own { };       // The user's, "title"
    std::optional<std::string> own_notes { }; // The user's, "notes"
    std::optional<GearPick>    gear { };
};

// The names in a sidecar, from one read of it.
struct SidecarTitles {
    std::optional<std::string> service { };   // sidecar_title()
    std::optional<std::string> own { };       // sidecar_own_title()
    std::optional<std::string> own_notes { }; // The user's description, "notes"
    std::optional<GearPick>    gear { };
    std::optional<StravaTitle> strava { };
    // Strava activities that aren't this one, though the titles run
    // matched them: see reject_sidecar_strava().
    std::vector<u64>       strava_rejected { };
    std::vector<LegTitles> legs { };
};

SidecarTitles sidecar_titles(fs::path const &sidecar);

// A Strava title in a sidecar: the activity's, or leg `leg`'s.
struct SidecarStrava {
    std::optional<size_t> leg { };
    StravaTitle           title { };
};

// All the Strava titles in `titles`: the activity's, and its legs'.
std::vector<SidecarStrava> sidecar_stravas(SidecarTitles const &titles);

// The name and description in a `.strava` file, which the old Zig app
// wrote next to some activities: Strava's activity, as JSON. Nothing for a
// file that isn't there or can't be read.
struct StravaFileNames {
    std::optional<std::string> name { };
    std::optional<std::string> description { };
};

StravaFileNames read_strava_file(fs::path const &file);

// The sidecar as JSON, if it's there and is JSON.
std::optional<JSONValue> read_sidecar(fs::path const &sidecar);

// The activity's part of the sidecar's `json`, or leg `leg`'s, its
// object in `"legs"`; nothing for a leg that isn't there.
std::optional<JSONValue> sidecar_part(JSONValue const &json, std::optional<size_t> leg);

// Changes the activity's part of the sidecar's `json` with `change`, or
// leg `leg`'s. Legs with nothing in them are left off the end, and
// `"legs"` without any is left out.
void change_sidecar_part(JSONValue &json, std::optional<size_t> leg, std::function<void(JSONValue &)> const &change);

// Changes the activity's sidecar with `change`, keeping the rest of it.
// Makes the sidecar if there isn't one, and removes it if nothing is left
// in it. A sidecar that isn't a JSON object is left as it is, and is an
// error.
std::expected<void, LibCError> update_sidecar(fs::path const &sidecar, std::function<void(JSONValue &)> const &change);

// Saves what Strava has for the activity in its sidecar, with
// update_sidecar(), or for its leg `leg`. A leg's takes the place of the
// activity's: one leg's title, from before the legs had their own.
std::expected<void, LibCError> save_sidecar_strava(fs::path const &sidecar, StravaTitle const &strava, std::optional<size_t> leg = { });

// Removes Strava's activity `id` from the sidecar, and its legs, where the titles run
// put it on the wrong activity, and remembers it as rejected under
// `"strava_rejected"`, so that the titles run doesn't put it back. See
// specs/52-strava-export-other-recordings.md.
std::expected<void, LibCError> reject_sidecar_strava(fs::path const &sidecar, u64 id);

// The laps the user made, under SweatTrails' key `"laps"` in the sidecar:
// the Unix times the laps after the first start. Nothing for the device's
// laps, and an empty list for one lap. See specs/26-after-the-fact-laps.md.
std::optional<std::vector<i64>> sidecar_laps(fs::path const &sidecar);

// Saves the user's laps in the sidecar, with update_sidecar(), or removes
// them for nothing.
std::expected<void, LibCError> save_sidecar_laps(fs::path const &sidecar, std::optional<std::vector<i64>> const &starts);

// Saves the user's name for the activity in its sidecar, or for its leg
// `leg`, with update_sidecar(), or removes it for an empty `title`.
std::expected<void, LibCError> save_sidecar_title(fs::path const &sidecar, std::string_view title, std::optional<size_t> leg = { });

// Saves the user's description of the activity in its sidecar, or of its
// leg `leg`, as `"notes"`, with update_sidecar(), or removes it for empty
// `notes`. See specs/41-edit-description.md.
std::expected<void, LibCError> save_sidecar_notes(fs::path const &sidecar, std::string_view notes, std::optional<size_t> leg = { });

// Saves the gear picked for the activity in its sidecar, or for its leg
// `leg`, with update_sidecar(), or removes the pick for none, so that the
// default applies again.
std::expected<void, LibCError> save_sidecar_gear(fs::path const &sidecar, std::optional<GearPick> const &pick, std::optional<size_t> leg = { });

struct Segment {
    DateTime                    start_time { };
    DateTime                    end_time { };
    Duration                    elapsed { };
    Duration                    moving { };
    float32                     distance { 0 };
    float32                     computed_distance { 0 };
    Range<float32>              computed_speed_range { };
    SmoothedRange<u16, 3>       computed_power_range { };
    NormalizedRange<u16, 30>    computed_normalized_range { };
    SmoothedRange<u8, 3>        computed_cadence_range { };
    std::optional<CadenceStats> cadence { };
    SmoothedRange<u8, 3>        computed_hr_range { };
    Range<i16>                  computed_elevation_range { };
    float32                     computed_climb { 0 }; // Meters climbed; descents don't count
    std::optional<u16>          total_ascent { };     // Meters climbed, as the device worked it out
    std::optional<float32>      variability_index { };
    // Σ HR² × seconds, over the gaps of RangeMovingGap or less: an hrTSS
    // against the LTHR, which the segment doesn't know.
    std::optional<float64> hr_load { };
    std::optional<Box>     box { };
    // A pool swim's, from its lengths: see specs/76-pool-swims.md. Its
    // moving time is the segment's.
    std::optional<SwimStats> swim { };

    void analyze(std::span<record> records, bool smooth);

    // The device's climb if it has one, else the one analyze() worked out.
    [[nodiscard]] float32 climb() const
    {
        return total_ascent ? static_cast<float32>(*total_ascent) : computed_climb;
    }
};

struct Lap {
    // The lap's records are Activity::records[first_record, end_record). These
    // are indices rather than a span, so that they stay valid when the
    // Activity is copied or moved.
    size_t      first_record { 0 };
    size_t      end_record { 0 };
    std::string title { };
    std::string notes { };
    Segment     segment { };
};

// A session of a multisport FIT file: a leg of a triathlon, or a
// transition between two. See specs/56-multisport.md.
struct Leg {
    std::optional<FIT::sport>     sport { };
    std::optional<FIT::sub_sport> sub_sport { };
    std::optional<float32>        pool_length { }; // A pool swim's, m
    // From the session; on a deep load, the rest from its records.
    Segment segment { };
    // Its records are Activity::records[first_record, end_record): from
    // its start up to the next leg's.
    size_t first_record { 0 };
    size_t end_record { 0 };
    // The session's laps in the FIT file's, if it says.
    std::optional<u16> first_lap_index { };
    std::optional<u16> num_laps { };
    // The device's laps in it, with their records in Activity::records.
    std::vector<Lap> laps { };
    // As Activity has them: see specs/58-multisport-leg-titles.md.
    std::string title { };
    std::string original_title { }; // Without the name the user gave it
    std::string notes { };
    std::string original_notes { }; // Without the user's description: Strava's
    // The gear picked for it in the sidecar.
    std::optional<GearPick> gear_pick { };
};

// Which leg an activity shown on a leg's tab is: its name, and its
// number among the legs that aren't transitions, of how many.
struct LegShown {
    std::string name { };
    size_t      number { 0 };
    size_t      count { 0 };
    size_t      index { 0 }; // Among all the legs, transitions too
};

// The folder of a main recording's others, `<start>.recordings/` next to
// it, and the FIT files in it, by name, which is by start.
constexpr std::string_view          RecordingsSuffix = ".recordings";
[[nodiscard]] fs::path              recordings_dir(fs::path const &main_fit);
[[nodiscard]] std::vector<fs::path> recordings_of(fs::path const &main_fit);

struct Activity {
    Storage                      *storage { nullptr };
    LoadingDepth                  depth { LoadingDepth::None };
    ActivityID                    id { };
    u32                           serial { 0 };
    u16                           number { 0 };
    ST::sport                     sport { ST::sport::Running };
    std::optional<FIT::sub_sport> sub_sport { };
    // Who made the FIT file: Zwift, for a ride in one of its worlds.
    std::optional<FIT::manufacturer> manufacturer { };
    // The device's, if the FIT file has it: file_id's, or, on a deep
    // load, the device's own device_info listing's.
    std::string        product_name { };
    std::optional<u16> product { }; // The number of the device's model
    // The sensors connected to the device, on a deep load
    // (specs/48-device-info.md).
    std::vector<Sensor> sensors { };
    std::string         title { };
    std::string         original_title { }; // Without the name the user gave it
    std::string         fit_title { };      // The FIT file's: the workout's, or the start time
    std::string         notes { };
    std::string         original_notes { }; // Without the user's description: Strava's
    Segment             segment { };
    std::vector<record> records { };  // Smoothed, for the graph
    std::vector<record> recorded { }; // As recorded, for a range's stats
    // Where a Wahoo was while it was paused, on a deep load: drawn on the
    // map, not part of the activity (specs/64-wahoo-paused-track.md).
    std::vector<record> paused { };
    std::vector<Lap>    laps { };
    std::vector<Lap>    device_laps { }; // The FIT file's, which the user's laps replace
    // A pool swim's lengths, and its pool's length, on every load: see
    // specs/76-pool-swims.md.
    std::vector<Length>    lengths { };
    std::optional<float32> pool_length { };
    // This one, and the others of the activity, in its `.recordings`
    // folder (specs/31-multiple-recordings.md), on a deep load. Which of
    // them this is: 1 for the main one, then the others by their start.
    size_t recordings { 1 };
    size_t recording_number { 1 };
    // The starts of the laps the user made, after the first: nothing for
    // the device's laps.
    std::optional<std::vector<i64>> user_lap_starts { };
    // The gear picked for it in the sidecar, or for the leg on its tab:
    // none for the default.
    std::optional<GearPick> gear_pick { };
    // The FIT file's sessions, one for most. With more, it's a multisport
    // activity, and its device laps are the legs.
    std::vector<Leg> legs { };
    // Set on one leg of a multisport activity, shown on its own tab.
    std::optional<LegShown> leg { };

    // Local time minus UTC in seconds, from the FIT activity message. Empty
    // if the file doesn't record the local time.
    std::optional<i32> utc_offset { };

    // `<name>.json` next to the FIT file, whether it's there or not, with
    // the laps. Empty for an activity loaded otherwise, which can't be
    // renamed.
    fs::path sidecar { };
    // The main recording's sidecar, which the names are read from and
    // saved in: the title is the activity's, whichever recording is shown.
    // The same as `sidecar` for the main one.
    fs::path activity_sidecar { };

    Activity(Storage &the_storage, ActivityID the_id)
        : storage(&the_storage)
        , id(std::move(the_id))
    {
    }

    static bool less_than(Activity const &lhs, Activity const &rhs)
    {
        return lhs.segment.start_time.less_than(rhs.segment.start_time);
    }

    // TODO: subspan() doesn't check bounds, so a Lap that is out of date with
    // `records` reads out of bounds. Consider asserting that
    // first_record <= end_record <= records.size().
    [[nodiscard]] std::span<record const> lap_records(Lap const &lap) const
    {
        return std::span { records }.subspan(lap.first_record, lap.end_record - lap.first_record);
    }

    StorageResult<bool> load(LoadingDepth depth);
    StorageResult<bool> load_from_dir(fs::path const &dir);
    // Loads `file`, whatever its name, rather than `<id.name>.fit`.
    StorageResult<bool> load_from_file(fs::path const &file);
    StorageResult<bool> load_from_slice(std::string_view const &buffer);

    [[nodiscard]] bool is_multisport() const
    {
        return legs.size() > 1;
    }

    // Whether, loaded deep, it's only a summary: a FIT file without
    // records (storage/Stubs.h), without a track or graphs.
    [[nodiscard]] bool is_stub() const
    {
        return depth == LoadingDepth::Deep && recorded.empty();
    }

    // A swim in a pool, with its lengths: its records and stats are made
    // from them. The swim leg of a multisport activity, on its tab, is
    // one; the whole isn't.
    [[nodiscard]] bool is_pool_swim() const
    {
        return sport == ST::sport::Swimming && sub_sport == FIT::sub_sport::lap_swimming && !lengths.empty();
    }

    // The starts of the laps after the first: the user's, or the device's.
    [[nodiscard]] std::vector<i64> lap_starts() const;

    // Gives the activity the laps `starts` make, the user's, or the
    // device's laps again for nothing, and saves them in the sidecar
    // first: if they can't be saved, the laps stay as they were.
    std::expected<void, LibCError> set_lap_starts(std::optional<std::vector<i64>> starts);

    // Reads the names and the notes from the sidecar again, as when the
    // activity was loaded, after something else changed them. A
    // multisport activity's legs get theirs, and a leg on its own tab its
    // own.
    void read_names();

    // Gives the activity the user's name, trimmed, and saves it in the
    // sidecar, as a leg's on a leg's tab. An empty name goes back to the
    // original title.
    std::expected<void, LibCError> rename(std::string_view name);
    // Gives the activity the user's description, trimmed, and saves it in
    // the sidecar. An empty one goes back to Strava's, and an unchanged
    // one isn't saved, so that Strava's isn't copied into the user's.
    std::expected<void, LibCError> set_notes(std::string_view text);
    // Picks the gear, for the leg on a leg's tab, and saves it in the
    // sidecar; none goes back to the default.
    std::expected<void, LibCError> set_gear(std::optional<GearPick> pick);

private:
    Error<StorageError> analyze();
    void                take_legs();
    void                take_lengths(std::span<FIT::length const> fit_lengths);
    void                make_swim_records();
    [[nodiscard]] bool  in_pool_swim(DateTime const &t) const;
    bool                load_fit_file_filter(FITDataRecord const &rec);
    StorageResult<bool> load_fit_file(FITFile &fit_file);
    StorageResult<bool> load_fit_file_by_name(fs::path const &file);
    void                read_leg_names(SidecarTitles const &names);
    void                read_whole_names(SidecarTitles const &names);
};

// The activity's FIT file, from the store, and where its original is kept
// once its gaps are filled: `<start>.fit.original`. Empty for an activity
// loaded otherwise.
[[nodiscard]] fs::path fit_path(Activity const &activity);
[[nodiscard]] fs::path original_path(Activity const &activity);

// A range counts as moving between two records at most this many seconds
// apart: a longer gap is a pause, which records nothing.
constexpr u32 RangeMovingGap = 10;

// And, where a record has a speed, at least this speed, in m/s: below it,
// the record stands still.
constexpr float32 RangeMovingSpeed = 0.5f;

// The stats of `activity.recorded[first..last]`, as a lap's would be. A
// lap's distance and times come from the FIT file; a range's come from its
// records: the distance from the first's to the last's, the elapsed time
// between them, and the moving time leaving out pauses and stops, close to
// the device's timer but not the same. Empty for a range out of bounds.
std::optional<Segment> range_segment(Activity const &activity, size_t first, size_t last);

struct Activities {
    Storage              *storage { nullptr };
    Month                 id { };
    std::vector<Activity> activities { };

    Activities(Storage &the_storage, Month const &month)
        : storage(&the_storage)
        , id(month)
    {
    }

    Error<StorageError> list();
};

template<>
JSONValue encode(Segment const &value);
template<>
JSONValue encode(Lap const &value);
template<>
JSONValue encode(Activity const &value);
template<>
JSONValue encode(Activities const &value);

}

inline std::ostream &operator<<(std::ostream &os, ST::Activity const &activity)
{
    os << activity.id;
    return os;
}

inline std::ostream &operator<<(std::ostream &os, ST::Activities const &activities)
{
    os << activities.id << " [" << activities.activities.size() << "]";
    return os;
}
