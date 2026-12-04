/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 *
 * Backups: an exact mirror of the parts of the data directory worth keeping,
 * in a folder of this machine's own in each of the destinations the user
 * set, such as iCloud Drive. See specs/71-backups.md.
 */

#pragma once

#include <array>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <Error.h>
#include <JSON.h>
#include <Logging.h>

namespace ST {

namespace fs = std::filesystem;

// The directories the backed-up files come from. On macOS they're one and
// the same; on Windows the settings roam, in %APPDATA%.
enum class BackupRoot {
    Data,
    Config,
    State,
};

// A file or directory, directly in its root, that is backed up.
struct BackedUpEntry {
    std::string_view name;
    BackupRoot       root;
};

// What's backed up, the one place that says so. Anything else, including
// files later features add, is left out until it's added here. The
// summaries and the map tiles are rebuilt, the inbox can be filled again,
// and the tokens and certificates are secrets that can be made again.
constexpr std::array<BackedUpEntry, 9> BackedUp { {
    { "activity", BackupRoot::Data },
    { "deleted", BackupRoot::Data },
    { "overlays", BackupRoot::Data },
    { "gear.json", BackupRoot::Data },
    { "garmin-unavailable.txt", BackupRoot::Data },
    { "wahoo-complete.txt", BackupRoot::Data },
    { "settings.json", BackupRoot::Config },
    { "overlay.json", BackupRoot::State },
    { "state", BackupRoot::State },
} };

// The machine's folder in a destination holds these as well as the backup.
constexpr std::string_view BackupMarker = "sweattrails-backup.json";
constexpr std::string_view BackupReadme = "README.txt";
// What a file is copied to before it's renamed into place, so that a backup
// cut off halfway leaves no half-written files.
constexpr std::string_view PartialSuffix = ".sweattrails-partial";

struct BackupSources {
    fs::path data { };
    fs::path config { };
    fs::path state { };

    [[nodiscard]] fs::path const &dir(BackupRoot root) const;
};

// Whether `relative`, a path as the backup lays it out, is backed up.
[[nodiscard]] bool is_backed_up(fs::path const &relative);
// Where the file at `relative` in the backup comes from. None if it isn't
// backed up.
[[nodiscard]] std::optional<fs::path> source_of(BackupSources const &sources, fs::path const &relative);

// The `backup.to` setting: the destinations, none without the setting.
[[nodiscard]] std::expected<std::vector<std::string>, std::string> decode_backup(std::optional<JSONValue> const &backup);

enum class BackupSystem {
    MacOS,
    Windows,
    Other,
};

// Where the shorthands "icloud" and "google-drive" look: the system's, or
// a test's.
struct BackupPlaces {
    BackupSystem          system { BackupSystem::Other };
    fs::path              home { };
    std::vector<fs::path> drive_roots { }; // On Windows, such as `G:\`
};

[[nodiscard]] BackupPlaces system_places();

// The folder a destination in the settings is: "icloud", "google-drive",
// or a path, with a leading `~` for the home directory. It must exist: a
// disk that isn't plugged in would otherwise get a backup on the internal
// disk, where it was mounted.
[[nodiscard]] std::expected<fs::path, std::string> resolve_destination(std::string_view entry, BackupPlaces const &places);
// What messages call a destination: "iCloud", "Google Drive", or its path.
[[nodiscard]] std::string destination_name(std::string_view entry);

// The computer's name as the system shows it, made fit to be a folder's
// name.
[[nodiscard]] std::string computer_name();
[[nodiscard]] std::string folder_safe(std::string_view name);
// `<destination>/SweatTrails Backup/<computer>`.
[[nodiscard]] fs::path machine_folder(fs::path const &destination, std::string_view computer);
// Makes the machine's folder in `destination`, which must exist, if it
// isn't there. Refuses one that has files but no marker: the mirror
// removes files, and the folder may be somewhere like ~/Documents.
[[nodiscard]] std::expected<fs::path, std::string> claim_folder(fs::path const &destination, std::string_view computer);
// When the last backup to `folder` finished, a Unix time. None if none
// did, the one after it didn't finish, or the marker can't be read.
[[nodiscard]] std::optional<i64> last_backup(fs::path const &folder);
// Says in the marker that a backup started, so that last_backup() doesn't
// count the one before it until this one finishes: one cut off is carried
// on by the next.
[[nodiscard]] std::expected<void, LibCError> mark_started(fs::path const &folder);
[[nodiscard]] std::expected<void, LibCError> write_marker(fs::path const &folder, i64 finished);
[[nodiscard]] std::string                    backup_readme(std::string_view computer);

struct FileState {
    fs::path           relative { };
    std::uintmax_t     size { 0 };
    fs::file_time_type modified { };

    bool operator==(FileState const &) const = default;
};

// The backed-up files, by their paths in the backup.
[[nodiscard]] std::expected<std::vector<FileState>, LibCError> list_sources(BackupSources const &sources);
// The files in the machine's folder, but for the marker and README.txt.
[[nodiscard]] std::expected<std::vector<FileState>, LibCError> list_backup(fs::path const &folder);

struct MirrorPlan {
    std::vector<fs::path> copy { };   // New, or changed since the last backup
    std::vector<fs::path> remove { }; // Gone from the sources
};

[[nodiscard]] MirrorPlan plan_mirror(std::vector<FileState> const &sources, std::vector<FileState> const &backup);

// Copies `from` to `to`, giving it `from`'s modification time, through a
// temporary file. False if `from` isn't there any more: a file that went
// since the backup was planned is passed over.
[[nodiscard]] std::expected<bool, LibCError> copy_into(fs::path const &from, fs::path const &to);
// Removes `relative` from `folder`, and the directories that leaves empty.
[[nodiscard]] std::expected<void, LibCError> remove_from(fs::path const &folder, fs::path const &relative);

// How a backup to one destination went.
struct DestinationReport {
    std::string name { };
    size_t      copied { 0 };
    size_t      removed { 0 };
    bool        fresh { false }; // Automatic, and backed up less than a day ago
    std::string error { };       // Why it was skipped or stopped
};

// A day: how old a destination's backup gets before the automatic backup
// backs it up again.
constexpr i64 BackupInterval = 24 * 60 * 60;

// A backup to each of the destinations in turn, a step at a time, so that
// the job can let others run in between.
struct BackupRun {
    BackupSources            sources { };
    BackupPlaces             places { };
    std::string              computer { };
    std::vector<std::string> destinations { };
    bool                     automatic { false };

    // The destination being backed up, from its first step: its folder,
    // what to do there, the next file to remove and to copy, and the files
    // copied.
    size_t                  next { 0 };
    std::optional<fs::path> folder { };
    MirrorPlan              plan { };
    size_t                  next_remove { 0 };
    size_t                  next_copy { 0 };
    size_t                  copied { 0 };

    std::vector<DestinationReport> reports { };

    [[nodiscard]] bool done() const { return next >= destinations.size(); }
    // Starts the next destination, or removes and copies up to `budget`
    // files there, or finishes it. `now` is a Unix time.
    void step(size_t budget, i64 now);
};

// What the status line says when a backup is done: the files copied and
// removed per destination, and the destinations that were skipped or
// failed. Empty if there's nothing to say: every destination was fresh.
[[nodiscard]] std::string backup_summary(std::vector<DestinationReport> const &reports);
// The destinations that were skipped or failed, and why, a line each, for
// a message box. Empty if there were none.
[[nodiscard]] std::string backup_problems(std::vector<DestinationReport> const &reports);

}
