/*
 * Copyright (c) 2026, Jan de Visser <jan@finiandarcy.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <algorithm>
#include <chrono>
#include <format>
#include <map>
#include <system_error>

#ifdef __APPLE__
#include <SystemConfiguration/SystemConfiguration.h>
#elif defined(_WIN32)
#include <Win32.h>
#else
#include <unistd.h>
#endif

#include <Date.h>
#include <FileIO.h>
#include <Logging.h>
#include <StringUtil.h>

#include <storage/Backup.h>

namespace ST {

fs::path const &BackupSources::dir(BackupRoot root) const
{
    switch (root) {
    case BackupRoot::Data:
        return data;
    case BackupRoot::Config:
        return config;
    case BackupRoot::State:
        return state;
    }
    return data;
}

namespace {

std::optional<BackedUpEntry> entry_of(fs::path const &relative)
{
    if (relative.empty() || relative.is_absolute()) {
        return { };
    }
    auto const first = relative.begin()->string();
    auto const it = std::ranges::find_if(BackedUp, [&first](BackedUpEntry const &entry) { return entry.name == first; });
    if (it == BackedUp.end()) {
        return { };
    }
    return *it;
}

}

bool is_backed_up(fs::path const &relative)
{
    return entry_of(relative).has_value();
}

std::optional<fs::path> source_of(BackupSources const &sources, fs::path const &relative)
{
    auto const entry = entry_of(relative);
    if (!entry) {
        return { };
    }
    return sources.dir(entry->root) / relative;
}

std::expected<std::vector<std::string>, std::string> decode_backup(std::optional<JSONValue> const &backup)
{
    if (!backup || backup->is_null()) {
        return std::vector<std::string> { };
    }
    if (!backup->is_object()) {
        return std::unexpected(std::string { "`backup` isn't an object" });
    }
    if (!backup->has("to")) {
        return std::vector<std::string> { };
    }
    auto const to = backup->try_get_array<std::string>("to");
    if (!to) {
        return std::unexpected(std::string { "`backup.to` isn't a list of folders" });
    }
    return *to;
}

BackupPlaces system_places()
{
#ifdef __APPLE__
    return { .system = BackupSystem::MacOS, .home = home_dir() };
#elif defined(_WIN32)
    BackupPlaces places { .system = BackupSystem::Windows, .home = home_dir() };
    // From C: on: A: and B: are floppies, slow to ask when there's none.
    auto const drives = GetLogicalDrives();
    for (auto letter = 'C'; letter <= 'Z'; ++letter) {
        if ((drives & (1u << (letter - 'A'))) != 0) {
            places.drive_roots.emplace_back(std::format("{}:\\", letter));
        }
    }
    return places;
#else
    return { .system = BackupSystem::Other, .home = home_dir() };
#endif
}

namespace {

bool directory_exists(fs::path const &path)
{
    std::error_code ec { };
    return fs::is_directory(path, ec);
}

constexpr std::string_view NotThere = "Is the disk plugged in, or the app that syncs it installed and signed in?";

std::expected<fs::path, std::string> icloud_drive(BackupPlaces const &places)
{
    fs::path folder;
    switch (places.system) {
    case BackupSystem::MacOS:
        folder = places.home / "Library" / "Mobile Documents" / "com~apple~CloudDocs";
        break;
    case BackupSystem::Windows:
        folder = places.home / "iCloudDrive";
        break;
    case BackupSystem::Other:
        return std::unexpected(std::string { "iCloud Drive isn't available on this system" });
    }
    if (!directory_exists(folder)) {
        return std::unexpected(std::format("iCloud Drive isn't there, at {}. Is iCloud Drive turned on?", folder.string()));
    }
    return folder;
}

// My Drive of each Google account that Google Drive for desktop has.
std::vector<fs::path> google_drives(BackupPlaces const &places)
{
    std::vector<fs::path> drives;
    switch (places.system) {
    case BackupSystem::MacOS: {
        std::error_code ec { };
        for (fs::directory_iterator it { places.home / "Library" / "CloudStorage", ec }; !ec && it != fs::directory_iterator { }; it.increment(ec)) {
            auto const my_drive = it->path() / "My Drive";
            if (it->path().filename().string().starts_with("GoogleDrive-") && directory_exists(my_drive)) {
                drives.push_back(my_drive);
            }
        }
        break;
    }
    case BackupSystem::Windows:
        for (auto const &root : places.drive_roots) {
            if (directory_exists(root / "My Drive")) {
                drives.push_back(root / "My Drive");
            }
        }
        break;
    case BackupSystem::Other:
        break;
    }
    std::ranges::sort(drives);
    return drives;
}

std::expected<fs::path, std::string> google_drive(BackupPlaces const &places)
{
    if (places.system == BackupSystem::Other) {
        return std::unexpected(std::string { "Google Drive for desktop isn't available on this system" });
    }
    auto const drives = google_drives(places);
    if (drives.empty()) {
        return std::unexpected(std::string {
            "Google Drive isn't there. Is Google Drive for desktop installed and signed in? "
            "Otherwise, put the path of the folder in `backup.to`" });
    }
    if (drives.size() > 1) {
        return std::unexpected(std::string {
            "Google Drive for desktop has more than one account signed in. "
            "Put the path of the My Drive to back up to in `backup.to`" });
    }
    return drives.front();
}

fs::path expand_home(std::string_view entry, fs::path const &home)
{
    if (entry == "~") {
        return home;
    }
    if (entry.starts_with("~/") || entry.starts_with("~\\")) {
        return home / fs::path { entry.substr(2) };
    }
    return fs::path { entry };
}

}

std::expected<fs::path, std::string> resolve_destination(std::string_view entry, BackupPlaces const &places)
{
    if (entry == "icloud") {
        return icloud_drive(places);
    }
    if (entry == "google-drive") {
        return google_drive(places);
    }
    auto const folder = expand_home(entry, places.home);
    if (!folder.is_absolute()) {
        return std::unexpected(std::format("{} isn't a full path, from the root or `~`", entry));
    }
    if (!directory_exists(folder)) {
        return std::unexpected(std::format("{} isn't there. {}", entry, NotThere));
    }
    return folder;
}

std::string destination_name(std::string_view entry)
{
    if (entry == "icloud") {
        return "iCloud";
    }
    if (entry == "google-drive") {
        return "Google Drive";
    }
    return std::string { entry };
}

std::string computer_name()
{
    std::string name;
#ifdef __APPLE__
    if (auto const cf = SCDynamicStoreCopyComputerName(nullptr, nullptr); cf != nullptr) {
        auto const  length = CFStringGetMaximumSizeForEncoding(CFStringGetLength(cf), kCFStringEncodingUTF8) + 1;
        std::string buffer(static_cast<size_t>(length), '\0');
        if (CFStringGetCString(cf, buffer.data(), length, kCFStringEncodingUTF8)) {
            name = buffer.c_str();
        }
        CFRelease(cf);
    }
#elif defined(_WIN32)
    // The device name that Settings shows.
    DWORD size { 0 };
    GetComputerNameExW(ComputerNameDnsHostname, nullptr, &size);
    std::wstring buffer(size, L'\0');
    if (GetComputerNameExW(ComputerNameDnsHostname, buffer.data(), &size)) {
        buffer.resize(size);
        name = from_wide(buffer);
    }
#else
    std::array<char, 256> buffer { };
    if (gethostname(buffer.data(), buffer.size() - 1) == 0) {
        name = buffer.data();
    }
#endif
    return folder_safe(name);
}

std::string folder_safe(std::string_view name)
{
    std::string ret;
    for (auto const ch : name) {
        auto const forbidden = std::string_view { "/\\:*?\"<>|" }.contains(ch) || static_cast<unsigned char>(ch) < 0x20;
        ret += forbidden ? '-' : ch;
    }
    // Windows drops trailing dots and spaces from a folder's name, and a
    // leading dot hides it elsewhere.
    auto const first = ret.find_first_not_of(". ");
    if (first == std::string::npos) {
        return "Computer";
    }
    auto const last = ret.find_last_not_of(". ");
    return ret.substr(first, last - first + 1);
}

fs::path machine_folder(fs::path const &destination, std::string_view computer)
{
    return destination / "SweatTrails Backup" / fs::path { computer };
}

std::expected<fs::path, std::string> claim_folder(fs::path const &destination, std::string_view computer)
{
    if (!directory_exists(destination)) {
        return std::unexpected(std::format("{} isn't there. {}", destination.string(), NotThere));
    }
    auto const      folder = machine_folder(destination, computer);
    auto const      marker = folder / BackupMarker;
    std::error_code ec { };
    if (fs::exists(marker, ec)) {
        return folder;
    }
    if (directory_exists(folder) && !fs::is_empty(folder, ec)) {
        return std::unexpected(std::format(
            "{} has files that aren't a SweatTrails backup, and a backup would remove them. "
            "Move them, or back up somewhere else",
            folder.string()));
    }
    if (fs::create_directories(folder, ec); ec) {
        return std::unexpected(std::format("Can't make {}: {}", folder.string(), ec.message()));
    }
    // Marked as ours before any file is copied, so that a backup cut off
    // halfway can carry on.
    if (auto const written = write_file_atomically(marker, "{}\n"); !written) {
        return std::unexpected(std::format("Can't write {}: {}", marker.string(), written.error().to_string()));
    }
    return folder;
}

std::optional<i64> last_backup(fs::path const &folder)
{
    auto const text = read_file_by_name((folder / BackupMarker).string());
    if (!text) {
        return { };
    }
    auto const json = JSONValue::deserialize(*text);
    if (!json) {
        return { };
    }
    auto const finished = json->try_get<std::string>("finished");
    if (!finished || json->try_get<bool>("unfinished").value_or(false)) {
        return { };
    }
    auto const time = DateTime::parse_iso8601(*finished);
    if (!time) {
        return { };
    }
    return static_cast<i64>(time->timestamp);
}

std::expected<void, LibCError> mark_started(fs::path const &folder)
{
    auto const path = folder / BackupMarker;
    auto       marker = JSONValue::object();
    if (auto const text = read_file_by_name(path.string()); text) {
        if (auto json = JSONValue::deserialize(*text); json && json->is_object()) {
            marker = std::move(*json);
        }
    }
    marker["unfinished"] = JSONValue { true };
    return write_file_atomically(path, marker.serialize(true) + "\n");
}

std::expected<void, LibCError> write_marker(fs::path const &folder, i64 finished)
{
    auto const at = std::chrono::sys_seconds { std::chrono::seconds { finished } };
    auto       marker = JSONValue::object();
    marker["finished"] = JSONValue { std::format("{:%FT%TZ}", at) };
    return write_file_atomically(folder / BackupMarker, marker.serialize(true) + "\n");
}

std::string backup_readme(std::string_view computer)
{
    return std::format(R"(This folder is a backup of SweatTrails's data on the computer "{}".

SweatTrails makes it the same as its data each time it backs up, so it
removes anything else put in this folder.

To restore it:

1. Quit SweatTrails.
2. Copy everything in this folder, except sweattrails-backup.json and
   README.txt, into SweatTrails's data directory, replacing what's there.
   That's ~/Library/Application Support/sweattrails on macOS, and
   %LOCALAPPDATA%\sweattrails on Windows, but for settings.json, which
   goes into %APPDATA%\sweattrails.
3. Start SweatTrails. The totals and the map tiles are rebuilt as needed,
   and the Strava and Wahoo connections have to be made again.
)",
        computer);
}

namespace {

std::expected<FileState, LibCError> state_of(fs::path const &path, fs::path relative)
{
    std::error_code ec { };
    auto const      size = fs::file_size(path, ec);
    if (ec) {
        return std::unexpected(LibCError { ec });
    }
    auto const modified = fs::last_write_time(path, ec);
    if (ec) {
        return std::unexpected(LibCError { ec });
    }
    return FileState { .relative = std::move(relative), .size = size, .modified = modified };
}

// The regular files under `dir`, as `prefix` / their path in it.
std::expected<void, LibCError> list_files(fs::path const &dir, fs::path const &prefix, std::vector<FileState> &files)
{
    std::error_code ec { };
    for (fs::recursive_directory_iterator it { dir, ec }; !ec && it != fs::recursive_directory_iterator { }; it.increment(ec)) {
        std::error_code type_ec { };
        if (!it->is_regular_file(type_ec)) {
            continue;
        }
        files.push_back(TRY_EVAL(state_of(it->path(), prefix / it->path().lexically_relative(dir))));
    }
    if (ec) {
        return std::unexpected(LibCError { "Can't list {}: {}", dir.string(), ec.message() });
    }
    return { };
}

void sort_by_path(std::vector<FileState> &files)
{
    std::ranges::sort(files, { }, &FileState::relative);
}

}

std::expected<std::vector<FileState>, LibCError> list_sources(BackupSources const &sources)
{
    std::vector<FileState> files;
    for (auto const &entry : BackedUp) {
        auto const      path = sources.dir(entry.root) / entry.name;
        std::error_code ec { };
        auto const      status = fs::status(path, ec);
        if (status.type() == fs::file_type::not_found) {
            continue;
        }
        // Not taken for gone: the plan would remove its copy.
        if (ec) {
            return std::unexpected(LibCError { "Can't read {}: {}", path.string(), ec.message() });
        }
        if (fs::is_directory(status)) {
            TRY(list_files(path, entry.name, files));
        } else if (fs::is_regular_file(status)) {
            files.push_back(TRY_EVAL(state_of(path, entry.name)));
        }
    }
    sort_by_path(files);
    return files;
}

std::expected<std::vector<FileState>, LibCError> list_backup(fs::path const &folder)
{
    std::vector<FileState> files;
    TRY(list_files(folder, { }, files));
    std::erase_if(files, [](FileState const &file) {
        return file.relative == fs::path { BackupMarker } || file.relative == fs::path { BackupReadme };
    });
    sort_by_path(files);
    return files;
}

MirrorPlan plan_mirror(std::vector<FileState> const &sources, std::vector<FileState> const &backup)
{
    // Some file systems keep coarser times than the data directory's, such
    // as exFAT on an external disk, or FAT's two seconds.
    auto const same_time = [](fs::file_time_type a, fs::file_time_type b) {
        return std::chrono::abs(a - b) < std::chrono::seconds { 2 };
    };
    std::map<fs::path, FileState const *> backed_up;
    for (auto const &file : backup) {
        backed_up[file.relative] = &file;
    }
    MirrorPlan plan;
    for (auto const &file : sources) {
        auto const it = backed_up.find(file.relative);
        if (it == backed_up.end() || it->second->size != file.size || !same_time(it->second->modified, file.modified)) {
            plan.copy.push_back(file.relative);
        }
        if (it != backed_up.end()) {
            backed_up.erase(it);
        }
    }
    for (auto const &[relative, file] : backed_up) {
        plan.remove.push_back(relative);
    }
    return plan;
}

namespace {

// If `path` is there.
void make_writable(fs::path const &path)
{
    std::error_code ec { };
    fs::permissions(path, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::add, ec);
}

}

std::expected<bool, LibCError> copy_into(fs::path const &from, fs::path const &to)
{
    std::error_code ec { };
    // Read before copying: a file changed while it's copied keeps the older
    // time, so that the next backup copies it again.
    auto const modified = fs::last_write_time(from, ec);
    if (ec == std::errc::no_such_file_or_directory) {
        return false;
    }
    if (ec) {
        return std::unexpected(LibCError { "Can't read {}: {}", from.string(), ec.message() });
    }
    if (fs::create_directories(to.parent_path(), ec); ec) {
        return std::unexpected(LibCError { "Can't make {}: {}", to.parent_path().string(), ec.message() });
    }
    auto partial = to;
    partial += PartialSuffix;
    make_writable(partial);
    fs::copy_file(from, partial, fs::copy_options::overwrite_existing, ec);
    if (ec == std::errc::no_such_file_or_directory && !fs::exists(from)) {
        return false;
    }
    if (ec) {
        return std::unexpected(LibCError { "Can't copy {}: {}", from.string(), ec.message() });
    }
    // copy_file() copies a read-only source's permissions, and Windows
    // doesn't replace a read-only file: the next backup couldn't.
    make_writable(partial);
    make_writable(to);
    if (fs::last_write_time(partial, modified, ec); ec) {
        return std::unexpected(LibCError { "Can't set the time of {}: {}", partial.string(), ec.message() });
    }
    if (fs::rename(partial, to, ec); ec) {
        return std::unexpected(LibCError { "Can't rename {}: {}", partial.string(), ec.message() });
    }
    return true;
}

std::expected<void, LibCError> remove_from(fs::path const &folder, fs::path const &relative)
{
    std::error_code ec { };
    auto const      path = folder / relative;
    if (fs::remove(path, ec); ec) {
        return std::unexpected(LibCError { "Can't remove {}: {}", path.string(), ec.message() });
    }
    for (auto dir = path.parent_path(); dir != folder && dir.string().starts_with(folder.string()); dir = dir.parent_path()) {
        if (!fs::is_empty(dir, ec) || ec) {
            break;
        }
        fs::remove(dir, ec);
    }
    return { };
}

namespace {

bool has_activities(std::vector<FileState> const &files)
{
    return std::ranges::any_of(files, [](FileState const &file) { return *file.relative.begin() == "activity"; });
}

// A data directory without activities, when the backup has them, is much
// more likely one that's missing, or the wrong one, than a store whose
// activities were all removed: deleting moves them to deleted/. The backup
// isn't emptied for it.
std::optional<std::string> losing_activities(std::vector<FileState> const &sources, std::vector<FileState> const &backup)
{
    if (has_activities(sources) || !has_activities(backup)) {
        return { };
    }
    return std::string { "SweatTrails has no activities, but the backup has: it would remove them all. "
                         "If that's what you want, remove the backup's activity folder" };
}

void end_destination(BackupRun &run, DestinationReport report)
{
    if (!report.error.empty()) {
        warning(Backup, "Couldn't back up to {}: {}", report.name, report.error);
    }
    run.reports.push_back(std::move(report));
    run.folder.reset();
    run.plan = { };
    run.next_remove = 0;
    run.next_copy = 0;
    run.copied = 0;
    ++run.next;
}

void start_destination(BackupRun &run, i64 now)
{
    auto const &entry = run.destinations[run.next];
    auto const  name = destination_name(entry);
    auto const  fail = [&run, &name](std::string error) {
        end_destination(run, DestinationReport { .name = name, .error = std::move(error) });
    };
    auto const destination = resolve_destination(entry, run.places);
    if (!destination) {
        return fail(destination.error());
    }
    auto const folder = claim_folder(*destination, run.computer);
    if (!folder) {
        return fail(folder.error());
    }
    // A time in the future is from a clock that was wrong: not fresh, or the
    // backup would wait for the clock to catch up.
    if (auto const last = last_backup(*folder); run.automatic && last && *last <= now && now - *last < BackupInterval) {
        return end_destination(run, DestinationReport { .name = name, .fresh = true });
    }
    auto const sources = list_sources(run.sources);
    if (!sources) {
        return fail(sources.error().to_string());
    }
    auto const backup = list_backup(*folder);
    if (!backup) {
        return fail(backup.error().to_string());
    }
    if (auto const problem = losing_activities(*sources, *backup); problem) {
        return fail(*problem);
    }
    run.plan = plan_mirror(*sources, *backup);
    if (auto const marked = mark_started(*folder); !marked) {
        return fail(std::format("Can't write {}: {}", BackupMarker, marked.error().to_string()));
    }
    run.folder = *folder;
}

void finish_destination(BackupRun &run, i64 now)
{
    auto const name = destination_name(run.destinations[run.next]);
    auto const readme = run.folder.value() / BackupReadme;
    auto const text = backup_readme(run.computer);
    if (read_file_by_name(readme.string()).value_or("") != text) {
        if (auto const written = write_file_atomically(readme, text); !written) {
            return end_destination(run, { .name = name, .error = std::format("Can't write {}: {}", readme.string(), written.error().to_string()) });
        }
    }
    if (auto const written = write_marker(*run.folder, now); !written) {
        return end_destination(run, { .name = name, .error = std::format("Can't write {}: {}", BackupMarker, written.error().to_string()) });
    }
    info(Backup, "Backed up to {}: {} copied, {} removed", run.folder->string(), run.copied, run.plan.remove.size());
    end_destination(run, { .name = name, .copied = run.copied, .removed = run.plan.remove.size() });
}

}

void BackupRun::step(size_t budget, i64 now)
{
    if (done()) {
        return;
    }
    if (!folder) {
        start_destination(*this, now);
        return;
    }
    auto n = 0uz;
    // Removed first, to make room for the copies.
    for (; n < budget && next_remove < plan.remove.size(); ++n, ++next_remove) {
        if (auto const removed = remove_from(*folder, plan.remove[next_remove]); !removed) {
            end_destination(*this, { .name = destination_name(destinations[next]), .error = removed.error().to_string() });
            return;
        }
    }
    for (; n < budget && next_copy < plan.copy.size(); ++n, ++next_copy) {
        auto const &relative = plan.copy[next_copy];
        auto const  copied_one = copy_into(source_of(sources, relative).value(), *folder / relative);
        if (!copied_one) {
            end_destination(*this, { .name = destination_name(destinations[next]), .error = copied_one.error().to_string() });
            return;
        }
        copied += *copied_one ? 1 : 0;
    }
    if (next_remove == plan.remove.size() && next_copy == plan.copy.size()) {
        finish_destination(*this, now);
    }
}

std::string backup_summary(std::vector<DestinationReport> const &reports)
{
    std::vector<std::string> done;
    std::vector<std::string> failed;
    for (auto const &report : reports) {
        if (report.fresh) {
            continue;
        }
        if (!report.error.empty()) {
            failed.push_back(report.name);
        } else if (report.copied == 0 && report.removed == 0) {
            done.push_back(std::format("{}, nothing changed", report.name));
        } else {
            done.push_back(std::format("{}, {} copied and {} removed", report.name, integer_to_string(report.copied, 10, ','), integer_to_string(report.removed, 10, ',')));
        }
    }
    std::vector<std::string> parts;
    if (!done.empty()) {
        parts.push_back(std::format("Backed up to {}", join(done, "; ")));
    }
    if (!failed.empty()) {
        parts.push_back(std::format("Couldn't back up to {}", join(failed, ", ")));
    }
    return join(parts, ". ");
}

std::string backup_problems(std::vector<DestinationReport> const &reports)
{
    std::vector<std::string> lines;
    for (auto const &report : reports) {
        if (!report.error.empty()) {
            lines.push_back(std::format("Couldn't back up to {}: {}", report.name, report.error));
        }
    }
    return join(lines, "\n");
}

}
