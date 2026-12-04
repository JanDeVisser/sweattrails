/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <chrono>
#include <filesystem>
#include <string>

#include <FileIO.h>

#include <storage/Backup.h>

#include <TempDir.h>
#include <TestApp.h>

namespace ST::Test {

namespace {

namespace fs = std::filesystem;

void write(fs::path const &path, std::string_view contents)
{
    fs::create_directories(path.parent_path());
    MUST(write_file_by_name(path.string(), contents));
}

// A destination as a string, as CHECK_EQ prints it: its path, or its error.
std::string text(std::expected<fs::path, std::string> const &folder)
{
    return folder ? folder->string() : std::format("error: {}", folder.error());
}

std::vector<std::string> strings(std::vector<fs::path> const &paths)
{
    std::vector<std::string> ret;
    for (auto const &path : paths) {
        ret.push_back(path.string());
    }
    return ret;
}

std::string read(fs::path const &path)
{
    return read_file_by_name(path.string()).value_or("<missing>");
}

// A data directory with a file of each kind, backed up or not, and a
// separate config directory, as on Windows.
struct Fixture {
    TempDir       dir { "backup" };
    BackupSources sources { };
    fs::path      destination { };

    Fixture()
    {
        sources = { .data = dir.path / "data", .config = dir.path / "config", .state = dir.path / "data" };
        destination = dir.path / "disk";
        fs::create_directories(destination);
        write(sources.data / "activity" / "2026" / "01" / "run.fit", "fit");
        write(sources.data / "activity" / "2026" / "01" / "run.json", "{}");
        write(sources.data / "deleted" / "2025" / "12" / "old.fit", "old");
        write(sources.data / "gear.json", "gear");
        write(sources.data / "state", "state");
        write(sources.config / "settings.json", "settings");
        write(sources.data / "summaries.json", "computed");
        write(sources.data / "tiles" / "1" / "2" / "3.png", "tile");
        write(sources.data / "inbox" / "new.fit", "inbox");
        write(sources.data / "strava-tokens.json", "secret");
        write(sources.data / "localhost.pem", "secret");
        write(sources.data / "something-new.json", "later feature");
    }

    [[nodiscard]] BackupRun run(bool automatic = false) const
    {
        return BackupRun {
            .sources = sources,
            .places = { .system = BackupSystem::MacOS, .home = dir.path / "home" },
            .computer = "Jan's Mac",
            .destinations = { destination.string() },
            .automatic = automatic,
        };
    }

