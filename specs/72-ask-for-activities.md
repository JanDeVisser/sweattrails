# Asking for activities

Status: Done

<!--
Status is one of:
- Draft: the Analyst and Jan are working on it.
- Ready: no open questions left; the Developer can start.
- In progress: the Developer is working on it, on branch <branch>.
- In review: the Reviewer is reviewing the branch.
- Done: merged into main.
-->

## Goal

Finding activities by asking for them in plain words, such as "runs in
Toronto last year" or "long runs in the last three months", instead of
going through a filter UI. Claude turns the question into a search, and
the app lists the activities that match. Claude comes first; other
agents, such as a local model, can follow later.

## Feature

### What there is now

- Activities are found by browsing: Ctrl+Y (years), the month list,
  Ctrl+M (a month's activities), Left and Right on the main screen, and
  the top bar's trail (specs 21, 60, 61). There's no search across
  months: typing in Ctrl+M's list filters one month's titles.
- The summaries (`storage/Summaries.h`, `summaries.json`) are in memory
  on the UI thread, one per activity (per leg for multisport): start
  time, sport and sub-sport, distance, moving time, ascent, NP, HR load,
  power curve, a run's best times. Reading them all again takes about a
  minute for Jan's store of ~6,000 activities.
- The summaries **don't** have the start position or the title. The
  title is in the sidecar (`sidecar_titles()`) or the FIT file; the
  start position only in the FIT file's records.
- `HttpFetch` (`Http.h`) does HTTPS requests with libcurl, and can be
  given canned responses in tests.
- Service credentials are in the settings: `"strava": { "client_id",
  "client_secret" }`; Garmin's key in an environment variable or a file.

### How it works: Claude writes the search, the app runs it

Claude is asked once per question to turn it into a **search**: a small
JSON object of conditions on what the summaries know, such as

```json
{ "sports": ["running"],
  "from": "2025-01-01", "to": "2025-12-31",
  "near": { "lat": 43.65, "lon": -79.38, "radius_km": 25 },
  "min_distance_km": null, "max_distance_km": null,
  "explanation": "Runs within 25 km of Toronto, in 2025" }
```

The app then runs the search over the summaries itself. Why this and not
letting Claude look through the activities itself, with tools:

- **Nothing about the activities leaves the machine**: Claude gets the
  question, today's date and the list of sports, nothing else.
- **One request, fast and cheap**, with a small model.
- **Places need no geocoding**: Claude knows where Toronto is, and gives
  a point and a radius.
- **Testable**: running a search is a pure function over the summaries;
  turning a question into one is a single request with a canned
  response in tests.
- **Other agents later** only have to produce the same JSON.

What it can't do: questions that need the data, such as "my fastest
10k this year" or "runs like last Sunday's" *(deferred)*.

### What a search can ask for

Each condition is optional; an activity matches when it meets all that
are given:

- **Sports**: one or more of the app's sports (and sub-sports, such as
  trail running or indoor cycling). The request lists the ones there are.
- **A date range**, from and to, inclusive, in local dates. Claude works
  out "last year" and "the last three months" from today's date, which
  the request gives.
- **Near a place**: a point and a radius in km, matched on the
  activity's start position. Claude knows where places are, and picks
  the radius to fit: a city's is larger than a park's. An activity
  without a position, such as one indoors, never matches.
- **Distance, moving time and ascent**: a minimum, a maximum, or both.
- **Words in the title**: each word must be in the title,
  case-insensitively, as the command palette matches (spec 36). For a
  multisport activity, a leg's own title counts, as the other conditions
  do per leg: "swim" finds a triathlon whose swim leg is "Lake swim".
- **An explanation**: one line saying how Claude read the question,
  with the numbers it chose: "Runs of 18 km or more, since 4 Sep 2026".

**Vague words such as "long" or "hilly"**: Claude picks the numbers, and
the explanation shows them, always, at the top of the results. Asking
again ("long runs over 25 km") refines it. Sending Claude figures about
the user's own activities, so that "long" is relative to them, or
thresholds in the settings, were considered and left out: the first
sends data off the machine, the second is a setting to maintain, and a
visible explanation with a retry covers it.

### The summaries get the start position and the title

The summaries don't have either now, so:

