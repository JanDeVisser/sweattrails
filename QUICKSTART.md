# SweatTrails quick start

This gets you from a fresh install to your activities on the screen,
with Garmin Connect, Wahoo, Strava, Claude and backups set up. Each section is
the short version: the [README](README.md) has the details.

## Before you start

Install SweatTrails from the
[releases page](https://github.com/JanDeVisser/sweattrails/releases), as
the README's "Installing" says, and start it once, so that it makes its
folders:

| | macOS | Windows | Linux |
|---|---|---|---|
| Config folder, with `settings.json` | `~/Library/Application Support/sweattrails` | `%APPDATA%\sweattrails` | `~/.config/sweattrails` |
| Data folder, with the activities and the `inbox` | `~/Library/Application Support/sweattrails` | `%LOCALAPPDATA%\sweattrails` | `~/.local/share/sweattrails` |

All the settings below go in `settings.json` in the config folder. It's
one JSON object, so the sections go side by side:

```json
{
  "garmin": { "days": 30 },
  "wahoo": { "client_id": "..." },
  "strava": { "client_id": "...", "client_secret": "..." }
}
```

Without any of it, SweatTrails still files the FIT files you put in the
inbox, the `inbox` folder in the data folder.

## Garmin Connect

1. On the Garmin Connect website, go to Settings, Personal API
   (https://connect.garmin.com/app/settings/personalApiToken), and create
   a key. Pick a year for how long it lasts. The key is shown only once,
   so copy it then.
2. Save it where SweatTrails looks for it, readable only by you. On
   macOS:

   ```sh
   mkdir -p ~/.config/garmin
   pbpaste > ~/.config/garmin/connect-personal-api-key   # with the key copied
   chmod 600 ~/.config/garmin/connect-personal-api-key
   ```

   Or put it in the environment variable `GARMIN_PERSONAL_API_KEY`, which
   wins over the file.
3. Start SweatTrails, or press Ctrl+G. It downloads the last 30 days;
   `"garmin": { "days": 365 }` looks further back.

When the key expires, SweatTrails says so: make a new one the same way.

## Wahoo

1. Register an app at https://developers.wahooligan.com, as a sandbox
   app, not confidential. Tick the scopes `workouts_read`, `user_read`
   and `offline_data`, all three, and give it the redirect URI
   `https://localhost:8090/callback`.
2. Put its client ID in `settings.json`:

   ```json
   { "wahoo": { "client_id": "..." } }
   ```

3. Make a certificate for localhost, as the login comes back to an
   `https` address. With [mkcert](https://github.com/FiloSottile/mkcert)
   (`brew install mkcert`, or `winget install FiloSottile.mkcert` on
   Windows), in the config folder. On macOS:

   ```sh
   mkcert -install    # once: asks for your password
   cd ~/Library/Application\ Support/sweattrails
   mkcert -cert-file localhost.pem -key-file localhost-key.pem localhost 127.0.0.1 ::1
   ```

   Strava uses the same certificate, so this is only needed once.
4. Press Ctrl+G, and choose Yes when SweatTrails asks to log in to
   Wahoo. Log in to Wahoo in the browser and allow access; the browser comes back to
   SweatTrails, which downloads your workouts.

`"wahoo": { "days": 365 }` looks further back than 30 days. After 60
days without SweatTrails, Wahoo forgets the login, and Ctrl+G asks
again.

## Strava

SweatTrails doesn't download activities from Strava: it takes the names
and descriptions of your activities from Strava, and can upload
activities to Strava.

1. Create an app at https://www.strava.com/settings/api, with the
   Authorization Callback Domain `localhost`. The website can be
   anything, such as `http://localhost`.
2. Put its client ID and client secret in `settings.json`. The secret is
   yours alone: don't share the file with it in.

   ```json
   { "strava": { "client_id": "...", "client_secret": "..." } }
   ```

3. Make the localhost certificate, if you haven't for Wahoo: step 3
   above.
4. Press Ctrl+G, and choose Yes when SweatTrails asks to log in to
   Strava.

After that, Ctrl+G gets the Strava names for the last 30 days, and
Ctrl+Shift+G for all your activities. To bring in your whole Strava history
at once, request your account export on Strava (Settings, My Account,
Download or Delete Your Account), unzip it, and drop its
`activities.csv` on the window.

## Claude

Claude, Anthropic's model, answers questions such as "runs in Toronto
last year" (Ctrl+F), and makes a weekly training plan (Ctrl+P). It needs
a login to the Anthropic API, one of:

- **The `ant` command line tool** (macOS and Linux). Install it (`brew
  install anthropics/tap/ant` on macOS, a release from
  https://github.com/anthropics/anthropic-cli/releases on Linux), and log
  in once:

  ```sh
  ant auth login
  ```

  There's no key to copy: SweatTrails asks `ant` for a token each time.
- **An API key** (the only way on Windows), from
  https://console.anthropic.com, in `settings.json`:

  ```json
  { "anthropic": { "api_key": "sk-ant-..." } }
  ```

  or in the environment variable `ANTHROPIC_API_KEY`, which wins.

For the weekly plan, tell Claude what you're training for in `PLAN.md`
in the config folder: races and their dates, injuries, the hours you
have, the days you ride with the club. Free text; without it, Claude
plans from your recent training.

A search sends Anthropic the question, today's date, your sports and the
rough areas you're most active in (`"anthropic": { "send_hotspots":
false }` leaves those out). A plan sends your training of the last six
weeks: the README's "Weekly plan" says exactly what.

## Backups

SweatTrails keeps a copy of its data in folders you pick, so that a dead
disk or a lost laptop doesn't lose your activities and what you did to
them. Name the folders in `settings.json`:

```json
{ "backup": { "to": ["icloud", "google-drive"] } }
```

Each is `"icloud"` for iCloud Drive, `"google-drive"` for My Drive in
Google Drive for desktop (with one account signed in), or the path of
any other folder, such as an external disk or Dropbox; `~` is your home
directory. SweatTrails doesn't talk to iCloud or Google: their apps sync
the folders.

It backs up when it starts and then once a day, into `SweatTrails
Backup/<computer name>/` in each folder; **Back up now**, in the ☰ menu
and the command palette, does it straight away. The backup holds the
activities (with your names, descriptions, laps and gear), the settings,
the overlay layouts and the weekly plans. It leaves out the logins' tokens,
so after a restore you log in to Wahoo and Strava again. It's a mirror,
not a history: what's gone from SweatTrails goes from the backup too.

To restore, quit SweatTrails and copy the files back, as `README.txt` in
the backup's folder says.

## Commands

Cmd+Shift+P (Ctrl+Shift+P off macOS) opens the command palette, with
every command that works on the screen you're on. Type part of a name
and press Enter. The ☰ menu at the top left has the screens.

The tables give the keys with Ctrl. On macOS, Cmd takes Ctrl's place
for four of them: the command palette (Cmd+Shift+P), Activity info
(Cmd+I), Weather (Cmd+Shift+I) and Rename activity (Cmd+Shift+R). Option
takes Alt's place everywhere.

### Anywhere

| Command | Key |
|---|---|
| Show the command palette | Ctrl+Shift+P |
| Download new activities (Garmin, Wahoo, Strava titles) | Ctrl+G |
| Download activities from… | |
| Download from Garmin Connect | |
| Download from Wahoo | |
| Log in to Wahoo | |
| Log in to Strava | |
| Get all the titles from Strava | Ctrl+Shift+G |
| Import Strava's export… | |
| Ask for activities | Ctrl+F |
| Weekly plan | Ctrl+P |
| List the month's activities | Ctrl+M |
| List the years with activities | Ctrl+Y |
| Show or close the totals | Ctrl+T |
| Show the activity / totals / year to date / fitness / best power / best pace | |
| Gear: list | |
| Back up now | |
| Quit | Ctrl+Q |
| Quit without asking | Ctrl+Shift+Q |

### The activity screen

| Command | Key |
|---|---|
| Previous / next activity | Left / Right |
| Previous / next lap | Up / Down |
| Show the whole activity | Esc |
| Previous / next recording, or leg | Shift+Tab / Tab |
| Rename activity | F2, Ctrl+Shift+R |
| Edit description | |
| Activity info | Ctrl+I |
| Weather | Ctrl+Shift+I |
| Make the range a lap | Ctrl+L |
| Split into laps | Ctrl+Shift+L |
| Back to the device's laps | Ctrl+Alt+L |
| Selection: back to / on to the km, lap or stop | |
| Graph: zoom in / out | Z |
| Graph: zoom to the selection / zoom out | |
| Zoom the map in / out | + / - |
| Show the whole route on the map | 0 |
| Fill the gaps from the paused track | Ctrl+Alt+F |
| Remove the filled gaps | Ctrl+Shift+F |
| Group recordings, or make this the main one | Ctrl+J |
| Split the recordings | Ctrl+Alt+R (Ctrl+Shift+R on macOS) |
| Compare the recordings | Ctrl+K |
| Gear: pick for this activity | |
| Upload to Strava | |
| Delete activity | |
| Preview the overlay | Ctrl+O |
| Pick the overlay's layout | Ctrl+Shift+O |
| Render the overlay | Ctrl+E |

Dropping a FIT file on the window fills a gap in the activity on display
with that file's track.

### The totals screen

| Command | Key |
|---|---|
| By week / month / year | W / M / Y |
| Running / cycling | R / C |
| Distance / time / number of activities / ascent | D / T / N / A |
| Earlier / later | Left / Right |
| Show year to date | G |
| Show fitness | F |
| Show best power or pace | P |
| Open the selected row | Enter |
| Go back | Backspace |
| Go back, or close at the top | Esc |

### The Gear screen

| Command | Key |
|---|---|
| Back to the activity | Esc |
