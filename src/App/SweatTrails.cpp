/*
 * Copyright (c) 2024, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <charconv>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <functional>
#include <thread>
#include <variant>

#include <config.h>
#include <raylib.h>

#include <Expected.h>
#include <FileIO.h>
#include <JSON.h>
#include <Logging.h>
#include <Options.h>
#include <Program.h>

#include <App.h>
#include <Modal.h>
#include <PopupMenu.h>
#include <TextAreaBox.h>
#include <Widget.h>

#include <DataDir.h>
#include <Desktop.h>
#include <Http.h>
#include <OAuth.h>
#include <SweatTrails.h>
#include <overlay/LayoutFile.h>
#include <overlay/OverlayRender.h>
#include <overlay/Render.h>
#include <storage/Activity.h>
#include <storage/Gaps.h>
#include <storage/Garmin.h>
#include <storage/Laps.h>
#include <storage/Legs.h>
#include <storage/Plan.h>
#include <storage/Recordings.h>
#include <storage/Storage.h>
#include <storage/Strava.h>
#include <storage/StravaBacklog.h>
#include <storage/StravaExport.h>
#include <storage/StravaTitles.h>
#include <storage/StravaUpload.h>
#include <storage/Summaries.h>
#include <storage/Training.h>
#include <storage/Types.h>
#include <storage/Volume.h>
#include <storage/Wahoo.h>
#include <widget/Activity.h>
#include <widget/ActivityInfoBox.h>
#include <widget/ActivitySelector.h>
#include <widget/SearchResults.h>
#include <widget/WeekPlan.h>

namespace ST {

namespace fs = std::filesystem;

namespace {

// How long a login waits for the browser to come back.
constexpr std::chrono::minutes LoginTimeout { 5 };

// The certificate the login's server answers with: Wahoo only sends the
// browser back to an https URL, and Strava's login comes back to the same
// server. The user makes it with mkcert.
fs::path certificate_file(fs::path const &config_dir)
{
    return config_dir / "localhost.pem";
}

fs::path certificate_key_file(fs::path const &config_dir)
{
    return config_dir / "localhost-key.pem";
}

SourceOutcome failed(SourceOutcome outcome, std::string message, bool limited = false)
{
    outcome.kind = SourceOutcome::Kind::Failed;
    outcome.message = std::move(message);
    outcome.limited = limited;
    return outcome;
}

// The Garmin Connect API key, where Garmin's own client looks for it.
std::optional<std::string> garmin_key()
{
    auto const *variable = std::getenv(GarminKeyVariable);
    return read_api_key(variable ? std::optional<std::string_view> { variable } : std::nullopt, garmin_key_file());
}

// The pacing of a download from `source`, which says on the status line
// when it pauses, and pauses the download's job.
Pacing paced(pSweatTrails const &the, std::string const &source)
{
    return Pacing {
        .wait = [the, source](std::chrono::seconds pause) {
            the->notify_latest<NotificationType::Downloading>(Downloading { .source = source, .step = DownloadStep::Pausing });
            std::this_thread::sleep_for(pause);
        },
    };
}

// Waits on the job thread until `until`, a Unix time, for `source`'s limit
// on requests to reset, and says so on the status line. Only for a short
// wait that the user asked for: it holds up the jobs behind it.
std::function<void(i64)> waiting_for_limit(pSweatTrails const &the, std::string const &source)
{
    return [the, source](i64 until) {
        the->notify_latest<NotificationType::Downloading>(Downloading { .source = source, .step = DownloadStep::Waiting, .until = clock_time(until) });
        std::this_thread::sleep_until(std::chrono::system_clock::from_time_t(static_cast<time_t>(until)));
    };
}

SourceOutcome download_from_garmin(pSweatTrails const &the, int days)
{
    SourceOutcome outcome { .source = "Garmin Connect" };
    auto const    key = garmin_key();
    if (!key) {
        outcome.kind = SourceOutcome::Kind::NotSetUp;
        outcome.message = std::format(
            "There's no Garmin Connect API key. Create one in Garmin Connect's settings, under Personal API, and save it in {}.",
            garmin_key_file().string());
        return outcome;
    }
    the->notify_latest<NotificationType::Downloading>(Downloading { .source = outcome.source, .step = DownloadStep::Listing });
    GarminConnect garmin { .fetch = http_fetch };
    if (auto const token = garmin.obtain_token(*key); !token) {
        return failed(outcome, token.error().to_string());
    }
    auto const on_activity = [&the](size_t index, size_t count) {
        the->notify_latest<NotificationType::Downloading>(Downloading { "Garmin Connect", index, count });
    };
    auto const count = download_new_activities(garmin, the->storage, garmin_start_date(days, std::time(nullptr)), on_activity, paced(the, "Garmin Connect"));
    if (!count) {
        return failed(outcome, count.error().to_string());
    }
    info(ST, "Downloaded {} activities from Garmin Connect", *count);
    outcome.count = *count;
    return outcome;
}

SourceOutcome download_from_wahoo(pSweatTrails const &the, std::optional<std::string> const &client_id, int days, int overlap_days)
{
    SourceOutcome outcome { .source = "Wahoo" };
    if (!client_id) {
        outcome.kind = SourceOutcome::Kind::NotSetUp;
        outcome.message = "Wahoo isn't set up. Register an app with Wahoo, and put its client ID in the settings, as "
                          "\"wahoo\": { \"client_id\": \"...\" }. The README says how.";
        return outcome;
    }
    the->notify_latest<NotificationType::Downloading>(Downloading { .source = outcome.source, .step = DownloadStep::Listing });
    auto const tokens_file = wahoo_tokens_file(the->user_config_dir);
    Wahoo      wahoo {
        .fetch = http_fetch,
        .client_id = *client_id,
        .tokens_file = tokens_file,
        .tokens = read_tokens(tokens_file),
        .wait_for_limit = waiting_for_limit(the, outcome.source),
    };
    auto const on_workout = [&the](size_t index, size_t count) {
        the->notify_latest<NotificationType::Downloading>(Downloading { "Wahoo", index, count });
    };
    constexpr i64 Day = 24 * 60 * 60;
    auto const    since = static_cast<i64>(std::time(nullptr)) - static_cast<i64>(days) * Day;
    auto const    count = download_wahoo_history(wahoo, the->storage, since, static_cast<i64>(overlap_days) * Day, on_workout, paced(the, "Wahoo"));
    if (!count && count.error().kind == WahooError::Kind::NotLoggedIn) {
        outcome.kind = SourceOutcome::Kind::NeedsLogin;
        return outcome;
    }
    if (!count) {
        return failed(outcome, count.error().to_string(), count.error().status == TooManyRequests);
    }
    info(ST, "Downloaded {} workouts from Wahoo", *count);
    outcome.count = *count;
    return outcome;
}

// How many descriptions the background has to fetch, for the closing
// message.
size_t descriptions_waiting(Storage const &storage)
{
    auto const backlog = strava_backlog(storage);
    if (!backlog) {
        warning(ST, "Can't count the descriptions Strava has to fetch: {}", backlog.error().to_string());
        return 0;
    }
    return backlog->size();
}

// Gives the activities in the store that started since `after` their
// titles from Strava, and tells the UI which changed. With `descriptions`,
// says how many descriptions follow in the background.
SourceOutcome download_from_strava(pSweatTrails const &the, std::optional<StravaClient> const &client, i64 after, bool descriptions)
{
    SourceOutcome outcome { .source = "Strava", .kind = SourceOutcome::Kind::Titled };
    // Without a client ID, the user doesn't use Strava; without the secret,
    // they do, and should hear about it.
    if (auto problem = strava_setup_problem(client); problem) {
        outcome.kind = client ? SourceOutcome::Kind::Failed : SourceOutcome::Kind::NotSetUp;
        outcome.message = std::move(*problem);
        return outcome;
    }
    auto const tokens_file = strava_tokens_file(the->user_config_dir);
    Strava     strava {
        .fetch = http_fetch,
        .client_id = client->id,
        .client_secret = client->secret,
        .tokens_file = tokens_file,
        .tokens = read_tokens(tokens_file),
        .wait = [&the](std::chrono::seconds pause) {
            the->notify_latest<NotificationType::Downloading>(Downloading { .source = "Strava", .step = DownloadStep::Retrying });
            std::this_thread::sleep_for(pause);
        },
        .wait_for_limit = waiting_for_limit(the, "Strava"),
    };
    the->notify_latest<NotificationType::Downloading>(Downloading { .source = outcome.source, .step = DownloadStep::Listing });
    auto const update = update_strava_titles(strava, the->storage, after, static_cast<i64>(std::time(nullptr)));
    if (!update) {
        switch (update.error().kind) {
        case StravaError::Kind::NotLoggedIn:
        case StravaError::Kind::Forbidden:
            outcome.kind = SourceOutcome::Kind::NeedsLogin;
            return outcome;
        case StravaError::Kind::RateLimited:
            return failed(outcome, std::format("Strava: its limit is reached for now. Try again after {}.", clock_time(update.error().resets_at)), true);
        case StravaError::Kind::Failed:
            return failed(outcome, update.error().to_string());
        }
    }
    if (!update->changed.empty()) {
        the->notify<NotificationType::TitlesChanged>(TitlesChanged { update->changed });
    }
    outcome.count = update->titles;
    outcome.waiting = descriptions ? descriptions_waiting(the->storage) : 0;
    outcome.message = update->error;
    info(ST, "Strava: {} titles, {} descriptions to fetch", outcome.count, outcome.waiting);
    return outcome;
}

// Files what's in the inbox, and tells the UI what it grouped and which
// stubs it replaced, with `progress` called for each file, and `also`
// with what the inbox did with it.
StorageResult<u32> file_inbox(pSweatTrails const &the, Storage::InboxProgress const &progress, Storage::InboxFiled const &also = { })
{
    // A recording of an activity in the store goes with it.
    std::vector<Grouped> groups;
    StubsReplaced        replaced;
    auto const           on_filed = [&the, &groups, &replaced, &also](std::string_view file_name, Storage::InboxFiling const &filing) {
        if (also) {
            also(file_name, filing);
        }
        if (!filing.filed()) {
            return;
        }
        auto grouped = group_new(the->storage, filing.start);
        if (!grouped) {
            warning(ST, "Can't group the activity starting at {} with its recordings: {}", filing.start, grouped.error().to_string());
        } else if (*grouped) {
            groups.push_back(std::move(**grouped));
        }
        if (filing.outcome == Storage::InboxOutcome::Replaced) {
            replaced.moved.emplace_back(filing.stub_start, filing.start);
        }
    };
    auto res = the->storage.process_inbox(progress, on_filed);
    if (!replaced.moved.empty()) {
        the->notify<NotificationType::StubsReplaced>(std::move(replaced));
    }
    if (!groups.empty()) {
        the->notify<NotificationType::RecordingsGrouped>(RecordingsGrouped { .groups = std::move(groups) });
    }
    if (res) {
        info(ST, "Processed {} inbox files", res.value());
        if (res.value() > 0) {
            the->update_summaries();
        }
    }
    return res;
}

// Moves what the downloads brought into the store, and tells the UI how
// far it got.
void process_inbox(pSweatTrails const &the)
{
    // Files are processed faster than the UI handles notifications, so each
    // update replaces the previous one if the UI hasn't got to it yet.
    auto const on_file = [&the](std::string_view const &file_name, size_t index, size_t count) {
        trace(ST, "Processing inbox file {}", file_name);
        the->notify_latest<NotificationType::ImportingFile>(ImportingFile { std::string { file_name }, index, count });
    };
    auto const res = file_inbox(the, on_file);
    the->notify_latest<NotificationType::ImportingFile>(ImportingFile { });
    if (!res) {
        the->notify<NotificationType::Message>(std::format("Error processing inbox: {}", res.error().to_string()));
    }
}

// One chunk of the update, which schedules the next, and tells the UI.
void update_summaries_chunk(pSweatTrails const &the, SummaryProgress progress)
{
    auto done = update_summaries(the->storage);
    if (!done.error.empty()) {
        warning(ST, "{}", done.error);
    }
    progress.done += done.read;
    auto const more = done.left > 0 && done.error.empty();
    the->notify_latest<NotificationType::SummariesUpdated>(SummariesUpdated {
        .summaries = std::move(done.summaries),
        .done = progress.done,
        .total = more ? progress.done + done.left : progress.done,
        .error = std::move(done.error),
    });
    if (more) {
        the->schedule<JobType::UpdateSummaries>(progress);
        return;
    }
    std::lock_guard lock { the->summaries_mutex };
    if (the->summaries_again) {
        the->summaries_again = false;
        the->schedule<JobType::UpdateSummaries>(SummaryProgress { });
        return;
    }
    the->updating_summaries = false;
}

// Says the once over the store for recordings is done, so that it isn't
// done again.
std::filesystem::path recordings_grouped_marker(Storage const &storage)
{
    return storage.data_dir / "recordings-grouped";
}

// One chunk of the once over the store for recordings, which schedules
// the next, and tells the UI. Newest first, so that what's shown first is
// grouped first. Stopped by an error, it's done again at the next start.
void group_recordings_chunk(pSweatTrails const &the, GroupingProgress progress)
{
    constexpr size_t  MonthsPerChunk = 6;
    RecordingsGrouped grouped { .once_over = true };
    if (!progress.months) {
        auto months = the->storage.months_with_activities();
        if (months) {
            std::ranges::reverse(*months);
            progress.months = std::move(*months);
        } else {
            grouped.error = std::format("Can't group the activities recorded more than once: {}", months.error().to_string());
            progress.months = std::vector<Month> { };
        }
    }
    for (auto chunk = 0uz; grouped.error.empty() && chunk < MonthsPerChunk && progress.done < progress.months->size(); ++chunk, ++progress.done) {
        auto groups = group_month(the->storage, (*progress.months)[progress.done]);
        if (!groups) {
            grouped.error = std::format("Can't group the activities recorded more than once: {}", groups.error().to_string());
            break;
        }
        progress.grouped += groups->size();
        std::ranges::move(*groups, std::back_inserter(grouped.groups));
    }
    grouped.done = progress.done;
    grouped.total = progress.months->size();
    grouped.grouped = progress.grouped;
    auto const more = grouped.error.empty() && progress.done < progress.months->size();
    if (grouped.error.empty() && !more) {
        if (auto const written = write_file_by_name(recordings_grouped_marker(the->storage).string(), std::string_view { "" }); !written) {
            warning(ST, "Can't write {}: {}", recordings_grouped_marker(the->storage).string(), written.error().to_string());
        }
    }
    if (!grouped.error.empty()) {
        warning(ST, "{}", grouped.error);
    }
    the->notify<NotificationType::RecordingsGrouped>(std::move(grouped));
    if (more) {
        the->schedule<JobType::GroupRecordings>(std::move(progress));
        return;
    }
    the->grouping_recordings = false;
    the->update_summaries();
}

// Downloads from the sources the request asks for, one after the other,
// and tells the UI what they brought in. If anything came in, the inbox is
// processed and the newest activity shown. Strava comes last, after the
// inbox, so that what the others brought in gets its title too.
void run_downloads(pSweatTrails const &the, DownloadRequest const &request)
{
    std::vector<SourceOutcome> outcomes;
    if (request.garmin) {
        outcomes.push_back(download_from_garmin(the, request.garmin_days));
    }
    if (request.wahoo) {
        outcomes.push_back(download_from_wahoo(the, request.wahoo_client_id, request.wahoo_days, request.wahoo_overlap_days));
    }
    // What was downloaded before an error is in the inbox too.
    auto const brought_any = std::ranges::any_of(outcomes, [](SourceOutcome const &outcome) {
        return outcome.kind == SourceOutcome::Kind::Failed || (outcome.kind == SourceOutcome::Kind::Downloaded && outcome.count > 0);
    });
    if (brought_any) {
        process_inbox(the);
        the->schedule<JobType::FindNewestActivity>(FindNewest { });
    }
    if (request.strava) {
        auto const after = static_cast<i64>(std::time(nullptr)) - static_cast<i64>(request.strava_days) * 24 * 60 * 60;
        outcomes.push_back(download_from_strava(the, request.strava_client, after, request.strava_descriptions));
    }
    auto report = download_report(outcomes, request.quiet);
    report.login_arguments = login_arguments(request, report.ask_login);
    report.describe = request.strava && request.strava_descriptions;
    if (!report.status.empty()) {
        warning(ST, "The download at startup stopped: {}", report.status);
    }
    the->notify<NotificationType::DownloadDone>(report);
}

}

template<>
char const *value_to_string(JobType type)
{
    switch (type) {
#undef S
#define S(V, P)      \
    case JobType::V: \
        return #V;
        JOBTYPE(S)
    default:
        UNREACHABLE();
    }
}

template<>
char const *value_to_string(NotificationType type)
{
    switch (type) {
#undef S
#define S(V, P)                   \
    case ST::NotificationType::V: \
        return #V;
        NOTIFICATIONTYPE(S)
    default:
        UNREACHABLE();
    }
}

void SweatTrails::job_find_current_folder(Job::Payload const &)
{
    auto res = SweatTrails::the()->storage.find_current_folder();
    if (!res) {
        SweatTrails::the()->notify<NotificationType::Message>(
            std::format("Error finding current folder: {}", res.error().to_string()));
        return;
    }
    auto activities = res.value();
    if (!activities) {
        SweatTrails::the()->notify<NotificationType::Message>(
            std::string { "No current folder found" });
        return;
    }
    SweatTrails::the()->notify<NotificationType::ActivityList>(*activities);
}

void SweatTrails::job_find_newest_activity(Job::Payload const &data)
{
    auto const at_startup = std::get<FindNewest>(data).at_startup;
    auto const the = SweatTrails::the();
    auto       res = the->storage.find_newest();
    if (!res) {
        the->notify<NotificationType::Message>(std::format("Error finding newest activity: {}", res.error().to_string()));
    } else if (*res) {
        the->notify<NotificationType::Activity>(**res);
    }
    // The UI says there are none, unless it offers to download them.
    if (at_startup) {
        the->notify<NotificationType::StoreChecked>(StoreChecked { .empty = res && !*res });
    } else if (res && !*res) {
        the->notify<NotificationType::Message>(std::string { "No activities found" });
    }
}

void SweatTrails::job_process_inbox(Job::Payload const &)
{
    process_inbox(SweatTrails::the());
}

void SweatTrails::job_download_tiles(Job::Payload const &data)
{
    auto const &download = std::get<pTileDownload>(data);
    auto const &storage = SweatTrails::the()->storage;
    auto        failed = fetch_tiles(
        *download,
        [&storage](Tile const &tile) {
            return tile.get_tile(storage);
        },
        [&download](Tile const &tile, std::string png) {
            SweatTrails::the()->notify<NotificationType::MapTile>(
                MapTile { download, tile, std::move(png) });
        });
    SweatTrails::the()->notify<NotificationType::MapTilesDone>(MapTilesDone { download, std::move(failed) });
}

void SweatTrails::job_prepare_zwift_world(Job::Payload const &data)
{
    auto const &world = std::get<ZwiftWorld>(data);
    auto const  the = SweatTrails::the();
    auto        map = ::ST::prepare_zwift_world(the->zwift_cache(), world);
    if (!map) {
        the->notify<NotificationType::ZwiftWorldReady>(ZwiftWorldReady { .cache_name = world.cache_name(), .error = map.error().to_string() });
        return;
    }
    info(ST, "Cut {}'s map into tiles", world.name);
    the->notify<NotificationType::ZwiftWorldReady>(ZwiftWorldReady { .cache_name = world.cache_name(), .map = std::move(*map) });
}

void SweatTrails::job_update_summaries(Job::Payload const &data)
{
    update_summaries_chunk(SweatTrails::the(), std::get<SummaryProgress>(data));
}

// Reads the sidecars of the store for the Gear screen: thousands of
// small files, off the UI thread.
void SweatTrails::job_read_gear_picks(Job::Payload const &data)
{
    auto const the = SweatTrails::the();
    auto       picks = read_gear_picks(the->storage, std::get<GearPicksRequest>(data).summaries);
    the->notify<NotificationType::GearPicksRead>(GearPicksRead { .picks = std::move(picks) });
}

// A chunk of a backup, then the next, so that other jobs can run in
// between: a first backup copies hundreds of megabytes.
void SweatTrails::job_backup(Job::Payload const &data)
{
    constexpr size_t FilesPerChunk = 200;
    auto const       run = std::get<pBackupRun>(data);
    auto const       the = SweatTrails::the();
    run->step(FilesPerChunk, static_cast<i64>(std::time(nullptr)));
    // Only while it copies: a check that has nothing to do says nothing.
    if (run->folder && !run->plan.copy.empty()) {
        the->notify_latest<NotificationType::BackingUp>(BackingUp {
            .name = destination_name(run->destinations[run->next]),
            .done = run->next_copy,
            .total = run->plan.copy.size(),
        });
    }
    if (!run->done()) {
        the->schedule<JobType::Backup>(run);
        return;
    }
    the->notify<NotificationType::BackupDone>(BackupDone { .reports = run->reports, .automatic = run->automatic });
}

void SweatTrails::job_group_recordings(Job::Payload const &data)
{
    group_recordings_chunk(SweatTrails::the(), std::get<GroupingProgress>(data));
}

// The activity to show after splitting from `id`: a recording is an
// activity of its own now, where the inbox would file it, found by its
// start.
ActivityID split_shown(Storage const &storage, ActivityID const &id)
{
    i64 start { 0 };
    if (std::from_chars(id.recording.data(), id.recording.data() + id.recording.size(), start).ec != std::errc { }) {
        return id.main();
    }
    auto const found = storage.activity_starts(start, start);
    if (!found || found->empty()) {
        return id.main();
    }
    return activity_id_of(fs::path { found->front().sidecar }.replace_extension(".fit")).value_or(id.main());
}

// Both jobs carry a RecordingsRequest: theirs is by its index, a job
// type's payload one after its value.
template<JobType Type>
RecordingsRequest const &recordings_request(Job::Payload const &data)
{
    return std::get<static_cast<size_t>(Type) + 1>(data);
}

void SweatTrails::job_split_recordings(Job::Payload const &data)
{
    auto const &request = recordings_request<JobType::SplitRecordings>(data);
    auto const  the = SweatTrails::the();
    auto const  moved = split_recordings(the->storage, request.fit);
    if (auto const rescanned = the->storage.rescan(); !rescanned) {
        warning(ST, "Can't read the store after splitting: {}", rescanned.error().to_string());
    }
    if (!moved) {
        // The recording may have moved before it failed.
        the->notify<NotificationType::RecordingsChanged>(RecordingsChanged {
            .id = split_shown(the->storage, request.id),
            .done = "Not all the recordings were split",
            .error = std::format("Couldn't split the recordings: {}", moved.error().to_string()),
        });
        return;
    }
    the->notify<NotificationType::RecordingsChanged>(RecordingsChanged { .id = split_shown(the->storage, request.id), .done = std::format("Split into {} activities", *moved + 1) });
}

void SweatTrails::job_group_with_main(Job::Payload const &data)
{
    auto const &request = recordings_request<JobType::GroupWithMain>(data);
    auto const  the = SweatTrails::the();
    auto const  grouped = request.id.recording.empty() ? group_with_main(the->storage, request.fit) : make_main(the->storage, request.fit);
    if (auto const rescanned = the->storage.rescan(); !rescanned) {
        warning(ST, "Can't read the store after grouping: {}", rescanned.error().to_string());
    }
    if (!grouped) {
        // A recording may have moved before it failed: its activity's main
        // one is where it was.
        the->notify<NotificationType::RecordingsChanged>(RecordingsChanged {
            .id = request.id.main(),
            .done = "Not all the recordings were grouped",
            .error = std::format("Couldn't group the recordings: {}", grouped.error().to_string()),
        });
        return;
    }
    the->notify<NotificationType::RecordingsChanged>(RecordingsChanged {
        .id = activity_id_of(grouped->main).value_or(request.id.main()),
        .done = "This is the main recording now",
    });
}

// The activity to show after deleting `id`, a listed activity, if it
// isn't there any more: the one after it, else the one before it, else
// none. Asked before
// deleting: after, `id` isn't listed, and activity_next_to() would pass
// over the rest of its month.
std::optional<ActivityID> shown_after_deleting(Storage &storage, ActivityID const &id)
{
    for (auto const step : { 1, -1 }) {
        auto const next = storage.activity_next_to(id, step);
        if (!next) {
            warning(ST, "Can't find the activity next to {}: {}", id, next.error().to_string());
        } else if (*next) {
            return *next;
        }
    }
    return { };
}

void SweatTrails::job_delete_activity(Job::Payload const &data)
{
    auto const &request = std::get<DeleteRequest>(data);
    auto const  the = SweatTrails::the();
    // Also for the main one of several: if regrouping the others fails
    // after it moved, there's no main one left to show.
    auto const next = request.id.recording.empty()
        ? shown_after_deleting(the->storage, request.id)
        : std::optional<ActivityID> { };
    auto const deleted = delete_recording(the->storage, request.fit);
    if (auto const rescanned = the->storage.rescan(); !rescanned) {
        warning(ST, "Can't read the store after deleting: {}", rescanned.error().to_string());
    }
    if (!deleted) {
        // Its files may have moved before it failed.
        auto const      main = activity_id_of(main_of(request.fit));
        std::error_code ec { };
        the->notify<NotificationType::ActivityDeleted>(ActivityDeleted {
            .show = fs::exists(main_of(request.fit), ec) ? main : next,
            .done = "Not deleted",
            .error = std::format("Couldn't delete the activity: {}", deleted.error().to_string()),
        });
        return;
    }
    info(ST, "Deleted `{}`: it's `{}` now", request.fit.string(), deleted->to.string());
    the->notify<NotificationType::ActivityDeleted>(ActivityDeleted {
        .show = deleted->main ? activity_id_of(*deleted->main) : next,
        .done = request.done,
    });
}

void SweatTrails::job_download(Job::Payload const &data)
{
    run_downloads(SweatTrails::the(), std::get<DownloadRequest>(data));
}

// Uploads the recording on display to Strava, and says how it went. See
// specs/66-strava-upload.md.
void SweatTrails::job_upload_to_strava(Job::Payload const &data)
{
    auto const &job = std::get<StravaUploadJob>(data);
    auto const  the = SweatTrails::the();
    auto const  tokens_file = strava_tokens_file(the->user_config_dir);
    Strava      strava {
        .fetch = http_fetch,
        .client_id = job.client.id,
        .client_secret = job.client.secret,
        .tokens_file = tokens_file,
        .tokens = read_tokens(tokens_file),
        .wait = [](std::chrono::seconds pause) { std::this_thread::sleep_for(pause); },
    };
    the->notify<NotificationType::Uploading>(Uploading { });
    UploadPacing const pacing {
        .wait = [&the, waited = std::chrono::seconds { 0 }](std::chrono::seconds pause) mutable {
            std::this_thread::sleep_for(pause);
            waited += pause;
            the->notify<NotificationType::Uploading>(Uploading { waited });
        },
    };
    auto const outcome = upload_to_strava(strava, job.upload, pacing);
    if (outcome && outcome->kind == UploadOutcome::Kind::Uploaded) {
        info(ST, "Uploaded `{}` to Strava, as activity {}", job.upload.fit.string(), outcome->activity_id);
        the->notify<NotificationType::TitlesChanged>(TitlesChanged { { job.start } });
    }
    the->notify<NotificationType::UploadedToStrava>(upload_report(outcome));
}

void SweatTrails::job_wahoo_login(Job::Payload const &data)
{
    auto const &login = std::get<WahooLogin>(data);
    auto const  the = SweatTrails::the();
    Wahoo       wahoo {
        .fetch = http_fetch,
        .client_id = login.client_id,
        .tokens_file = wahoo_tokens_file(the->user_config_dir),
    };
    if (auto const exchanged = wahoo.exchange_code(login.code, login.verifier); !exchanged) {
        the->notify<NotificationType::LoginEnded>(LoginEnded { exchanged.error().to_string() });
        return;
    }
    info(ST, "Logged in to Wahoo");
    the->notify<NotificationType::LoginEnded>(LoginEnded { .downloading = true });
    // What the user logged in for. The report says how it went.
    run_downloads(the, DownloadRequest { .wahoo = true, .wahoo_days = login.days, .wahoo_overlap_days = login.overlap_days, .wahoo_client_id = login.client_id });
}

// Fetches the titles the request asks for, and tells the UI how it went.
// The login it may offer fetches the same titles after it.
void run_strava_titles(pSweatTrails const &the, StravaTitlesRequest const &request)
{
    auto const now = static_cast<i64>(std::time(nullptr));
    auto       after = now - static_cast<i64>(request.days.value_or(0)) * 24 * 60 * 60;
    if (!request.days) {
        auto const oldest = the->storage.oldest_start();
        if (!oldest) {
            the->notify<NotificationType::DownloadDone>(DownloadReport { .text = std::format("Could not read the store: {}", oldest.error().to_string()) });
            return;
        }
        after = oldest->value_or(now) - StravaMatchSeconds;
    }
    auto report = download_report({ download_from_strava(the, request.client, after, request.descriptions) }, false);
    report.describe = request.descriptions;
    report.login_arguments = JSONValue::object();
    if (request.days) {
        report.login_arguments.set("days", JSONValue { *request.days });
    } else {
        report.login_arguments.set("history", JSONValue { true });
    }
    the->notify<NotificationType::DownloadDone>(report);
}

void SweatTrails::job_strava_titles(Job::Payload const &data)
{
    run_strava_titles(SweatTrails::the(), std::get<StravaTitlesRequest>(data));
}

// Fills in Strava's descriptions from the activities.csv of its account
// export, replaces the activities that are only a summary, and adds those
// the store doesn't have. See specs/45-strava-export-import.md,
// specs/50-stub-activities.md, specs/51-strava-export-activities.md and
// specs/55-tracks-from-strava.md.
void SweatTrails::job_import_strava_export(Job::Payload const &data)
{
    auto const &file = std::get<StravaExportRequest>(data).file;
    auto const  the = SweatTrails::the();
    auto const  done = [&the](std::string message) {
        the->notify<NotificationType::ImportingDescriptions>(ImportingDescriptions { .done = std::move(message) });
    };
    auto const progress = [&the](ImportStep step) {
        return [&the, step](size_t index, size_t count) {
            the->notify_latest<NotificationType::ImportingDescriptions>(ImportingDescriptions { .step = step, .index = index, .count = count });
        };
    };
    the->notify_latest<NotificationType::ImportingDescriptions>(ImportingDescriptions { });
    auto const csv = read_file_by_name(file.string());
    if (!csv) {
        done(std::format("Couldn't read {}: {}", file.string(), csv.error().description));
        return;
    }
    auto const activities = read_export(*csv, file.filename().string());
    if (!activities) {
        done(activities.error());
        return;
    }
    auto imported = import_descriptions(the->storage, *activities, progress(ImportStep::Descriptions));
    if (!imported) {
        done(std::format("Couldn't import Strava's descriptions: {}", imported.error().to_string()));
        return;
    }
    if (!imported->changed.empty()) {
        the->notify<NotificationType::TitlesChanged>(TitlesChanged { imported->changed });
    }
    info(ST, "Strava's export: {} descriptions, {} empty, {} activities without a Strava title", imported->descriptions, imported->empty, imported->untitled);

    auto stubs = import_originals(the->storage, *activities, file.parent_path(), progress(ImportStep::Stubs));
    if (!stubs) {
        done(std::format("{} Couldn't replace the activities that are only a summary: {}", imported->message(), stubs.error().to_string()));
        return;
    }
    info(ST, "Strava's export: replaced {} stubs, {} have a GPX or TCX file; {} activities got their track back", stubs->replaced, stubs->unreadable, stubs->tracks);
    if (!stubs->moved.empty()) {
        // As the inbox does with what it files.
        std::vector<Grouped> groups;
        for (auto const &[stub_start, start] : stubs->moved) {
            if (auto grouped = group_new(the->storage, start); !grouped) {
                warning(ST, "Can't group the activity starting at {} with its recordings: {}", start, grouped.error().to_string());
            } else if (*grouped) {
                groups.push_back(std::move(**grouped));
            }
        }
        the->notify<NotificationType::StubsReplaced>(StubsReplaced { .moved = stubs->moved });
        if (!groups.empty()) {
            the->notify<NotificationType::RecordingsGrouped>(RecordingsGrouped { .groups = std::move(groups) });
        }
    }
    if (!stubs->retracked.empty()) {
        // The same start, so the activity on display is loaded again.
        StubsReplaced retracked;
        for (auto const start : stubs->retracked) {
            retracked.moved.emplace_back(start, start);
        }
        the->notify<NotificationType::StubsReplaced>(std::move(retracked));
    }
    if (!stubs->moved.empty() || !stubs->retracked.empty()) {
        the->update_summaries();
    }
    imported->stubs = std::move(*stubs);

    // Last, so that the stubs' step only sees what was in the store. The
    // inbox runs here, not as a job of its own, to count what it did.
    auto const adding = progress(ImportStep::Activities);
    auto       missing = queue_missing(the->storage, *activities, file.parent_path(), adding);
    if (!missing) {
        done(std::format("{} Couldn't add the activities that aren't here: {}", imported->message(), missing.error().to_string()));
        return;
    }
    if (!missing->retitled.empty()) {
        the->notify<NotificationType::TitlesChanged>(TitlesChanged { missing->retitled });
    }
    if (missing->queued > 0) {
        auto const filed = file_inbox(
            the,
            [&adding](std::string_view const &, size_t index, size_t count) { adding(index, count); },
            [&missing](std::string_view file_name, Storage::InboxFiling const &filing) { missing->count(file_name, filing); });
        imported->missing = *missing;
        if (!filed) {
            done(std::format("{} Couldn't file them: {}", imported->message(), filed.error().to_string()));
            return;
        }
    }
    info(ST, "Strava's export: put {} activities in the inbox, which added {} and set {} aside; {} have a GPX or TCX file; moved {} Strava titles",
        missing->queued, missing->added, missing->set_aside, missing->unreadable, missing->titles_moved);
    imported->missing = std::move(*missing);
    done(imported->message());
}

// One chunk of Strava's descriptions in the background, which schedules
// the next while Strava's limit allows, so that the jobs the user asks for
// wait for a chunk at most. When it stops, the UI says when to go on: see
// specs/44-rate-limits.md.
void describe_chunk(pSweatTrails const &the, DescribingProgress progress)
{
    // A few seconds' worth of requests.
    constexpr size_t ChunkSize = 10;
    auto const       pause = [&the](std::optional<i64> resume_at) {
        the->notify<NotificationType::DescribingPaused>(DescribingPaused { .resume_at = resume_at });
    };
    auto const tokens_file = strava_tokens_file(the->user_config_dir);
    auto       tokens = read_tokens(tokens_file);
    // Without a login, the titles run offers one, and starts this again.
    if (!tokens) {
        pause({ });
        return;
    }
    if (!progress.waiting) {
        auto backlog = strava_backlog(the->storage);
        if (!backlog) {
            warning(ST, "Can't read which descriptions Strava has to fetch: {}", backlog.error().to_string());
            pause({ });
            return;
        }
        progress.waiting = std::move(*backlog);
    }
    if (progress.waiting->empty()) {
        pause({ });
        return;
    }
    the->notify_latest<NotificationType::Describing>(Describing { .to_go = progress.waiting->size() });
    Strava strava {
        .fetch = http_fetch,
        .client_id = progress.client.id,
        .client_secret = progress.client.secret,
        .tokens_file = tokens_file,
        .tokens = std::move(tokens),
        // A failure goes on at the next quarter hour, rather than waiting
        // on the job thread to ask again.
        .retries = 0,
        .usage = progress.usage,
    };
    auto const chunk = fetch_backlog(strava, *progress.waiting, ChunkSize);
    if (!chunk.changed.empty()) {
        the->notify<NotificationType::TitlesChanged>(TitlesChanged { chunk.changed });
    }
    trace(ST, "Strava: {} descriptions, {} to go", chunk.fetched, progress.waiting->size());
    if (chunk.stopped || chunk.resume_at || progress.waiting->empty()) {
        if (chunk.resume_at) {
            info(ST, "Strava's descriptions go on at {}: {} to go", clock_time(*chunk.resume_at), progress.waiting->size());
        }
        pause(chunk.resume_at);
        return;
    }
    progress.usage = strava.usage;
    the->schedule<JobType::DescribeFromStrava>(std::move(progress));
}

void SweatTrails::job_describe_from_strava(Job::Payload const &data)
{
    describe_chunk(SweatTrails::the(), std::get<DescribingProgress>(data));
}

void SweatTrails::job_strava_login(Job::Payload const &data)
{
    auto const &login = std::get<StravaLogin>(data);
    auto const  the = SweatTrails::the();
    auto const &client = login.titles.client.value();
    Strava      strava {
        .fetch = http_fetch,
        .client_id = client.id,
        .client_secret = client.secret,
        .tokens_file = strava_tokens_file(the->user_config_dir),
    };
    if (auto const exchanged = strava.exchange_code(login.code); !exchanged) {
        the->notify<NotificationType::LoginEnded>(LoginEnded { exchanged.error().to_string() });
        return;
    }
    info(ST, "Logged in to Strava");
    the->notify<NotificationType::LoginEnded>(LoginEnded { .downloading = true });
    // What the user logged in for. The report says how it went.
    run_strava_titles(the, login.titles);
}

pSweatTrails SweatTrails::the()
{
    return std::dynamic_pointer_cast<SweatTrails>(App::the());
}

SweatTrails::SweatTrails()
    : Main<Job, Notification>(SWEATTRAILS_ID)
{
    system_config_dir = data_dir();
#ifndef __APPLE__
    // macOS windows have no icon: the Dock and Finder show the bundle's.
    icon_file = (data_dir() / "icons" / "sweattrails.png").string();
#endif
}

bool SweatTrails::query_close()
{
    bus.submit("st-quit", JSONValue { });
    return false;
}

void SweatTrails::on_start()
{
    monitor = GetCurrentMonitor();
}

void SweatTrails::on_resize()
{
    App::on_resize();

    auto const &appearance = settings.get("appearance").value_or(JSONValue(JSONType::Object));
}

void SweatTrails::on_terminate()
{
    // Not waiting for a browser that's not coming back.
    login.request_stop();
    weather_thread.request_stop();
    // While there's an OpenGL context to let go of the render texture in.
    // A render that isn't done stops, and its file is removed.
    overlay_render.reset();
}

// The activity the activity screen shows, if it shows one, also behind
// the totals.
std::optional<ActivityID> activity_on_display(pSweatTrails const &sweattrails)
{
    if (auto const &displayed = sweattrails->activity_display->activity; displayed) {
        return displayed->activity.id;
    }
    return { };
}

void SweatTrails::process_input()
{
    // Each frame, as the activity on display changes in many places.
    if (!showing_activity()) {
        top_bar->trail.clear();
    } else {
        auto const shown = activity_on_display(self<SweatTrails>());
        top_bar->trail = activity_trail(shown ? std::optional { shown->month } : std::nullopt);
    }
    Main<Job, Notification>::process_input();
    step_render();
    // Strava's limit has reset: the descriptions go on.
    if (describe_at && !describing && static_cast<i64>(std::time(nullptr)) >= *describe_at) {
        describe_from_strava();
    }
    // At the first frame, and then every hour: the backup itself passes
    // over the destinations backed up in the last day, so that one that
    // was missing is backed up soon after it's back.
    if (auto const now = static_cast<i64>(std::time(nullptr)); now >= backup_check_at) {
        constexpr i64 BackupCheck = 60 * 60;
        backup_check_at = now + BackupCheck;
        back_up(true);
    }
}

void SweatTrails::back_up(bool automatic)
{
    if (backing_up) {
        if (!automatic) {
            set_status("A backup is running already");
        }
        return;
    }
    if (!backup_error.empty() || backup_to.empty()) {
        if (!automatic) {
            message_box(backup_error.empty()
                    ? std::format("There's nowhere to back up to. Put the folders in {}, as\n\n"
                                  "\"backup\": {{ \"to\": [\"icloud\", \"google-drive\"] }}\n\n"
                                  "Each is \"icloud\" for iCloud Drive, \"google-drive\" for Google Drive for desktop, or a folder's path.",
                          (user_config_dir / "settings.json").string())
                    : std::format("In the settings, {}. SweatTrails doesn't back up until it's fixed.", backup_error));
        }
        return;
    }
    backing_up = true;
    schedule<JobType::Backup>(std::make_shared<BackupRun>(BackupRun {
        .sources = { .data = storage.data_dir, .config = user_config_dir, .state = user_state_dir(app_name) },
        .places = system_places(),
        .computer = computer_name(),
        .destinations = backup_to,
        .automatic = automatic,
    }));
}

void SweatTrails::describe_from_strava()
{
    if (describing) {
        return;
    }
    describe_at.reset();
    auto const client = strava_client(settings);
    if (!strava_descriptions(settings) || strava_setup_problem(client)) {
        return;
    }
    describing = true;
    describe_again = false;
    schedule<JobType::DescribeFromStrava>(DescribingProgress { .client = *client });
}

void SweatTrails::terminate()
{
    quit = true;
}

void cmd_force_quit(pSweatTrails const &sweattrails, JSONValue const &)
{
    sweattrails->terminate();
}

void cmd_quit(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (!sweattrails->modals.empty()) {
        // User probably clicked the close window button twice
        return;
    }
    auto const *prompt = sweattrails->overlay_render
        ? "An overlay is rendering, and quitting stops it. Are you sure you want to quit?"
        : "Are you sure you want to quit?";
    auto        are_you_sure = [](pSweatTrails const &sweattrails, QueryOption selection) {
        if (selection == QueryOption::QueryOptionYes) {
            sweattrails->terminate();
        }
    };
    query_box(sweattrails, prompt, are_you_sure, QueryOptionYesNo);
}

// Downloads new activities from the sources asked for. Arguments: `days`,
// how far back to look, instead of the settings, and `quiet`, as at
// startup.
void start_download(pSweatTrails const &sweattrails, JSONValue const &arguments, Sources sources)
{
    // Not under a modal, as in cmd_quit, and not while a download runs:
    // another would only list what this one is downloading. The quiet one
    // at startup isn't a key pressed under a modal: it runs under a
    // message from the startup, such as "No activities found".
    auto const request = make_download_request(sweattrails->settings, arguments, sources);
    if ((!request.quiet && !sweattrails->modals.empty()) || sweattrails->downloading) {
        return;
    }
    sweattrails->downloading = true;
    // The download can wait behind other jobs, and asks for lists before
    // it downloads anything: say right away that it's coming.
    if (!request.quiet) {
        sweattrails->set_status(download_status(DownloadStep::Starting));
    }
    sweattrails->schedule<JobType::Download>(request);
}

void cmd_download(pSweatTrails const &sweattrails, JSONValue const &arguments)
{
    start_download(sweattrails, arguments, Sources { .garmin = true, .wahoo = true, .strava = true });
}

// Offers the periods to download: see specs/43-download-history.md.
void offer_download_periods(pSweatTrails const &sweattrails, std::string_view prompt)
{
    std::vector<std::pair<std::string, int>> entries;
    for (auto const &period : download_periods(static_cast<i64>(std::time(nullptr)))) {
        entries.emplace_back(period.text, period.days);
    }
    auto const download = [](pSweatTrails const &the, int days) {
        auto arguments = JSONValue::object();
        arguments.set("days", JSONValue { days });
        the->bus.submit("st-download", arguments);
    };
    list_box(sweattrails, prompt, entries, download);
}

void cmd_download_period(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (!sweattrails->modals.empty() || sweattrails->downloading) {
        return;
    }
    offer_download_periods(sweattrails, "Download activities from…");
}

void cmd_garmin_download(pSweatTrails const &sweattrails, JSONValue const &arguments)
{
    start_download(sweattrails, arguments, Sources { .garmin = true });
}

void cmd_wahoo_download(pSweatTrails const &sweattrails, JSONValue const &arguments)
{
    start_download(sweattrails, arguments, Sources { .wahoo = true });
}

// Gives the activities in the store their titles from Strava. Arguments:
// `days`, how far back to look; without, the store's whole history.
void cmd_strava_titles(pSweatTrails const &sweattrails, JSONValue const &arguments)
{
    if (!sweattrails->modals.empty() || sweattrails->downloading) {
        return;
    }
    StravaTitlesRequest request { .client = strava_client(sweattrails->settings), .descriptions = strava_descriptions(sweattrails->settings) };
    if (arguments.is_object()) {
        if (auto const days = arguments.try_get<int>("days"); days) {
            request.days = *days;
        }
    }
    sweattrails->downloading = true;
    sweattrails->schedule<JobType::StravaTitles>(request);
}

// Strava's activities.csv dropped on the window, `paths`, is imported;
// from the palette, without, this says how. See
// specs/45-strava-export-import.md.
void cmd_strava_export(pSweatTrails const &sweattrails, JSONValue const &arguments)
{
    auto const paths = arguments.is_object()
        ? arguments.try_get_array<std::string>("paths").value_or(std::vector<std::string> { })
        : std::vector<std::string> { };
    if (paths.empty()) {
        message_box("Unzip the archive Strava emailed you, and drop activities.csv from it on this window.");
        return;
    }
    sweattrails->schedule<JobType::ImportStravaExport>(StravaExportRequest { .file = paths.front() });
}

// What differs between the logins: the service, its login page, the
// `state` that comes back with the code, and what to do with the code.
struct LoginFlow {
    std::string                                                        service { }; // "Wahoo", "Strava"
    std::string                                                        url { };
    std::string                                                        state { };
    std::function<void(pSweatTrails const &, std::string const &code)> on_code { };
};

// Logs in to a service: opens the browser at its login page, and waits, on
// a thread of its own, for the browser to come back with the code. Waiting
// as a job would hold up the other jobs, such as the inbox, for as long as
// the user takes to log in.
void start_login(pSweatTrails const &sweattrails, LoginFlow flow)
{
    auto const &config_dir = sweattrails->user_config_dir;
    auto        tls = TlsContext::load(certificate_file(config_dir), certificate_key_file(config_dir));
    if (!tls) {
        warning(ST, "No certificate for the {} login: {}", flow.service, tls.error().to_string());
        message_box(std::format(
            "Logging in to {} needs a certificate for localhost. Make one with mkcert: run `mkcert -install` once, "
            "and then, in {}, `mkcert -cert-file localhost.pem -key-file localhost-key.pem localhost 127.0.0.1 ::1`.",
            flow.service, config_dir.string()));
        return;
    }
    auto server = LoopbackServer::listen(WahooCallbackPort, std::move(*tls));
    if (!server) {
        message_box(std::format("Could not wait for the {} login: {}. Is another program using port {}?",
            flow.service, server.error().to_string(), WahooCallbackPort));
        return;
    }
    if (auto const opened = open_browser(flow.url); !opened) {
        message_box(std::format("Could not open the browser for the {} login: {}", flow.service, opened.error().to_string()));
        return;
    }
    sweattrails->logging_in = flow.service;
    sweattrails->set_status("");
    sweattrails->login = std::jthread {
        [server = std::move(*server), flow = std::move(flow)](std::stop_token const &stop) mutable {
            auto const redirect = server.wait_for_redirect(WahooCallbackPath, flow.state, LoginTimeout, stop);
            // The app is quitting, and may be gone already: whatever the
            // browser brought, leave the app alone.
            if (stop.stop_requested()) {
                return;
            }
            auto const the = SweatTrails::the();
            auto const code = login_code(redirect, flow.service);
            if (!code) {
                the->notify<NotificationType::LoginEnded>(LoginEnded { code.error() });
                return;
            }
            flow.on_code(the, *code);
        }
    };
}

// Whether a login can start: not under a modal, as in cmd_quit, and not
// while another waits for the browser, as they share the port.
bool can_log_in(pSweatTrails const &sweattrails)
{
    if (!sweattrails->modals.empty()) {
        return false;
    }
    if (!sweattrails->logging_in.empty()) {
        message_box(std::format("The {} login is still waiting for your browser.", sweattrails->logging_in));
        return false;
    }
    return true;
}

// Logs in to Wahoo, and then downloads. Arguments: `days`, how far back,
// else `wahoo.days` from the settings.
void cmd_wahoo_login(pSweatTrails const &sweattrails, JSONValue const &arguments)
{
    if (!can_log_in(sweattrails)) {
        return;
    }
    auto const client_id = wahoo_client_id(sweattrails->settings);
    if (!client_id) {
        message_box("Wahoo isn't set up. Register an app with Wahoo, and put its client ID in the settings, as "
                    "\"wahoo\": { \"client_id\": \"...\" }. The README says how.");
        return;
    }
    auto const request = make_download_request(sweattrails->settings, arguments, Sources { .wahoo = true });
    auto const pkce = Pkce::make();
    auto const state = random_token(16);
    start_login(sweattrails,
        LoginFlow {
            .service = "Wahoo",
            .url = Wahoo { .client_id = *client_id }.authorize_url(pkce.challenge, state),
            .state = state,
            .on_code = [client_id = *client_id, verifier = pkce.verifier, days = request.wahoo_days, overlap_days = request.wahoo_overlap_days](pSweatTrails const &the, std::string const &code) {
                the->schedule<JobType::WahooLogin>(WahooLogin { .client_id = client_id, .code = code, .verifier = verifier, .days = days, .overlap_days = overlap_days });
            },
        });
}

// Logs in to Strava, and then fetches titles. Arguments: `days`, how far
// back, else `strava.days` from the settings, or `history`, back to the
// store's oldest activity, as Ctrl+Shift+G does.
void cmd_strava_login(pSweatTrails const &sweattrails, JSONValue const &arguments)
{
    if (!can_log_in(sweattrails)) {
        return;
    }
    auto const          request = make_download_request(sweattrails->settings, arguments, Sources { .strava = true });
    StravaTitlesRequest titles { .days = request.strava_days, .client = request.strava_client, .descriptions = request.strava_descriptions };
    if (arguments.is_object() && arguments.try_get<bool>("history").value_or(false)) {
        titles.days.reset();
    }
    if (auto const problem = strava_setup_problem(titles.client); problem) {
        message_box(*problem);
        return;
    }
    auto const state = random_token(16);
    start_login(sweattrails,
        LoginFlow {
            .service = "Strava",
            .url = Strava { .client_id = titles.client->id }.authorize_url(state),
            .state = state,
            .on_code = [titles](pSweatTrails const &the, std::string const &code) {
                the->schedule<JobType::StravaLogin>(StravaLogin { .code = code, .titles = titles });
            },
        });
}

// The activity on display, for the keys that act on it, such as the lap
// keys: none under a modal, as in cmd_quit, or without an activity.
std::shared_ptr<DisplayedActivity> activity_for_keys(pSweatTrails const &sweattrails)
{
    if (!sweattrails->modals.empty()) {
        return nullptr;
    }
    return sweattrails->activity_display->activity;
}

void cmd_next_lap(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (auto activity = activity_for_keys(sweattrails)) {
        activity->next_lap();
    }
}

void cmd_previous_lap(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (auto activity = activity_for_keys(sweattrails)) {
        activity->previous_lap();
    }
}

// The activity in full, or why it can't be shown: it can list, but fail
// to load all of it, or be gone since it was listed.
std::expected<Activity, std::string> load_to_show(Storage &storage, ActivityID const &id)
{
    auto const  loaded = id.load(storage, LoadingDepth::Deep);
    auto const &name = id.recording.empty() ? id.name : id.recording;
    if (!loaded) {
        return std::unexpected(std::format("`{}` can't be loaded: {}", name, loaded.error().to_string()));
    }
    if (!*loaded) {
        return std::unexpected(std::format("`{}` isn't there any more", name));
    }
    return **loaded;
}

// The recording whose route the map shows for `shown`, which has none:
// the longest of the activity's others with positions, such as Zwift's
// file of a ride a Garmin recorded indoors. None if `shown` has a route,
// or none of the others has. See specs/52-strava-export-other-recordings.md.
std::optional<Activity> route_for(Storage &storage, Activity const &shown)
{
    if (shown.segment.box || shown.recordings < 2) {
        return { };
    }
    std::vector<Activity> others;
    for (auto const &id : recordings_in_order(storage, shown.id)) {
        if (id == shown.id) {
            continue;
        }
        if (auto loaded = load_to_show(storage, id); loaded) {
            others.push_back(std::move(*loaded));
        }
    }
    auto const ix = route_source(others);
    return ix ? std::optional { std::move(others[*ix]) } : std::nullopt;
}

// The activity before (`step` -1) or after (+1) the one on display, in
// another month if need be, as choosing it in Ctrl+M's list shows it. At
// the first and the last, nothing. One that doesn't load is passed over,
// and named, so that it doesn't stand in the way.
void show_activity_next_to(pSweatTrails const &sweattrails, int step)
{
    auto const activity = activity_for_keys(sweattrails);
    if (activity == nullptr) {
        return;
    }
    std::vector<std::string> skipped;
    auto                     id = activity->activity.id;
    while (true) {
        auto const next = sweattrails->storage.activity_next_to(id, step);
        if (!next) {
            skipped.push_back(std::format("The activities can't be listed: {}", next.error().to_string()));
            break;
        }
        if (!*next) {
            break;
        }
        auto loaded = load_to_show(sweattrails->storage, **next);
        if (loaded) {
            sweattrails->show_activity(*loaded);
            break;
        }
        skipped.push_back(loaded.error());
        id = **next;
    }
    if (!skipped.empty()) {
        message_box(join(skipped, "\n"));
    }
}

void cmd_next_activity(pSweatTrails const &sweattrails, JSONValue const &)
{
    show_activity_next_to(sweattrails, 1);
}

void cmd_previous_activity(pSweatTrails const &sweattrails, JSONValue const &)
{
    show_activity_next_to(sweattrails, -1);
}

void cmd_whole_activity(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (auto activity = activity_for_keys(sweattrails)) {
        activity->whole_activity();
    }
}

// The map, for the map keys: none under a modal, as for the lap keys.
// ActivityMap does nothing without a map of its own.
std::shared_ptr<ActivityMap> map_keys_map(pSweatTrails const &sweattrails)
{
    if (!sweattrails->modals.empty()) {
        return nullptr;
    }
    return sweattrails->activity_display->map;
}

void cmd_map_zoom_in(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (auto map = map_keys_map(sweattrails)) {
        map->zoom_by(1);
    }
}

void cmd_map_zoom_out(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (auto map = map_keys_map(sweattrails)) {
        map->zoom_by(-1);
    }
}

void cmd_map_whole_route(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (auto map = map_keys_map(sweattrails)) {
        map->show_whole_route();
    }
}

// The gear picker for `displayed`, the activity on display or its leg,
// with the gear that fits it and Default and None, at its choice now.
// `picked` runs after a pick is saved, as the info box shows it.
void pick_gear(pSweatTrails const &sweattrails, std::shared_ptr<DisplayedActivity> const &displayed, std::function<void()> picked = { })
{
    auto const &activity = displayed->activity;
    if (!activity.leg && activity.is_multisport()) {
        sweattrails->set_status("A multisport activity's gear is its legs': pick it on a leg's tab");
        return;
    }
    sweattrails->read_gear_file();
    auto const choices = gear_choices(sweattrails->gear.value_or(GearList { }), gear_kinds(activity.sport, activity.sub_sport),
        activity.gear_pick, day_of(activity.segment.start_time));
    // By their index: the list box orders its entries by their payloads.
    std::vector<std::pair<std::string, size_t>> entries;
    for (auto ix = 0uz; ix < choices.choices.size(); ++ix) {
        entries.emplace_back(choices.choices[ix].text, ix);
    }
    auto save = [displayed, picked, choices](pSweatTrails const &st, size_t ix) {
        if (auto const saved = displayed->activity.set_gear(choices.choices[ix].pick); !saved) {
            st->set_status(std::format("Couldn't save the gear: {}", saved.error().to_string()));
            return;
        }
        if (picked) {
            picked();
        }
    };
    auto const prompt = sweattrails->gear ? "Gear" : "Gear: there's none yet, see gear.json in the README";
    // In order: Default and None first, then the gear as in gear.json.
    list_box<ListBoxConfig { .search = true, .sort = false }>(sweattrails, prompt, entries, save, choices.choices[choices.current].text);
}

// From the palette: gear for the activity on display.
void cmd_pick_gear(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (auto activity = activity_for_keys(sweattrails)) {
        pick_gear(sweattrails, activity);
    }
}

// Opens a box with the activity's name. A name that can't be saved keeps
// the title it had, and the status line says why.
void cmd_rename_activity(pSweatTrails const &sweattrails, JSONValue const &)
{
    auto activity = activity_for_keys(sweattrails);
    if (!activity) {
        return;
    }
    auto save = [activity](pSweatTrails const &st, std::string const &name) {
        if (auto const renamed = activity->activity.rename(name); !renamed) {
            st->set_status(std::format("Couldn't save the name: {}", renamed.error().to_string()));
            return;
        }
        // So that asking for activities finds the new name.
        st->update_summaries();
    };
    input_box(sweattrails, "Name", save, activity->activity.title);
}

// Opens a box with the activity's description (specs/41-edit-description.md).
// One that can't be saved keeps the description it had, and the status
// line says why. The panel's height goes with the description's lines.
void cmd_edit_description(pSweatTrails const &sweattrails, JSONValue const &)
{
    auto activity = activity_for_keys(sweattrails);
    if (!activity) {
        return;
    }
    auto save = [activity](pSweatTrails const &st, std::string const &text) {
        if (auto const saved = activity->activity.set_notes(text); !saved) {
            st->set_status(std::format("Couldn't save the description: {}", saved.error().to_string()));
        }
        st->activity_display->resize();
    };
    text_area_box(sweattrails, "Description", save, activity->activity.notes);
}

// The activity on display gets the laps `starts` make, the device's for
// nothing, and the table shows them. What goes wrong goes on the status
// line, as for a rename.
bool set_laps(pSweatTrails const &sweattrails, DisplayedActivity &displayed, std::optional<std::vector<i64>> starts)
{
    if (auto const set = displayed.activity.set_lap_starts(std::move(starts)); !set) {
        sweattrails->set_status(std::format("Couldn't save the laps: {}", set.error().to_string()));
        return false;
    }
    displayed.whole_activity();
    sweattrails->activity_display->laps_changed();
    return true;
}

// The activity on display, for the keys that work on its FIT file: its
// laps, its fills and the overlay. Not a leg of a multisport activity,
// which says so (specs/56-multisport.md).
std::shared_ptr<DisplayedActivity> whole_for_keys(pSweatTrails const &sweattrails)
{
    auto displayed = activity_for_keys(sweattrails);
    if (displayed && displayed->activity.leg) {
        message_box("Not on a single leg: press Tab to go to Whole.");
        return nullptr;
    }
    return displayed;
}

// The activity whose laps the lap keys change, if there is one. Not while
// rendering: the render reads the laps from the same activity, and the
// video's lap lines would change halfway through. Nor on a pool swim,
// whose laps are the watch's intervals: a lap through a length would make
// its lengths and SWOLF mean nothing (specs/76-pool-swims.md).
std::shared_ptr<DisplayedActivity> activity_for_lap_keys(pSweatTrails const &sweattrails)
{
    if (sweattrails->overlay_render) {
        sweattrails->set_status("The laps can't change while a video is rendering");
        return nullptr;
    }
    auto displayed = whole_for_keys(sweattrails);
    if (displayed && displayed->activity.is_pool_swim()) {
        message_box("Not on a pool swim: its laps are the watch's.");
        return nullptr;
    }
    return displayed;
}

// Makes the range dragged in the graph a lap, and selects it.
void cmd_mark_lap(pSweatTrails const &sweattrails, JSONValue const &)
{
    auto activity = activity_for_lap_keys(sweattrails);
    if (!activity) {
        return;
    }
    // A finished drag of MinRangeSeconds or more: not a lap, nor a range
    // still being dragged.
    if (!activity->segment || !activity->range_stats) {
        message_box("Drag across the graph to select a range first: Ctrl+L makes it a lap.");
        return;
    }
    auto const &a = activity->activity;
    auto const  first = activity->segment->min;
    // Where the marked lap starts, which snapping can move to a record
    // that's in the lap before the range's first.
    auto const start = mark_start(a, a.lap_starts(), first);
    if (!set_laps(sweattrails, *activity, mark_starts(a, a.lap_starts(), first, activity->segment->max))) {
        return;
    }
    if (auto const lap = activity->lap_of(record_at(activity->activity, start)); lap && activity->has_laps()) {
        activity->select_lap(*lap);
    }
}

// The selection's six extensions (specs/38-extend-selection.md), each a
// task of its own, so that the command palette has them, and the
// graph's right-click menu runs them.
struct Extension {
    std::string_view task;
    std::string_view title;     // In the command palette
    std::string_view menu_item; // In the graph's menu
    Boundary         boundary;
    Direction        direction;
};

constexpr std::array<Extension, 6> Extensions { {
    { "st-extend-back-km", "Selection: back to the km", "Back to the km", Boundary::Km, Direction::Back },
    { "st-extend-back-lap", "Selection: back to the lap", "Back to the lap", Boundary::Lap, Direction::Back },
    { "st-extend-back-stop", "Selection: back to the stop", "Back to the stop", Boundary::Stop, Direction::Back },
    { "st-extend-on-km", "Selection: on to the km", "On to the km", Boundary::Km, Direction::On },
    { "st-extend-on-lap", "Selection: on to the lap", "On to the lap", Boundary::Lap, Direction::On },
    { "st-extend-on-stop", "Selection: on to the stop", "On to the stop", Boundary::Stop, Direction::On },
} };

// The menu passes the record right-clicked, as "from": the task runs a
// frame or more after the menu closed, and by then hovering the graph can
// have moved the mark. From the palette there's no right-click: without a
// selection or a mark, there's nothing to extend from.
void extend_selection(pSweatTrails const &sweattrails, Extension const &extension, JSONValue const &arguments)
{
    auto activity = activity_for_keys(sweattrails);
    if (!activity) {
        return;
    }
    std::optional<size_t> from;
    if (arguments.is_object()) {
        if (auto const record = arguments.try_get<int>("from"); record && *record >= 0) {
            from = static_cast<size_t>(*record);
        }
    }
    if (!activity->extend(extension.boundary, extension.direction, from)) {
        message_box("Drag or right-click in the graph to select a range first.");
    }
}

// Zooms the graph to the selection, or out (specs/39-graph-zoom-and-pace.md).
// Z toggles, so it can't zoom further in while zoomed: the menu and the
// palette can.
void cmd_graph_zoom_in(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (auto activity = activity_for_keys(sweattrails)) {
        activity->zoom_in();
    }
}

void cmd_graph_zoom_out(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (auto activity = activity_for_keys(sweattrails)) {
        activity->zoom_out();
    }
}

void cmd_graph_zoom(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (auto activity = activity_for_keys(sweattrails)) {
        activity->toggle_zoom();
    }
}

// Asks how to split the activity into laps, such as every "1 km", and
// splits it.
void cmd_split_laps(pSweatTrails const &sweattrails, JSONValue const &)
{
    auto activity = activity_for_lap_keys(sweattrails);
    if (!activity) {
        return;
    }
    auto split = [activity](pSweatTrails const &st, std::string const &text) {
        auto const every = parse_split(text);
        if (!every) {
            message_box(every.error());
            return;
        }
        auto const starts = split_starts(activity->activity, *every);
        if (!starts) {
            message_box(starts.error());
            return;
        }
        set_laps(st, *activity, *starts);
    };
    input_box(sweattrails, "Split every", split, (activity->activity.segment.distance > 0) ? "1 km" : "10 min");
}

// Goes back to the laps the device recorded.
void cmd_device_laps(pSweatTrails const &sweattrails, JSONValue const &)
{
    auto activity = activity_for_lap_keys(sweattrails);
    if (!activity || !activity->activity.user_lap_starts) {
        return;
    }
    set_laps(sweattrails, *activity, std::nullopt);
}

// Today, in the computer's time zone, as the store files activities.
std::chrono::year_month_day local_today()
{
    return day_of(DateTime::from_timestamp(static_cast<i32>(std::time(nullptr))));
}

// Opens the summaries on this year by week, on `sport`, or else on the
// sport of the activity on display.
void open_summaries(pSweatTrails const &sweattrails, std::optional<VolumeSport> sport)
{
    if (auto const &activity = sweattrails->activity_display->activity; !sport && activity) {
        sport = volume_sport(activity->activity.sport, activity->activity.sub_sport);
    }
    auto const today = local_today();
    sweattrails->summaries_screen->thresholds = sweattrails->storage.thresholds;
    sweattrails->summaries_screen->thresholds_error = sweattrails->thresholds_error;
    sweattrails->summaries_screen->open(sport.value_or(VolumeSport::Running), today);
    sweattrails->show_summaries(true);
}

// Ctrl+T: opens the summaries, or closes them.
void cmd_summaries(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (sweattrails->showing_summaries()) {
        sweattrails->show_summaries(false);
        return;
    }
    open_summaries(sweattrails, { });
}

// The menu's items for the totals' views go to them, from any screen:
// from another, the totals open as Ctrl+T opens them.
void show_summary(pSweatTrails const &sweattrails, Graph graph, std::optional<VolumeSport> sport = { })
{
    if (!sweattrails->showing_summaries()) {
        open_summaries(sweattrails, sport);
    }
    sweattrails->summaries_screen->go_to(graph, sport);
}

void cmd_show_activity(pSweatTrails const &sweattrails, JSONValue const &)
{
    sweattrails->widget_stack->activate<ActivityDisplay>();
}

void cmd_show_totals(pSweatTrails const &sweattrails, JSONValue const &)
{
    show_summary(sweattrails, Graph::Bars);
}

void cmd_show_year_to_date(pSweatTrails const &sweattrails, JSONValue const &)
{
    show_summary(sweattrails, Graph::YearToDate);
}

void cmd_show_fitness(pSweatTrails const &sweattrails, JSONValue const &)
{
    show_summary(sweattrails, Graph::Fitness);
}

void cmd_show_power(pSweatTrails const &sweattrails, JSONValue const &)
{
    show_summary(sweattrails, Graph::Curve, VolumeSport::Cycling);
}

void cmd_show_pace(pSweatTrails const &sweattrails, JSONValue const &)
{
    show_summary(sweattrails, Graph::Curve, VolumeSport::Running);
}

// The hamburger's menu, made when it opens. An item is greyed when
// choosing it would change nothing, so the menu shows where you are.
std::vector<MenuItem> menu_items(pSweatTrails const &sweattrails)
{
    auto const on_totals = [&sweattrails](Graph graph, std::optional<VolumeSport> sport = { }) {
        return sweattrails->showing_summaries() && sweattrails->summaries_screen->shows(graph, sport);
    };
    auto const item = [&sweattrails](std::string_view title, std::string_view task, bool enabled) {
        return MenuItem {
            .title = std::string { title },
            .enabled = enabled,
            .action = [sweattrails, task = std::string { task }]() { sweattrails->bus.submit(task, JSONValue { }); },
        };
    };
    return {
        item("Activities", "st-show-activity", !sweattrails->showing_activity()),
        item("Ask for activities", "st-ask-activities", true),
        item("Weekly plan", "st-weekly-plan", true),
        item("Totals", "st-show-totals", !on_totals(Graph::Bars)),
        item("Year to date", "st-show-year-to-date", !on_totals(Graph::YearToDate)),
        item("Fitness", "st-show-fitness", !on_totals(Graph::Fitness)),
        item("Best power", "st-show-power", !on_totals(Graph::Curve, VolumeSport::Cycling)),
        item("Best pace", "st-show-pace", !on_totals(Graph::Curve, VolumeSport::Running)),
        item("Gear", "st-gear-list", !sweattrails->showing_gear()),
        item("Back up now", "st-backup-now", !sweattrails->backing_up),
        item("Quit", "st-quit", true),
    };
}

// The Gear screen. The gear is read again, and the sidecars' picks by a
// job, so that an edit shows. From the menu and the palette, so it goes
// there rather than toggling, as the other items do.
void cmd_gear_list(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (sweattrails->showing_gear()) {
        return;
    }
    sweattrails->read_gear_file();
    auto const today = local_today();
    sweattrails->gear_screen->open(sweattrails->gear, gear_path(sweattrails->storage), today, sweattrails->gear_error);
    sweattrails->gear_screen->set_summaries(sweattrails->summaries);
    sweattrails->schedule<JobType::ReadGearPicks>(GearPicksRequest { .summaries = sweattrails->summaries });
    sweattrails->show_gear(true);
}

void cmd_backup_now(pSweatTrails const &sweattrails, JSONValue const &)
{
    sweattrails->back_up(false);
}

void cmd_gear_close(pSweatTrails const &sweattrails, JSONValue const &)
{
    sweattrails->show_gear(false);
}

// Up and Down through the Gear screen's rows.
void cmd_gear_row(pSweatTrails const &sweattrails, JSONValue const &arguments)
{
    sweattrails->gear_screen->step_row(arguments.try_get<int>("step").value_or(0));
}

// Esc: back up a level, and at the top, back to the activity.
void cmd_summaries_close(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (!sweattrails->summaries_screen->up()) {
        sweattrails->show_summaries(false);
    }
}

// Backspace: back up a level, if there's one.
void cmd_summaries_up(pSweatTrails const &sweattrails, JSONValue const &)
{
    (void) sweattrails->summaries_screen->up();
}

// G: the year-to-date lines, or back to the bars.
void cmd_summaries_graph(pSweatTrails const &sweattrails, JSONValue const &)
{
    sweattrails->summaries_screen->toggle_lines();
}

// F: the fitness, or back to the bars.
void cmd_summaries_fitness(pSweatTrails const &sweattrails, JSONValue const &)
{
    sweattrails->summaries_screen->toggle_fitness();
}

// P: the power curve, or back to the bars.
void cmd_summaries_curve(pSweatTrails const &sweattrails, JSONValue const &)
{
    sweattrails->summaries_screen->toggle_curve();
}

// Enter: into the selected period, or the power table's ride.
void cmd_summaries_drill(pSweatTrails const &sweattrails, JSONValue const &)
{
    sweattrails->summaries_screen->drill();
}

// W, M and Y, with the period's name.
void cmd_summaries_period(pSweatTrails const &sweattrails, JSONValue const &arguments)
{
    if (auto const period = Period_by_name(arguments.try_get<std::string>("period").value_or("")); period) {
        sweattrails->summaries_screen->set_period(*period);
    }
}

void cmd_summaries_sport(pSweatTrails const &sweattrails, JSONValue const &arguments)
{
    if (auto const sport = VolumeSport_by_name(arguments.try_get<std::string>("sport").value_or("")); sport) {
        sweattrails->summaries_screen->set_sport(*sport);
    }
}

void cmd_summaries_metric(pSweatTrails const &sweattrails, JSONValue const &arguments)
{
    if (auto const metric = Metric_by_name(arguments.try_get<std::string>("metric").value_or("")); metric) {
        sweattrails->summaries_screen->set_metric(*metric);
    }
}

// Left and Right: a year back or forward.
void cmd_summaries_year(pSweatTrails const &sweattrails, JSONValue const &arguments)
{
    sweattrails->summaries_screen->step_year(arguments.try_get<int>("step").value_or(0));
}

// Up and Down through the table's rows.
void cmd_summaries_row(pSweatTrails const &sweattrails, JSONValue const &arguments)
{
    sweattrails->summaries_screen->step_row(arguments.try_get<int>("step").value_or(0));
}

// Cmd+Shift+P (Ctrl+Shift+P off macOS): the commands that work on the
// screen on display, but itself, to run one by its title. On Enter the
// palette closes, and the command runs next frame, as from its key.
void cmd_command_palette(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (!sweattrails->modals.empty()) {
        return;
    }
    auto commands = sweattrails->bus.commands();
    std::erase_if(commands, [](Command const &command) { return command.task == "st-command-palette"; });
    command_palette(commands, sweattrails->recent_commands, [sweattrails](Command const &command) {
        sweattrails->recent_commands.used(command.title);
        sweattrails->bus.submit(command.task, command.arguments);
    });
}

// The arguments of a summaries key, such as { "period": "week" }.
JSONValue summaries_argument(std::string_view key, JSONValue value)
{
    auto ret = JSONValue::object();
    ret.set(key, std::move(value));
    return ret;
}

// The layout the preview shows before the user picks one.
constexpr char const DefaultOverlayLayout[] = "cycling-basic";

fs::path overlay_state_file(pSweatTrails const &sweattrails)
{
    return user_state_dir(sweattrails->app_name) / "overlay.json";
}

// The built-in layouts, and the user's in the data directory.
std::vector<LayoutEntry> overlay_layouts(pSweatTrails const &sweattrails)
{
    return overlay_layouts(data_dir() / "overlays", sweattrails->storage.overlays_dir);
}

std::optional<LayoutEntry> overlay_layout(pSweatTrails const &sweattrails, std::string_view name)
{
    for (auto const &layout : overlay_layouts(sweattrails)) {
        if (layout.name == name) {
            return layout;
        }
    }
    return { };
}

// The layout picked last, or the default if there's none, or it's gone.
std::optional<LayoutEntry> chosen_overlay_layout(pSweatTrails const &sweattrails)
{
    if (auto const chosen = read_chosen_layout(overlay_state_file(sweattrails)); chosen) {
        if (auto layout = overlay_layout(sweattrails, *chosen); layout) {
            return layout;
        }
    }
    return overlay_layout(sweattrails, DefaultOverlayLayout);
}

void cmd_overlay_preview(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (!whole_for_keys(sweattrails)) {
        return;
    }
    auto const &display = sweattrails->activity_display;
    if (display->previewing()) {
        display->show_preview(false);
        return;
    }
    if (!display->preview->file) {
        if (auto const layout = chosen_overlay_layout(sweattrails); layout) {
            display->preview->set_layout(layout->path);
        }
    }
    display->show_preview(true);
}

// Picking a layout shows it, and it's the one shown after a restart.
void cmd_overlay_layout(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (!whole_for_keys(sweattrails)) {
        return;
    }
    std::vector<std::pair<std::string, std::string>> entries;
    for (auto const &layout : overlay_layouts(sweattrails)) {
        entries.emplace_back(layout.name, layout.name);
    }
    if (entries.empty()) {
        sweattrails->set_status("There are no overlay layouts");
        return;
    }
    auto const current = chosen_overlay_layout(sweattrails);
    auto       pick = [](pSweatTrails const &st, std::string const &name) {
        auto const layout = overlay_layout(st, name);
        if (!layout) {
            return;
        }
        if (auto const saved = save_chosen_layout(overlay_state_file(st), name); !saved) {
            st->set_status(std::format("Couldn't keep the choice of layout: {}", saved.error().to_string()));
        }
        st->activity_display->preview->set_layout(layout->path);
        st->activity_display->show_preview(true);
    };
    list_box(sweattrails, "Overlay layout", entries, pick, current ? current->name : "");
}

// The overlay layout the preview shows, or would show, loaded.
std::expected<LayoutFile, std::string> overlay_to_render(pSweatTrails const &sweattrails)
{
    auto const &preview = sweattrails->activity_display->preview;
    // The preview only looks for changes while it's showing.
    if (preview->file) {
        auto file = *preview->file;
        file.reload_if_changed();
        return file;
    }
    auto const chosen = chosen_overlay_layout(sweattrails);
    if (!chosen) {
        return std::unexpected("There are no overlay layouts");
    }
    LayoutFile file { chosen->path };
    file.reload_if_changed();
    return file;
}

// Homebrew's directories: an app opened from the Finder gets a PATH
// without them.
std::vector<fs::path> const HomebrewDirs { "/opt/homebrew/bin", "/usr/local/bin" };

std::string_view path_variable()
{
    auto const *path = std::getenv("PATH");
    return (path != nullptr) ? path : "";
}

// Where ffmpeg is. On Windows, winget puts a link to ffmpeg in a folder of
// its own, which is on the PATH of programs started after the install, but
// not before.
std::optional<fs::path> find_ffmpeg()
{
    std::vector<fs::path> extra;
#ifdef _WIN32
    if (auto const *local = std::getenv("LOCALAPPDATA"); local != nullptr) {
        extra.push_back(fs::path { local } / "Microsoft" / "WinGet" / "Links");
    }
#else
    extra = HomebrewDirs;
#endif
    return find_program("ffmpeg", path_variable(), extra);
}

// Where `ant`, Anthropic's command line tool, is. Windows has it only in
// WSL, which the app can't run.
std::optional<fs::path> find_ant()
{
#ifdef _WIN32
    return { };
#else
    return find_program("ant", path_variable(), HomebrewDirs);
#endif
}

#ifdef _WIN32
constexpr char const *InstallFfmpeg = "winget install ffmpeg";
#else
constexpr char const *InstallFfmpeg = "brew install ffmpeg";
#endif

void start_render(pSweatTrails const &sweattrails, RenderJob job)
{
    auto render = OverlayRender::start(
        std::move(job),
        [](std::string_view name) { return SweatTrails::the()->find_font(name); },
        SweatTrails::image_finder(),
        [](Tile const &tile) { return tile.get_cached_tile(SweatTrails::the()->storage.tiles_dir); },
        [](pTileDownload const &download) { SweatTrails::the()->schedule<JobType::DownloadTiles>(download); });
    if (!render) {
        sweattrails->set_status(std::format("Couldn't render the overlay: {}", render.error()));
        return;
    }
    sweattrails->overlay_render = std::move(*render);
    sweattrails->render_percent = -1;
    sweattrails->step_render();
}

// A range longer than this asks first, with the file's size.
constexpr double LongRender = 10 * 60;

// Renders the activity's overlay to video, for the range the user picks,
// starting with the graph's selection or lap. During a render, asks
// whether to stop it.
void cmd_overlay_render(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (sweattrails->overlay_render) {
        if (!sweattrails->modals.empty()) {
            return;
        }
        auto const prompt = std::format("Stop rendering {}?", sweattrails->overlay_render->output().filename().string());
        auto const stop = [](pSweatTrails const &st, QueryOption selection) {
            if (selection == QueryOption::QueryOptionYes) {
                st->stop_render();
            }
        };
        query_box(sweattrails, prompt, stop, QueryOptionYesNo);
        return;
    }
    auto activity = whole_for_keys(sweattrails);
    if (!activity) {
        return;
    }
    auto const file = overlay_to_render(sweattrails);
    if (!file) {
        sweattrails->set_status(file.error());
        return;
    }
    if (!file->layout) {
        sweattrails->set_status(std::format("The overlay layout {} has an error: the preview (Ctrl+O) shows it", file->path.filename().string()));
        return;
    }
    auto const settings = decode_render_settings(sweattrails->settings.get("overlay"), home_dir());
    if (!settings) {
        sweattrails->set_status(std::format("Can't render the overlay: in the settings, {}", settings.error()));
        return;
    }
    auto const ffmpeg = find_ffmpeg();
    if (!ffmpeg) {
        sweattrails->set_status(std::format("Rendering the overlay needs ffmpeg, which isn't installed: {}", InstallFfmpeg));
        return;
    }
    auto const clock = activity_clock(activity->activity);
    auto const initial = initial_render_range(activity->activity, activity->selection());
    RenderJob  job {
        .activity = activity,
        .layout = *file->layout,
        .layout_file = file->path,
        .settings = *settings,
        .range = initial,
        .output = { },
        .ffmpeg = *ffmpeg,
    };
    auto picked = [job, clock](pSweatTrails const &st, std::string const &text) mutable {
        auto const range = parse_range(text, clock);
        if (!range) {
            st->set_status(range.error());
            return;
        }
        job.range = *range;
        job.output = output_path(job.settings.folder, clock, *range, [](fs::path const &p) { return fs::exists(p); });
        if (range->to - range->from <= LongRender) {
            start_render(st, std::move(job));
            return;
        }
        auto const prompt = std::format("{} will be about {:.0f} GB. Render it?", job.output.filename().string(),
            std::ceil(estimated_gigabytes(job.settings.resolution, *range)));
        auto const render = [job](pSweatTrails const &st, QueryOption selection) {
            if (selection == QueryOption::QueryOptionYes) {
                start_render(st, job);
            }
        };
        query_box(st, prompt, render, QueryOptionYesNo);
    };
    input_box(sweattrails, "Range", picked, format_range(initial));
}

void show_year(pSweatTrails const &sweattrails, size_t year, std::optional<Month> const &select);

// The activities of `month` (Ctrl+M's list), with `select` selected if
// it's there. Also from the month list, so with a modal open.
void show_month(pSweatTrails const &sweattrails, Month const &month, ActivityID const &select)
{
    auto activity_selected = [sweattrails](std::shared_ptr<ActivitySelector> const &selector, ActivityID const &id) -> void {
        selector->status = ModalStatus::Dismissed;
        if (auto const activity = load_to_show(selector->storage, id); activity) {
            sweattrails->show_activity(*activity);
        } else {
            message_box(activity.error());
        }
    };
    auto const &selector = Widget::make<ActivitySelector>(activity_selected, month, sweattrails->storage);
    selector->up_fnc = [sweattrails](std::shared_ptr<ActivitySelector> const &list) {
        list->hide();
        show_year(sweattrails, list->month.year, list->month);
    };
    selector->show();
    // A recording isn't listed: its activity is.
    selector->select(select.main());
}

// The activities each month lists, for the year and month lists, or none
// after saying why.
std::optional<MonthCounts> counts_or_message(pSweatTrails const &sweattrails)
{
    auto counts = month_counts(sweattrails->storage, sweattrails->summaries);
    if (!counts) {
        message_box(std::format("The activities can't be listed: {}", counts.error().to_string()));
        return { };
    }
    if (counts->empty()) {
        message_box("There are no activities yet");
        return { };
    }
    return std::move(*counts);
}

// The year list, with `year` selected if it has activities, else the
// latest.
void show_years(pSweatTrails const &sweattrails, size_t year)
{
    auto const counts = counts_or_message(sweattrails);
    if (!counts) {
        return;
    }
    auto const year_selected = [sweattrails](std::shared_ptr<YearSelector> const &, size_t selected) {
        show_year(sweattrails, selected, std::nullopt);
    };
    auto const &years = Widget::make<YearSelector>(year_selected, *counts);
    years->show();
    // The second does nothing for a year that isn't listed.
    years->select(counts->rbegin()->first.year);
    years->select(year);
}

// The month list of `year`, with `select` selected, or else the month of
// the activity on display, or the year's latest. For a year without
// activities, the year list: going up from a month the counts don't have,
// whose files aren't named by their start time, would show an empty list.
void show_year(pSweatTrails const &sweattrails, size_t year, std::optional<Month> const &select)
{
    auto const counts = counts_or_message(sweattrails);
    if (!counts) {
        return;
    }
    if (!month_to_select(*counts, year, std::nullopt)) {
        show_years(sweattrails, year);
        return;
    }
    auto const month_selected = [sweattrails](std::shared_ptr<MonthSelector> const &, Month const &month) {
        show_month(sweattrails, month, sweattrails->last_activity);
    };
    auto const up = [sweattrails](std::shared_ptr<MonthSelector> const &list) {
        list->hide();
        show_years(sweattrails, list->year);
    };
    // The activity on display, as the top bar's trail names it, so that
    // the year crumb selects the month the trail shows.
    auto const  on_display = activity_on_display(sweattrails);
    auto const  shown = on_display ? std::optional { on_display->month } : std::nullopt;
    auto const &months = Widget::make<MonthSelector>(month_selected, up, *counts, year, shown);
    months->show();
    if (auto const month = select ? select : month_to_select(*counts, year, shown); month) {
        months->select(*month);
    }
}

// Lists the month of `shown`, with it selected, or the latest month that
// lists any activities if it isn't in the store.
void list_month(pSweatTrails const &sweattrails, ActivityID const &shown)
{
    if (!sweattrails->modals.empty()) {
        // Not while any modal is open, as in cmd_quit. In particular, Ctrl-M
        // with the list already open shouldn't open another.
        return;
    }
    auto const months = sweattrails->storage.months_with_activities();
    if (!months) {
        message_box(std::format("The activities can't be listed: {}", months.error().to_string()));
        return;
    }
    if (months->empty()) {
        message_box("There are no activities yet");
        return;
    }
    auto month = shown.month;
    if (!std::ranges::binary_search(*months, shown.month)) {
        auto const latest = sweattrails->storage.listed_month(months->back(), -1, true);
        if (!latest || !*latest) {
            message_box("There are no activities yet");
            return;
        }
        month = (*latest)->id;
    }
    show_month(sweattrails, month, shown);
}

// Loads the activity on display again, after its FIT file changed, and
// says `done` on the status line, or that it can't be shown.
void show_again(pSweatTrails const &sweattrails, ActivityID const &id, std::string const &done)
{
    if (auto loaded = load_to_show(sweattrails->storage, id); loaded) {
        sweattrails->show_activity(*loaded);
        sweattrails->set_status(done);
    } else {
        sweattrails->set_status(std::format("{}, but {}", done, loaded.error()));
    }
    // The file's size changed: the totals read it again.
    sweattrails->update_summaries();
}

// Asks whether to fill the gaps of `displayed` with `fills`, which can
// be, and on Yes fills them and shows the activity again.
void ask_to_fill(pSweatTrails const &sweattrails, std::shared_ptr<DisplayedActivity> const &displayed, std::vector<FIT::FITFill> const &fills)
{
    auto fill = [displayed, fills](pSweatTrails const &st, QueryOption selection) {
        if (selection != QueryOption::QueryOptionYes) {
            return;
        }
        if (auto const filled = fill_gaps(displayed->activity, fills); !filled) {
            message_box(std::format("Couldn't fill the gaps: {}", filled.error()));
            return;
        }
        auto distance = 0.0;
        for (auto const &f : fills) {
            distance += f.distance;
        }
        show_again(st, displayed->activity.id,
            std::format("Filled {}: {:.1f} km", fills.size() == 1 ? std::string { "the gap" } : std::format("{} gaps", fills.size()), distance / 1000));
    };
    query_box(sweattrails, fill_question(fills, displayed->activity.recorded.front().timestamp), fill, QueryOptionYesNo);
}

// A FIT file dropped on the window, `paths`: fills the gaps of the
// activity on display that it covers. See specs/30-fill-gaps.md.
void cmd_fill_gaps(pSweatTrails const &sweattrails, JSONValue const &arguments)
{
    auto const paths = arguments.try_get_array<std::string>("paths").value_or(std::vector<std::string> { });
    auto const displayed = sweattrails->activity_display->activity;
    auto const showing = sweattrails->showing_activity() && sweattrails->modals.empty() && displayed != nullptr;
    if (auto const problem = drop_problem(paths, showing); problem) {
        message_box(*problem);
        return;
    }
    if (displayed->activity.leg) {
        message_box("Not on a single leg: press Tab to go to Whole.");
        return;
    }
    Activity other { sweattrails->storage, ActivityID::dummy(ActivityFile::Fit) };
    other.depth = LoadingDepth::Deep;
    auto const loaded = other.load_from_file(paths.front());
    if (!loaded || !*loaded) {
        message_box(std::format("{} isn't a FIT file of an activity that SweatTrails can read{}", paths.front(),
            loaded ? std::string { "." } : std::format(": {}", loaded.error().to_string())));
        return;
    }
    auto const &activity = displayed->activity;
    auto const  gaps = find_gaps(activity.recorded);
    if (gaps.empty()) {
        message_box("This activity has no gaps to fill.");
        return;
    }
    auto const fills = plan_fills(activity.recorded, gaps, other.recorded);
    if (fills.empty()) {
        message_box("This activity wasn't where you were when the watch stopped.");
        return;
    }
    if (auto const can = check_fills(activity, fills); !can) {
        message_box(std::format("This activity can't be filled: {}.", can.error()));
        return;
    }
    ask_to_fill(sweattrails, displayed, fills);
}

// Ctrl+Alt+F: fills the gaps of the activity on display with the track its
// Wahoo logged while it was paused. See specs/65-fill-from-paused-track.md.
void cmd_fill_from_paused(pSweatTrails const &sweattrails, JSONValue const &)
{
    auto const displayed = whole_for_keys(sweattrails);
    if (!displayed) {
        return;
    }
    auto const &activity = displayed->activity;
    auto const  fills = plan_paused_fills(activity.recorded, activity.paused);
    if (!fills) {
        message_box(fills.error());
        return;
    }
    if (auto const can = check_fills(activity, *fills); !can) {
        message_box(std::format("This activity can't be filled: {}.", can.error()));
        return;
    }
    ask_to_fill(sweattrails, displayed, *fills);
}

// Ctrl+Shift+F: the activity as the watch recorded it, without the fills.
void cmd_remove_fills(pSweatTrails const &sweattrails, JSONValue const &)
{
    auto const displayed = whole_for_keys(sweattrails);
    if (!displayed) {
        return;
    }
    if (std::error_code ec { }; !std::filesystem::exists(original_path(displayed->activity), ec)) {
        message_box("This activity has no fills to remove.");
        return;
    }
    auto put_back = [displayed](pSweatTrails const &st, QueryOption selection) {
        if (selection != QueryOption::QueryOptionYes) {
            return;
        }
        if (auto const removed = remove_fills(displayed->activity); !removed) {
            message_box(removed.error());
            return;
        }
        show_again(st, displayed->activity.id, "The fills are removed");
    };
    query_box(sweattrails, "Put back the activity as the watch recorded it?", put_back, QueryOptionYesNo);
}

// Tab and Shift+Tab: the next (`step` +1) or previous (-1) recording of
// `displayed`, the activity on display, the main one first, wrapping
// around. One that doesn't load is passed over, and named, as Left and
// Right do. The activity info popup runs it too, under its modal.
void show_recording_next_to(pSweatTrails const &sweattrails, std::shared_ptr<DisplayedActivity> const &displayed, int step)
{
    // A multisport activity's recordings grouped before it loaded as one
    // aren't stepped through: Tab steps through its legs.
    if (!displayed || sweattrails->activity_display->multisport) {
        return;
    }
    auto const &id = displayed->activity.id;
    auto const  order = recordings_in_order(sweattrails->storage, id);
    auto const  here = std::ranges::find(order, id);
    if (order.size() < 2 || here == order.end()) {
        return;
    }
    auto const               count = static_cast<int>(order.size());
    auto                     ix = static_cast<int>(here - order.begin());
    std::vector<std::string> skipped;
    for (auto tries = 1; tries < count; ++tries) {
        ix = (ix + step + count) % count;
        if (auto loaded = load_to_show(sweattrails->storage, order[static_cast<size_t>(ix)]); loaded) {
            sweattrails->show_recording(*loaded);
            break;
        } else {
            skipped.push_back(loaded.error());
        }
    }
    if (!skipped.empty()) {
        message_box(join(skipped, "\n"));
    }
}

// Ctrl+K: compares the recording on display with another, the main one,
// on every activity of several recordings, until Ctrl+K again.
void cmd_compare_recordings(pSweatTrails const &sweattrails, JSONValue const &)
{
    auto const displayed = activity_for_keys(sweattrails);
    if (!displayed) {
        return;
    }
    if (sweattrails->comparing) {
        sweattrails->comparing = false;
        sweattrails->activity_display->compare_with(std::nullopt);
        return;
    }
    if (displayed->activity.recordings < 2 || sweattrails->activity_display->multisport) {
        message_box("This activity has one recording.");
        return;
    }
    sweattrails->comparing = true;
    sweattrails->compare_if_on();
}

// Tab and Shift+Tab: a multisport activity's next or previous tab, or
// else its next or previous recording.
void step_tab_or_recording(pSweatTrails const &sweattrails, int step)
{
    auto const displayed = activity_for_keys(sweattrails);
    if (displayed && sweattrails->activity_display->multisport) {
        sweattrails->activity_display->step_tab(step);
        return;
    }
    show_recording_next_to(sweattrails, displayed, step);
}

void cmd_next_recording(pSweatTrails const &sweattrails, JSONValue const &)
{
    step_tab_or_recording(sweattrails, 1);
}

void cmd_previous_recording(pSweatTrails const &sweattrails, JSONValue const &)
{
    step_tab_or_recording(sweattrails, -1);
}

// Cmd+I: the activity on display's file, device and sensors, in a popup
// (specs/48-device-info.md). The popup follows Tab and Shift+Tab to the
// other recordings.
void cmd_activity_info(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (!activity_for_keys(sweattrails)) {
        return;
    }
    sweattrails->read_gear_file();
    auto describe_shown = [sweattrails]() -> std::optional<ActivityInfo> {
        auto const displayed = sweattrails->activity_display->activity;
        if (!displayed) {
            return { };
        }
        return describe(displayed->activity, sweattrails->storage.data_dir, sweattrails->gear.value_or(GearList { }));
    };
    auto switch_recording = [sweattrails](int step) {
        show_recording_next_to(sweattrails, sweattrails->activity_display->activity, step);
    };
    auto reveal = [sweattrails](fs::path const &file) {
        if (auto const revealed = reveal_file(file); !revealed) {
            sweattrails->set_status(std::format("Couldn't show the file: {}", revealed.error().to_string()));
        }
    };
    auto const copy = [](std::string const &text) { SetClipboardText(text.c_str()); };
    // The picker opens over the box, which shows the pick once it's saved.
    // The box is made after its callback: the callback finds it here.
    auto made = std::make_shared<std::weak_ptr<ActivityInfoBox>>();
    auto gear = [sweattrails, made]() {
        auto const displayed = sweattrails->activity_display->activity;
        if (!displayed) {
            return;
        }
        pick_gear(sweattrails, displayed, [made]() {
            if (auto const shown = made->lock(); shown) {
                shown->refresh();
                shown->resize();
            }
        });
    };
    auto const box = Widget::make<ActivityInfoBox>(describe_shown, switch_recording, reveal, copy, gear);
    *made = box;
    box->show();
}

// http_fetch(), giving up when `stop` is requested, so that quitting
// doesn't wait for the answer.
HttpFetch stoppable_fetch(std::stop_token const &stop)
{
    return [stop](HttpRequest request) {
        request.stop = stop;
        return http_fetch(request);
    };
}

// Asks Open-Meteo for the weather on the weather's thread, or, while it
// asks for another, once it's done.
void get_weather(pSweatTrails const &sweattrails, WeatherRequest request)
{
    if (sweattrails->getting_weather) {
        sweattrails->weather_next = std::move(request);
        return;
    }
    sweattrails->getting_weather = true;
    sweattrails->weather_thread = std::jthread {
        [request = std::move(request)](std::stop_token const &stop) {
            auto weather = fetch_weather(stoppable_fetch(stop), request.points);
            // The app is quitting, and may be gone already.
            if (stop.stop_requested()) {
                return;
            }
            WeatherArrived arrived { .request = request };
            if (weather) {
                arrived.weather = std::move(*weather);
            } else {
                arrived.error = weather.error().description;
            }
            SweatTrails::the()->notify<NotificationType::WeatherArrived>(std::move(arrived));
        }
    };
}

// What the status line says while Claude is asked.
constexpr char const AskingClaude[] = "Asking Claude…";

// Claude's settings, with a key or with `ant`, or none after saying how
// to set it up for `what`. `ant` is only looked for without a key.
std::optional<ClaudeSettings> claude_or_message(pSweatTrails const &sweattrails, std::string_view what)
{
    auto const *variable = std::getenv(AnthropicKeyVariable);
    auto        settings = claude_settings(sweattrails->settings, variable ? std::optional<std::string_view> { variable } : std::nullopt);
    if (!settings.api_key.empty()) {
        return settings;
    }
    auto ant = find_ant();
    if (!ant) {
        message_box(no_login_message(what, { }));
        return { };
    }
    settings.ant = std::move(*ant);
    return settings;
}

// `ant` for a token, which it may have to refresh.
std::expected<ProgramOutput, LibCError> run_ant(std::vector<std::string> const &command)
{
    return run_program(command, AntTimeLimit);
}

// The activities the search asked finds in the summaries there are, in a
// list, or a message that there are none.
void show_search_results(pSweatTrails const &sweattrails, LastAsk &asked)
{
    auto const &search = asked.search;
    // The asking thread read the tracks for a search through a place. Not
    // when the summaries have changed since: then they're read here.
    if (search.passes && !asked.tracks) {
        asked.tracks = read_tracks(tracks_path(sweattrails->storage));
    }
    auto const hits = run_search(sweattrails->summaries, search, asked.tracks.value_or(ActivityTracks { }));
    // While the summaries are read, the tracks are built too.
    auto const incomplete = sweattrails->reading_summaries;
    if (hits.empty()) {
        message_box(no_matches_message(search, incomplete));
        return;
    }
    auto const show = [sweattrails](ActivityID const &id) {
        if (auto const activity = load_to_show(sweattrails->storage, id); activity) {
            sweattrails->show_activity(*activity);
        } else {
            message_box(activity.error());
        }
    };
    Widget::make<SearchResults>(results_prompt(search, hits.size(), incomplete), hits, show)->show();
}

// Sends `question` to Claude on the asking thread, or, while another is
// on its way, once that's answered.
void ask_for_activities(pSweatTrails const &sweattrails, std::string const &question)
{
    auto const settings = claude_or_message(sweattrails, AskingForActivities);
    if (!settings) {
        return;
    }
    if (sweattrails->asking) {
        sweattrails->ask_next = question;
        return;
    }
    sweattrails->asking = true;
    sweattrails->set_status(AskingClaude);
    SearchQuestion asked {
        .question = question,
        .today = local_today(),
        .sports = summary_sports(sweattrails->summaries),
        .hotspots = settings->send_hotspots ? hotspots(sweattrails->summaries) : std::vector<Hotspot> { },
    };
    sweattrails->ask_thread = std::jthread {
        [settings = *settings, asked = std::move(asked), tracks_file = tracks_path(sweattrails->storage)](std::stop_token const &stop) {
            auto result = ask_claude(stoppable_fetch(stop), run_ant, settings, asked);
            // The app is quitting, and may be gone already.
            if (stop.stop_requested()) {
                return;
            }
            // Here, not on the UI thread: it takes a few hundred
            // milliseconds in a debug build.
            std::optional<ActivityTracks> tracks;
            if (result && result->passes) {
                tracks = read_tracks(tracks_file);
            }
            SweatTrails::the()->notify<NotificationType::ClaudeAnswered>(ClaudeAnswered { .question = asked.question, .result = std::move(result), .tracks = std::move(tracks) });
        }
    };
}

// The prompt, with `question` in it, selected. Enter on the last question,
// unchanged, shows its results again without asking Claude.
void open_ask_prompt(pSweatTrails const &sweattrails, std::string const &question)
{
    auto const ask = [](pSweatTrails const &st, std::string const &text) {
        auto const asked = std::string { strip(text) };
        if (asked.empty()) {
            return;
        }
        if (st->last_ask && st->last_ask->question == asked) {
            show_search_results(st, *st->last_ask);
            return;
        }
        ask_for_activities(st, asked);
    };
    input_box(sweattrails, "Ask for activities", ask, question, nullptr, InputText::Selected);
}

// Ctrl+F: asks for activities in plain words (specs/72-ask-for-activities.md).
// Not while a modal is open, as Ctrl+M.
void cmd_ask_activities(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (!sweattrails->modals.empty() || !claude_or_message(sweattrails, AskingForActivities)) {
        return;
    }
    open_ask_prompt(sweattrails, sweattrails->last_ask ? sweattrails->last_ask->question : std::string { });
}

// What the status line says while Claude makes a plan.
constexpr char const AskingForPlan[] = "Asking Claude for a plan…";

// PLAN.md, as the user wrote it; none if it isn't there.
std::optional<std::string> read_plan_md(fs::path const &path)
{
    auto text = read_file_by_name(path.string());
    if (!text) {
        return { };
    }
    return std::move(*text);
}

void request_plan(pSweatTrails const &sweattrails, std::chrono::year_month_day monday);

// The plan's box on the week of `monday`, or, if it's open, that week in
// it.
std::shared_ptr<PlanBox> open_plan_box(pSweatTrails const &sweattrails, std::chrono::year_month_day monday)
{
    if (auto box = sweattrails->plan_box.lock(); box && box->status == ModalStatus::Active) {
        box->show_week(monday);
        box->resize();
        return box;
    }
    auto const      plan_md = plan_md_path(sweattrails->user_config_dir);
    std::error_code error;
    auto const      missing = fs::exists(plan_md, error) ? std::nullopt : std::optional { plan_md };
    auto const      ask = [](std::chrono::year_month_day week) { request_plan(SweatTrails::the(), week); };
    auto            box = std::make_shared<PlanBox>(plans_dir(sweattrails->user_config_dir), local_today(), missing, ask);
    box->show_week(monday);
    box->asking = sweattrails->planning;
    box->show();
    sweattrails->plan_box = box;
    return box;
}

// Asks Claude for the plan of the week of `monday`, on the plan's thread.
// Claude gets the plan there was only for this week, whose days gone it
// keeps: next week's is made afresh.
void request_plan(pSweatTrails const &sweattrails, std::chrono::year_month_day monday)
{
    if (sweattrails->planning) {
        sweattrails->set_status(AskingForPlan);
        return;
    }
    auto const settings = claude_or_message(sweattrails, WeeklyPlanNeeds);
    if (!settings) {
        return;
    }
    auto const   day = local_today();
    auto const  &config = sweattrails->user_config_dir;
    PlanQuestion question {
        .today = day,
        .monday = monday,
        .plan_md = read_plan_md(plan_md_path(config)),
        .snapshot = training_snapshot(sweattrails->summaries, sweattrails->storage.thresholds, day),
        .old_plan = (monday == monday_of(day)) ? read_plan(plans_dir(config), monday) : std::nullopt,
    };
    sweattrails->planning = true;
    sweattrails->set_status(AskingForPlan);
    if (auto const box = sweattrails->plan_box.lock(); box) {
        box->asking = true;
        // It says less while asking.
        if (box->status == ModalStatus::Active) {
            box->resize();
        }
    }
    sweattrails->plan_thread = std::jthread {
        [settings = *settings, question = std::move(question)](std::stop_token const &stop) {
            auto result = ask_for_plan(stoppable_fetch(stop), run_ant, settings, question);
            // The app is quitting, and may be gone already.
            if (stop.stop_requested()) {
                return;
            }
            SweatTrails::the()->notify<NotificationType::PlanAnswered>(PlanAnswered { .monday = question.monday, .asked_on = question.today, .old_plan = question.old_plan, .result = std::move(result) });
        }
    };
}

// Ctrl+P: this week's plan, from its file, or else from Claude
// (specs/77-weekly-plan.md). Not while a modal is open, as Ctrl+F.
void cmd_weekly_plan(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (!sweattrails->modals.empty()) {
        return;
    }
    auto const monday = monday_of(local_today());
    if (sweattrails->planning || read_plan(plans_dir(sweattrails->user_config_dir), monday)) {
        open_plan_box(sweattrails, monday);
        return;
    }
    request_plan(sweattrails, monday);
}

// Cmd+Shift+I: the weather at the start and the end of the activity on
// display, or of the leg on its tab (specs/59-weather.md).
void cmd_weather(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (!activity_for_keys(sweattrails)) {
        return;
    }
    auto const leg_index = [](Activity const &activity) {
        return activity.leg.transform([](LegShown const &shown) { return shown.index; });
    };
    auto describe_shown = [sweattrails, leg_index]() -> std::optional<WeatherBox::Shown> {
        auto const displayed = sweattrails->activity_display->activity;
        if (!displayed) {
            return { };
        }
        auto const &activity = displayed->activity;
        return WeatherBox::Shown {
            .points = weather_points(activity),
            .saved = activity.sidecar.empty() ? std::nullopt : sidecar_weather(activity.sidecar, leg_index(activity)),
            .utc_offset = activity.utc_offset,
            .leg = activity.leg ? activity.leg->name : std::string { },
        };
    };
    auto fetch = [sweattrails, leg_index](WeatherPoints const &points) {
        auto const displayed = sweattrails->activity_display->activity;
        if (!displayed) {
            return;
        }
        get_weather(sweattrails, WeatherRequest { .points = points, .sidecar = displayed->activity.sidecar, .leg = leg_index(displayed->activity) });
    };
    auto const box = Widget::make<WeatherBox>(describe_shown, fetch);
    sweattrails->weather_box = box;
    box->show();
}

// Ctrl+Shift+R: the activity on display's recordings as activities of
// their own. See specs/31-multiple-recordings.md.
void cmd_split_recordings(pSweatTrails const &sweattrails, JSONValue const &)
{
    auto const displayed = activity_for_keys(sweattrails);
    if (!displayed) {
        return;
    }
    auto const &activity = displayed->activity;
    if (activity.recordings < 2) {
        message_box("This activity has one recording.");
        return;
    }
    // From a recording, the group its main one heads.
    auto split = [request = RecordingsRequest { .id = activity.id, .fit = main_of(fit_path(activity)) }](pSweatTrails const &st, QueryOption selection) {
        if (selection == QueryOption::QueryOptionYes) {
            st->schedule<JobType::SplitRecordings>(request);
        }
    };
    query_box(sweattrails, std::format("Split the {} recordings into separate activities?", activity.recordings), split, QueryOptionYesNo);
}

// The palette's "Delete activity": the activity on display, or the
// recording on display of several, into deleted/, after asking. No is
// selected, so that Enter right after opening it does nothing. See
// specs/54-delete-activity.md.
void cmd_delete_activity(pSweatTrails const &sweattrails, JSONValue const &)
{
    auto const displayed = activity_for_keys(sweattrails);
    if (!displayed) {
        return;
    }
    auto const &activity = displayed->activity;
    auto        remove = [request = DeleteRequest { .id = activity.id, .fit = fit_path(activity), .done = deleted_status(activity) }](pSweatTrails const &st, QueryOption selection) {
        if (selection == QueryOption::QueryOptionYes) {
            st->schedule<JobType::DeleteActivity>(request);
        }
    };
    query_box(sweattrails, delete_question(activity), remove, QueryOptionYesNo, QueryOptionNo);
}

// The palette's "Upload to Strava": the recording on display, as it is in
// the store, with the activity's title and the description Strava had.
// See specs/66-strava-upload.md.
void cmd_upload_to_strava(pSweatTrails const &sweattrails, JSONValue const &)
{
    auto const displayed = activity_for_keys(sweattrails);
    if (!displayed) {
        return;
    }
    auto const &activity = displayed->activity;
    // Their Strava titles are per leg.
    if (activity.leg) {
        message_box("Not on a single leg: press Tab to go to Whole.");
        return;
    }
    if (activity.legs.size() > 1) {
        message_box("Uploading a multisport activity to Strava isn't supported yet.");
        return;
    }
    auto const client = strava_client(sweattrails->settings);
    if (auto const problem = strava_setup_problem(client); problem) {
        message_box(*problem);
        return;
    }
    auto const fit = fit_path(activity);
    auto const main = main_of(fit);
    auto const json_of = [](fs::path file) { return file.replace_extension(".json"); };
    // The main recording, and the others but the one on display.
    std::vector<fs::path> others;
    for (auto const &recording : recordings_of(main)) {
        others.push_back(json_of(recording));
    }
    others.push_back(json_of(main));
    std::erase(others, activity.sidecar);
    auto const strava = sidecar_titles(activity.sidecar).strava;
    // The activity's name is its start, which TitlesChanged goes by.
    i64 start { 0 };
    std::from_chars(activity.id.name.data(), activity.id.name.data() + activity.id.name.size(), start);
    sweattrails->schedule<JobType::UploadToStrava>(StravaUploadJob {
        .client = *client,
        .upload = UploadRequest {
            .fit = fit,
            .sidecar = activity.sidecar,
            .name = activity.title,
            .description = strava ? strava->description : std::nullopt,
            .others = std::move(others),
        },
        .start = start,
    });
}

// Ctrl+J: groups the activity on display with the activities that are
// recordings of the same one, those split before too, with it as the main
// one.
void cmd_group_recordings(pSweatTrails const &sweattrails, JSONValue const &)
{
    auto const displayed = activity_for_keys(sweattrails);
    if (!displayed) {
        return;
    }
    // It's never grouped (specs/56-multisport.md): not even with a
    // recording of one of its legs.
    if (sweattrails->activity_display->multisport) {
        message_box("This activity has one recording.");
        return;
    }
    auto const &activity = displayed->activity;
    auto const  fit = fit_path(activity);
    if (!activity.id.recording.empty()) {
        auto make = [request = RecordingsRequest { .id = activity.id, .fit = fit }](pSweatTrails const &st, QueryOption selection) {
            if (selection == QueryOption::QueryOptionYes) {
                st->schedule<JobType::GroupWithMain>(request);
            }
        };
        query_box(sweattrails, "Make this the main recording?", make, QueryOptionYesNo);
        return;
    }
    auto const others = recordings_to_group(sweattrails->storage, fit);
    if (!others) {
        message_box(std::format("Can't group this activity's recordings: {}", others.error().to_string()));
        return;
    }
    if (others->empty()) {
        message_box("This activity has no other recordings.");
        return;
    }
    auto group = [request = RecordingsRequest { .id = activity.id, .fit = fit }](pSweatTrails const &st, QueryOption selection) {
        if (selection == QueryOption::QueryOptionYes) {
            st->schedule<JobType::GroupWithMain>(request);
        }
    };
    // With all of them in its folder already, Yes only keeps it the main one.
    auto const folder = recordings_dir(fit);
    auto const count = static_cast<size_t>(std::ranges::count_if(*others, [&folder](RecordingInfo const &other) {
        return other.fit.parent_path() != folder;
    }));
    auto const question = count == 0
        ? std::format("Keep this as the main one of its {} recordings?", others->size() + 1)
        : std::format("Group {} other {} with this one as the main one?", count, count == 1 ? "recording" : "recordings");
    query_box(sweattrails, question, group, QueryOptionYesNo);
}

// If grouping moved the activity on display into a folder, its main
// recording is shown instead, on the activity screen even if it's behind
// the totals. If it's the main one, it's loaded again, as it has more
// recordings now.
// Loads `id`, as the activity on display, again, also behind the totals.
void load_again(pSweatTrails const &the, ActivityID const &id)
{
    auto loaded = load_to_show(the->storage, id);
    if (!loaded) {
        the->set_status(loaded.error());
    } else if (!the->showing_activity()) {
        the->last_activity = id;
        the->activity_display->set_activity(*loaded, route_for(the->storage, *loaded));
        the->compare_if_on();
    } else {
        the->show_activity(*loaded);
    }
}

void show_main_again(pSweatTrails const &the, std::vector<Grouped> const &groups)
{
    for (auto const &group : groups) {
        auto const moved = std::ranges::any_of(group.hidden, [&the](i64 start) {
            return the->last_activity.name == std::format("{}", start);
        });
        auto const id = activity_id_of(group.main);
        if (!id || !(moved || id->name == the->last_activity.name)) {
            continue;
        }
        load_again(the, *id);
        return;
    }
}

// At the activity on display.
void cmd_list_month(pSweatTrails const &sweattrails, JSONValue const &)
{
    list_month(sweattrails, sweattrails->last_activity);
}

// Ctrl+Y. Not while a modal is open, as Ctrl+M.
void cmd_list_years(pSweatTrails const &sweattrails, JSONValue const &)
{
    if (sweattrails->modals.empty()) {
        show_years(sweattrails, sweattrails->last_activity.month.year);
    }
}

// A click on the top bar's crumb `ix`, "Activities", the year or the month
// of the activity on display, lists what's in it. Not while a modal is
// open, as Ctrl+Y, although the bar can't be clicked then.
void open_crumb(pSweatTrails const &sweattrails, size_t ix)
{
    if (!sweattrails->modals.empty()) {
        return;
    }
    auto const shown = activity_on_display(sweattrails);
    switch (ix) {
    case 0:
        // Without an activity, year 0 isn't listed: the latest is selected.
        show_years(sweattrails, shown ? shown->month.year : 0);
        break;
    case 1:
        // With the month on display selected, as Enter on the year does.
        if (shown) {
            show_year(sweattrails, shown->month.year, std::nullopt);
        }
        break;
    case 2:
        if (shown) {
            list_month(sweattrails, *shown);
        }
        break;
    default:
        break;
    }
}

void cmd_message(pSweatTrails const &, JSONValue const &msg)
{
    message_box(msg.to_string());
}

void SweatTrails::notif_message(Notification::Payload const &data)
{
    message_box(std::get<std::string>(data));
}

void SweatTrails::notif_activity_list(Notification::Payload const &data)
{
    auto activities = std::get<Activities>(data);
    message_box(
        std::format("Got activities for {}-{}",
            static_cast<int>(activities.id.month),
            activities.id.year));
}

void SweatTrails::notif_activity(Notification::Payload const &data)
{
    SweatTrails::the()->show_activity(std::get<Activity>(data));
}

void SweatTrails::notif_importing_file(Notification::Payload const &data)
{
    auto const &file = std::get<ImportingFile>(data);
    SweatTrails::the()->set_status(file.file_name.empty()
            ? std::string { }
            : std::format("Importing {} of {}: {}", file.index + 1, file.count, file.file_name));
}

void SweatTrails::notif_downloading(Notification::Payload const &data)
{
    auto const &download = std::get<Downloading>(data);
    SweatTrails::the()->set_status(download_status(download.step, download.source, download.index, download.count, download.until));
}

void SweatTrails::notif_download_done(Notification::Payload const &data)
{
    auto const &report = std::get<DownloadReport>(data);
    auto const  the = SweatTrails::the();
    the->downloading = false;
    // A limit at startup stays until something else is put there.
    the->set_status(report.status);
    // A running chain has read the store before these titles: it looks
    // again when it's done. One waiting for Strava's limit reads the store
    // when it goes on; started now, it would spend a request of the ones
    // left for the user before it knew.
    if (report.describe && the->describing) {
        the->describe_again = true;
    } else if (report.describe && !the->describe_at) {
        the->describe_from_strava();
    }
    // Not while a login is waiting for the browser already.
    if (!report.ask_login.empty() && the->logging_in.empty()) {
        auto const task = (report.ask_login == "Strava") ? "st-strava-login" : "st-wahoo-login";
        auto const log_in = [task, arguments = report.login_arguments](pSweatTrails const &sweattrails, QueryOption selection) {
            if (selection == QueryOption::QueryOptionYes) {
                sweattrails->bus.submit(task, arguments);
            }
        };
        query_box(the, std::format("{} Log in to {} now?", report.text, report.ask_login), log_in, QueryOptionYesNo);
        return;
    }
    if (!report.text.empty()) {
        message_box(report.text);
    }
}

void SweatTrails::notif_login_ended(Notification::Payload const &data)
{
    auto const &ended = std::get<LoginEnded>(data);
    auto const  the = SweatTrails::the();
    the->logging_in.clear();
    the->set_status("");
    // The download its DownloadDone ends: until then, Ctrl+G mustn't start
    // another.
    if (ended.downloading) {
        the->downloading = true;
    }
    if (!ended.message.empty()) {
        message_box(ended.message);
    }
}

void SweatTrails::notif_titles_changed(Notification::Payload const &data)
{
    auto const &changed = std::get<TitlesChanged>(data);
    // So that asking for activities finds the new names.
    SweatTrails::the()->update_summaries();
    auto const displayed = SweatTrails::the()->activity_display->activity;
    if (!displayed) {
        return;
    }
    auto &activity = displayed->activity;
    if (std::ranges::any_of(changed.starts, [&activity](i64 start) { return activity.id.name == std::to_string(start); })) {
        activity.read_names();
        // A multisport activity's legs, shown or not.
        if (auto &whole = SweatTrails::the()->activity_display->multisport; whole) {
            whole->read_names();
        }
        // A new description can change the data panel's height.
        SweatTrails::the()->activity_display->resize();
    }
}

// Each of the maps that download tiles takes its own: the app's, the
// overlay preview's, and a render's.
void SweatTrails::notif_map_tile(Notification::Payload const &data)
{
    auto const  the = SweatTrails::the();
    auto const &tile = std::get<MapTile>(data);
    the->activity_display->map->add_tile(tile);
    the->activity_display->preview->tiles.add_tile(tile);
    if (the->overlay_render) {
        the->overlay_render->tiles().add_tile(tile);
    }
}

void SweatTrails::notif_map_tiles_done(Notification::Payload const &data)
{
    auto const  the = SweatTrails::the();
    auto const &done = std::get<MapTilesDone>(data);
    the->activity_display->map->tiles_done(done);
    the->activity_display->preview->tiles.tiles_done(done);
    if (the->overlay_render) {
        the->overlay_render->tiles().tiles_done(done);
    }
}

// A world that failed stays on OpenStreetMap: there's nothing the user can
// do about it, so it's only logged.
void SweatTrails::notif_zwift_world_ready(Notification::Payload const &data)
{
    auto const  the = SweatTrails::the();
    auto const &ready = std::get<ZwiftWorldReady>(data);
    the->zwift_preparing.erase(ready.cache_name);
    if (!ready.map) {
        warning(ST, "No Zwift map for {}: {}", ready.cache_name, ready.error);
        the->zwift_failed.insert(ready.cache_name);
        return;
    }
    the->activity_display->map->world_ready(ready);
}

void SweatTrails::prepare_zwift_world(ZwiftWorld const &world)
{
    auto const name = world.cache_name();
    if (zwift_preparing.contains(name) || zwift_failed.contains(name)) {
        return;
    }
    zwift_preparing.insert(name);
    schedule<JobType::PrepareZwiftWorld>(world);
}

void SweatTrails::update_summaries()
{
    // The once over for recordings updates them when it's done.
    if (grouping_recordings) {
        return;
    }
    std::lock_guard lock { summaries_mutex };
    if (updating_summaries) {
        summaries_again = true;
        return;
    }
    updating_summaries = true;
    schedule<JobType::UpdateSummaries>(SummaryProgress { });
}

bool SweatTrails::showing_summaries() const
{
    return !widget_stack->widgets.empty() && widget_stack->widgets.front() == summaries_screen;
}

void SweatTrails::show_summaries(bool on)
{
    if (on) {
        widget_stack->activate<SummariesScreen>();
    } else {
        widget_stack->activate<ActivityDisplay>();
    }
}

bool SweatTrails::showing_gear() const
{
    return !widget_stack->widgets.empty() && widget_stack->widgets.front() == gear_screen;
}

void SweatTrails::show_gear(bool on)
{
    if (on) {
        widget_stack->activate<GearScreen>();
    } else {
        widget_stack->activate<ActivityDisplay>();
    }
}

bool SweatTrails::showing_activity() const
{
    return !showing_summaries() && !showing_gear();
}

void SweatTrails::notif_gear_picks_read(Notification::Payload const &data)
{
    SweatTrails::the()->gear_screen->set_picks(std::get<GearPicksRead>(data).picks);
}

void SweatTrails::notif_backing_up(Notification::Payload const &data)
{
    auto const &backing_up = std::get<BackingUp>(data);
    SweatTrails::the()->set_status(std::format("Backing up to {}: {} of {} files", backing_up.name,
        integer_to_string(backing_up.done, 10, ','), integer_to_string(backing_up.total, 10, ',')));
}

void SweatTrails::notif_backup_done(Notification::Payload const &data)
{
    auto const &done = std::get<BackupDone>(data);
    auto const  the = SweatTrails::the();
    the->backing_up = false;
    auto const problems = backup_problems(done.reports);
    auto       reports = done.reports;
    if (done.automatic) {
        if (problems == the->backup_problems_said) {
            std::erase_if(reports, [](DestinationReport const &report) { return !report.error.empty(); });
        }
        the->backup_problems_said = problems;
    }
    if (auto const summary = backup_summary(reports); !summary.empty()) {
        the->set_status(summary);
    }
    if (!done.automatic && !problems.empty()) {
        message_box(problems);
    }
}

// Claude's answer: a search, whose results are listed, or why there's
// none. Asked again meanwhile, the newer question is asked instead.
void SweatTrails::notif_claude_answered(Notification::Payload const &data)
{
    auto const &answered = std::get<ClaudeAnswered>(data);
    auto const  the = SweatTrails::the();
    the->asking = false;
    // Before asking the next question: without a login, it isn't asked, and
    // the status line would keep saying it's asking.
    if (the->status->message == AskingClaude) {
        the->set_status("");
    }
    if (the->ask_next) {
        auto const next = std::move(*the->ask_next);
        the->ask_next.reset();
        ask_for_activities(the, next);
        return;
    }
    if (!answered.result) {
        auto const &error = answered.result.error();
        if (error.kind == AskError::Kind::Unreadable) {
            message_box("Claude's answer couldn't be read");
            return;
        }
        if (error.kind == AskError::Kind::NotLoggedIn) {
            message_box(no_login_message(AskingForActivities, error.message));
            return;
        }
        // Closing it opens the prompt again, to try again.
        auto const again = [question = answered.question](pSweatTrails const &st, QueryOption) {
            open_ask_prompt(st, question);
        };
        query_box(the, std::format("Claude couldn't be reached: {}", error.message), again, QueryOptionOK);
        return;
    }
    auto const &search = *answered.result;
    if (!search.has_conditions()) {
        message_box(not_a_search_message(search));
        return;
    }
    the->last_ask = LastAsk { .question = answered.question, .search = search, .tracks = answered.tracks };
    show_search_results(the, *the->last_ask);
}

void SweatTrails::notif_summaries_updated(Notification::Payload const &data)
{
    auto const &updated = std::get<SummariesUpdated>(data);
    auto const  the = SweatTrails::the();
    the->summaries = updated.summaries;
    // The tracks went with the summaries: the last question's are read
    // again when it's asked again.
    if (the->last_ask) {
        the->last_ask->tracks.reset();
    }
    the->summaries_screen->set_summaries(updated.summaries);
    // Working out the gear's totals goes over every activity: not while
    // the screen is closed, as it's given the summaries when it opens.
    if (the->showing_gear()) {
        the->gear_screen->set_summaries(updated.summaries);
    }
    // Whatever adds or removes activities updates the summaries, so this
    // keeps the status bar's summary of the store up to date.
    the->status->idle = store_summary(the->summaries);
    if (!updated.error.empty()) {
        the->reading_summaries = false;
        the->set_status(updated.error);
    } else if (updated.done < updated.total) {
        the->reading_summaries = true;
        the->set_status(std::format("Reading activities for the totals: {} of {}", updated.done, updated.total));
    } else if (the->reading_summaries) {
        the->reading_summaries = false;
        the->set_status("");
    }
}

void SweatTrails::notif_recordings_grouped(Notification::Payload const &data)
{
    auto const &grouped = std::get<RecordingsGrouped>(data);
    auto const  the = SweatTrails::the();
    show_main_again(the, grouped.groups);
    if (!grouped.once_over) {
        return;
    }
    if (!grouped.error.empty()) {
        the->set_status(grouped.error);
    } else if (grouped.done < grouped.total) {
        the->set_status(std::format("Looking for activities recorded more than once: {} of {} months", grouped.done, grouped.total));
    } else if (grouped.grouped > 0) {
        the->set_status(std::format("Grouped {} {} recorded more than once", grouped.grouped, grouped.grouped == 1 ? "activity" : "activities"));
    } else {
        the->set_status("");
    }
}

// At startup, after the inbox: an empty store, with a source that brings
// in activities, is offered its history; else the quiet download of the
// last days runs, as at every start.
void SweatTrails::notif_store_checked(Notification::Payload const &data)
{
    auto const the = SweatTrails::the();
    auto const empty = std::get<StoreChecked>(data).empty;
    if (empty && downloads_activities(the->settings, garmin_key().has_value())) {
        offer_download_periods(the, "There are no activities yet. Download from…");
        return;
    }
    if (empty) {
        message_box("No activities found");
    }
    auto quiet = JSONValue::object();
    quiet["quiet"] = JSONValue { true };
    the->bus.submit("st-download", quiet);
}

void SweatTrails::notif_recordings_changed(Notification::Payload const &data)
{
    auto const &changed = std::get<RecordingsChanged>(data);
    if (!changed.error.empty()) {
        message_box(changed.error);
    }
    show_again(SweatTrails::the(), changed.id, changed.done);
}

void SweatTrails::notif_activity_deleted(Notification::Payload const &data)
{
    auto const &deleted = std::get<ActivityDeleted>(data);
    auto const  the = SweatTrails::the();
    if (!deleted.error.empty()) {
        message_box(deleted.error);
    }
    if (deleted.show) {
        show_again(the, *deleted.show, deleted.done);
        return;
    }
    // The store is empty now.
    the->last_activity = { };
    the->activity_display->clear_activity();
    the->set_status(deleted.done);
    the->update_summaries();
}

void SweatTrails::notif_uploading(Notification::Payload const &data)
{
    auto const &uploading = std::get<Uploading>(data);
    SweatTrails::the()->set_status(uploading.waited.count() == 0
            ? std::string { "Uploading to Strava…" }
            : std::format("Waiting for Strava to process the upload: {}", uploading.waited));
}

// Says how the upload went, and offers to open the activity Strava still
// has, to delete it, or to log in again.
void SweatTrails::notif_uploaded_to_strava(Notification::Payload const &data)
{
    auto const &report = std::get<UploadReport>(data);
    auto const  the = SweatTrails::the();
    the->set_status("");
    if (report.open) {
        auto const open = [url = std::format("{}/activities/{}", StravaBaseUrl, *report.open)](pSweatTrails const &, QueryOption selection) {
            if (selection != QueryOption::QueryOptionYes) {
                return;
            }
            if (auto const opened = open_browser(url); !opened) {
                message_box(std::format("Couldn't open {}: {}", url, opened.error().to_string()));
            }
        };
        query_box(the, report.asked(), open, QueryOptionYesNo);
        return;
    }
    // Not while a login is waiting for the browser already: then the text
    // goes without the question.
    if (report.log_in && the->logging_in.empty()) {
        auto const log_in = [](pSweatTrails const &sweattrails, QueryOption selection) {
            if (selection == QueryOption::QueryOptionYes) {
                sweattrails->bus.submit("st-strava-login", JSONValue::object());
            }
        };
        query_box(the, report.asked(), log_in, QueryOptionYesNo);
        return;
    }
    message_box(report.text);
}

// Claude's plan: saved, and shown in the plan's box, which opens if it
// was closed. Or why there's none.
void SweatTrails::notif_plan_answered(Notification::Payload const &data)
{
    auto const &answered = std::get<PlanAnswered>(data);
    auto const  the = SweatTrails::the();
    the->planning = false;
    if (the->status->message == AskingForPlan) {
        the->set_status("");
    }
    auto box = the->plan_box.lock();
    if (box) {
        box->asking = false;
    }
    if (!answered.result) {
        auto const &error = answered.result.error();
        switch (error.kind) {
        case AskError::Kind::Unreadable:
            message_box("Claude's plan couldn't be read");
            break;
        case AskError::Kind::NotLoggedIn:
            message_box(no_login_message(WeeklyPlanNeeds, error.message));
            break;
        case AskError::Kind::Unreachable:
            message_box(std::format("Claude couldn't be reached: {}", error.message));
            break;
        }
        if (box && box->status == ModalStatus::Active) {
            box->resize();
        }
        return;
    }
    // The days gone when Claude was asked, which planned from then on: an
    // answer after midnight would otherwise lose a day.
    auto const plan = merge_plan(answered.old_plan, *answered.result, answered.asked_on);
    if (auto const written = write_plan(plans_dir(the->user_config_dir), plan); !written) {
        message_box(std::format("The plan couldn't be saved: {}", written.error().to_string()));
    }
    if (!box || box->status != ModalStatus::Active) {
        box = open_plan_box(the, plan.monday);
    } else if (box->monday != plan.monday) {
        the->set_status(plan_ready_line(plan.monday));
    }
    box->plan_arrived(plan);
}

// Keeps the weather in the sidecar, whether the box is still open or not,
// and shows it if it is. Nothing is kept for an error, so that the box
// asks again next time.
void SweatTrails::notif_weather_arrived(Notification::Payload const &data)
{
    auto const &arrived = std::get<WeatherArrived>(data);
    auto const  the = SweatTrails::the();
    the->getting_weather = false;
    if (arrived.weather && !arrived.request.sidecar.empty()) {
        if (auto const saved = save_sidecar_weather(arrived.request.sidecar, *arrived.weather, arrived.request.leg); !saved) {
            warning(ST, "Couldn't keep the weather in `{}`: {}", arrived.request.sidecar.string(), saved.error().to_string());
        }
    }
    if (auto const box = the->weather_box.lock(); box) {
        std::expected<ActivityWeather, std::string> result = std::unexpected(arrived.error);
        if (arrived.weather) {
            result = *arrived.weather;
        }
        box->weather_arrived(arrived.request.points, result);
    }
    if (auto next = next_weather_request(std::exchange(the->weather_next, std::nullopt), arrived.request); next) {
        get_weather(the, std::move(*next));
    }
}

void SweatTrails::notif_describing(Notification::Payload const &data)
{
    auto const the = SweatTrails::the();
    // A download says how far it is itself.
    if (!the->downloading) {
        the->set_status(describing_status(std::get<Describing>(data).to_go));
    }
}

void SweatTrails::notif_describing_paused(Notification::Payload const &data)
{
    auto const &paused = std::get<DescribingPaused>(data);
    auto const  the = SweatTrails::the();
    the->describing = false;
    if (!the->downloading) {
        the->set_status("");
    }
    the->describe_at = paused.resume_at;
    // Done with what it read, and a titles run brought more since: those
    // too, now. At a limit, the next batch reads the store anyway.
    if (the->describe_again && !paused.resume_at) {
        the->describe_from_strava();
    }
    the->describe_again = false;
}

// The stub on display is loaded again as its recording, which may have
// another start.
void SweatTrails::notif_stubs_replaced(Notification::Payload const &data)
{
    auto const &replaced = std::get<StubsReplaced>(data);
    auto const  the = SweatTrails::the();
    for (auto const &[stub_start, start] : replaced.moved) {
        if (the->last_activity.name != std::format("{}", stub_start)) {
            continue;
        }
        if (auto const id = activity_id_of(fs::path { the->storage.sidecar_of(start) }.replace_extension(".fit")); id) {
            load_again(the, *id);
        }
        return;
    }
}

void SweatTrails::notif_importing_descriptions(Notification::Payload const &data)
{
    auto const &importing = std::get<ImportingDescriptions>(data);
    auto const  the = SweatTrails::the();
    if (importing.done) {
        the->set_status("");
        message_box(*importing.done);
    } else if (importing.count == 0) {
        the->set_status("Importing Strava's descriptions…");
    } else {
        switch (importing.step) {
        case ImportStep::Descriptions:
            the->set_status(std::format("Importing Strava's descriptions: {} of {}", importing.index, importing.count));
            break;
        case ImportStep::Stubs:
            the->set_status(std::format("Replacing activities with Strava's files: {} of {}", importing.index, importing.count));
            break;
        case ImportStep::Activities:
            the->set_status(std::format("Adding Strava's activities: {} of {}", importing.index, importing.count));
            break;
        }
    }
}

// A CSV file is Strava's export; anything else fills gaps.
void SweatTrails::files_dropped(std::vector<std::string> const &paths)
{
    auto arguments = JSONValue::object();
    auto list = JSONValue::array();
    for (auto const &path : paths) {
        list.append(JSONValue { path });
    }
    arguments.set("paths", list);
    bus.submit(!paths.empty() && is_csv_file(paths.front()) ? "st-strava-export" : "st-fill-gaps", arguments);
}

void SweatTrails::selection_menu(Vector2 at)
{
    auto const activity = activity_display->activity;
    if (!activity) {
        return;
    }
    // The record right-clicked, which the graph has just marked.
    auto const from = activity->mark;
    auto       arguments = JSONValue::object();
    if (from) {
        arguments.set("from", JSONValue { static_cast<int>(*from) });
    }
    std::vector<MenuItem> items;
    for (auto const &extension : Extensions) {
        items.push_back(MenuItem {
            .title = std::string { extension.menu_item },
            .enabled = activity->can_extend(extension.boundary, extension.direction, from),
            .action = [this, task = extension.task, arguments]() { bus.submit(task, arguments); },
        });
    }
    items.push_back(MenuItem {
        .title = "Zoom to selection",
        .enabled = activity->can_zoom_in(),
        .action = [this]() { bus.submit("st-graph-zoom-in", JSONValue { }); },
    });
    items.push_back(MenuItem {
        .title = "Zoom out",
        .enabled = activity->can_zoom_out(),
        .action = [this]() { bus.submit("st-graph-zoom-out", JSONValue { }); },
    });
    popup_menu(at, std::move(items));
}

void SweatTrails::show_activity(Activity const &activity)
{
    trace(ST, "Showing activity {}", activity.id);
    last_activity = activity.id;
    auto display = widget_stack->activate<ActivityDisplay>();
    assert(display != nullptr);
    auto const before = display->activity;
    display->set_activity(activity, route_for(storage, activity));
    compare_if_on(before);
}

void SweatTrails::show_recording(Activity const &recording)
{
    trace(ST, "Showing recording {} of activity {}", recording.id.recording, recording.id);
    last_activity = recording.id;
    auto display = widget_stack->activate<ActivityDisplay>();
    assert(display != nullptr);
    auto const before = display->activity;
    display->switch_recording(recording, route_for(storage, recording));
    compare_if_on(before);
}

void SweatTrails::compare_if_on(std::shared_ptr<DisplayedActivity> const &before)
{
    auto const displayed = activity_display->activity;
    if (!comparing || !displayed || displayed->activity.recordings < 2) {
        return;
    }
    auto const &id = displayed->activity.id;
    auto const  order = recordings_in_order(storage, id);
    if (order.size() < 2) {
        return;
    }
    auto const &wanted = id.recording.empty() ? order[1] : order[0];
    if (before && before->activity.id == wanted) {
        activity_display->compare_with(before->activity);
        return;
    }
    if (before && before->compared && before->compared->activity.id == wanted) {
        activity_display->compare_with(before->compared->activity);
        return;
    }
    auto const other = load_to_show(storage, wanted);
    if (!other) {
        set_status(std::format("Can't compare: {}", other.error()));
        return;
    }
    activity_display->compare_with(*other);
}

void SweatTrails::initialize()
{
    MUST(read_settings());
    load_font();

    std::string project_dir { "." };
    if (!arguments.empty()) {
        auto project_dir_maybe = arguments.front();
        if (fs::is_directory(project_dir_maybe)) {
            project_dir = project_dir_maybe;
            arguments.pop_front();
        }
    }
    storage = MUST_EVAL(Storage::init(app_name));
    if (auto worlds = read_zwift_worlds(system_config_dir / "zwift-worlds.json"); worlds) {
        zwift_worlds = std::move(*worlds);
    } else {
        warning(ST, "No Zwift maps: {}", worlds.error().to_string());
    }

    // The top bar, the screens, and the status bar, top to bottom.
    top_bar = add_widget<TopBar>();
    top_bar->menu = [this]() { return menu_items(the()); };
    top_bar->on_crumb = [this](size_t ix) { open_crumb(the(), ix); };
    widget_stack = add_widget<WidgetStack>();
    activity_display = widget_stack->add_widget<ActivityDisplay>();
    summaries_screen = widget_stack->add_widget<SummariesScreen>();
    gear_screen = widget_stack->add_widget<GearScreen>();
    // Drilling into a week lists it, at its first activity.
    summaries_screen->on_week = [this](ActivitySummary const &summary) {
        if (auto const id = summary_activity(summary); id) {
            list_month(the(), *id);
        }
    };
    summaries_screen->on_ride = [this](ActivitySummary const &summary) {
        auto const id = summary_activity(summary);
        if (!id) {
            return;
        }
        auto const loaded = load_to_show(storage, *id);
        if (!loaded) {
            message_box(loaded.error());
            return;
        }
        show_activity(*loaded);
        // A leg's best shows on its tab: what set it.
        if (summary.leg && *summary.leg < loaded->legs.size()) {
            activity_display->show_tab(tab_of_leg(*loaded, *summary.leg));
        }
    };
    // As the activity list names them: the FIT file's name, or the
    // sidecar's. A leg's best by the leg's own title, or as "IM Ottawa ·
    // Bike".
    summaries_screen->ride_name = [this](ActivitySummary const &summary) -> std::string {
        auto const id = summary_activity(summary);
        if (!id) {
            return { };
        }
        Activity activity { storage, *id };
        if (auto const loaded = activity.load(LoadingDepth::Shallow); !loaded || !*loaded) {
            return { };
        }
        if (summary.leg && *summary.leg < activity.legs.size()) {
            return best_leg_title(activity, *summary.leg);
        }
        return activity.title;
    };
    // The status bar at the bottom of the window, always there. Its hint
    // is set with the palette's key, below.
    status = add_widget<StatusBar>();
    // Before any job runs, which reads them from the job thread.
    if (auto const thresholds = decode_thresholds(settings.get("thresholds")); thresholds) {
        storage.thresholds = *thresholds;
    } else {
        thresholds_error = thresholds.error();
        set_status(std::format("No TSS: in the settings, {}", thresholds_error));
    }
    read_gear_file();
    // In a message box, not on the status line: the once over the store
    // would replace it there, and choose the main recordings without it.
    std::string prefer_error { };
    if (auto const prefer = decode_prefer(settings.get("recordings")); prefer) {
        storage.prefer = *prefer;
    } else {
        prefer_error = prefer.error();
    }
    if (auto const to = decode_backup(settings.get("backup")); to) {
        backup_to = *to;
    } else {
        backup_error = to.error();
    }

    bus.add_task<SweatTrails>("st-force-quit", self(), cmd_force_quit)
        .titled("Quit without asking")
        .bind(KeyCombo { KEY_Q, KModControl | KModShift })
        .run_under_modals();
#ifdef __APPLE__
    auto const palette_key = KeyCombo { KEY_P, KModSuper | KModShift };
#else
    auto const palette_key = KeyCombo { KEY_P, KModControl | KModShift };
#endif
    bus.add_task<SweatTrails>("st-command-palette", self(), cmd_command_palette)
        .titled("Show the command palette")
        .bind(palette_key);
    status->hint = std::format("{} for commands", key_text(palette_key));
    status->on_hint = [this]() { bus.submit("st-command-palette", JSONValue { }); };
    bus.add_task<SweatTrails>("st-quit", self(), cmd_quit)
        .titled("Quit")
        .bind(KeyCombo { KEY_Q, KModControl });
    bus.add_task<SweatTrails>("st-list-month", self(), cmd_list_month)
        .titled("List the month's activities")
        .bind(KeyCombo { KEY_M, KModControl });
    bus.add_task<SweatTrails>("st-list-years", self(), cmd_list_years)
        .titled("List the years with activities")
        .bind(KeyCombo { KEY_Y, KModControl });
    bus.add_task<SweatTrails>("st-ask-activities", self(), cmd_ask_activities)
        .titled("Ask for activities")
        .bind(KeyCombo { KEY_F, KModControl });
    bus.add_task<SweatTrails>("st-weekly-plan", self(), cmd_weekly_plan)
        .titled("Weekly plan")
        .bind(KeyCombo { KEY_P, KModControl });
    bus.add_task<SweatTrails>("st-download", self(), cmd_download)
        .titled("Download new activities")
        .bind(KeyCombo { KEY_G, KModControl });
    bus.add_task<SweatTrails>("st-download-period", self(), cmd_download_period)
        .titled("Download activities from…");
    bus.add_task<SweatTrails>("st-garmin-download", self(), cmd_garmin_download)
        .titled("Download from Garmin Connect");
    bus.add_task<SweatTrails>("st-wahoo-download", self(), cmd_wahoo_download)
        .titled("Download from Wahoo");
    // No key: Ctrl+G offers it when it's needed.
    bus.add_task<SweatTrails>("st-wahoo-login", self(), cmd_wahoo_login)
        .titled("Log in to Wahoo");
    // Ctrl+G's titles go back strava.days; this goes back all the way.
    bus.add_task<SweatTrails>("st-strava-titles", self(), cmd_strava_titles)
        .titled("Get all the titles from Strava")
        .bind(KeyCombo { KEY_G, KModControl | KModShift });
    // No key: it's for once in a long while, and from the palette, it only
    // says to drop the export on the window.
    bus.add_task<SweatTrails>("st-strava-export", self(), cmd_strava_export)
        .titled("Import Strava's export…");
    bus.add_task<SweatTrails>("st-strava-login", self(), cmd_strava_login)
        .titled("Log in to Strava");
    bus.add_task<SweatTrails>("st-message", self(), cmd_message);
    // The screens' keys: Left, Right, Up, Down and Esc are both's.
    auto const on_activity_screen = [this] { return showing_activity(); };
    auto const on_summaries = [this] { return showing_summaries(); };
    auto const on_gear = [this] { return showing_gear(); };
    bus.add_task<SweatTrails>("st-summaries", self(), cmd_summaries)
        .titled("Show or close the totals")
        .bind(KeyCombo { KEY_T, KModControl });
    bus.add_task<SweatTrails>("st-summaries-close", self(), cmd_summaries_close)
        .titled("Totals: back up, or close at the top")
        .bind(KeyCombo { KEY_ESCAPE, KModNone })
        .when(on_summaries);
    bus.add_task<SweatTrails>("st-summaries-up", self(), cmd_summaries_up)
        .titled("Totals: back up")
        .bind(KeyCombo { KEY_BACKSPACE, KModNone })
        .when(on_summaries);
    bus.add_task<SweatTrails>("st-summaries-graph", self(), cmd_summaries_graph)
        .titled("Totals: show year to date")
        .bind(KeyCombo { KEY_G, KModNone })
        .when(on_summaries);
    bus.add_task<SweatTrails>("st-summaries-fitness", self(), cmd_summaries_fitness)
        .titled("Totals: show fitness")
        .bind(KeyCombo { KEY_F, KModNone })
        .when(on_summaries);
    bus.add_task<SweatTrails>("st-summaries-curve", self(), cmd_summaries_curve)
        .titled("Totals: show best power or pace")
        .bind(KeyCombo { KEY_P, KModNone })
        .when(on_summaries);
    bus.add_task<SweatTrails>("st-summaries-drill", self(), cmd_summaries_drill)
        .titled("Totals: open the selected row")
        .bind(KeyCombo { KEY_ENTER, KModNone })
        .bind(KeyCombo { KEY_KP_ENTER, KModNone })
        .when(on_summaries);
    auto &period = bus.add_task<SweatTrails>("st-summaries-period", self(), cmd_summaries_period).when(on_summaries);
    period.bind(KeyCombo { KEY_W, KModNone }, summaries_argument("period", JSONValue { "week" }), "Totals: by week");
    period.bind(KeyCombo { KEY_M, KModNone }, summaries_argument("period", JSONValue { "month" }), "Totals: by month");
    period.bind(KeyCombo { KEY_Y, KModNone }, summaries_argument("period", JSONValue { "year" }), "Totals: by year");
    auto &sport = bus.add_task<SweatTrails>("st-summaries-sport", self(), cmd_summaries_sport).when(on_summaries);
    sport.bind(KeyCombo { KEY_R, KModNone }, summaries_argument("sport", JSONValue { "running" }), "Totals: running");
    sport.bind(KeyCombo { KEY_C, KModNone }, summaries_argument("sport", JSONValue { "cycling" }), "Totals: cycling");
    auto &metric = bus.add_task<SweatTrails>("st-summaries-metric", self(), cmd_summaries_metric).when(on_summaries);
    metric.bind(KeyCombo { KEY_D, KModNone }, summaries_argument("metric", JSONValue { "distance" }), "Totals: distance");
    metric.bind(KeyCombo { KEY_T, KModNone }, summaries_argument("metric", JSONValue { "time" }), "Totals: time");
    metric.bind(KeyCombo { KEY_N, KModNone }, summaries_argument("metric", JSONValue { "count" }), "Totals: number of activities");
    metric.bind(KeyCombo { KEY_A, KModNone }, summaries_argument("metric", JSONValue { "ascent" }), "Totals: ascent");
    auto &year = bus.add_task<SweatTrails>("st-summaries-year", self(), cmd_summaries_year).when(on_summaries);
    year.bind(KeyCombo { KEY_LEFT, KModNone }, summaries_argument("step", JSONValue { -1 }), "Totals: earlier");
    year.bind(KeyCombo { KEY_RIGHT, KModNone }, summaries_argument("step", JSONValue { 1 }), "Totals: later");
    // The menu's items: no keys, as Ctrl+T and G, F or P are short, and
    // on every screen, so that the palette goes straight to a view.
    bus.add_task<SweatTrails>("st-show-activity", self(), cmd_show_activity)
        .titled("Show the activity");
    bus.add_task<SweatTrails>("st-show-totals", self(), cmd_show_totals)
        .titled("Show totals");
    bus.add_task<SweatTrails>("st-show-year-to-date", self(), cmd_show_year_to_date)
        .titled("Show year to date");
    bus.add_task<SweatTrails>("st-show-fitness", self(), cmd_show_fitness)
        .titled("Show fitness");
    bus.add_task<SweatTrails>("st-show-power", self(), cmd_show_power)
        .titled("Show best power");
    bus.add_task<SweatTrails>("st-show-pace", self(), cmd_show_pace)
        .titled("Show best pace");
    // No key: from the palette and the menu, as it isn't often looked at.
    bus.add_task<SweatTrails>("st-gear-list", self(), cmd_gear_list)
        .titled("Gear: list");
    bus.add_task<SweatTrails>("st-backup-now", self(), cmd_backup_now)
        .titled("Back up now");
    bus.add_task<SweatTrails>("st-gear-close", self(), cmd_gear_close)
        .titled("Gear: back to the activity")
        .bind(KeyCombo { KEY_ESCAPE, KModNone })
        .when(on_gear);
    auto &gear_row = bus.add_task<SweatTrails>("st-gear-row", self(), cmd_gear_row).when(on_gear);
    gear_row.bind(KeyCombo { KEY_UP, KModNone }, summaries_argument("step", JSONValue { -1 }));
    gear_row.bind(KeyCombo { KEY_DOWN, KModNone }, summaries_argument("step", JSONValue { 1 }));
    auto &row = bus.add_task<SweatTrails>("st-summaries-row", self(), cmd_summaries_row).when(on_summaries);
    row.bind(KeyCombo { KEY_UP, KModNone }, summaries_argument("step", JSONValue { -1 }));
    row.bind(KeyCombo { KEY_DOWN, KModNone }, summaries_argument("step", JSONValue { 1 }));
    // The table and the data panel follow the lap these select.
    bus.add_task<SweatTrails>("st-next-lap", self(), cmd_next_lap)
        .titled("Next lap")
        .bind(KeyCombo { KEY_DOWN, KModNone })
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-previous-lap", self(), cmd_previous_lap)
        .titled("Previous lap")
        .bind(KeyCombo { KEY_UP, KModNone })
        .when(on_activity_screen);
    // As Left and Right go through the months in Ctrl+M's list.
    bus.add_task<SweatTrails>("st-next-activity", self(), cmd_next_activity)
        .titled("Next activity")
        .bind(KeyCombo { KEY_RIGHT, KModNone })
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-previous-activity", self(), cmd_previous_activity)
        .titled("Previous activity")
        .bind(KeyCombo { KEY_LEFT, KModNone })
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-whole-activity", self(), cmd_whole_activity)
        .titled("Show the whole activity")
        .bind(KeyCombo { KEY_ESCAPE, KModNone })
        .when(on_activity_screen);
    // F2 rather than Ctrl+R, which often means reload, and Cmd+Shift+R
    // (Ctrl+Shift+R off macOS) for keyboards without function keys. A
    // click on the title in the data panel runs it too.
#ifdef __APPLE__
    auto const command = KModSuper;
#else
    auto const command = KModControl;
#endif
    bus.add_task<SweatTrails>("st-mark-lap", self(), cmd_mark_lap)
        .titled("Make the range a lap")
        .bind(KeyCombo { KEY_L, KModControl })
        .when(on_activity_screen);
    // No keys: six would be a lot to learn for something rarely needed.
    for (auto const &extension : Extensions) {
        bus.add_task<SweatTrails>(extension.task, self(), [&extension](pSweatTrails const &sweattrails, JSONValue const &arguments) {
               extend_selection(sweattrails, extension, arguments);
           })
            .titled(extension.title)
            .when(on_activity_screen);
    }
    bus.add_task<SweatTrails>("st-graph-zoom", self(), cmd_graph_zoom)
        .titled("Graph: zoom in or out")
        .bind(KeyCombo { KEY_Z, KModNone })
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-graph-zoom-in", self(), cmd_graph_zoom_in)
        .titled("Graph: zoom to the selection")
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-graph-zoom-out", self(), cmd_graph_zoom_out)
        .titled("Graph: zoom out")
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-split-laps", self(), cmd_split_laps)
        .titled("Split into laps")
        .bind(KeyCombo { KEY_L, KModControl | KModShift })
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-device-laps", self(), cmd_device_laps)
        .titled("Back to the device's laps")
        .bind(KeyCombo { KEY_L, KModControl | KModAlt })
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-edit-description", self(), cmd_edit_description)
        .titled("Edit description")
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-rename-activity", self(), cmd_rename_activity)
        .titled("Rename activity")
        .bind(KeyCombo { KEY_F2, KModNone })
        .bind(KeyCombo { KEY_R, command | KModShift })
        .when(on_activity_screen);
    // Off macOS, Ctrl+Shift+R renames.
#ifdef __APPLE__
    auto const split_recordings_key = KeyCombo { KEY_R, KModControl | KModShift };
#else
    auto const split_recordings_key = KeyCombo { KEY_R, KModControl | KModAlt };
#endif
    // No key: deleting is rare, and a key is easy to hit by mistake.
    bus.add_task<SweatTrails>("st-delete-activity", self(), cmd_delete_activity)
        .titled("Delete activity")
        .when([this] { return showing_activity() && activity_display->activity != nullptr; });
    // No key: uploading is rare, and only for Strava's users.
    bus.add_task<SweatTrails>("st-upload-to-strava", self(), cmd_upload_to_strava)
        .titled("Upload to Strava")
        .when([this] { return showing_activity() && activity_display->activity != nullptr && strava_client(settings).has_value(); });
    bus.add_task<SweatTrails>("st-split-recordings", self(), cmd_split_recordings)
        .titled("Split the recordings")
        .bind(split_recordings_key)
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-group-recordings", self(), cmd_group_recordings)
        .titled("Group recordings, or make this the main one")
        .bind(KeyCombo { KEY_J, KModControl })
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-compare-recordings", self(), cmd_compare_recordings)
        .titled("Compare the recordings")
        .bind(KeyCombo { KEY_K, KModControl })
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-next-recording", self(), cmd_next_recording)
        .titled("Next recording, or leg")
        .bind(KeyCombo { KEY_TAB, KModNone })
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-previous-recording", self(), cmd_previous_recording)
        .titled("Previous recording, or leg")
        .bind(KeyCombo { KEY_TAB, KModShift })
        .when(on_activity_screen);
    // No key: it isn't done often enough to spend a key on.
    bus.add_task<SweatTrails>("st-gear", self(), cmd_pick_gear)
        .titled("Gear: pick for this activity")
        .when([this] { return showing_activity() && activity_display->activity != nullptr; });
    bus.add_task<SweatTrails>("st-activity-info", self(), cmd_activity_info)
        .titled("Activity info")
        .bind(KeyCombo { KEY_I, command })
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-weather", self(), cmd_weather)
        .titled("Weather")
        .bind(KeyCombo { KEY_I, command | KModShift })
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-overlay-preview", self(), cmd_overlay_preview)
        .titled("Preview the overlay")
        .bind(KeyCombo { KEY_O, KModControl })
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-overlay-layout", self(), cmd_overlay_layout)
        .titled("Pick the overlay's layout")
        .bind(KeyCombo { KEY_O, KModControl | KModShift })
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-overlay-render", self(), cmd_overlay_render)
        .titled("Render the overlay")
        .bind(KeyCombo { KEY_E, KModControl })
        .when(on_activity_screen);
    // + is Shift = on most keyboards.
    bus.add_task<SweatTrails>("st-map-zoom-in", self(), cmd_map_zoom_in)
        .titled("Zoom the map in")
        .bind(KeyCombo { KEY_EQUAL, KModNone })
        .bind(KeyCombo { KEY_EQUAL, KModShift })
        .bind(KeyCombo { KEY_KP_ADD, KModNone })
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-map-zoom-out", self(), cmd_map_zoom_out)
        .titled("Zoom the map out")
        .bind(KeyCombo { KEY_MINUS, KModNone })
        .bind(KeyCombo { KEY_KP_SUBTRACT, KModNone })
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-fill-gaps", self(), cmd_fill_gaps);
    // Ctrl+F asks for activities.
    bus.add_task<SweatTrails>("st-fill-from-paused", self(), cmd_fill_from_paused)
        .titled("Fill the gaps from the paused track")
        .bind(KeyCombo { KEY_F, KModControl | KModAlt })
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-remove-fills", self(), cmd_remove_fills)
        .titled("Remove the filled gaps")
        .bind(KeyCombo { KEY_F, KModControl | KModShift })
        .when(on_activity_screen);
    bus.add_task<SweatTrails>("st-map-whole-route", self(), cmd_map_whole_route)
        .titled("Show the whole route on the map")
        .bind(KeyCombo { KEY_ZERO, KModNone })
        .when(on_activity_screen);

    // Jobs run one at a time in the order they're scheduled: the newest
    // activity shows before Garmin Connect or Wahoo is asked for anything,
    // which can take a while, and again after the download if it brought
    // anything. The download is started when the newest activity has been
    // looked for: an empty store is offered its history instead. The once
    // over the store for recordings comes before the summaries' update, and
    // does it when it's done; as its chunks schedule each other, the
    // startup download waits for the last of them.
    std::error_code ec { };
    grouping_recordings = !std::filesystem::exists(recordings_grouped_marker(storage), ec);
    bus.schedule(make_job<JobType::ProcessInbox>(std::monostate { }));
    if (grouping_recordings) {
        schedule<JobType::GroupRecordings>(GroupingProgress { });
    }
    bus.schedule(make_job<JobType::FindNewestActivity>(FindNewest { .at_startup = true }));
    update_summaries();
    if (!settings_error.empty()) {
        message_box(std::format("{}. SweatTrails starts without those settings.", settings_error));
    }
    if (!font_error.empty()) {
        message_box(std::format("{}. SweatTrails uses its own font instead.", font_error));
    }
    if (!prefer_error.empty()) {
        message_box(std::format("In the settings, {}. SweatTrails chooses the longest recording of an activity as its main one.", prefer_error));
    }
    if (!backup_error.empty()) {
        message_box(std::format("In the settings, {}. SweatTrails doesn't back up until it's fixed.", backup_error));
    }
}

void SweatTrails::read_gear_file()
{
    auto read = read_gear(gear_path(storage));
    if (!read) {
        auto const message = std::format("{}. {}", read.error(),
            gear ? "SweatTrails keeps the gear it read before." : "SweatTrails has no gear until it's fixed.");
        set_status(message);
        // Easy to miss on the status line, which the next message replaces.
        // A notification, so that the box opens over the box or the screen
        // that read the file, rather than under it.
        if (read.error() != gear_error) {
            notify<NotificationType::Message>(message);
        }
        gear_error = read.error();
        return;
    }
    gear_error.clear();
    gear = std::move(*read);
}

EError SweatTrails::read_settings()
{
    if (!settings.is_null()) {
        return { };
    }
    settings = JSONValue::object();
    settings["appearance"] = JSONValue::object();

    auto merge_settings = [this](fs::path const &dir, std::string const &file = "settings.json") -> EError {
        auto settings_file = dir / file;
        // std::println("--> {}", settings_file.string());
        if (exists(settings_file)) {
            // A file that can't be read is left out, and the user told,
            // rather than the app ending before its window shows why.
            auto const text = read_file_by_name(settings_file.string());
            if (!text) {
                settings_error = std::format("{} can't be read: {}", settings_file.string(), text.error().to_string());
                return { };
            }
            auto const json = JSONValue::deserialize(*text);
            if (!json) {
                settings_error = std::format("{} can't be read: {}", settings_file.string(), json.error().to_string());
                return { };
            }
            settings.merge(*json);
        }
        return { };
    };

    if (auto const &e = merge_settings(data_dir(), SWEATTRAILS_SYSTEM ".json"); !e) {
        return std::unexpected(e.error());
    }
    if (auto const &e = merge_settings(system_config_dir); !e) {
        return std::unexpected(e.error());
    }
    if (auto const &e = merge_settings(user_config_dir); !e) {
        return std::unexpected(e.error());
    }
    if (auto const &e = merge_settings(".sweattrails"); !e) {
        return std::unexpected(e.error());
    }
    auto appearance = settings.get_with_default("appearance");
    ASSERT_JSON_TYPE(appearance, Object);
    std::string theme_name = "darcula";
    if (auto theme_name_value = appearance.get("theme")) {
        theme_name = theme_name_value.value().to_string();
    }
    return { };
}

// TODO: This, like initialize(), read_settings() and load_font(), uses
// std::filesystem calls that throw, which end the app on e.g. an unreadable
// font directory. Use the error_code overloads, as the job thread code in
// Storage does.
StringList SweatTrails::get_font_dirs()
{
    if (font_dirs.empty()) {
        auto &appearance = settings["appearance"];
        auto &directories = appearance["font_directories"];

        auto const home = home_dir().string();
        auto const append_dir = [&home, this](std::string_view const &dir) -> void {
            std::string d { dir };
            replace_all(d, "${HOME}", home);
            replace_all(d, "${sweattrails_DATADIR}", data_dir().string());
            if (std::find(font_dirs.begin(), font_dirs.end(), d) == font_dirs.end()) {
                if (!fs::is_directory(d)) {
                    return;
                }
                font_dirs.push_back(d);
                for (auto const &dir_entry : fs::recursive_directory_iterator(d)) {
                    if (dir_entry.is_directory()) {
                        font_dirs.push_back(dir_entry.path().string());
                    }
                }
            }
        };

        if (directories.is_string()) {
            append_dir(directories.to_string());
        } else if (directories.is_array()) {
            std::vector<std::string> dirs;
            if (directories.convert(dirs)) {
                for (auto const &dir : dirs) {
                    append_dir(dir);
                }
            }
        }
    }
    return font_dirs;
}

void SweatTrails::load_font()
{
    auto        appearance = settings["appearance"];
    std::string default_font { "VictorMono-Regular.ttf" };
    std::string font_name { default_font };
    auto const  font_maybe = appearance.try_get<std::string>("font");
    if (font_maybe.has_value()) {
        font_name = font_maybe.value();
    }
    int        font_size = 20;
    auto const font_size_maybe = appearance.try_get<int>("font_size");
    if (font_size_maybe.has_value()) {
        font_size = font_size_maybe.value();
    }
    font_sizes[static_cast<size_t>(FontSize::XSmall)] = font_size / 2;
    font_sizes[static_cast<size_t>(FontSize::Small)] = (3 * font_size) / 4;
    font_sizes[static_cast<size_t>(FontSize::Medium)] = font_size;
    font_sizes[static_cast<size_t>(FontSize::Large)] = (3 * font_size) / 2;
    font_sizes[static_cast<size_t>(FontSize::XLarge)] = font_size * 2;
    info(ST, "font: {}", font_name);

    auto const load = [this](std::string_view font) -> bool {
        if (auto const path = find_font(font); path) {
            set_fonts(path->string());
            return true;
        }
        return false;
    };
    if (!load(font_name) && (font_name != default_font)) {
        warning(ST, "Font `{}` not found in the font directories, using `{}`", font_name, default_font);
        font_error = std::format("The font `{}` in the settings isn't in any of the font directories", font_name);
        assert(load(default_font));
    }
    set_emoji(data_dir() / "emoji" / "twemoji.zip");
}

ImageFinder SweatTrails::image_finder()
{
    return [](std::string_view src, fs::path const &layout_dir) {
        return find_image(src, layout_dir, data_dir() / "overlays", [](fs::path const &path) {
            std::error_code ec { };
            return fs::is_regular_file(path, ec);
        });
    };
}

std::optional<fs::path> SweatTrails::find_font(std::string_view name)
{
    for (auto const &dir : get_font_dirs()) {
        std::error_code ec { };
        if (auto const path = fs::path { dir } / name; fs::is_regular_file(path, ec)) {
            return path;
        }
    }
    return { };
}

void SweatTrails::set_message(std::string_view const &text)
{
    notify<NotificationType::Message>(std::string { text });
}

// At most this long a UI frame, so that the app stays usable.
constexpr double RenderBudget = 0.010;

void SweatTrails::step_render()
{
    if (!overlay_render) {
        return;
    }
    overlay_render->step(RenderBudget);
    auto const name = overlay_render->output().filename().string();
    if (!overlay_render->over()) {
        auto const percent = static_cast<int>(overlay_render->progress() * 100);
        auto const waiting = overlay_render->waiting();
        if (percent != render_percent || waiting != render_waiting) {
            render_percent = percent;
            render_waiting = waiting;
            set_status(std::format("Rendering {}: {}%{}", name, percent, waiting ? ", downloading map tiles" : ""));
        }
        return;
    }
    auto const &result = *overlay_render->result();
    auto const  failed = overlay_render->tiles().failed();
    auto const  without = (failed == 0) ? std::string { } : std::format(". Couldn't download {} map {}", failed, (failed == 1) ? "tile" : "tiles");
    set_status(result
            ? std::format("Rendered the overlay to {}{}", overlay_render->output().string(), without)
            : std::format("Couldn't render {}: {}", name, result.error()));
    overlay_render.reset();
}

void SweatTrails::stop_render()
{
    if (!overlay_render) {
        return;
    }
    overlay_render->stop();
    set_status(std::format("Stopped rendering {}, and removed it", overlay_render->output().filename().string()));
    overlay_render.reset();
}

// Must be called on the UI thread; jobs send a notification instead.
void SweatTrails::set_status(std::string_view const &status_text)
{
    // A download or the inbox may finish while a login waits.
    auto const waiting = std::format("Waiting for the {} login in your browser", logging_in);
    auto const text = (status_text.empty() && !logging_in.empty())
        ? std::string_view { waiting }
        : status_text;
    status->message = text;
}

}

int main(int argc, char const **argv)
{
    auto sweattrails = ST::App::create<ST::SweatTrails>(argc, argv);
    sweattrails->start();
    return 0;
}
