# SweatTrails

A desktop app for exploring sports activities: rides, runs, walks and
more, from FIT files, Garmin Connect and Wahoo, with their titles from
Strava. It shows an activity on a map, with its data and graphs. It's
written in C++26, on [raylib](https://www.raylib.com).

## Installing

The [releases page](https://github.com/JanDeVisser/sweattrails/releases)
has a package for each platform:

- **macOS** (13.3 or later, Apple silicon): open
  `SweatTrails-<version>.dmg` and drag SweatTrails to Applications.
- **Windows** (10 or 11, x64): run `SweatTrails-<version>-setup.exe`. It
  installs for you only, without administrator rights, in
  `%LOCALAPPDATA%\Programs\SweatTrails`, with a Start menu shortcut.
  The installer isn't signed yet, so Windows warns that it "protected
  your PC": "More info", then "Run anyway". Uninstall it from Settings ›
  Apps › Installed apps.

Your activities and settings aren't part of the app: uninstalling, or
dragging the app to the Trash, leaves them. SweatTrails files the FIT
files you put in its inbox, the `inbox` folder in its data folder
(`~/Library/Application Support/sweattrails` on macOS,
`%LOCALAPPDATA%\sweattrails` on Windows). Downloading from Garmin
Connect, Wahoo and Strava takes some setting up, described in their
sections below. [QUICKSTART.md](QUICKSTART.md) has the short version of
setting them up, Claude and backups, with a list of the commands.

## Requirements

SweatTrails builds with Clang and libc++, for C++26: the build links
against libc++ whatever the platform's default. It needs CMake 3.27 or
later, Ninja, and these libraries:

| Library | Used for | macOS | Linux |
|---|---|---|---|
| [raylib](https://www.raylib.com) | windows, drawing, input | Homebrew | your distribution, or built from source |
| FreeType | fonts | Homebrew | your distribution |
| libcurl | map tiles, Garmin Connect, Wahoo, Strava | the system's | your distribution |
| zlib | unzipping Garmin Connect downloads | the system's | your distribution |
| OpenSSL 3 or later | the Wahoo and Strava logins | Homebrew | your distribution |
| OpenGL | reading back the overlay's frames | the system's | your distribution |

Rendering the overlay to video runs [ffmpeg](https://ffmpeg.org), which
the app looks for on the `PATH`, and in `/opt/homebrew/bin` and
`/usr/local/bin` (on Windows, in winget's `Links` folder). It's not needed
to build.

### macOS

The Xcode Command Line Tools, for Clang, libc++, libcurl and zlib,
and from [Homebrew](https://brew.sh):

```sh
brew install cmake ninja pkgconf raylib freetype openssl llvm
brew install ffmpeg   # for rendering the overlay to video
```

`llvm` is for its clang-format, which the pre-commit hook uses (Apple's
formats differently); the build itself uses Apple's Clang. Regenerating
the app icon (`share/icons/make-app-icon.sh`) uses Swift and `iconutil`,
which come with the Command Line Tools.

### Linux

Not tested yet. On Debian or Ubuntu, the packages would be:

```sh
sudo apt install clang libc++-dev libc++abi-dev cmake ninja-build pkg-config \
    libraylib-dev libfreetype-dev libcurl4-openssl-dev zlib1g-dev libssl-dev \
    libgl-dev ffmpeg
```

Distributions that don't package raylib need it built from
[source](https://github.com/raysan5/raylib).

### Windows

Built on a Mac, with [llvm-mingw](https://github.com/mstorsjo/llvm-mingw)
(the x86_64 UCRT release for macOS), and tested under
[Wine](https://github.com/Gcenx/macOS_Wine_builds) (Homebrew's Wine casks
are disabled; they installed these same builds). The build expects them
in `~/opt`:

- llvm-mingw unpacked in `~/opt/llvm-mingw`, or set `LLVM_MINGW_ROOT`
  when configuring.
- Wine's `wine` linked as `~/opt/wine-bin`, or set `WINE`, or have `wine`
  on the `PATH`.

The libraries are built from source by `scripts/windows-deps.sh`, see
below. Windows itself needs no extra libraries. For rendering the overlay
to video, `winget install ffmpeg`.

## Building

```sh
cmake -B build -G Ninja
ninja -C build
ctest --test-dir build --output-on-failure
ninja -C build install
```

The app reads its icons, fonts, themes and settings from `build/share`,
which only the install step fills: run it after changing anything in
`share`, such as an icon. The app is then `build/sweattrails.app` on
macOS, and `build/sweattrails` elsewhere.

The app starts in a maximized window on the monitor it was last on.
That has been tried on macOS, not yet on Linux. Under Wayland, an app
can't place its own window, so it may not start on the last monitor, and
glfw warns about that when it starts; X11 doesn't have this problem.

### For Windows

From the repository root on a Mac:

```sh
scripts/windows-deps.sh
cmake -B build-windows -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/llvm-mingw.cmake
ninja -C build-windows
ctest --test-dir build-windows -j4 --timeout 120
ninja -C build-windows install
```

`scripts/windows-deps.sh` downloads raylib, zlib, FreeType, OpenSSL and
curl at pinned, checksummed versions, and builds them as static libraries
in `build-windows/deps`. It skips a library that's already built, and,
like configuring, only needs to run once. After that, `ninja -C
build-windows` is enough.

`ctest` runs the tests under Wine. One test on its own:

```sh
scripts/wine-run.sh build-windows/child_test.exe
```

The app is `build-windows/sweattrails.exe`, a single program that only
needs Windows's own DLLs. To run it under Wine:

```sh
cd build-windows && ../scripts/wine-run.sh ./sweattrails.exe
```

Wine keeps its own `C:` drive in `build-windows/wineprefix`, away from
`~/.wine`; the app's activities are in
`drive_c/users/<you>/AppData/Local/sweattrails`.

The app finds its icons, fonts and themes in `share` next to the
program, as installed, and otherwise in `build-windows/share`, whose Mac
path is compiled in. Wine shows the Mac's files as drive `Z:`, so that
works under Wine.

### Packages

From the repository root on a Mac, one command makes each package, in
`dist/`:

```sh
scripts/package-macos.sh      # dist/SweatTrails-<version>.dmg
scripts/package-windows.sh    # dist/SweatTrails-<version>-setup.exe
```

Each builds its libraries from source (`scripts/macos-deps.sh` and
`scripts/windows-deps.sh`, at the same versions, from
`scripts/deps.sh`), builds the app as a Release build in a folder of its
own (`build-macos/release`, `build-windows/release`), and runs the
tests. The macOS app links raylib, FreeType and OpenSSL statically, so it
needs nothing from Homebrew. The Windows script needs `makensis` (`brew
install makensis`); the installer is made from
`src/App/windows/sweattrails.nsi`.

The macOS package is signed and notarized with a Developer ID:

```sh
xcrun notarytool store-credentials sweattrails    # once
SWEATTRAILS_SIGN_IDENTITY="Developer ID Application: ..." \
SWEATTRAILS_NOTARY_PROFILE=sweattrails scripts/package-macos.sh
```

Without them it's signed ad hoc and not notarized, and Gatekeeper warns
whoever opens it. The version is in `CMakeLists.txt`, in `project()`. A
release: bump it, commit, tag the commit `v<version>`, make both
packages, and upload them with `gh release create v<version>
dist/SweatTrails-<version>*`.

## Finding a command

Cmd+Shift+P (Ctrl+Shift+P off macOS) opens the command palette: every
command that works on the screen you're on, with its key. Type part of
a command's name, its words in any order ("garmin down" finds
"Download from Garmin Connect"), and Enter runs it, as its key would.
The commands you last ran from it come first. It's also the way to the
few commands without a key, such as logging in to Wahoo or Strava.
Clicking "for commands" at the right of the status bar opens it too.

The bar at the top of the window has a menu button at the left. Its
menu has an item for each screen and view: Activities, Totals, Year to
date, Fitness, Best power, Best pace and Gear, and Back up now and Quit. They go to
their screen or view from wherever you are, where Ctrl+T, G, F and P
toggle it; the item of what's on display is greyed. They're in the
palette too, as "Show fitness" and the like.

In the palette, and in every other list, a click selects an entry, and
a double click chooses it, as Enter does.

## Choosing an activity

SweatTrails starts with the newest activity. Left and Right show the one
before or after it, also in another month. Up and Down go through its
laps, and Escape back to the whole activity. Dragging across the graph,
either way, selects part of the activity, such as a climb: when you let
go, the data panel shows that part's stats, as it does a lap's. A drag
of less than 10 seconds selects nothing.

The laps are in a table under the data panel, beside the map: clicking
one selects it, and clicking it again goes back to the whole activity.
F2, or a click on the title or the pen after it, renames the activity.
The pen after the description, "Add a description" where there's none,
or "Edit description" in the command palette, opens the description in
a box: Enter starts a new line, Cmd+Enter (Ctrl+Enter off macOS) saves,
and Esc cancels, asking first if you changed it. A description you
write wins over Strava's, and a Strava sync leaves it alone; saving it
empty brings Strava's back. It's kept in the activity's `.json` file, and
isn't sent to Strava.

Emoji in titles and descriptions show in colour, also skin tones, flags
and families. Paste them in: the emoji picker (Ctrl+Cmd+Space) doesn't
reach the app. An emoji is one character to the arrows and Backspace.
The video overlay doesn't draw them yet.

A right-click in the graph extends the selection, back from its start or
on from its end, to the next whole km, lap or stop: "Back to the km",
"On to the lap", "On to the stop", and so on. Choosing one again goes a
km, lap or stop further. A selected lap becomes a range when extended,
and without a selection, it starts from the point clicked. A stop is a
pause of more than 10 seconds, or standing still for about as long. An
item with nowhere to go, such as the km for an activity without
distance, is greyed out. The six are also in the command palette, as
"Selection: on to the km" and so on.

The graph under the map shows altitude as a gray area, and speed, heart
rate and power as lines, with the elapsed time along the bottom and the
distance in km along the top. Power and speed are averaged over 5
seconds. The legend above it gives each line's range, "HR 102–178 bpm",
and while the mouse is over the graph, the values of the second under
it, marked by a gold line, as recorded, then its time and distance. A pause that recorded nothing takes no room, so the
time labels bunch on either side of it, and a dropout in a sensor's data
is a gap in its line. Runs, walks and hikes show pace in place of
speed, in min/km, faster higher, down to 20:00 min/km.

Z zooms the graph to the selection, so that a lap or a dragged range
fills its width, and Z again zooms out to the whole activity. The
right-click menu has "Zoom to selection" and "Zoom out" too, and can
zoom further in while zoomed. Zoomed in, the lines fill the graph's
height over the part shown, the labels still count from the activity's
start, and dragging and the lap strip work as before. Changing the
selection leaves the zoom; another activity zooms out.

You can give an activity laps afterwards, in place of the device's.
Ctrl+Shift+L splits it every distance or time, such as "1 km" or "10
min". Ctrl+L makes the range dragged in the graph a lap, splitting the
lap it was in. Ctrl+Alt+L (Ctrl+Option on a Mac) goes back to the
device's laps. The laps are kept in the activity's `.json` file next to
its FIT file, which isn't changed.

Ctrl+M lists the activities of the month of the one on display, oldest
first, with each one's sport, day and time, title, distance and moving
time. Up and Down select one, typing searches the titles, Enter shows
the one selected, and Escape closes the list. Left and Right go to the
month before or after that has activities, and Shift+Left and
Shift+Right a year back or on.

To go further back, Ctrl+Y lists the years with activities, and how
many each has, with the year of the activity on display selected.
Enter on a year lists its months with activities, at the month of the
activity on display or the year's latest, and Left and Right there go
to the year before or after. Enter on a month lists its activities, as
Ctrl+M does. Cmd+Up (Ctrl+Up off macOS) goes back up: from a month's
activities to its year's months, and from those to the years. Escape
closes the list, whichever it is.

The top bar shows where the activity on display is: "Activities ›
2025 › November". Clicking a part opens its list: Activities the years,
the year its months, and the month its activities, each with the
activity on display selected.

Cmd+I (Ctrl+I off macOS) shows the activity's file, the device that
recorded it and its sensors. F shows the file in the Finder, and C, or
a click on the file's name, copies its full path to the clipboard.

## Asking for activities

Ctrl+F asks for activities in plain words, such as "runs in Toronto
last year", "long runs in the last three months" or "hilly rides over
80 km". Claude, Anthropic's model, turns the question into a search,
and SweatTrails lists the activities that match, newest first, as
Ctrl+M does, with the year. Enter shows the one selected, typing
filters the titles, and Escape closes the list. The list's title says
how Claude read the question, with the numbers it chose for words such
as "long" or "hilly": ask again with your own ("long runs over 25 km")
to change them.

A search can ask for sports, dates, a place, distance, moving time,
climbing, and words in the title. A place "near", "in" or "from" is
matched on where the activity started: "runs in Toronto" are runs from
Toronto. A place "through", "past" or "via" is matched on the whole
route, which has to come within about a kilometre of it, more for a
city: "rides through Elora". A question can have both: "rides from
Waterloo through Elora". Indoor activities are never at a place. A
triathlon is found by any of its legs. Going along a street or a trail,
"runs along Union St", can't be asked yet: Claude doesn't know a
street's course well enough. Nor can questions that need the data, such
as "my fastest 10k this year".

For "through", SweatTrails keeps a rough copy of each activity's route
in `tracks.json`, next to the summaries. The first start of a version
with it reads every activity again to make them, in the background, as
the totals are made; until it's done, the list's title says there may
be more.

Ctrl+F again opens with the last question, selected: type a new one, or
press Enter to see its results again without asking Claude.

A place whose name is in many towns, such as "Union St", is the one in
the area you're most active in that has one. The list's title says which
town Claude chose: if it's not the one you meant, ask again with the
town ("runs on Union St in Aberdeen").

The question goes to Anthropic with today's date, the names of the
sports you do, and the areas you're most active in: up to 10 areas of
about 10 km where at least 5 of your activities start, each as a rough
centre and radius. Nothing else about your activities goes: not the
activities themselves, their routes or times, or how many there are.
`"anthropic": { "send_hotspots": false }` in the settings leaves the
areas out; then "Union St" is the best known one.

Asking needs a login to the Anthropic API. On macOS and Linux, the easy
way is Anthropic's command line tool, `ant`: install it (`brew install
anthropics/tap/ant` on macOS, a release from
https://github.com/anthropics/anthropic-cli/releases on Linux) and log
in once:

```sh
ant auth login
```

It opens the browser to log in to the Claude Console, where you pick
the organization and workspace. SweatTrails asks `ant` for a token
before each question, and `ant` keeps the login fresh: there's no key
to copy or keep secret. `ant profile activate <name>` chooses which of
your logins is used.

The alternative, and the only way on Windows, is an API key (from
https://console.anthropic.com), in `settings.json`:

```json
"anthropic": { "api_key": "sk-ant-..." }
```

or in the environment variable `ANTHROPIC_API_KEY`, which wins. With a
key, `ant` isn't used. The model is Claude Haiku, which is fast and cheap; `"anthropic": { "model":
"..." }` picks another.

## Weekly plan

Ctrl+P (or "Weekly plan" in the ☰ menu) shows a training plan for this
week, Monday to Sunday, a line a day, with Claude's notes on the week
under the days. The first time in a week, Claude, Anthropic's model,
makes the plan: the status line says "Asking Claude for a plan…", the
app keeps working, and the plan shows when it's there, in a minute or
so. After that, Ctrl+P shows the plan Claude made, without asking again.

In the plan, Left and Right go to other weeks: back to the first plan
you had, forward to next week, which is the one to ask for on a Sunday
evening. R asks Claude again for this week or next, after an injury say,
or a change to `PLAN.md`. For this week, the days gone keep their plan,
and Claude plans from today on, knowing what the old plan was and what
you did. Escape closes it.

Tell Claude what to plan for in `PLAN.md`, in SweatTrails' config folder
(next to `settings.json`: `~/Library/Application Support/sweattrails`
on macOS, `~/.config/sweattrails` on Linux). It's free text: your races
and their dates, injuries, how many hours you have, which days you swim
or ride with the club, how you like your week set up. Without it, Claude
still makes a plan from your recent training, and the plan's box says
where to put the file.

Each week's plan is kept in the config folder's `plans` folder, as
`plans/2026-12-14.json`, the Monday's date. The backups take them, with
the rest of the config folder.

Unlike the search, a plan sends your training to Anthropic, as that's
what a plan is made from. Claude gets:

- today's date and the week's;
- `PLAN.md`, as you wrote it;
- your FTP and lactate threshold heart rates from the settings; CTL,
  ATL, TSB and the ramp rate as of today; and CP and W', and critical
  pace and D', over the last 90 days, each only if SweatTrails has it;
- for each of the 6 weeks before this one, per sport: the number of
  activities, distance, moving time and TSS;
- each activity of the last 14 days: its date, sport, title, distance,
  moving time, average pace or speed, NP, TSS and climbing;
- when asking again for this week, the plan it had.

Not the routes, places, heart rate or power data, or anything older.
The plan uses the same login as the search, and its own model, Claude
Sonnet, as it takes more thought; `"anthropic": { "plan_model": "..." }`
picks another.

## Filling a gap

If you stopped your watch, at a traffic light say, and forgot to start
it again, the activity has a gap: more than 90 seconds and 100 m
between two records. If someone ran that stretch with you, drop their
FIT file from the Finder on the window while your activity is on
display. SweatTrails finds the gaps their file covers, where it was
within 200 m of you when your watch stopped and started again, asks
"Fill 2 gaps: 1.4 km at 0:23:10, 1.6 km at 0:41:05?", and on Yes fills
them with their track: positions, altitude, distance and speed. Their
heart rate, cadence and power aren't yours, so the gap has none. The
distance after the gap, and the activity's and lap's distance and
moving time, go up by the gap's.

A Wahoo ELEMNT that was paused keeps logging where it is, and the map
shows that track dashed. If you rode on without starting it again,
Ctrl+Alt+F (Ctrl+Option+F on a Mac), "Fill the gaps from the paused
track", fills the gaps with that
track, without another file: it asks as a drop does, and the gap's
distance is the length of the track's path. A pause where you stood
still isn't a gap, and stays dashed.

This changes the activity's FIT file, so that the totals, the overlay
and other programs get the whole activity too. The original is kept
next to it, as `<start>.fit.original`, and Ctrl+Shift+F puts it back,
undoing all the fills. Their file isn't copied anywhere. A FIT file
with compressed timestamps can't be filled.

## One activity, several recordings

If you record a ride on two devices at once, a Garmin and a Wahoo say,
to compare their power meters, both recordings come into the store.
SweatTrails keeps them as one activity: two recordings of the same
sport that overlap for at least 80% of the shorter one are one
activity. It's listed, counted in the totals and the fitness, and shown
once, as its main recording. The others are kept in a folder next to
it, `<start>.recordings/`. The first time SweatTrails starts with this,
it looks through the whole store once, in the background.

The summary line under the title says which recording is on display,
and on which device: "Recording 1 of 2: Garmin". Tab shows the next
recording, and Shift+Tab the one before. The map stays where it is, and
so does the selected lap, so you can flip between them to compare. A
recording without positions, such as a head unit's indoors, shows the
route of another recording that has them, "Route: Zwift" in the map's
corner.
Laps, fills and the overlay work on the recording on display, while the
name (F2) is the activity's. Ctrl+J on a recording that isn't the main
one makes it the main one.

Ctrl+K compares the recording on display with the main one, or the main
one with recording 2, until Ctrl+K again. The graph then shows power,
heart rate and cadence of both, the other's lighter, and the data panel
gives both and the difference, "245 / 238 W · +7 W (+3%)", for the
activity, the selected lap or a dragged range. The difference is the
one on display minus the other. The lap table gets a "Δ Power" column.
The recordings are matched by the clock, second by second, and only the
seconds both recorded count. So the compared maxima are of single
seconds, and may differ from the maxima the panel shows otherwise, which
are over 3 seconds.

The main recording is the one from the first device in the settings'
list that any of them is from, by FIT's names for the makers, and
otherwise the longest:

```json
"recordings": { "prefer": ["garmin", "wahoo_fitness"] }
```

If two activities were grouped that aren't one, Ctrl+Shift+R (Ctrl+Alt+R
off macOS) splits them into separate activities again, and they aren't
grouped again. Ctrl+J groups the activity on display with its other
recordings, those split before too, with it as the main one. It stays
the main one when a recording from a preferred device comes in later.

## Triathlons and other multisport activities

A triathlon or a duathlon recorded in a watch's multisport mode is one
FIT file with a session per leg: swim, transition, bike, transition,
run. SweatTrails shows it as one activity, with the triathlon icon, its
distance and time the legs' added up. A strip of tabs under the title
has a Whole tab and one per leg: "Whole Swim Bike Run". Tab shows the
next tab and Shift+Tab the one before, or click one. The activity
opens on Whole.

On Whole, the laps are the legs, the transitions too, as in a race's
results: "Swim · T1 · Bike · T2 · Run". A leg's tab shows that leg as an
activity of its own: its map, its data (speed on the bike, pace on the
run), its laps and its graph. The summary line says which leg it is:
"Bike, leg 2 of 3".

Laps, fills and the overlay work on the FIT file, so only on Whole. The
name (F2) and the description are the activity's, on any tab. A
multisport activity isn't grouped with other recordings, not even a
head unit's of the bike leg.

## Deleting an activity

"Delete activity" in the command palette deletes the activity on
display, after asking; it has no key, so it isn't hit by mistake. The
next activity is shown, or the one before it if it was the last, and the
totals and the fitness no longer count it. Garmin Connect, Wahoo and
Strava keep it: this deletes it from SweatTrails only.

For an activity with several recordings, it deletes the recording on
display, such as a head unit's that dropped out. Deleting the main one
makes another the main one, as when they came in: the preferred
device's, else the longest. It gets the activity's name, unless you gave
it one of its own. The laps and fills made on the deleted one go with
it. With one recording left, it's an activity of its own.

Nothing is removed outright: the files go into `deleted/` in the data
folder, next to `activity/`, in the same `<year>/<month>/` folders,
with their names. A recording of an activity with several lands there
next to the others, not in a `.recordings/` folder. SweatTrails never
empties `deleted/`; you can, whenever you want. *(Undo, or a restore
command, isn't there yet.)*

To get an activity back, move its `.fit` and `.json` files from
`deleted/` into the inbox: it's filed as if it had just come in, and a
recording is grouped with its activity again. The inbox only takes
those two, though. If the activity also has a `.fit.original` (from
filling a gap, without which Ctrl+Shift+F can't undo the fill), a
`.fit.stub` or a `.strava` file, move all its files by hand into
`activity/<year>/<month>/` instead. Moved by hand, a recording isn't
grouped: it's listed as an activity of its own, and a former main one
next to the new one. Ctrl+J on the one you want as the main one groups
them again. Move the files rather than copy them: as long as a copy is
in `deleted/`, the downloads take that activity as deleted.

`deleted/` is also how SweatTrails remembers what you deleted: the
downloads from Garmin Connect and Wahoo, "Everything" too, and importing
Strava's export, skip an activity that's in it. Once you empty it, they
may fetch those activities again. A file you put in the inbox yourself
is filed even if it was deleted: the copy in `deleted/` stays.

## Backups

SweatTrails keeps a copy of its data in folders you pick, such as iCloud
Drive or Google Drive, so that a dead disk or a lost laptop doesn't lose
your activities and what you did to them. Set the folders in
`settings.json`:

```json
"backup": { "to": ["icloud", "google-drive"] }
```

Each is `"icloud"` for iCloud Drive, `"google-drive"` for My Drive in
Google Drive for desktop (with one account signed in), or the path of
any other folder, such as an external disk or Dropbox; a leading `~` is
your home directory. SweatTrails doesn't talk to iCloud or Google: their
apps sync the folders. A folder that isn't there, such as a disk that
isn't plugged in, isn't made.

SweatTrails backs up when it starts, and then once a day, to each folder
whose last backup is more than a day old; **Back up now**, in the menu
and the palette, backs up straight away. The backup goes into
`SweatTrails Backup/<computer name>/` in each folder, a folder per
computer. It holds the activities, deleted ones too, with your names,
descriptions, laps and gear, and the settings, the gear and the overlay
layouts. The summaries and the map tiles are rebuilt instead, and the
logins' tokens are left out. Only what changed is copied, and what's gone
from SweatTrails is removed from the backup too, so it's always a copy
of SweatTrails as it is: it doesn't keep older versions.

To restore, quit SweatTrails and copy the backup's files back, as
`README.txt` in the backup's folder says.

## Totals

Ctrl+T shows how far and how long you've run or ridden, per week, month
or year: a bar chart, and a table of each period's distance, moving
time, number of activities and ascent under it. It opens on this year,
by week, and on running or cycling as the activity on display is.
Treadmill runs and indoor and Zwift rides count; other sports don't.

On that screen, W, M and Y show weeks, months or years; R and C running
or cycling; and D, T, N and A put distance, time, the number of
activities or ascent in the chart. Left and Right go a year back or on,
and Up and Down through the table. Ctrl+T or Escape goes back to the
activity. The menu's Totals, Year to date, Fitness, Best power and Best
pace go straight to those views, from any screen; Best power on
cycling, Best pace on running.

G shows the year so far instead: a line of the total up to each day of
the year, against the two years before, and a table of where each month
ended, in this year and the last, and the difference. G again goes back
to the bars.

Enter on a row, or a click on a bar, goes into it: a year shows its
months, a month its weeks, and a week opens the activity list at its
first activity. Backspace or Escape goes back up. In a month's weeks,
Left and Right go a month back or on.

A week starts on Monday, and belongs to the year its Monday is in. The
totals come from `summaries.json` in the data directory, which the app
builds in the background the first time, reading every activity, and
keeps up to date after that. The status line says how far it is.
Removing the file only means it's built again.

## Fitness

F on the totals screen shows fitness, fatigue and form through the
year, as TrainingPeaks' Performance Management Chart does:

- Each activity has a training stress score (TSS), where an hour at
  threshold is 100. With power, it's from the normalized power against
  your FTP; without, from the heart rate against your lactate threshold
  heart rate (LTHR), shown as hrTSS. An activity with neither counts as
  a day of rest.
- **CTL**, fitness, is the average TSS a day over about the last 42
  days, weighted to the recent ones; **ATL**, fatigue, the same over 7
  days. **TSB**, form, is yesterday's CTL less its ATL: below zero
  you're tired, above it fresh.

The heading has today's values, and how much CTL rose in the last week.
The table has the year's weeks, their TSS, and CTL, ATL and TSB at
their end. Left and Right go a year back or on; F again, G, or W, M and
Y leave it. It counts every sport together.

The scores need your thresholds, in `settings.json`, from the date
they were right:

```json
"thresholds": [
  { "from": "2012-01-01", "ftp": 240, "lthr_running": 170, "lthr_cycling": 162 },
  { "from": "2024-03-01", "ftp": 275 }
]
```

An entry that leaves a threshold out keeps the one before it, and the
first counts back to your first activity. Rides use the cycling LTHR,
everything else the running one. The activity's IF and TSS on the main
screen use them too. Without thresholds there is no TSS.

## Power and pace curves

P on the totals screen shows your power curve when it's on cycling, and
your pace curve when it's on running; R and C switch between them.

The power curve is the best average power
you held for each length of time, from a second to your longest ride,
over the 90 days up to today, in bold. Behind it, faint, is your best
ever. Time runs along the bottom on a logarithmic scale.

The heading has your **critical power** (CP) and **W'** for those 90
days, next to the FTP in `settings.json`. CP is the power you could
hold for a long time, and W' the work you can do above it before you
run out. They come from fitting `work = CP × time + W'` to your best
efforts of 3 to 20 minutes. CP usually comes out a little above FTP:
if they're far apart, the FTP may want changing. Without a ride of 20
minutes or more in the 90 days, there's no CP.

The table has the bests for 5 s up to 2 h, and the date and name of
the ride each is from. Up and Down go through it, and Enter opens the
ride. Left and Right move the 90 days 4 weeks back or on. P again, F,
G, or W, M and Y leave it.

Every ride with power counts, indoor and Zwift ones too. A stop counts
as zero power, so a best effort never spans a coffee break, and
readings over 1500 W count as zero, as they're dropouts. Only an
activity's main recording counts: if your power meter's isn't the main
one, Ctrl+J on it makes it so.

The pace curve has your best times over distances from 400 m to the
marathon, as a pace in min/km, against the distance, so lower is
faster. The heading has your **critical speed** (CS), as a pace, and
**D'**: CS is the pace you could hold for a long time, about the pace
of an hour's race, and D' the distance you can run faster than it
before you run out. They come from fitting `distance = CS × time + D'`
to your bests of 3 to 20 minutes, which a run of 20 minutes or more
gives, if some of it was faster than the rest: from runs all at one
pace there's no D' to see, and no CS. The table has your bests over 400 m, 1 km, a mile, 5 and 10 km
and the half and full marathon, with their pace.

Outdoor runs count, trail runs too, but not treadmill or indoor runs,
whose distance is the watch's guess. The distance is your watch's. Time
runs on through a stop, such as at a traffic light, and distance gained
faster than 8 m/s between two records is a GPS glitch, and doesn't
count. The pace is as run: hills aren't taken into account.

## Gear

SweatTrails keeps track of your shoes, bikes and the bikes' parts, and
the distance on each, for example to know when a pair of shoes or a
chain is worn out, or a chain needs waxing. You write
the gear in `gear.json` in the data directory, next to `summaries.json`
(`~/Library/Application Support/sweattrails` on macOS; the Gear screen
says where):

```json
{
  "shoes": [
    { "name": "Pegasus blue", "brand": "Nike", "model": "Pegasus",
      "version": "41", "colourway": "Blue",
      "purchased": "2026-03-14", "where": "Running Room", "price": "179.99",
      "start_km": 0, "retired": "2026-11-01" }
  ],
  "bikes": [
    { "name": "Canyon", "brand": "Canyon", "model": "Ultimate CF SL", "year": 2022,
      "purchased": "2022-05-01", "where": "canyon.com", "price": "3200",
      "start_km": 4300 },
    { "name": "Gravel", "brand": "Cervélo", "model": "Áspero" }
  ],
  "defaults": [
    { "for": "running", "gear": "Pegasus blue", "from": "2026-03-14" },
    { "for": "road", "gear": "Canyon", "from": "2022-05-01" },
    { "for": "indoor", "gear": "Canyon", "from": "2025-11-01" },
    { "for": "indoor", "gear": "Gravel", "from": "2026-04-01" }
  ]
}
```

- `name` is what the app shows, and what an activity's pick refers to:
  it's unique over shoes, bikes and parts. Renaming gear leaves the activities
  picked under the old name on gear that isn't there, shown as
  `Old Canyon (unknown)`, until you name it back.
- Everything else is optional. `version` is the model's, as makers
  bring out a new one most years: the 5 of a Saucony Endorphin Speed 5.
  It's text, for a "v3" or a "Pro 4". Dates are `YYYY-MM-DD`, and `price` is
  text, so you can write a currency with it. `start_km` is what the gear
  did before SweatTrails knew about it. `retired` is the day it went out
  of use. Fields of your own in an entry, such as a note, are left
  alone, but anything besides `shoes`, `bikes`, `unfitted`, `defaults`
  and `swaps` at the top is taken for a typo, and the file isn't read.
- `defaults` says which gear an activity uses when you haven't picked
  any: from its date on, until a later entry for the same kind. The kinds
  are `running`; `road`, `gravel`, `mountain` and `tt` rides, which fall
  back to `cycling` without an entry of their own; `indoor`, for the
  trainer and Zwift, which also falls back to `cycling`; and `cycling`,
  for every other ride. The FIT files have no time trials, so a TT bike
  is picked. Walks and hikes have no default. A default whose gear was
  retired before an activity's day gives it no gear: add an entry for
  the new shoes or bike.

The app reads the file at startup, and again as the Gear screen, the
picker or the activity info box opens, so edits show without a restart.
What's wrong with it is on the status line, and the gear read before
stays.

The activity info box (Cmd+I) shows the activity's gear; a default is
dimmed, as a guess. Click it, or run **Gear: pick for this activity**
from the command palette, to pick other gear, **Default** to go back to
the default, or **None** for no gear, such as for a run in borrowed
shoes. The pick is saved in the activity's sidecar. A multisport
activity's gear is picked per leg, on the leg's tab.

### A bike's parts

A bike's chainset, wheels, cassettes, chains and tyres are gear too,
with the same fields as a bike and a `type`: `chainset`, `front wheel`,
`rear wheel`, `cassette`, `chain` or `tyre`. A pair of wheels is two
parts, a front wheel and a rear wheel. A part is listed where it's
fitted, in a bike's `fitted`, or a wheel's; parts that aren't on
anything, such as a spare race wheel, are in `unfitted`, with what's
fitted on them:

```json
"bikes": [
  { "name": "Roadie", "brand": "Cervélo", "model": "S2", "year": 2018,
    "fitted": [
      { "name": "SRAM Force AXS 48/34 w/ Quarq", "type": "chainset" },
      { "name": "Flo45 front", "type": "front wheel",
        "fitted": [ { "name": "GP5000 Flo45 front", "type": "tyre" } ] },
      { "name": "Flo45 rear", "type": "rear wheel",
        "fitted": [ { "name": "GP5000 Flo45 rear", "type": "tyre", "max_km": 4000 },
                    { "name": "SRAM AXS 10-30", "type": "cassette" } ] },
      { "name": "KMC old", "type": "chain", "retired": "2026-06-01" },
      { "name": "SRAM Force AXS Chain (S2)", "type": "chain",
        "since": "2026-06-01", "max_km": 3000, "wax_km": 300,
        "waxed": ["2026-11-20", "2026-08-16"] }
    ] }
],
"unfitted": [
  { "name": "Flo Disk", "type": "rear wheel",
    "fitted": [ { "name": "GP5000 Flo Disk", "type": "tyre" },
                { "name": "SRAM AXS 10-28", "type": "cassette" } ] }
],
"swaps": [
  { "part": "Flo Disk", "on": "Roadie", "from": "2026-08-30", "until": "2026-08-30" }
]
```

- A chainset, a chain or a wheel is fitted on a bike, a cassette on a
  rear wheel, and a tyre on either wheel. In `unfitted`, anything goes.
- `since` is the day a part was fitted where it's listed: rides there
  before it don't count for it. Without one, it's the day the part was
  `purchased`, and without either, the part has always been there, so
  most parts don't need one.
- A replaced part stays where it was, with a `retired` day, and the new
  one gets a `since`: of the parts of a type in a place, the one with
  the latest `since` is there, and on the day of a replacement that's
  the new one. A retired part with no replacement leaves its place
  without one.
- A part that moves for good, such as a wheel to another bike, is moved
  in the file and gets a `since` for the day it moved; add the distance
  it did so far, from the Gear screen, to its `start_km`. Without the
  `since` it would take the new bike's past rides.
- `swaps` put a part on another bike or wheel for a few days, from
  `from` to `until`, both included: the race wheel for a race day, or a
  10-34 on the rear wheel for a week in the mountains. A wheel brings
  what's fitted on it, and the part's own place is without it for those
  days. A lasting change goes in the tree instead.
- A ride counts for the parts on its bike that day, the bike it was
  picked for or the default. An indoor ride counts for the chain and
  chainset only: on a direct-drive trainer the wheels don't turn.
- A chain's `waxed` lists the days it was waxed, in any order. A wax
  counts from the next day, as a chain is usually waxed after the day's
  ride. To count that day's rides too, give it a time:
  `"2026-11-20T08:00"`.
- Any gear can have a `max_km`, and a chain a `wax_km`. Past them, its
  distance, or a chain's distance since its wax, is orange on the Gear
  screen.

### The Gear screen

**Gear** in the menu, or **Gear: list** in the palette, lists the gear:
shoes, then bikes, then parts, retired gear dimmed at the bottom of
each, with the activities it was used for and the distance on it,
`start_km` included. A part's row says where it is today (`On`): a
bike, or for a cassette or tyre its wheel, or `–` if it isn't on a
bike. Parts are in the order of the file. A chain's row says how far
it went since its last wax (`Waxed`).
Names picked for activities that aren't in `gear.json` have a row of
their own. Escape goes back to the activity.

## Zwift

A ride in Zwift shows on the map of its Zwift world rather than on
OpenStreetMap, where Watopia, for example, is open sea. The first time a
world comes up, the map shows OpenStreetMap for a few seconds while the
app downloads Zwift's image of the world and cuts it into map tiles,
kept with OpenStreetMap's; from then on it's there right away. This works
for the files Zwift makes, as Garmin Connect and Strava pass them on.

The worlds, their images and where each lies, are in
`share/zwift-worlds.json`. Zwift doesn't document its images, and may
move them: a world whose image doesn't download stays on OpenStreetMap,
and a new world, or a new image, is an edit to that file (and
`ninja -C build install`). Zwift's images of France, the Makuri
Islands, Paris and Scotland have north to the right: `"turn": "ccw"` turns such an image
north up before it's cut.

## Garmin Connect

SweatTrails downloads your activities from Garmin Connect with Garmin's
Personal API, which is free for your own data:

1. Create a key on the Garmin Connect website, under Settings, Personal
   API (https://connect.garmin.com/app/settings/personalApiToken). It's
   shown only once, and lasts from 30 days to a year: pick a year.
2. Save it where Garmin's own tools look for it, readable only by you:

   ```sh
   mkdir -p ~/.config/garmin
   pbpaste > ~/.config/garmin/connect-personal-api-key   # with the key copied
   chmod 600 ~/.config/garmin/connect-personal-api-key
   ```

   Or set `GARMIN_PERSONAL_API_KEY`, which wins over the file.

SweatTrails then downloads new activities when it starts, and on Ctrl+G.
It looks at the last 30 days; `"garmin": { "days": 365 }` in your
`settings.json` (in `~/Library/Application Support/sweattrails` on macOS,
`~/.config/sweattrails` on Linux, SweatTrails' config folder) looks
further back. Activities it already has aren't downloaded again. The name
an activity has on Garmin Connect becomes its title. When the key
expires, SweatTrails says so: create a new one the same way.

## Wahoo

SweatTrails downloads your workouts from Wahoo, such as an ELEMNT's rides,
with Wahoo's Cloud API. Wahoo has you register an app of your own for
that, and log in to it:

1. Register an app at https://developers.wahooligan.com, as a sandbox app,
   which works right away and is plenty for one person. Don't make it
   confidential: SweatTrails logs in without a client secret, with PKCE.
   Tick the scopes `workouts_read`, `user_read` and `offline_data`, all
   three: without one, Wahoo refuses the login, saying "The requested
   scope is invalid". Give it the redirect URI
   `https://localhost:8090/callback`.
2. Put its client ID in your `settings.json`, in SweatTrails' config
   folder:

   ```json
   { "wahoo": { "client_id": "..." } }
   ```

3. Wahoo only sends the browser back to an `https` address, so the login
   needs a certificate for localhost that your browser trusts. Make one
   with [mkcert](https://github.com/FiloSottile/mkcert) (`brew install
   mkcert` on macOS, `sudo apt install mkcert libnss3-tools` on Debian or
   Ubuntu; Firefox needs `nss` from Homebrew on macOS too):

   ```sh
   mkcert -install    # once: asks for your password
   cd ~/Library/Application\ Support/sweattrails    # ~/.config/sweattrails on Linux
   mkcert -cert-file localhost.pem -key-file localhost-key.pem localhost 127.0.0.1 ::1
   ```

   On Windows, in a terminal (PowerShell):

   ```powershell
   winget install FiloSottile.mkcert
   mkcert -install    # once: Windows asks whether to trust it
   cd $env:APPDATA\sweattrails
   mkcert -cert-file localhost.pem -key-file localhost-key.pem localhost 127.0.0.1 ::1
   ```

   The certificate lasts a little over two years: make a new one the same
   way when it expires.
4. Press Ctrl+G. SweatTrails asks whether to log in to Wahoo: Yes opens
   the browser at Wahoo's login page. Once you've logged in and allowed
   SweatTrails access, the browser comes back to SweatTrails, which
   downloads your workouts. The login is saved in `wahoo-tokens.json` in
   the config folder, readable only by you.

SweatTrails then downloads new workouts when it starts, and on Ctrl+G,
along with Garmin Connect's. It looks at the last 30 days; `"wahoo": {
"days": 365 }` in the settings looks further back. The name a workout has
on Wahoo becomes its title. A ride recorded on a Wahoo and a Garmin at the
same time shows up twice. If you don't use SweatTrails for 60 days, Wahoo
forgets the login, and Ctrl+G asks you to log in again.

## Strava

SweatTrails doesn't download activities from Strava, which doesn't hand
out the FIT files, but it gives the activities it has their names and
descriptions from Strava, and uploads an activity to it. Strava has you register an app of your own for
that, and log in to it:

1. Create an app at https://www.strava.com/settings/api. Give it the
   Authorization Callback Domain `localhost`; the website can be anything,
   such as `http://localhost`.
2. Put its client ID and client secret in your `settings.json`, in
   SweatTrails' config folder. The secret is yours alone: don't share the
   file with it in.

   ```json
   { "strava": { "client_id": "...", "client_secret": "..." } }
   ```

3. The login comes back to the same address as Wahoo's, so it needs the
   same certificate: see step 3 under Wahoo.
4. Press Ctrl+G. SweatTrails asks whether to log in to Strava: Yes opens
   the browser at Strava's login page, which asks to let SweatTrails read
   your activities, private ones too, and upload them. The browser then comes back to
   SweatTrails, which fetches the titles. The login is saved in
   `strava-tokens.json` in the config folder, readable only by you.

Ctrl+G, and starting SweatTrails, then give the activities of the last 30
days their names from Strava, after the Garmin Connect and Wahoo
downloads; `"strava": { "days": 365 }` in the settings looks further
back. Ctrl+Shift+G does it for all the activities SweatTrails has, back
to the oldest. An activity takes the name of the Strava activity that
started within a minute of it, so a ride on two devices gets the name on
both. A name you gave an activity in SweatTrails wins over Strava's.

The description, which SweatTrails shows under the title, takes a
request of its own for each activity. Strava allows 100 requests every 15
minutes and 1,000 a day, so the descriptions of a long history take days.
SweatTrails fetches them in the background, newest first, while it runs:
the status line says how many are to go while a batch comes in. It stops
20 requests short of either limit, so that Ctrl+G still works, and
carries on when the limit resets, also after a restart.
`"strava": { "descriptions": false }` in the settings turns this off.
Strava's account export has them all: see below. A description changed
on Strava, without the name, isn't seen again. One you wrote in
SweatTrails wins over Strava's.

### Uploading to Strava

"Upload to Strava" in the command palette sends the FIT file of the
activity on display to Strava, as it is in SweatTrails: a ride with its
gaps filled goes with the fills. Of an activity with several recordings,
it's the one on display. The activity on Strava gets its name from
SweatTrails, and the description Strava had, if SweatTrails has it.

Strava can't replace an activity's file, and its API can't delete an
activity. So when Strava already has the activity, SweatTrails asks to
open it in the browser: delete it there, and upload again. Its gear,
privacy, photos, kudos and comments are lost with it. Uploads need a
login with write access: one from before SweatTrails asked for it is
refused, and SweatTrails asks you to log in again. Multisport activities
aren't uploaded yet.

## Strava's export

Strava makes an export of your account on request (on Strava, Settings,
My Account, Download or Delete Your Account), and emails it as a zip
file. Unzip it, and drop `activities.csv` from it on the window ("Import
Strava's export…" in the command palette says the same). SweatTrails
then fills every gap it can in one go:

- It brings in the descriptions of the activities that have none, which
  would take days to fetch one by one.
- It replaces the activities that are only a summary with their
  recordings, and gives the rewrites that lost their map their track
  back: see below.
- It adds the activities it doesn't have, such as the years before
  Garmin Connect or Wahoo, or Zwift rides uploaded straight to Strava.
  They go through the inbox, as a download's do: one at the start time
  of an activity that's already here is set aside in `inbox/duplicates`,
  and isn't added again when you drop the file again. One that's another
  recording of an activity here is grouped with it.
- It adds Strava's file of an activity here when it's another recording
  than the one here: Zwift's file of a ride your Garmin recorded indoors,
  say, which gets the ride a map. A copy of the recording here, as Garmin
  Connect rewrites them, isn't added. When Strava's file is another
  activity altogether, Strava's title was on the wrong one: it moves to
  the activity Strava's file adds, and getting the titles from Strava
  again doesn't put it back.

Activities entered by hand on Strava, without a file, aren't added. Nor
are GPX or TCX files, as SweatTrails reads only FIT files; the closing
message says how many there are.

## Activities that are only a summary

Some activities have no map, no graphs and no laps: their FIT file has
only the totals, no records, because a program made it from a summary,
not the device that recorded it. SweatTrails calls such an activity a
stub, and says on the activity screen that it's only a summary.

Stubs get their real recordings in two ways:

- Dropping Strava's `activities.csv`, in the folder of the export it came
  in, replaces each stub with a Strava title by the FIT file Strava keeps
  of it, in the export's `activities` folder. A GPX or TCX file isn't
  used, as SweatTrails reads only FIT files; the closing message says how
  many there are.
- The Garmin Connect and Wahoo downloads fetch an activity whose start
  time only a stub has, or one within a minute of it, and the inbox
  replaces the stub with it.

The recording is filed under its own start time, and the stub is kept
next to it as `<start>.fit.stub`. The name, notes and laps stay with the
activity.

A recording that came in before SweatTrails knew about stubs was set
aside in the inbox's `duplicates` folder. To have it replace its stub,
move it, with its `.json` file, back into the inbox: SweatTrails takes
it the next time it starts.

Some activities have records but no map: their FIT file is a rewrite by
a program that kept the heart rate but dropped the positions, and has
no device's serial number. Dropping Strava's `activities.csv` replaces
such a file with Strava's FIT file of it, when that has a track, starts
in the same second and is as long, also for a recording in an
activity's `.recordings` folder. The rewrite is kept next to it as
`<start>.fit.stub`; the closing message says how many got their map
back. One without a Strava title, or whose Strava activity has no FIT
file in the export, keeps its file.

## Video overlay

SweatTrails draws an activity's data as a video overlay, to put over the
footage of the ride, with a transparent background. Ctrl+O previews it in
place of the data panel and the map, at the moment marked in the graph,
and Ctrl+Shift+O picks the layout. A layout is a JSON file that says
what's shown where; the built-in ones,
`share/overlays/cycling-basic.overlay.json`, `running-basic` and
`cycling-dashboard`, with a map, an elevation profile, a power gauge and a
heart rate graph, are a good
start for your own. Put those in the `overlays` folder in SweatTrails'
data folder, which the app makes when it starts
(`~/Library/Application Support/sweattrails/overlays` on macOS), named
`<name>.overlay.json`: the preview shows a change as soon as it's saved,
and one named like a built-in layout replaces it.
The format is in `specs/02-overlay-layout.md`.

A `text` element shows a template, such as `"{speed:.1f} {speed.unit}"`,
and a `value` element a field with its unit. The fields:

| Field | Shows |
|---|---|
| `speed`, `pace` | km/h or mph; min/km or min/mi, as `4:35` |
| `power`, `heart_rate`, `cadence` | W, bpm, rpm (spm for runs) |
| `distance`, `altitude` | km or mi; m or ft |
| `grade` | %, over the 30 m around the moment; a `value` can set `"window": 20`, from 10 to 200 m |
| `temperature` | °C or °F |
| `lr_balance` | left/right, as `48/52` |
| `elapsed` | `{elapsed}` is `1:05:09`, `{elapsed:ms}` `65:09` |
| `time_of_day` | `{time_of_day}` is `09:44`, `{time_of_day:hms}` `09:44:10` |
| `lap`, `title` | the lap, from 1; the activity's title |
| `date` | `{date}` is `14 Jun 2025`; `{date:%Y-%m-%d}` takes `strftime`-like specs |

During a pause, speed, power and cadence are 0, and heart rate is
missing. A number can change color with its value, in the unit shown:

```json
{ "type": "value", "field": "power",
  "color_by": { "thresholds": [[0, "#8ecae6"], [220, "#f9c74f"], [260, "#f94144"]] } }
```

A `gauge` shows a number as a `bar`, a `vbar` or an `arc`, and a `graph`
a field over the last `window` seconds or meters, or over the whole
activity with `"all"`, with a cursor at the moment. Their `min` and `max`
are the activity's lowest and highest unless they say. Any element can
have a panel behind it:

```json
{ "type": "gauge", "field": "power", "shape": "arc", "min": 0, "max": 400,
  "track": "#ffffff30", "fill": "#ffb703", "thickness": 14,
  "at": { "x": -40, "y": -40, "anchor": "bottom-right" }, "size": { "width": 200, "height": 200 } }
{ "type": "graph", "field": "heart_rate", "x_axis": "time", "window": 60,
  "line": { "color": "#f94144", "width": 3 }, "fill": "#f9414430", "cursor": { "radius": 6 },
  "background": "#00000060", "radius": 16, "padding": 16,
  "at": { "x": 40, "y": -200, "anchor": "bottom-left" }, "size": { "width": 400, "height": 100 } }
```

A `profile` shows the elevation of the whole ride, or with
`"extent": "lap"` of the lap, with a marker where the rider is, the part
done and the part remaining in their own colors, and a label by the
marker:

```json
{ "type": "profile", "extent": "all",
  "done": { "line": { "color": "#ffb703", "width": 3 }, "fill": "#ffb70360" },
  "remaining": { "line": { "color": "#ffffff", "width": 2 }, "fill": "#ffffff20" },
  "marker": { "radius": 7, "outline": "#ffb703", "drop_line": true },
  "marker_label": { "text": "{altitude:.0f} {altitude.unit} · {grade:+.1f}%", "font_size": 22 },
  "axis_labels": { "min_max": true }, "laps": { "color": "#ffffff60" },
  "at": { "x": "50%", "y": 40, "anchor": "top" }, "size": { "width": 900, "height": 120 } }
```

A `map` shows the track, the part ridden in one color and the rest in
another, with a marker where the rider is: the whole track with
`"view": "fit"`, or following the rider at an OpenStreetMap zoom level with
`"view": "follow"`. It's clipped to a `rect`, a `rounded` rectangle or a
`circle`, and so is its panel. With `tiles`, OpenStreetMap is under the
track, at an `opacity`, and with a `filter`: `none`, `grayscale`, `dark`,
or a color to tint it. OpenStreetMap's credit is then below the map, or
above it at the bottom of the frame, in the `attribution`'s style:

```json
{ "type": "map", "view": "follow", "zoom": 15, "clip": "circle",
  "background": "#00000060", "border": { "color": "#ffffff40", "width": 2 },
  "track": { "done": { "color": "#ffb703", "width": 5 }, "remaining": { "color": "#ffffff80", "width": 3 },
             "outline": { "color": "#00000080", "width": 2 } },
  "marker": { "color": "#ffffff", "radius": 8, "outline": "#ffb703" },
  "tiles": { "opacity": 0.6, "filter": "dark" }, "attribution": { "style": "label", "font_size": 14 },
  "at": { "x": -40, "y": 40, "anchor": "top-right" }, "size": { "width": 300, "height": 300 } }
```

OpenStreetMap doesn't allow fetching its tiles ahead of time, so a render
downloads each frame's tiles as it gets to them, and waits for them:
the first render of a ride takes longer, and the next ones read them from
the cache. A tile that can't be downloaded is left out.

An `image` shows a PNG, looked for next to the layout file and
then with the built-in layouts. It's never stretched: give it a `width`,
a `height`, both to fit it in that box, or neither for its own size, and
a `tint` to color it. An image's `size` replaces one from a style or the
defaults rather than merging with it. The app has white icons to tint in
`share/overlays/icons/`: `heart`, `bolt`, `speedometer`, `cadence` and
`mountain`:

```json
{ "type": "image", "src": "icons/heart.png", "tint": "#f94144",
  "at": { "x": 40, "y": -152, "anchor": "bottom-left" }, "size": { "width": 24 } }
```

Any element can show for part of the video only, with `visible`: `from`
and `to` are seconds from the video's start, or back from its end if
negative, and `fade` fades it in and out within that time. The dashboard
has a title card for its first 5 seconds; an outro could be:

```json
{ "type": "text", "text": "Thanks for watching", "visible": { "from": -8 }, "fade": 1,
  "at": { "x": "50%", "y": "50%", "anchor": "center" } }
```

The preview measures these times from the start of the graph's
selection, or of the whole activity, as a render's range starts.

A `group` is a panel with elements in it, its `children`, which are
placed in its box less its `padding`: their percentages, negative
coordinates and anchors are about that box. Moving the group moves them,
and while it shows they do, fading with it. It needs a `size`. Its
`font`, `font_size`, `color` and `shadow` come down to its children,
under their own styles; its panel stays its own. The `defaults` are its
children's too, apart from `visible` and `fade`, which are the group's. Groups can hold groups.
An error in a child names it as `element 3.2`:

```json
{ "type": "group", "background": "#00000060", "radius": 16, "font_size": 40,
  "at": { "x": 40, "y": 40 }, "size": { "width": 320, "height": 120 },
  "children": [
    { "type": "text", "text": "{distance:.1f} {distance.unit}", "at": { "x": 24, "y": 16 } },
    { "type": "text", "text": "{elapsed}", "at": { "x": 24, "y": -16, "anchor": "bottom-left" } } ] }
```

Ctrl+E renders the overlay to a ProRes 4444 movie with alpha, which Final
Cut and other editors import, for the part of the activity selected in the
graph, the lap, or the whole activity; the box it opens takes elapsed
times, `1:12:00-1:20:30`, or times of day, `@09:44:00-@09:52:30`. The
movie's timecode is the time of day, to line it up with the footage. It
goes to `~/Movies`, at 1080p and 29.97 fps, unless `settings.json` says
otherwise:

```json
"overlay": { "resolution": "4k", "fps": "60000/1001", "folder": "~/Footage" }
```

The resolutions are `720p`, `1080p`, `1440p` and `4k`, each with a
`-portrait` too, or `{ "width": 1080, "height": 1350 }`. ProRes 4444 is
big: about 2.5 GB a minute at 1080p. Ctrl+E during a render stops it.

How the app is developed, from specs, is in `CLAUDE.md`; the coding style
is in `STYLE.md`, and how to write tests in `test/README.md`.

## Credits

The sport icons are by [Icons8](https://icons8.com).

The overlay's icons, in `share/overlays/icons/`, are from
[Tabler Icons](https://tabler.io/icons), by Paweł Kuna, under the MIT
License (`share/overlays/icons/LICENSE`).

The overlay's font is [Inter](https://rsms.me/inter/), by The Inter
Project Authors, under the SIL Open Font License 1.1
(`share/fonts/Inter-OFL.txt`).

Activities' names and descriptions can come from
[Strava](https://www.strava.com), through its API.

The emoji are [Twemoji](https://github.com/jdecked/twemoji)'s, © Twitter,
Inc and other contributors, under CC-BY 4.0
(`share/emoji/LICENSE-GRAPHICS`). `share/emoji/make-emoji-pack.sh` makes
`share/emoji/twemoji.zip` from a Twemoji release.

The map tiles are from [OpenStreetMap](https://www.openstreetmap.org),
© OpenStreetMap contributors.

The maps of Zwift's worlds are Zwift's, downloaded from Zwift when they're
shown. Where each lies on the earth is from
[zwift-data](https://github.com/andipaetzold/zwift-data), by Andi
Pätzold, under the MIT License.
