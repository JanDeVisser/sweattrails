/*
 * Copyright (c) 2024, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <atomic>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <set>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>

#include <Format.h>
#include <JSON.h>
#include <WeeklyPlan.h>

#include <App.h>
#include <CommandPalette.h>
#include <TopBar.h>

#include <Claude.h>
#include <Zwift.h>
#include <overlay/OverlayRender.h>
#include <storage/Activity.h>
#include <storage/Backup.h>
#include <storage/Download.h>
#include <storage/Garmin.h>
#include <storage/Gear.h>
#include <storage/Recordings.h>
#include <storage/Storage.h>
#include <storage/Strava.h>
#include <storage/StravaBacklog.h>
#include <storage/StravaUpload.h>
#include <storage/Summaries.h>
#include <storage/Types.h>
#include <storage/Wahoo.h>
#include <storage/Weather.h>
#include <widget/Activity.h>
#include <widget/Gear.h>
#include <widget/Summaries.h>
#include <widget/Weather.h>
#include <widget/WeekPlan.h>

namespace ST {

struct SettingsError {
    explicit SettingsError(std::string_view const &e)
        : error(e)
    {
    }

    std::string error;
};

class STError {
public:
    template<typename T>
    explicit STError(T const &e)
        : error(e)
    {
    }

    std::variant<LibCError, JSONError, SettingsError> error;

    [[nodiscard]] std::string to_string() const
    {
        return std::visit(
            overloaded {
                [](LibCError const &e) { return e.to_string(); },
                [](JSONError const &e) { return e.to_string(); },
                [](SettingsError const &e) { return e.error; },
            },
            error);
    }
};

using EError = Error<STError>;

using pSweatTrails = std::shared_ptr<struct SweatTrails>;
#define MESSAGE(N, T, VALUES) using N = Message < T, std::monostate,

// What the Wahoo login brought back from the browser, for the job that
// trades it for tokens.
struct WahooLogin {
    std::string client_id { };
    std::string code { };
    std::string verifier { };
    int         days { WahooDefaultDays };         // For the download after the login
    int         overlap_days { WahooDefaultDays }; // `wahoo.days` from the settings, for that download
};

// The st-strava-titles task: the titles of the last `days`, or, without,
// of the store's whole history.
struct StravaTitlesRequest {
    std::optional<int>          days { };
    std::optional<StravaClient> client { };
    bool                        descriptions { true }; // In the background, after the titles
};

// What the Strava login brought back from the browser, and the titles to
// fetch after it.
struct StravaLogin {
    std::string         code { };
    StravaTitlesRequest titles { };
};

// The UpdateSummaries job, a chunk at a time: how many files the chunks
// before it read.
struct SummaryProgress {
    size_t done { 0 };
};

// The GroupRecordings job, a chunk of months at a time, newest first:
// the months, once the first chunk has read them, how many the chunks
// before it did, and how many groups they made.
struct GroupingProgress {
    std::optional<std::vector<Month>> months { };
    size_t                            done { 0 };
    size_t                            grouped { 0 };
};

// Ctrl+Shift+R and Ctrl+J: the activity whose recordings to split or
// group, and its FIT file.
struct RecordingsRequest {
    ActivityID            id { };
    std::filesystem::path fit { };
};

// The DeleteActivity job: the activity or recording on display, and what
// the status line says when it's deleted. See specs/54-delete-activity.md.
struct DeleteRequest {
    ActivityID            id { };
    std::filesystem::path fit { };
    std::string           done { };
};

// The UploadToStrava job: the recording on display, and the activity's
// start, to read its names again after. See specs/66-strava-upload.md.
struct StravaUploadJob {
    StravaClient  client { };
    UploadRequest upload { };
    i64           start { 0 };
};

// The ReadGearPicks job, as the Gear screen opens: the summaries whose
// sidecars to read the gear picked for them from.
struct GearPicksRequest {
    ActivitySummaries summaries { };
};

// The FindNewestActivity job. At startup, it also tells the UI whether
// the store is empty, which then offers to download its history.
struct FindNewest {
    bool at_startup { false };
};

// The ImportStravaExport job: Strava's activities.csv, dropped on the
// window.
struct StravaExportRequest {
    std::filesystem::path file { };
};

// The DescribeFromStrava job, a chunk at a time: the descriptions still
// to fetch, once the first chunk has read them from the store, and what
// Strava said last about its limits.
struct DescribingProgress {
    StravaClient                            client { };
    std::optional<std::vector<Undescribed>> waiting { };
    std::optional<StravaUsage>              usage { };
};

// The Backup job, a chunk at a time: the backup, shared by the chunks.
// See specs/71-backups.md.
using pBackupRun = std::shared_ptr<BackupRun>;

#define JOBTYPE(S)                             \
    S(FindCurrentFolder, std::monostate)       \
    S(FindNewestActivity, FindNewest)          \
    S(ProcessInbox, std::monostate)            \
    S(DownloadTiles, pTileDownload)            \
    S(Download, DownloadRequest)               \
    S(WahooLogin, WahooLogin)                  \
    S(StravaTitles, StravaTitlesRequest)       \
    S(StravaLogin, StravaLogin)                \
    S(PrepareZwiftWorld, ZwiftWorld)           \
    S(UpdateSummaries, SummaryProgress)        \
    S(GroupRecordings, GroupingProgress)       \
    S(SplitRecordings, RecordingsRequest)      \
    S(GroupWithMain, RecordingsRequest)        \
    S(ImportStravaExport, StravaExportRequest) \
    S(DescribeFromStrava, DescribingProgress)  \
    S(DeleteActivity, DeleteRequest)           \
    S(UploadToStrava, StravaUploadJob)         \
    S(ReadGearPicks, GearPicksRequest)         \
    S(Backup, pBackupRun)

enum class JobType {
    JOBTYPE(ENUMVALUE2)
        Count,
};

template<>
char const *value_to_string(JobType type);

using Job = Message<
    JobType,
    std::monostate,
    JOBTYPE(ENUMPAYLOAD)
        std::monostate>;

// Sent by the inbox job for each file it processes, and with an empty
// file_name when it's done.
struct ImportingFile {
    std::string file_name { };
    size_t      index { 0 };
    size_t      count { 0 };
};

// Sent by a download when it asks a source what there is, before each
// activity, and when it pauses.
struct Downloading {
    std::string  source { }; // "Garmin Connect", "Wahoo", "Strava"
    size_t       index { 0 };
    size_t       count { 0 };
    DownloadStep step { DownloadStep::Downloading };
    std::string  until { }; // For Waiting: such as "20:15"
};

// Sent when a login is over, however it ended, with what to tell the
// user, if anything.
struct LoginEnded {
    std::string message { };
    bool        downloading { false }; // The login worked, and a download follows
};

// Sent when Strava has changed the names or notes of activities, by their
// start times.
struct TitlesChanged {
    std::vector<i64> starts { };
};

// Sent by the UpdateSummaries job after each chunk: the summaries so far,
// how many of the files to read it has read, and what went wrong, if
// anything did.
struct SummariesUpdated {
    ActivitySummaries summaries { };
    size_t            done { 0 };
    size_t            total { 0 };
    std::string       error { }; // Why it stopped early, for the status line
};

// Sent when the inbox, or a chunk of the once over the store, grouped
// recordings: what it grouped, and for the once over, how far it is, how
// many groups it made so far, and what went wrong, if anything did.
struct RecordingsGrouped {
    std::vector<Grouped> groups { };
    bool                 once_over { false };
    size_t               done { 0 };
    size_t               total { 0 };
    size_t               grouped { 0 };
    std::string          error { };
};

// Sent when Ctrl+Shift+R's or Ctrl+J's job is done: what it did, for the
// status line, or why it couldn't.
struct RecordingsChanged {
    ActivityID  id { };
    std::string done { };
    std::string error { };
};

// Sent when the DeleteActivity job is done: the activity to show, none if
// the store is empty now, what it did, for the status line, and why it
// couldn't.
struct ActivityDeleted {
    std::optional<ActivityID> show { };
    std::string               done { };
    std::string               error { };
};

// Sent by the UploadToStrava job as it uploads, and each time it has
// waited for Strava to process the upload: how long it has waited.
struct Uploading {
    std::chrono::seconds waited { 0 };
};

// The steps of the ImportStravaExport job, in order.
enum class ImportStep {
    Descriptions,
    Stubs,      // Replacing stubs, and rewrites that lost their track
    Activities, // Adding those the store doesn't have, through the inbox
};

// Sent by the ImportStravaExport job as it starts, before each description
// it saves, each stub it replaces, and each activity it puts in the inbox
// and then the inbox files, and when it's done, with what to tell the
// user.
struct ImportingDescriptions {
    ImportStep                 step { ImportStep::Descriptions };
    size_t                     index { 0 };
    size_t                     count { 0 };
    std::optional<std::string> done { };
};

// Sent by the DescribeFromStrava job before each chunk: the descriptions
// it has still to fetch.
struct Describing {
    size_t to_go { 0 };
};

// Sent when the DescribeFromStrava job stops: when to go on, for Strava's
// limit or a failure, or nothing if it's done or can't go on without the
// user, such as without a login.
struct DescribingPaused {
    std::optional<i64> resume_at { };
};

// Sent when activities that were only a summary got their recordings, by
// the inbox or Strava's export: the stubs' start times, and the
// recordings'. See specs/50-stub-activities.md. Also when Strava's export
// gave activities their track back, with the same start twice: see
// specs/55-tracks-from-strava.md.
struct StubsReplaced {
    std::vector<std::pair<i64, i64>> moved { };
};

// Sent by the weather's thread when Open-Meteo has answered: the weather,
// or why there's none.
struct WeatherArrived {
    WeatherRequest                 request { };
    std::optional<ActivityWeather> weather { };
    std::string                    error { };
};

// Sent by the thread that asks Claude for activities: the question, and
// the search, or why there's none (specs/72-ask-for-activities.md). For
// a search through a place, the tracks, which that thread reads so that
// the UI doesn't wait for them (specs/75-through-and-along.md).
struct ClaudeAnswered {
    std::string                   question { };
    AskResult                     result { };
    std::optional<ActivityTracks> tracks { };
};

// The last question asked for activities and its search, kept while the
// app runs: Enter on the same question shows its results again. And the
// tracks it was run over, until the summaries change.
struct LastAsk {
    std::string                   question { };
    ActivitySearch                search { };
    std::optional<ActivityTracks> tracks { };
};

// Sent by the thread that asks Claude for a weekly plan: the week, the
// day Claude was asked and the plan the week had then, and Claude's plan,
// or why there's none (specs/77-weekly-plan.md).
struct PlanAnswered {
    std::chrono::year_month_day monday { };
    std::chrono::year_month_day asked_on { };
    std::optional<WeekPlan>     old_plan { };
    PlanResult                  result { };
};

// Sent by the ReadGearPicks job: the gear picked in the sidecars.
struct GearPicksRead {
    GearPicks picks { };
};

// Sent by the Backup job as it copies files to a destination: how many of
// those to copy it has.
struct BackingUp {
    std::string name { };
    size_t      done { 0 };
    size_t      total { 0 };
};

// Sent when the Backup job is done: how it went at each destination.
struct BackupDone {
    std::vector<DestinationReport> reports { };
    bool                           automatic { false };
};

// What the FindNewestActivity job at startup found.
struct StoreChecked {
    bool empty { false };
};

#define NOTIFICATIONTYPE(S)                         \
    S(Message, std::string)                         \
    S(ActivityList, Activities)                     \
    S(Activity, Activity)                           \
    S(ImportingFile, ImportingFile)                 \
    S(MapTile, MapTile)                             \
    S(MapTilesDone, MapTilesDone)                   \
    S(Downloading, Downloading)                     \
    S(DownloadDone, DownloadReport)                 \
    S(LoginEnded, LoginEnded)                       \
    S(TitlesChanged, TitlesChanged)                 \
    S(ZwiftWorldReady, ZwiftWorldReady)             \
    S(SummariesUpdated, SummariesUpdated)           \
    S(RecordingsGrouped, RecordingsGrouped)         \
    S(RecordingsChanged, RecordingsChanged)         \
    S(StoreChecked, StoreChecked)                   \
    S(ImportingDescriptions, ImportingDescriptions) \
    S(Describing, Describing)                       \
    S(DescribingPaused, DescribingPaused)           \
    S(StubsReplaced, StubsReplaced)                 \
    S(ActivityDeleted, ActivityDeleted)             \
    S(WeatherArrived, WeatherArrived)               \
    S(Uploading, Uploading)                         \
    S(UploadedToStrava, UploadReport)               \
    S(GearPicksRead, GearPicksRead)                 \
    S(BackingUp, BackingUp)                         \
    S(BackupDone, BackupDone)                       \
    S(ClaudeAnswered, ClaudeAnswered)               \
    S(PlanAnswered, PlanAnswered)

enum class NotificationType {
    NOTIFICATIONTYPE(ENUMVALUE2)
        Count,
};

using Notification = Message<
    NotificationType,
    std::monostate,
    NOTIFICATIONTYPE(ENUMPAYLOAD)
        std::monostate>;

template<>
char const *value_to_string(NotificationType type);

struct SweatTrails : public Main<Job, Notification> {
    static void job_find_current_folder(Job::Payload const &data);
    static void job_find_newest_activity(Job::Payload const &data);
    static void job_process_inbox(Job::Payload const &data);
    static void job_download_tiles(Job::Payload const &data);
    static void job_download(Job::Payload const &data);
    static void job_wahoo_login(Job::Payload const &data);
    static void job_strava_titles(Job::Payload const &data);
    static void job_strava_login(Job::Payload const &data);
    static void job_prepare_zwift_world(Job::Payload const &data);
    static void job_update_summaries(Job::Payload const &data);
    static void job_group_recordings(Job::Payload const &data);
    static void job_split_recordings(Job::Payload const &data);
    static void job_group_with_main(Job::Payload const &data);
    static void job_import_strava_export(Job::Payload const &data);
    static void job_describe_from_strava(Job::Payload const &data);
    static void job_delete_activity(Job::Payload const &data);
    static void job_upload_to_strava(Job::Payload const &data);
    static void job_read_gear_picks(Job::Payload const &data);
    static void job_backup(Job::Payload const &data);

    // The payload variant starts with a std::monostate, so a job type's
    // payload comes one after its value.
    template<JobType Type>
    static Job make_job(auto data)
    {
        return Job::make<Type>(
            Job::Payload { std::in_place_index<static_cast<size_t>(Type) + 1>, data },
            {
                job_find_current_folder,
                job_find_newest_activity,
                job_process_inbox,
                job_download_tiles,
                job_download,
                job_wahoo_login,
                job_strava_titles,
                job_strava_login,
                job_prepare_zwift_world,
                job_update_summaries,
                job_group_recordings,
                job_split_recordings,
                job_group_with_main,
                job_import_strava_export,
                job_describe_from_strava,
                job_delete_activity,
                job_upload_to_strava,
                job_read_gear_picks,
                job_backup,
            });
    }

    template<JobType Type>
    void schedule(auto data)
    {
        bus.schedule(make_job<Type>(data));
    }

    static void notif_message(Notification::Payload const &data);
    static void notif_activity_list(Notification::Payload const &data);
    static void notif_activity(Notification::Payload const &data);
    static void notif_importing_file(Notification::Payload const &data);
    static void notif_map_tile(Notification::Payload const &data);
    static void notif_map_tiles_done(Notification::Payload const &data);
    static void notif_downloading(Notification::Payload const &data);
    static void notif_download_done(Notification::Payload const &data);
    static void notif_login_ended(Notification::Payload const &data);
    static void notif_titles_changed(Notification::Payload const &data);
    static void notif_zwift_world_ready(Notification::Payload const &data);
    static void notif_summaries_updated(Notification::Payload const &data);
    static void notif_recordings_grouped(Notification::Payload const &data);
    static void notif_recordings_changed(Notification::Payload const &data);
    static void notif_store_checked(Notification::Payload const &data);
    static void notif_importing_descriptions(Notification::Payload const &data);
    static void notif_describing(Notification::Payload const &data);
    static void notif_describing_paused(Notification::Payload const &data);
    static void notif_stubs_replaced(Notification::Payload const &data);
    static void notif_activity_deleted(Notification::Payload const &data);
    static void notif_weather_arrived(Notification::Payload const &data);
    static void notif_uploading(Notification::Payload const &data);
    static void notif_uploaded_to_strava(Notification::Payload const &data);
    static void notif_gear_picks_read(Notification::Payload const &data);
    static void notif_backing_up(Notification::Payload const &data);
    static void notif_backup_done(Notification::Payload const &data);
    static void notif_claude_answered(Notification::Payload const &data);
    static void notif_plan_answered(Notification::Payload const &data);

    template<NotificationType Type>
    static Notification make_notification(auto data)
    {
        return Notification::make<Type>(
            data,
            {
                notif_message,
                notif_activity_list,
                notif_activity,
                notif_importing_file,
                notif_map_tile,
                notif_map_tiles_done,
                notif_downloading,
                notif_download_done,
                notif_login_ended,
                notif_titles_changed,
                notif_zwift_world_ready,
                notif_summaries_updated,
                notif_recordings_grouped,
                notif_recordings_changed,
                notif_store_checked,
                notif_importing_descriptions,
                notif_describing,
                notif_describing_paused,
                notif_stubs_replaced,
                notif_activity_deleted,
                notif_weather_arrived,
                notif_uploading,
                notif_uploaded_to_strava,
                notif_gear_picks_read,
                notif_backing_up,
                notif_backup_done,
                notif_claude_answered,
                notif_plan_answered,
            });
    }

    template<NotificationType Type>
    void notify(auto data)
    {
        bus.notify(make_notification<Type>(data));
    }

    template<NotificationType Type>
    void notify_latest(auto data)
    {
        bus.notify_latest(make_notification<Type>(data));
    }

    std::optional<std::string_view> message = { };

    Storage    storage;
    ActivityID last_activity { };
    // Between a download task and the end of its job. Only used on the UI
    // thread.
    bool downloading { false };
    // The service whose login waits for the browser, "Wahoo" or "Strava",
    // from its login task until the login is over: one at a time, as they
    // share the port. Only used on the UI thread.
    std::string logging_in { };
    // Waits for the browser to come back from the login.
    std::jthread login { };
    // Gets the weather from Open-Meteo for the weather box, on a thread of
    // its own rather than as a job, which could wait behind a download for
    // an hour (specs/59-weather.md). One request at a time: whether one
    // runs, and the one to start when it's done. Only used on the UI
    // thread.
    std::jthread                  weather_thread { };
    bool                          getting_weather { false };
    std::optional<WeatherRequest> weather_next { };
    std::weak_ptr<WeatherBox>     weather_box { };
    // Asks Claude for activities, on a thread of its own, as the weather
    // does, since the user waits for the answer. One question at a time:
    // whether one is on its way, and the one asked meanwhile, which is
    // asked when it's answered. Only used on the UI thread.
    std::jthread               ask_thread { };
    bool                       asking { false };
    std::optional<std::string> ask_next { };
    std::optional<LastAsk>     last_ask { };
    // Asks Claude for a weekly plan, on a thread of its own: a plan takes
    // a minute, and the search shouldn't wait for it. One at a time. The
    // plan's box, while it's open. Only used on the UI thread.
    std::jthread           plan_thread { };
    bool                   planning { false };
    std::weak_ptr<PlanBox> plan_box { };
    // The overlay's render to video, while it runs. Only used on the UI
    // thread, where it draws.
    std::unique_ptr<OverlayRender> overlay_render { nullptr };
    int                            render_percent { -1 };    // As the status line says it
    bool                           render_waiting { false }; // For tiles, as the status line says

    // From share/zwift-worlds.json; none if it can't be read.
    std::vector<ZwiftWorld> zwift_worlds { };
    // The worlds being cut, and the ones that failed, which aren't tried
    // again until the app restarts. By cache name; only used on the UI
    // thread.
    std::set<std::string> zwift_preparing { };
    std::set<std::string> zwift_failed { };

    // The summaries the UpdateSummaries job read last. Only used on the UI
    // thread.
    ActivitySummaries summaries { };
    // From scheduling the UpdateSummaries job until its last chunk, so that
    // there's one at a time. And whether it was asked for again while it
    // ran, which may have looked at the store before the change: a
    // rename's title would be missed. Both under the mutex.
    std::mutex summaries_mutex { };
    bool       updating_summaries { false };
    bool       summaries_again { false };
    // The status line says how far it is.
    bool reading_summaries { false };
    // Ctrl+K: comparing recordings, until Ctrl+K again. Only used on the
    // UI thread.
    bool comparing { false };
    // From scheduling the once over the store for recordings until its last
    // chunk, which updates the summaries: until then they'd read files
    // that are about to move. Used by jobs and the UI.
    std::atomic<bool> grouping_recordings { false };

    std::shared_ptr<WidgetStack>     widget_stack { nullptr };
    std::shared_ptr<ActivityDisplay> activity_display { nullptr };
    std::shared_ptr<SummariesScreen> summaries_screen { nullptr };
    std::shared_ptr<GearScreen>      gear_screen { nullptr };
    std::string                      thresholds_error { }; // Why the settings' thresholds can't be read
    std::string                      settings_error { };   // Why a settings file can't be read
    std::string                      font_error { };       // Why the font in the settings isn't used
    std::shared_ptr<StatusBar>       status { nullptr };
    std::shared_ptr<TopBar>          top_bar { nullptr };
    // Strava's descriptions in the background: whether its job is queued or
    // running, when to start it again, and whether a titles run that ended
    // while it ran wants it to look at the store again. Only used on the
    // UI thread. See specs/44-rate-limits.md.
    bool               describing { false };
    std::optional<i64> describe_at { };
    bool               describe_again { false };
    // Run from the command palette, for as long as the app runs.
    RecentCommands recent_commands { };
    // From gear.json: none without the file. A file that can't be read
    // leaves the gear read before. Only used on the UI thread.
    std::optional<GearList> gear { };
    // Why gear.json can't be read, as it was last read: a new error gets
    // a message box, one said before only the status line.
    std::string gear_error { };
    // From the settings' `backup.to`, or why it can't be read, in which
    // case nothing is backed up. See specs/71-backups.md.
    std::vector<std::string> backup_to { };
    std::string              backup_error { };
    // From scheduling a backup until it's done, so that there's one at a
    // time, and when to see next whether a destination is due. Only used
    // on the UI thread.
    bool backing_up { false };
    i64  backup_check_at { 0 };
    // What went wrong in the last automatic backup: the same again, such
    // as a disk that stays unplugged, isn't said again every hour.
    std::string backup_problems_said { };

    SweatTrails();
    static pSweatTrails the();

    void   initialize() override;
    void   process_input() override;
    bool   query_close() override;
    void   on_start() override;
    void   on_resize() override;
    void   on_terminate() override;
    void   files_dropped(std::vector<std::string> const &paths) override;
    EError read_settings();
    // Reads gear.json again, so that an edit shows without a restart: at
    // startup, and as the gear is shown. What's wrong with it goes on the
    // status line.
    void read_gear_file();
    void load_font();
    // The font file of this name in the font directories, if there is one.
    std::optional<fs::path> find_font(std::string_view name);
    // The pictures next to a layout, or with the built-in ones.
    static ImageFinder image_finder();
    StringList         get_font_dirs();
    void               terminate();
    void               set_message(std::string_view const &text);
    // An empty text, while a login waits, shows that it waits.
    void set_status(std::string_view const &text);
    void show_activity(Activity const &activity);
    // The graph's right-click menu at `at`, to extend the selection, or
    // from the mark, the record right-clicked.
    void selection_menu(Vector2 at);
    // Another recording of the activity on display, keeping the view.
    void show_recording(Activity const &recording);
    // While comparing, the activity on display is compared with another
    // recording of it: the main one, or recording 2 on the main one. The
    // one shown `before`, or the one it was compared with, is used rather
    // than loaded again if it's that one, as with Tab.
    void compare_if_on(std::shared_ptr<DisplayedActivity> const &before = nullptr);
    // Has the job read what's new in the store for the summaries, unless
    // it's doing that already.
    void update_summaries();
    // Starts fetching Strava's descriptions in the background, unless it's
    // doing that already, or Strava isn't set up for it.
    void describe_from_strava();
    // Backs up to the destinations in the settings, unless a backup is
    // running. The automatic backup only backs up to those that weren't in
    // the last day, and only says what it did.
    void               back_up(bool automatic);
    [[nodiscard]] bool showing_summaries() const;
    void               show_summaries(bool on);
    [[nodiscard]] bool showing_gear() const;
    void               show_gear(bool on);
    // Neither the totals nor the Gear screen.
    [[nodiscard]] bool showing_activity() const;
    // Where Zwift worlds' maps are cut into tiles.
    [[nodiscard]] fs::path zwift_cache() const { return storage.tiles_dir / "zwift"; }
    // Has the job cut the world into tiles, unless it's doing that already,
    // or failed to before.
    void prepare_zwift_world(ZwiftWorld const &world);
    // Renders a few of the overlay's frames, and says how far it is.
    void step_render();
    void stop_render();
};

}

inline std::ostream &operator<<(std::ostream &os, ST::JobType type)
{
    os << ST::value_to_string(type);
    return os;
}

inline std::ostream &operator<<(std::ostream &os, ST::NotificationType type)
{
    os << ST::value_to_string(type);
    return os;
}