- Each summary gets the **start position** (the first record with a
  position, as the weather's start point) and the **title** (as the data
  panel shows it: the user's own, else the service's, else the FIT
  file's).
- `SummariesVersion` goes up, so the summaries are built again on the
  next start: about a minute for Jan's store, in the background, as on a
  first start.
- **Any change of title** updates its summary: renaming (spec 11), a
  leg's title (spec 58), and titles fetched from Strava (spec 24), so
  that a search finds the name the data panel shows.
- While the summaries are being built, a search runs over the ones there
  are, and the results say they may be incomplete.

### Asking

- **Ctrl+F** opens a one-line prompt in a box in the middle of the
  window, "Ask for activities", as rename's prompt is. It's a task,
  `st-ask-activities`, "Ask for activities", so it's in the command
  palette, and it's an item in the ☰ menu. It doesn't open while a modal
  is open.
- **Enter** sends the question; the status bar says "Asking Claude…"
  while it's on its way. The app keeps working meanwhile: the request
  runs as a job.
- **Escape** closes the prompt without asking.

### The results

- A list box, as Ctrl+M's list, with spec 21's rows (sport icon, day,
  start time, title, distance, moving time), and the **year** in the
  date, as the results span months and years.
- **Newest first**: a search is mostly after a recent activity. Ctrl+M's
  list is oldest first, but that's a calendar, which this isn't.
- **No cap**: the list scrolls.
- The **prompt line is Claude's explanation, with the count**, so it's
  always in view: "Runs near Toronto in 2025 — 87 activities".
- **Enter** shows the activity and closes the list; **Escape** closes
  it. Typing filters the rows by title, as in Ctrl+M's list.
- **A multisport activity** matches when any of its legs does, so
  "rides over 80 km" finds a triathlon's 90 km bike leg. It's in the
  results once, as the whole activity, with its own title and icon, and
  Enter shows the activity.

### Getting back to the results

- The last question and its results are kept while the app runs, not
  saved.
- **Ctrl+F opens the prompt with the last question in it**, selected, so
  typing replaces it. **Enter on the question unchanged** shows the kept
  results again without asking Claude, so going through several results
  is Ctrl+F, Enter, Enter each time.
- Left and Right on the main screen keep going by date. Making them go
  through the results while there are any was considered and left out:
  a mode that isn't visible would surprise.

### Errors

- **No network, or an error from the API**: a message box, "Claude
  couldn't be reached: …", with the error. Closing it reopens the prompt
  with the question, to try again without typing it again.
- **A question that isn't a search**, such as "what's the weather":
  Claude answers with an explanation and no conditions. The app shows
  the explanation in a message, saying what can be asked ("I can search
  by sport, date, place, distance, time, climbing and title"), and lists
  nothing. A search with no conditions never lists the whole store.
- **An answer that isn't a valid search**: a message, "Claude's answer
  couldn't be read", and the answer goes to the log.
- **No matches**: a message with the explanation, "No runs of 18 km or
  more since 4 Sep 2026", instead of an empty list.
- **A request that takes too long** times out after 30 seconds, as
  "couldn't be reached".

### Settings and the key

- The API key is in the settings, `"anthropic": { "api_key": "..." }`,
  or in the environment variable `ANTHROPIC_API_KEY`, which wins, as
  Garmin's key does.
- The model is `"anthropic": { "model": "..." }`, by default Haiku: the
  task is small, and Haiku is fast and cheap.
- Without a key, Ctrl+F says in a message how to set one up, as the
  Strava download does without its client id.

### README

The README describes Ctrl+F, what can be asked, that the question (and
nothing else) is sent to Anthropic, and how to set up the key.

### Version 1 scope

In: Ctrl+F, the search as above, the results list, the start position
and title in the summaries, the settings, the README.

*(Deferred)*:

- Questions that need the data ("my fastest 10k this year"), which would
  need Claude to use tools over the activities.
- Other agents, such as a local model.
- Figures about the user's activities to make "long" relative.
- Places whose name is ambiguous: "runs on Union St" picked Aberdeen's
  for Jan, who lives near Kitchener's, as Claude doesn't know where the
  user is. Spec 73.

## Open questions

None.

## Architecture

### Summaries: start position and titles (`storage/Summaries`)

- `ActivitySummary` gets `std::optional<Coordinates> start_position`
  (from `weather_points()`: none indoors or without GPS), `title` (its
  own: a leg's for a leg) and `activity_title` (the whole activity's, on
  legs only, for the results row). `SummariesVersion` goes to 6.
- `read_file_summaries()` reads the names as `load_from_dir()` does:
  it sets `fit_title` and `activity_sidecar` and calls `read_names()`,
  so the title is the data panel's, by the same code.
- **Title changes**: `SummaryFile` gets the sidecar's size and
  modification time (full resolution; 0 without a sidecar). A changed
  sidecar makes its FIT file "changed", so the next update reads it
  again (~10 ms a file). That catches every title change, also from a
  hand edit or an import, without code for each. Renaming (Ctrl+R, a
  leg's tab too) and `TitlesChanged` call `update_summaries()`.
  Other sidecar changes, such as the weather or gear, read a file again
  too, which is cheap.

### The search (`storage/Search.h`, new, pure)

```cpp
struct SportCondition { FIT::sport sport; std::optional<FIT::sub_sport> sub_sport; };
struct Range { std::optional<float64> min; std::optional<float64> max; };
struct Near { Coordinates centre; float64 radius_km; };
struct ActivitySearch {
    std::vector<SportCondition> sports;
    std::optional<std::chrono::year_month_day> from, to; // Local dates, inclusive
    std::optional<Near> near;
    Range distance_km, moving_minutes, ascent_m;
    std::vector<std::string> title_words;
    std::string explanation;
    bool has_conditions() const;
};
Decoded<ActivitySearch> decode_search(JSONValue const &);  // Claude's JSON
JSONValue search_schema();                                 // Its JSON schema
struct SearchHit { ActivityID id; i64 start; sport, sub_sport; title; distance; moving; };
std::vector<SearchHit> run_search(ActivitySummaries const &, ActivitySearch const &);
```

- The JSON: `sports` (`[{ "sport": "running", "sub_sport": "trail" }]`,
  FIT's names in lower case), `from`/`to` (`"2025-01-01"`), `near`
  (`{ lat, lon, radius_km }`), `min_/max_distance_km`,
  `min_/max_moving_minutes`, `min_/max_ascent_m`, `title_words`,
  `explanation`. Unknown sports make the answer unreadable.
- `run_search()` matches each summary (leg) on all conditions, title
  words with `matches_words()` (Modal.h) on the leg's own title, and
  gives one hit per file, the whole activity (its title, multisport
  icon, summed distance and time), newest first. Unreadable files never
  match.
- The prompt and message texts are functions here too, so they're
  tested: "Runs near Toronto in 2025 — 87 activities", and for none,
  "No activities found: Runs of 18 km or more, since 4 Sep 2026", since
  turning the explanation into "No runs of …" would need grammar.
  While the summaries are read, the count says "so far".

### Asking Claude (`src/App/Claude.h`, new)

- `claude_settings(settings, env)`: the key (`ANTHROPIC_API_KEY` wins
  over `anthropic.api_key`) and the model (`anthropic.model`, default
  `claude-haiku-5-5`); none without a key.
- `search_request(settings, question, today, sports)`: an `HttpRequest`
  for `POST https://api.anthropic.com/v1/messages`, with a system prompt
  that says what a search is, today's date and the sports there are
  (the distinct sports and sub-sports in the summaries), the question as
  the user message, `output_config.format` as a JSON schema
  (`search_schema()`), so the answer is the JSON, effort `low`.
  No SDK: there isn't one for C++, and `HttpFetch` is what the other
  services use.
- `parse_search_answer(response)`: `ActivitySearch`, or an `AskError`:
  `Unreachable` (no response, a non-200, a timeout) with the API's
  message, or `Unreadable` (a refusal, or JSON that isn't a search),
  with the answer for the log.
- `HttpRequest` gets a `timeout` (seconds, default the 60 it is now);
  this request's is 30.
- Other agents later: anything that produces the same JSON goes through
  `decode_search()`.

### The app

- The request goes on a thread of its own, `ask_thread`, as the
  weather's does, not as a job: jobs run one at a time, and a question
  would wait behind a download or a backup. One question at a time; one
  asked meanwhile is asked when the first is answered, whose answer is
  dropped. The notification `ClaudeAnswered { question, AskResult }`
  comes back, and the UI runs `run_search()` over the summaries it has
  then. *(Changed while building: the spec said a job.)*
- `SweatTrails::last_ask { question, search }`: kept while the app
  runs. Enter on the unchanged question runs the kept search again over
  the summaries (cheap, and a rename since shows).
- Task `st-ask-activities`, "Ask for activities", Ctrl+F, not while a
  modal is open; a ☰ item. Ctrl+F was spec 65's "Fill the gaps from the
  paused track" on the activity screen: that moves to Ctrl+Alt+F, next to
  Ctrl+Shift+F, which stays "Remove the filled gaps". The README says so.
- `widget/SearchResults.h` (new): `SearchResultList`, a
  `ListBox<ActivityID, { .search = true, .sort = false }>`, with
  `hit_entry()` making spec 21's row with the year: "Sat  4 Oct 2025
  10:00". Enter shows the activity as Ctrl+M's list does.
- Errors: `query_box()` for the "couldn't be reached" box, whose OK
  reopens the prompt with the question; `message_box()` for the others.

### Widget library

- `TextLine` gets a whole-text selection: `select_all()`; typing, paste,
  Backspace and Delete replace it, moving the cursor drops it.
  `input_box()` gets a flag to start with the default selected, and
  draws the selection. Rename and the others stay as they are.

### Files

New: `storage/Search.{h,cpp}`, `Claude.{h,cpp}`,
`widget/SearchResults.{h,cpp}`. Changed: `storage/Summaries`,
`Http`, `TextLine`, `Modal.h`, `SweatTrails`, README.

## Test plan

- `summaries_test`: version 6 round trip with position and titles;
  `plan_update()` reads a file again when only its sidecar changed;
  `read_file_summaries()` takes the user's title, and a leg's.
- `search_test` (new): each condition alone and together; date bounds
  inclusive in local time; `near` at the edge of the radius, and
  without a position; sub-sport vs sport; title words, case, per leg;
  a multisport file matches once, by any leg, as the whole; newest
  first; unreadable files; `decode_search()` of good and bad JSON,
  unknown sports, an explanation without conditions; the texts.
- `claude_test` (new): `claude_settings()` (env wins, default model,
  no key); `search_request()` has the headers, model, schema, date,
  sports and question and nothing else; `parse_search_answer()` with
  canned responses: a search, an API error, a 529, a refusal, bad JSON.
- `textline_test`: selection replaced by typing, paste, Backspace;
  dropped by moving.
- `search_results_test` (new): rows with the year, the prompt, Enter's
  payload, typing filters.
- By hand: Jan's store, the questions in the spec, no network, no key.

## Review notes

1. **Suggestion, verify by hand first (request shape)**, src/App/Claude.cpp:17 and :147-152. `ApiVersion` is "2026-10-21" and the request sends `output_config.effort = "low"`. I can't check either against the live API. Anthropic's documented `anthropic-version` is `2023-06-01`; an unknown value may be a 400. `effort` is only accepted by some models, so Haiku may reject it. If Jan's first try fails with a 400, look at these two and the default model name (Claude.h `DefaultClaudeModel`) first. The 400's message shows in the "couldn't be reached" box via `api_error()`. The schema itself fits the rules: every object has `additionalProperties: false`, all properties are required, nullables use `anyOf` with `null`, `format: date` is a supported string format, and the sport enums are non-empty.
2. **Bug (minor), quitting can hang up to 30 s**, src/App/SweatTrails.cpp:2586 (`ask_thread`). The jthread's destructor joins, but the curl request ignores the stop token, so closing the app while a question is on its way waits for the answer or the timeout. Same shape as the weather thread, but 30 s is longer. Fix: let `http_fetch` give up when asked (CURLOPT_XFERINFOFUNCTION with the stop token), or detach the thread and let it drop its answer.
3. **Bug (minor), stale status**, SweatTrails.cpp, `notif_claude_answered`: with `ask_next` set, the next `ask_for_activities()` returns early without setting the status if the key has gone from the settings meanwhile. `asking` is then false but the status keeps "Asking Claude…". Rare; fix by clearing the status on that path.
4. **Suggestion, Escape on "Claude couldn't be reached"**: the spec says "Closing it reopens the prompt". The box has only OK, and Escape closes it without reopening. That is a reasonable reading (Escape means give up, and Enter retries), but the spec doesn't say so. Either keep it and say so in the spec, or make Escape reopen too.
5. **Suggestion, stale comment**, SweatTrails.cpp:2337: "Ctrl+F: fills the gaps" above `cmd_fill_from_paused` should say Ctrl+Alt+F. Also grep specs/65 for Ctrl+F: its text still says Ctrl+F (history, fine).
6. **Suggestion, multisport titles**: a title word matches a leg's own title only (`matches()` uses `summary.title`), not the whole activity's `activity_title`. A search for a word in a triathlon's overall title that is in no leg's title finds nothing. Spec says the leg's own title counts, so this follows it, but consider also matching `activity_title`.

Tests: the Developer's tests cover the test plan (search, claude, summaries, textline, search_results, input box). I found no untested part that can be tested without a window, so I added none. Full run: 95/95 pass.


How each was resolved, with Jan:

1. Kept. `2026-10-21` is the current API version, and `claude-haiku-5-5`
   the current Haiku, which takes `effort`, as Anthropic's API reference
   says today. Jan's first try by hand settles it.
2. Fixed in 8f3e145: an `HttpRequest` carries a stop token, which aborts
   it, and the asking and the weather's threads pass theirs. http_test
   checks it.
3. Fixed in 4ee3e21: the status is cleared before the next question is
   asked.
4. Kept, as the spec's reading: OK or Enter reopens the prompt to try
   again, Escape gives up.
5. Fixed in e70f586.
6. Fixed in 030ca59: a leg matches on its own title and the whole's
   together, so "Muskoka" finds "Muskoka 70.3", and "Muskoka swim" its
   swim. search_test checks it.

Found by Jan trying it by hand, after the review:

- Claude's answer with quotes in it couldn't be read: JSON strings
  didn't read or write backslashes. Fixed in 3e92b85, for all JSON.
- The log went nowhere: LOGFILE was never written to (fixed in
  c6bd1cd), and warnings were dropped unless TRACE named their category
  (fixed in 8bdd484).
- The request is accepted by the API as it is, which settles finding 1.