    [[nodiscard]] fs::path folder() const { return machine_folder(destination, "Jan's Mac"); }
};

// Runs `run` to its end, a few files at a time, as the job does.
void finish(BackupRun &run, i64 now = 1'800'000'000)
{
    for (auto steps = 0; !run.done() && steps < 1000; ++steps) {
        run.step(2, now);
    }
    CHECK(run.done());
}

void test_what_is_backed_up()
{
    CHECK(is_backed_up("activity/2026/01/run.fit"));
    CHECK(is_backed_up("deleted/2025/12/old.json"));
    CHECK(is_backed_up("overlays/mine.json"));
    CHECK(is_backed_up("gear.json"));
    CHECK(is_backed_up("settings.json"));
    CHECK(is_backed_up("overlay.json"));
    CHECK(is_backed_up("state"));
    CHECK(is_backed_up("garmin-unavailable.txt"));
    CHECK(is_backed_up("wahoo-complete.txt"));
    CHECK(!is_backed_up("summaries.json"));
    CHECK(!is_backed_up("recordings-grouped"));
    CHECK(!is_backed_up("tiles/1/2/3.png"));
    CHECK(!is_backed_up("inbox/new.fit"));
    CHECK(!is_backed_up("strava-tokens.json"));
    CHECK(!is_backed_up("wahoo-tokens.json"));
    CHECK(!is_backed_up("localhost-key.pem"));
    CHECK(!is_backed_up("something-new.json"));
    CHECK(!is_backed_up(""));

    BackupSources const sources { .data = "/d", .config = "/c", .state = "/s" };
    CHECK_EQ(source_of(sources, "activity/x.fit").value_or("none").string(), fs::path { "/d/activity/x.fit" }.string());
    CHECK_EQ(source_of(sources, "settings.json").value_or("none").string(), fs::path { "/c/settings.json" }.string());
    CHECK_EQ(source_of(sources, "overlay.json").value_or("none").string(), fs::path { "/s/overlay.json" }.string());
    CHECK(!source_of(sources, "tiles/x.png"));
}

void test_decode_backup()
{
    auto const decode = [](std::string_view text) {
        return decode_backup(JSONValue::deserialize(text).value());
    };
    CHECK(decode_backup(std::nullopt).value().empty());
    CHECK(decode("{}").value().empty());
    CHECK(decode(R"({ "to": [] })").value().empty());
    auto const to = decode(R"({ "to": ["icloud", "~/Backups"] })");
    CHECK_EQ(to.value_or(std::vector<std::string> { }), (std::vector<std::string> { "icloud", "~/Backups" }));
    CHECK(!decode(R"(["icloud"])"));
    CHECK(!decode(R"({ "to": "icloud" })"));
    CHECK(!decode(R"({ "to": ["icloud", 3] })"));
}

void test_resolve_icloud()
{
    TempDir      dir { "backup-icloud" };
    BackupPlaces mac { .system = BackupSystem::MacOS, .home = dir.path };
    CHECK(!resolve_destination("icloud", mac));
    auto const drive = dir.path / "Library" / "Mobile Documents" / "com~apple~CloudDocs";
    fs::create_directories(drive);
    CHECK_EQ(text(resolve_destination("icloud", mac)), (drive).string());

    BackupPlaces windows { .system = BackupSystem::Windows, .home = dir.path };
    CHECK(!resolve_destination("icloud", windows));
    fs::create_directories(dir.path / "iCloudDrive");
    CHECK_EQ(text(resolve_destination("icloud", windows)), (dir.path / "iCloudDrive").string());

    CHECK(!resolve_destination("icloud", BackupPlaces { .home = dir.path }));
}

void test_resolve_google_drive()
{
    TempDir      dir { "backup-google" };
    BackupPlaces mac { .system = BackupSystem::MacOS, .home = dir.path };
    auto const   storage = dir.path / "Library" / "CloudStorage";
    fs::create_directories(storage / "Dropbox");
    CHECK(!resolve_destination("google-drive", mac));
    fs::create_directories(storage / "GoogleDrive-jan@example.com" / "My Drive");
    CHECK_EQ(text(resolve_destination("google-drive", mac)), (storage / "GoogleDrive-jan@example.com" / "My Drive").string());
    fs::create_directories(storage / "GoogleDrive-other@example.com" / "My Drive");
    auto const two = resolve_destination("google-drive", mac);
    CHECK(!two);
    CHECK(two.error().contains("more than one account"));

    BackupPlaces windows { .system = BackupSystem::Windows, .home = dir.path, .drive_roots = { dir.path / "C", dir.path / "G" } };
    fs::create_directories(dir.path / "C");
    CHECK(!resolve_destination("google-drive", windows));
    fs::create_directories(dir.path / "G" / "My Drive");
    CHECK_EQ(text(resolve_destination("google-drive", windows)), (dir.path / "G" / "My Drive").string());
}

void test_resolve_path()
{
    TempDir      dir { "backup-path" };
    BackupPlaces places { .system = BackupSystem::MacOS, .home = dir.path };
    auto const   missing = dir.path / "Volumes" / "Backup";
    CHECK(!resolve_destination(missing.string(), places));
    // A disk that isn't plugged in isn't made on the internal disk.
    CHECK(!fs::exists(missing));
    fs::create_directories(dir.path / "Backups");
    CHECK_EQ(text(resolve_destination("~/Backups", places)), (dir.path / "Backups").string());
    CHECK_EQ(text(resolve_destination((dir.path / "Backups").string(), places)), (dir.path / "Backups").string());
    CHECK(!resolve_destination("Backups", places));

    CHECK_EQ(destination_name("icloud"), "iCloud");
    CHECK_EQ(destination_name("google-drive"), "Google Drive");
    CHECK_EQ(destination_name("~/Backups"), "~/Backups");
}

void test_folder_safe()
{
    CHECK_EQ(folder_safe("Jan's MacBook Pro"), "Jan's MacBook Pro");
    CHECK_EQ(folder_safe("a/b:c\\d"), "a-b-c-d");
    CHECK_EQ(folder_safe(" .hidden. "), "hidden");
    CHECK_EQ(folder_safe(""), "Computer");
    auto const name = computer_name();
    CHECK(!name.empty());
    CHECK(!name.contains('/'));
    CHECK(!name.contains(':'));
}

void test_plan_mirror()
{
    auto const t = fs::file_time_type::clock::now();
    using std::chrono::seconds;
    std::vector<FileState> const sources {
        { .relative = "new", .size = 1, .modified = t },
        { .relative = "same", .size = 1, .modified = t },
        { .relative = "bigger", .size = 2, .modified = t },
        { .relative = "newer", .size = 1, .modified = t + seconds { 10 } },
        { .relative = "coarse", .size = 1, .modified = t + seconds { 1 } },
    };
    std::vector<FileState> const backup {
        { .relative = "same", .size = 1, .modified = t },
        { .relative = "bigger", .size = 1, .modified = t },
        { .relative = "newer", .size = 1, .modified = t },
        { .relative = "coarse", .size = 1, .modified = t },
        { .relative = "gone", .size = 1, .modified = t },
    };
    auto const plan = plan_mirror(sources, backup);
    CHECK_EQ(strings(plan.copy), (std::vector<std::string> { "new", "bigger", "newer" }));
    CHECK_EQ(strings(plan.remove), (std::vector<std::string> { "gone" }));
}

void test_claim_folder()
{
    TempDir dir { "backup-claim" };
    CHECK(!claim_folder(dir.path / "missing", "mac"));
    CHECK(!fs::exists(dir.path / "missing"));

    auto const folder = claim_folder(dir.path, "mac");
    CHECK(folder.has_value());
    CHECK(fs::exists(machine_folder(dir.path, "mac") / BackupMarker));
    CHECK(!last_backup(machine_folder(dir.path, "mac")));
    write(machine_folder(dir.path, "mac") / "activity" / "a.fit", "a");
    CHECK(claim_folder(dir.path, "mac").has_value());

    // Someone else's files: not ours to remove.
    write(machine_folder(dir.path, "other") / "letter.txt", "dear");
    CHECK(!claim_folder(dir.path, "other"));
    CHECK_EQ(read(machine_folder(dir.path, "other") / "letter.txt"), "dear");

    // An empty folder is fine.
    fs::create_directories(machine_folder(dir.path, "empty"));
    CHECK(claim_folder(dir.path, "empty").has_value());

    CHECK(write_marker(machine_folder(dir.path, "mac"), 1'800'000'000).has_value());
    CHECK_EQ(last_backup(machine_folder(dir.path, "mac")).value_or(0), 1'800'000'000);
}

void test_first_backup()
{
    Fixture f;
    auto    run = f.run();
    finish(run);
    auto const folder = f.folder();
    CHECK_EQ(read(folder / "activity" / "2026" / "01" / "run.fit"), "fit");
    CHECK_EQ(read(folder / "activity" / "2026" / "01" / "run.json"), "{}");
    CHECK_EQ(read(folder / "deleted" / "2025" / "12" / "old.fit"), "old");
    CHECK_EQ(read(folder / "gear.json"), "gear");
    CHECK_EQ(read(folder / "state"), "state");
    CHECK_EQ(read(folder / "settings.json"), "settings");
    CHECK(!fs::exists(folder / "summaries.json"));
    CHECK(!fs::exists(folder / "tiles"));
    CHECK(!fs::exists(folder / "inbox"));
    CHECK(!fs::exists(folder / "strava-tokens.json"));
    CHECK(!fs::exists(folder / "localhost.pem"));
    CHECK(!fs::exists(folder / "something-new.json"));
    CHECK(read(folder / BackupReadme).contains("Jan's Mac"));
    CHECK_EQ(last_backup(folder).value_or(0), 1'800'000'000);
    CHECK(fs::last_write_time(folder / "gear.json") == fs::last_write_time(f.sources.data / "gear.json"));

    CHECK_EQ(run.reports.size(), 1uz);
    CHECK_EQ(run.reports.front().copied, 6uz);
    CHECK_EQ(run.reports.front().removed, 0uz);
    CHECK(run.reports.front().error.empty());

    // Nothing changed: nothing copied.
    auto again = f.run();
    finish(again);
    CHECK_EQ(again.reports.front().copied, 0uz);
    CHECK_EQ(again.reports.front().removed, 0uz);
    CHECK_EQ(backup_summary(again.reports), std::format("Backed up to {}, nothing changed", f.destination.string()));
}

void test_changes_are_mirrored()
{
    Fixture f;
    auto    run = f.run();
    finish(run);

    auto const later = fs::last_write_time(f.sources.data / "gear.json") + std::chrono::seconds { 60 };
    write(f.sources.data / "gear.json", "more gear");
    fs::last_write_time(f.sources.data / "gear.json", later);
    write(f.sources.data / "activity" / "2026" / "02" / "ride.fit", "ride");
    fs::remove(f.sources.data / "activity" / "2026" / "01" / "run.fit");
    fs::remove(f.sources.data / "activity" / "2026" / "01" / "run.json");
    // Left by a backup that was cut off.
    write(f.folder() / "deleted" / "x.fit.sweattrails-partial", "half");

    auto again = f.run();
    finish(again);
    auto const folder = f.folder();
    CHECK_EQ(read(folder / "gear.json"), "more gear");
    CHECK_EQ(read(folder / "activity" / "2026" / "02" / "ride.fit"), "ride");
    CHECK(!fs::exists(folder / "activity" / "2026" / "01"));
    CHECK(fs::exists(folder / "activity" / "2026"));
    CHECK(!fs::exists(folder / "deleted" / "x.fit.sweattrails-partial"));
    CHECK(fs::exists(folder / BackupMarker));
    CHECK(fs::exists(folder / BackupReadme));
    CHECK_EQ(again.reports.front().copied, 2uz);
    CHECK_EQ(again.reports.front().removed, 3uz);
    CHECK_EQ(backup_summary(again.reports), std::format("Backed up to {}, 2 copied and 3 removed", f.destination.string()));
}

void test_missing_destination_doesnt_stop_others()
{
    Fixture    f;
    auto       run = f.run();
    auto const missing = (f.dir.path / "unplugged").string();
    run.destinations = { missing, f.destination.string() };
    finish(run);
    CHECK_EQ(run.reports.size(), 2uz);
    CHECK(!run.reports[0].error.empty());
    CHECK(run.reports[1].error.empty());
    CHECK_EQ(read(f.folder() / "gear.json"), "gear");
    CHECK(!fs::exists(missing));
    CHECK(backup_problems(run.reports).starts_with(std::format("Couldn't back up to {}: ", missing)));
    CHECK(backup_summary(run.reports).ends_with(std::format("Couldn't back up to {}", missing)));
}

void test_automatic_skips_fresh()
{
    Fixture f;
    auto    first = f.run(true);
    finish(first, 1'800'000'000);
    write(f.sources.data / "activity" / "new.fit", "new");

    auto fresh = f.run(true);
    finish(fresh, 1'800'000'000 + BackupInterval - 1);
    CHECK(fresh.reports.front().fresh);
    CHECK(!fs::exists(f.folder() / "activity" / "new.fit"));
    CHECK(backup_summary(fresh.reports).empty());

    // Back up now doesn't wait.
    auto now = f.run(false);
    finish(now, 1'800'000'000 + 10);
    CHECK_EQ(read(f.folder() / "activity" / "new.fit"), "new");

    auto stale = f.run(true);
    finish(stale, 1'800'000'010 + BackupInterval);
    CHECK(!stale.reports.front().fresh);
}

void test_failed_copy_is_tried_again()
{
    Fixture f;
    auto    first = f.run();
    finish(first, 1'800'000'000);
    write(f.sources.data / "activity" / "new.fit", "new");
    // As a full disk would: nothing can be written where the file goes.
    auto const activity = f.folder() / "activity";
    fs::permissions(activity, fs::perms::owner_write, fs::perm_options::remove);

    auto again = f.run();
    finish(again, 1'800'000'000 + BackupInterval * 2);
    CHECK(!again.reports.front().error.empty());
    // Not finished: the next automatic backup tries again, within the day.
    CHECK(!last_backup(f.folder()));
    CHECK(!fs::exists(activity / "new.fit"));
    fs::permissions(activity, fs::perms::owner_write, fs::perm_options::add);
    auto retry = f.run(true);
    finish(retry, 1'800'000'000 + BackupInterval * 2 + 60);
    CHECK_EQ(read(activity / "new.fit"), "new");
}

// The store changes between the chunks of a backup: a file that went since
// the plan was made is passed over, and the next backup catches up.
void test_store_changes_between_chunks()
{
    Fixture f;
    auto    run = f.run();
    run.step(1, 1'800'000'000); // Plans, and removes
    CHECK(run.folder.has_value());
    fs::remove(f.sources.data / "activity" / "2026" / "01" / "run.fit");
    write(f.sources.data / "activity" / "added.fit", "added");
    finish(run);
    CHECK(run.reports.front().error.empty());
    CHECK(!fs::exists(f.folder() / "activity" / "2026" / "01" / "run.fit"));
    CHECK(!fs::exists(f.folder() / "activity" / "added.fit"));
    CHECK_EQ(run.reports.front().copied, 5uz);

    auto again = f.run();
    finish(again);
    CHECK_EQ(read(f.folder() / "activity" / "added.fit"), "added");
    CHECK_EQ(again.reports.front().copied, 1uz);
}

// The mirror removes only inside the machine's folder, whatever's in it.
void test_mirror_stays_in_the_machines_folder()
{
    Fixture f;
    auto    first = f.run();
    finish(first);
    // A neighbor's backup, and a link out of the folder.
    auto const neighbor = f.destination / "SweatTrails Backup" / "Other Mac";
    write(neighbor / "activity" / "theirs.fit", "theirs");
    write(neighbor / BackupMarker, "{}");
    write(f.destination / "Documents" / "important.txt", "important");
    std::error_code ec { };
    fs::create_symlink(f.destination / "Documents", f.folder() / "activity" / "link", ec);
    fs::create_symlink(f.destination / "Documents" / "important.txt", f.folder() / "deleted" / "link.txt", ec);
    // Everything's gone from the sources.
    fs::remove_all(f.sources.data / "activity");
    fs::remove_all(f.sources.data / "deleted");

    auto again = f.run();
    finish(again);
    CHECK_EQ(read(neighbor / "activity" / "theirs.fit"), "theirs");
    CHECK_EQ(read(f.destination / "Documents" / "important.txt"), "important");
    CHECK(fs::exists(neighbor / BackupMarker));

    // A computer's name can't climb out of its place.
    CHECK_EQ(folder_safe(".."), "Computer");
    CHECK_EQ(folder_safe("../x"), "-x");
    CHECK(machine_folder(f.destination, folder_safe("../..")).string().starts_with((f.destination / "SweatTrails Backup").string()));
}

// A backup that can't see a part of the store mustn't take that part for
// gone, and remove its copy.
void test_unreadable_source_doesnt_wipe_the_backup()
{
    Fixture f;
    auto    first = f.run();
    finish(first);
    auto const activity = f.sources.data / "activity";
    fs::permissions(activity, fs::perms::owner_all, fs::perm_options::remove);

    auto again = f.run();
    finish(again);
    fs::permissions(activity, fs::perms::owner_all, fs::perm_options::add);
    CHECK_EQ(read(f.folder() / "activity" / "2026" / "01" / "run.fit"), "fit");
}

// Removing counts against a step's budget, as copying does, so that a
// backup after deleting many activities doesn't hold up the other jobs.
void test_removals_are_chunked()
{
    Fixture f;
    for (auto i = 0; i < 5; ++i) {
        write(f.sources.data / "deleted" / std::format("{}.fit", i), "deleted");
    }
    auto first = f.run();
    finish(first);
    for (auto i = 0; i < 5; ++i) {
        fs::remove(f.sources.data / "deleted" / std::format("{}.fit", i));
    }
    auto again = f.run();
    again.step(2, 1'800'000'000); // Plans
    CHECK_EQ(again.plan.remove.size(), 5uz);
    again.step(2, 1'800'000'000);
    CHECK_EQ(again.next_remove, 2uz);
    CHECK(fs::exists(f.folder() / "deleted" / "4.fit"));
    finish(again);
    CHECK(!fs::exists(f.folder() / "deleted" / "4.fit"));
    CHECK_EQ(again.reports.front().removed, 5uz);
}

// A read-only file's copy can be replaced: Windows doesn't rename over a
// read-only file.
void test_read_only_source()
{
    Fixture    f;
    auto const gear = f.sources.data / "gear.json";
    fs::permissions(gear, fs::perms::owner_write, fs::perm_options::remove);
    auto first = f.run();
    finish(first);
    auto const copy = fs::status(f.folder() / "gear.json").permissions();
    CHECK((copy & fs::perms::owner_write) != fs::perms::none);
    fs::permissions(gear, fs::perms::owner_write, fs::perm_options::add);
}

// A part of the store that can't be looked at isn't taken for gone.
void test_unseen_source_doesnt_wipe_the_backup()
{
    Fixture f;
    auto    first = f.run();
    finish(first);
    fs::permissions(f.sources.data, fs::perms::owner_exec, fs::perm_options::remove);
    auto again = f.run();
    finish(again);
    fs::permissions(f.sources.data, fs::perms::owner_exec, fs::perm_options::add);
    CHECK(!again.reports.front().error.empty());
    CHECK_EQ(read(f.folder() / "activity" / "2026" / "01" / "run.fit"), "fit");
    CHECK_EQ(read(f.folder() / "gear.json"), "gear");
}

// A data directory without activities, such as one that's missing, doesn't
// empty a backup that has them.
void test_store_without_activities_doesnt_wipe_the_backup()
{
    Fixture f;
    auto    first = f.run();
    finish(first);
    fs::remove_all(f.sources.data / "activity");
    auto again = f.run();
    finish(again);
    CHECK(again.reports.front().error.contains("no activities"));
    CHECK_EQ(read(f.folder() / "activity" / "2026" / "01" / "run.fit"), "fit");

    // Without activities in the backup either, it's backed up as usual.
    fs::remove_all(f.folder() / "activity");
    auto empty = f.run();
    finish(empty);
    CHECK(empty.reports.front().error.empty());
}

// A clock that was wrong once leaves a time in the future in the marker.
void test_marker_from_the_future_doesnt_silence_the_backup()
{
    Fixture f;
    auto    first = f.run();
    finish(first, 1'800'000'000 + 365 * BackupInterval);
    auto again = f.run(true);
    finish(again, 1'800'000'000 + BackupInterval);
    CHECK(!again.reports.front().fresh);
}

// A backup cut off before it finished, of a destination that had a finished
// one less than a day ago, is carried on by the next automatic backup.
void test_cut_off_backup_carries_on()
{
    Fixture f;
    auto    first = f.run(true);
    finish(first, 1'800'000'000);
    write(f.sources.data / "activity" / "new.fit", "new");
    auto cut = f.run(false);
    cut.step(1, 1'800'000'100);
    CHECK(cut.folder.has_value());
    // Quit here: the run isn't finished.
    auto next = f.run(true);
    finish(next, 1'800'000'200);
    CHECK_EQ(read(f.folder() / "activity" / "new.fit"), "new");
}

// A destination that can't be claimed isn't written to, and nothing is
// removed from it.
void test_foreign_folder_is_left_alone()
{
    Fixture f;
    write(f.folder() / "taxes.pdf", "taxes");
    auto run = f.run();
    finish(run);
    CHECK(!run.reports.front().error.empty());
    CHECK_EQ(read(f.folder() / "taxes.pdf"), "taxes");
    CHECK(!fs::exists(f.folder() / BackupMarker));
}

}

}

int main()
{
    using namespace ST::Test;
    test_what_is_backed_up();
    test_decode_backup();
    test_resolve_icloud();
    test_resolve_google_drive();
    test_resolve_path();
    test_folder_safe();
    test_plan_mirror();
    test_claim_folder();
    test_first_backup();
    test_changes_are_mirrored();
    test_missing_destination_doesnt_stop_others();
    test_automatic_skips_fresh();
    test_failed_copy_is_tried_again();
    test_store_changes_between_chunks();
    test_mirror_stays_in_the_machines_folder();
    test_unreadable_source_doesnt_wipe_the_backup();
    test_marker_from_the_future_doesnt_silence_the_backup();
    test_unseen_source_doesnt_wipe_the_backup();
    test_removals_are_chunked();
    test_read_only_source();
    test_store_without_activities_doesnt_wipe_the_backup();
    test_cut_off_backup_carries_on();
    test_foreign_folder_is_left_alone();
    return test_result();
}
