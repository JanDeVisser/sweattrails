# Backups

Status: In review

## Goal

Keep a copy of the user's SweatTrails data somewhere other than the data
directory, so that a dead disk, a lost laptop, or a bug or mistake that
damages the store doesn't lose years of activities and the edits made to
them.

Today nothing does this. The data directory (`~/Library/Application
Support/sweattrails` on macOS) isn't covered by any backup unless the user
set one up for the whole machine, and on Jan's machine Time Machine has no
destination.

## Feature

### What's in the data directory

What's there now, and whether it's worth backing up:

| Path | Size (Jan's) | Back up? |
|------|--------------|----------|
| `activity/` FIT files (and `.stub`, `.original`) | ~200 MB, 6,231 files | Yes. Downloading them again is possible but slow (rate limits) and not everything can be downloaded again. |
| `activity/` JSON sidecars | ~5 MB, 6,231 files | Yes. They hold the user's edits: names, descriptions, laps, gear. Nothing else has them. |
| `gear.json`, `settings.json`, `overlays/`, `overlay.json` | small | Yes: written by hand or edited in the app. |
| `deleted/` | small | Yes: deleted activities, so a delete can still be undone after a restore. |
| `summaries.json`, `recordings-grouped/` | 1.8 MB | No: computed from the activities. |
| `tiles/` | ~190 MB | No: a cache of map tiles. |
| `inbox/` | ~100 MB | No: files the inbox skipped or hasn't processed yet. They can be downloaded or dropped in again. |
| `*-tokens.json`, `localhost*.pem` | small | No: secrets, and they can be fetched or made again. |
| `garmin-unavailable.txt`, `wahoo-complete.txt`, `state` | small | Yes: without them, the downloads after a restore redo work and spend rate limit. |

Anything else, including files that later features add, is left out until
it's added to the list on purpose. The list is a single place in the code.

### What exists already

- `Storage` (`src/App/storage/Storage.h`) has the paths of the data
  directory and its parts.
- `src/Lib/Base/Zip.h` only *reads* ZIP and gzip files. There's no writer.

### What a backup is

A backup is a **mirrored folder**: a copy of the backed-up parts of the
data directory, with the same layout, in one or more folders the user
picks. Those are meant to be folders that a cloud service syncs, iCloud
Drive and Google Drive in particular, but an external disk or a Dropbox
folder works the same way. The purpose is a copy **off this machine's disk**. Undoing
damage the app did is not the goal of version 1 (see *Version 1 scope*).

Each backup copies only what's new or changed since the last one. After the
first one, which copies about 200 MB, a backup takes seconds. Because the
backup is plain files laid out like the data directory, restoring by hand is
just copying them back, and no ZIP writer is needed.

Why not a ZIP per backup: every backup would rewrite about 200 MB, and
`Zip.h` can only read ZIPs.

It's an **exact mirror**. A file that has left the data directory is also
removed from the backup, so that restoring gives back exactly what the
store held: no deleted activities coming back to life, and no stubs next to
the FIT files that replaced them. Deleted activities are still in the
backup, because `deleted/` is backed up. The price is that damage the app
does to a file reaches the backup at the next backup. Keeping history is
deferred.

A file counts as unchanged when its size and modification time match its
copy in the backup, so the copy is given the original's modification time.
Each file is copied to a temporary name in the backup
and then renamed, so a backup that's cut off, for example by quitting,
leaves no half-written files. The next backup carries on where it stopped.

### Where the backup goes

The user sets the destinations in `settings.json`, as a list:

```json
"backup": { "to": ["icloud", "google-drive"] }
```

Each entry is one of:

- **`"icloud"`**: iCloud Drive. On macOS that's `~/Library/Mobile
  Documents/com~apple~CloudDocs`, and on Windows (iCloud for Windows)
  `%USERPROFILE%\iCloudDrive`.
- **`"google-drive"`**: My Drive in Google Drive for desktop. On macOS
  that's `~/Library/CloudStorage/GoogleDrive-<account>/My Drive`, and on
  Windows `<letter>:\My Drive` on the drive that Google Drive for desktop
  mounts (`G:` by default; the app looks for the one letter that has a
  `My Drive`). If several Google accounts are signed in, or none is, the
  shorthand doesn't resolve. The error says so and asks for the path.
- **A path**, for any other folder: an external disk, Dropbox, or one
  specific Google account. A leading `~` is expanded.

The app doesn't talk to iCloud or Google itself: the desktop apps sync the
folders. Uploading through the Google Drive API, without Google Drive for
desktop, would need its own OAuth connection and incremental uploads, which
would make it a feature of its own *(deferred)*. iCloud Drive has no API
that a non-Apple app can use, so the folder is the only way there.

The destinations are backed up one after the other, each a full mirror in
its own right. A destination that's missing or fails doesn't stop the
others.

In each destination, the app backs up into a folder it owns **inside** it,
one per machine: `<destination>/SweatTrails Backup/<computer name>/`.
iCloud Drive and Google Drive are the same folder on every machine signed
in to the account, so with a single folder, two machines running
SweatTrails would mirror into it and delete each other's files. With one
folder each, they never touch each other's copies. The computer name is the
one the system shows (the Computer Name in macOS's Sharing settings, the
device name on Windows). After the computer is renamed, its next backup
starts a new folder and copies everything again. The old folder stays until
the user removes it.

Because the mirror deletes files, the app never deletes anything outside
its machine's folder. And because a path might point at somewhere like
`~/Documents`, the machine's folder is marked by a file
`sweattrails-backup.json` in it, and the app only writes to the folder when
it is empty or has that file. Otherwise the backup to that destination
fails with a message saying so.

`sweattrails-backup.json` also records when the last backup to that
destination finished, so each destination keeps its own time. A destination
that was missing for a while gets backed up as soon as it's back.

The backup also writes a `README.txt` into the machine's folder, saying what the
folder is and how to restore from it (see *Restoring*).

Errors:

- **No `backup` setting, or an empty list**: there's no automatic backup,
  and **Back up now** shows a message box saying how to set the
  destinations.
- **A destination that doesn't exist** (a disk that isn't plugged in, a
  shorthand whose desktop app isn't installed or signed in, or a typo): the
  app does **not** create it. Creating it could put the backup on the
  internal disk under `/Volumes/<disk>`. The automatic backup skips that
  destination, with a note in the status line. **Back up now** shows a
  message box naming it, after backing up the others.
- **A malformed `backup` setting**: a message box at startup, as other
  errors in hand-edited configuration get.
- **A file that fails to copy** (a full disk, permissions): the backup to
  that destination stops, and says which file failed and why. The next
  destination is still backed up. It shows a message box for
  **Back up now**, and a note in the status line for the automatic backup.
  `sweattrails-backup.json` is only updated by a backup that finished, so
  the next automatic backup tries again.

### When a backup runs

- **Back up now**: a command in the command palette and the menu.
- **Automatically**: when the app starts, and every 24 hours while it
  runs, for each destination whose last finished backup is more than 24
  hours old. Backing up when nothing changed costs only a check of each file's
  size and time, so there's no tracking of whether the store changed.

Either way, the backup runs as a job in the background, with its progress in
the status bar ("Backing up to iCloud: 1,234 of 12,500 files"). When it's
done, the status line says how many files were copied and removed, per
destination. Only one backup
runs at a time.

### Restoring

Restoring is done by hand in version 1. It's rare, and doing it in the app
means replacing the store while the app has it open. The steps, which
`README.txt` repeats:

1. Quit SweatTrails.
2. Copy everything in `SweatTrails Backup/<computer name>/`, from the
   machine you want to restore, except `sweattrails-backup.json`
   and `README.txt` into the data directory (`~/Library/Application
   Support/sweattrails` on macOS, `%LOCALAPPDATA%\sweattrails` on Windows),
   replacing what's there.
3. Start SweatTrails. The summaries and the map tiles are rebuilt as
   needed, and the Strava and Wahoo connections have to be made again.

### Version 1 scope

In version 1:

- **Back up now**, and the automatic daily backup, to a list of
  destinations in `settings.json`: `"icloud"`, `"google-drive"`, or paths.
- An incremental exact mirror of the files listed above.
- Restoring by hand, documented in `README.txt`.

Deferred:

- *(deferred)* Restoring in the app.
- *(deferred)* Uploading to Google Drive through its API, without Google
  Drive for desktop.
- *(deferred)* History: keeping the files that a backup overwrites or
  removes, so that damage can be undone.
- *(deferred)* Picking the folder in the app. There's no folder picker yet.
- *(deferred)* Showing the time of the last backup outside the status line,
  for example in the command palette.

## Open questions


## Architecture

### `storage/Backup.h`: the backup itself

Everything that decides and copies lives in a new `src/App/storage/Backup.h`
and `.cpp`, without the app, so that tests drive it on temporary
directories. The app only schedules it and shows what it says.

- **What's backed up** is one table, `BackedUp`: an entry per file or
  directory (`activity`, `deleted`, `overlays`, `gear.json`,
  `settings.json`, `overlay.json`, `garmin-unavailable.txt`,
  `wahoo-complete.txt`, `state`), each with the directory it lives in:
  the data, config or state directory. On macOS those are one directory;
  on Windows `settings.json` is in `%APPDATA%` (the config directory), the
  rest in `%LOCALAPPDATA%`. The backup lays them all out in the machine's
  folder as on macOS, and `README.txt` says where each goes on Windows.
  A `BackupSources` struct holds the three directories, so a test gives
  its own.
- **Destinations.** `decode_backup(JSONValue)` reads `backup.to` into a
  list of entries, or says what's wrong with it. `resolve_destination(entry,
  BackupPlaces)` turns `"icloud"`, `"google-drive"` or a path into a
  folder that exists, or says why it can't. `BackupPlaces` is where the
  shorthands look: the home directory, and on Windows the drive roots.
  `system_places()` fills it from the system; tests make their own.
  `destination_name(entry)` is what messages call it: "iCloud", "Google
  Drive", or the path.
- **The machine's folder**: `<destination>/SweatTrails Backup/<computer>/`.
  `computer_name()` asks the system (`SCDynamicStoreCopyComputerName` on
  macOS, which adds the SystemConfiguration framework to the link;
  `GetComputerNameExW` on Windows; `gethostname` elsewhere), with
  characters a folder name can't have replaced by `-`.
  `claim_folder()` creates it when it's missing (the destination itself
  must exist), and refuses one that has files but no
  `sweattrails-backup.json`.
- **`sweattrails-backup.json`**: `{ "finished": "<ISO 8601 UTC>" }`.
  A backup that starts adds `"unfinished": true`, which the one that
  finishes drops. `last_backup(folder)` reads the time, and gives none
  while a backup is unfinished, so that one cut off or failed is carried
  on by the next automatic backup, however recent the one before.
- **The mirror** is a pure function, `plan_mirror(source, backup)`, over
  two lists of `FileState { relative path, size, modification time }`: the
  files to copy (missing, or different size or time) and the files to
  remove (in the backup only). `sweattrails-backup.json` and `README.txt`
  are never in the backup's list, so never removed. Leftover temporary
  files from a cut-off backup aren't in the source, so the next backup
  removes them. Directories left empty by a removal are removed too.
- **Copying one file**, `copy_into()`: to `<name>.sweattrails-partial`,
  set its modification time to the original's, rename over the old copy.
  A source file that has gone since the plan was made is passed over,
  not a failure: the next backup removes its copy.
- **A run**, `BackupRun`: the state of a backup over its destinations, one
  after the other, with `step(file_budget)` doing at most that many
  copies and returning. Per destination: resolve, claim, (automatic: skip
  if the last backup is younger than 24 hours), list both sides, plan,
  remove, copy, then write `README.txt` and `sweattrails-backup.json`.
  It collects, per destination, what was copied and removed, or why it
  was skipped or stopped. The job is a loop of these steps, so tests run
  the same steps.

### In the app

- A new job, `Backup`, with a `BackupRun` as its payload. Like
  `UpdateSummaries`, each run of the job does a chunk (a few hundred
  files) and schedules the next, so that a first backup of 200 MB doesn't
  hold up deleting or renaming an activity. Between chunks the store can
  change; that's fine, because a mirror is per file and the next backup
  catches up.
- Two notifications: `BackingUp` (the destination's name, done, total)
  for the status bar, "Backing up to iCloud: 1,234 of 12,500 files",
  where the total is the files to copy; and `BackupDone`, with the report.
  For **Back up now**, problems go in a message box and the counts on the
  status line; for the automatic backup, everything on the status line.
- `backing_up` on the UI thread keeps it to one backup at a time. **Back
  up now** while one runs says so on the status line.
- **Automatic**: a backup is scheduled at startup and then checked every
  hour, from `process_input()` as Strava's `describe_at` is. The job skips
  destinations backed up in the last 24 hours, so an hourly check means a
  destination that was missing is backed up within an hour of coming
  back, and one that's there is backed up once a day. A check that has
  nothing to do says nothing.
- **Back up now**: task `st-backup-now`, titled "Back up now", in the
  palette and the menu (before Quit). Without destinations, a message box
  says how to set them.
- A malformed `backup` setting: a message box at startup, as
  `recordings.prefer`'s, and no automatic backups.

## Test plan

`test/BackupTest.cpp`, on temporary directories:

- `is_backed_up`/the table: what's in and what's out, including a file a
  later feature might add.
- `decode_backup`: missing, empty, a list, malformed (not an object, `to`
  not a list, an entry not a string).
- `resolve_destination`: `"icloud"` and `"google-drive"` with zero, one,
  and two Google accounts; a missing destination isn't created; `~`
  expanded; a plain path.
- `plan_mirror`: new, changed size, changed time, unchanged, removed;
  the marker and README never removed.
- `claim_folder`: new, empty, with a marker, with someone else's files.
- A whole `BackupRun`: the first backup copies everything listed and
  nothing else, with the times kept; a second copies nothing; a changed,
  added and removed file; a leftover `.sweattrails-partial` is removed;
  two destinations where the first is missing, and the second still
  backed up; automatic skips a fresh destination; the marker isn't
  written when a copy fails (a read-only destination).
- `computer_name()` isn't empty and has no `/` or `:`.

## Review notes

1. **Bug.** A manual (or any unfinished) backup that is cut off isn't carried on by the next automatic one when the destination had a finished backup less than 24 hours ago. `start_destination` (`Backup.cpp`) skips on `now - last < BackupInterval`, and `last` is the marker's `finished` from the earlier backup. Sequence: automatic backup at 09:00 (finished); at 10:00 Back up now, quit at once while it's copying; restart at 10:05: the destination is "fresh", so the half-done mirror stays so for up to a day, including the removals not yet done. The spec says the next automatic backup carries on where it stopped; that only holds for a destination that never finished. Fix: record "in progress" in the marker (or write `finished` only at the end but also an `unfinished` flag at the start) and don't treat that as fresh. Test `test_cut_off_backup_carries_on` fails.
2. **Bug.** A marker with a time in the future makes the destination "fresh" until the clock catches up: `now - *last` is negative, so `< BackupInterval`. A clock that was wrong once (or a marker copied from another machine's folder) silences the automatic backup for as long as the error. Treat `last > now` as stale. Test `test_marker_from_the_future_doesnt_silence_the_backup` fails.
3. **Suggestion, data safety.** A source that can't be seen is taken as empty by `list_sources`: `fs::status(path, ec)` ignores `ec`, so a permission error or I/O error on an entry (`activity/`) gives `file_type::none` and the entry is skipped, and the plan then removes its whole copy from the backup. (A directory that exists but can't be listed does fail properly, and `test_unreadable_source_doesnt_wipe_the_backup` passes.) More generally an empty data directory (an unmounted volume, a wiped profile) wipes the backup at the next run. Consider failing on `ec` other than not-found, and refusing a plan that removes everything, or more than some share, unless asked.
4. **Suggestion.** `plan_mirror` treats times within 2 seconds as equal (for FAT/exFAT). On APFS and NTFS a JSON sidecar edited to the same size within 2 seconds of the copy's time (an import followed at once by an edit that keeps the length) is never copied until it changes again. Rare, but the tolerance could apply only when the size matches and the backup is on a coarse-time file system, or be 1 second for exFAT only.
5. **Suggestion.** The automatic check runs hourly, and a destination that stays missing says "Couldn't back up to X" on the status line every hour, and isn't written to the log. Log it with `warn`, and say it on the status line once per cause.
6. **Suggestion.** All removals happen in the first step (`start_destination`), so a plan removing thousands of files (after a bulk delete) holds up the UI thread's jobs for that long, unlike the copies, which are chunked. Count removals against the budget as well.
7. **Suggestion.** In `copy_into` `last_write_time(partial)` is set after the copy, so a crash between copy and rename leaves a `.sweattrails-partial` with the right size and time; harmless, as the next backup removes it. But `copy_file` copies the source's permissions: a read-only source gives a read-only partial, and on Windows `rename` over a read-only existing copy fails. Probably not an issue for FIT files, but it's cheap to reset the permissions.

What holds: the mirror's removals only come from listing the machine's folder, with no `..` and symlinks not followed (`test_mirror_stays_in_the_machines_folder` passes: a neighbor's folder and a link to a folder outside survive); `folder_safe` can't produce `..`; a store that changes between chunks is passed over (`test_store_changes_between_chunks` passes); a foreign folder isn't touched. Windows: paths are compared element by element and `~\` is expanded; I can't run it here, so the `ERROR_FILE_NOT_FOUND` mapping in `copy_into`'s `no_such_file_or_directory` check on the Windows toolchain is untested.

Tests added in `test/BackupTest.cpp`: store changes between chunks, the mirror staying in the machine's folder, an unreadable source, a marker from the future (fails), a cut-off backup carried on (fails), a foreign folder left alone.

### Resolution

1. Fixed in d0028cb: a backup marks the marker `"unfinished": true` as it
   starts, and `last_backup()` gives no time until one finishes. A failed
   backup is now also tried again at the next hourly check
   (`test_failed_copy_is_tried_again`).
2. Fixed in afb3627: a time after now isn't fresh.
3. Fixed in cb597dc: `list_sources()` fails on any error but not-found,
   and a store without activities doesn't empty a backup that has them.
   The message says to remove the backup's activity folder to do that on
   purpose. Rather than refusing above some share of removals: deleting
   moves activities to `deleted/`, so a store with none is the telling
   case.
4. Kept, with Jan: a same-size edit within 2 seconds of the backup's copy
   is very rare, and without the tolerance every backup to an exFAT disk
   would copy everything.
5. Fixed in 5a61047: every failure is logged, and the automatic backup
   leaves the failures it said last time off the status line.
6. Fixed in 64654a3: removals count against a step's budget.
7. Fixed in 19519e4: the copy, and the one it replaces, are made
   writable.

