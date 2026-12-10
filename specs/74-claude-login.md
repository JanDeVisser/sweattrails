# Logging in to Claude without copying a key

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

Asking for activities (spec 72) works without an API key copied into
`settings.json` or the environment. The user logs in to the Anthropic
API once, with Anthropic's own command line tool, and SweatTrails uses
that login. No key to create, copy, keep secret or rotate.

## Feature

### Logging in

- The user installs Anthropic's command line tool, `ant`
  (`brew install anthropics/tap/ant` on macOS, a release tarball on
  Linux), and runs `ant auth login` once. It opens the browser for an
  OAuth login to the Claude Console, the user picks the organization
  and workspace, and `ant` keeps the login in a profile, in
  `~/.config/anthropic/credentials/<profile>.json`.
- SweatTrails looks for `ant` as it does for ffmpeg (spec 01): on the
  `PATH`, then in `/opt/homebrew/bin` and `/usr/local/bin`, since an
  app opened from the Finder gets a short `PATH`. There's no setting
  for where `ant` is: Homebrew is the documented install. A Go install
  (`~/go/bin`) isn't looked for.
- Before each question, SweatTrails runs
  `ant auth print-credentials --access-token`, which prints a
  short-lived token, refreshed by `ant` when it needs to be. It asks
  every time, and keeps no token between questions: `ant` prints the
  token without when it expires, and keeping one would mean handling
  an expired token with a second try. Running `ant` is quick next to
  the seconds Claude takes to answer. The request
  then has `Authorization: Bearer <token>` in place of `x-api-key`.
  Anthropic's docs (checked 2026-12-10, platform.claude.com, "CLI:
  Authentication" and the workload identity reference) document no
  `anthropic-beta` header for such a token: an earlier draft had
  `oauth-2025-04-20`, which belongs to Claude Code's subscription
  login, not to a Console login.
- The profile is `ant`'s active one: `ant profile activate <name>`
  chooses it, and `ANTHROPIC_PROFILE` in the environment, which `ant`
  inherits, overrides it. SweatTrails has no setting for it, as that
  would only repeat what `ant` already has.
- SweatTrails never stores the token, nor reads `ant`'s files itself:
  how `ant` keeps and refreshes them is its own business, and may
  change.

### Which credential wins

As Anthropic's own tools choose:

1. `ANTHROPIC_API_KEY` in the environment.
2. `"anthropic": { "api_key": "..." }` in `settings.json`.
3. The `ant` login.

An API key, in the environment or the settings, keeps working exactly
as it does now (spec 72): with a key, `ant` isn't looked for or run,
and the request has `x-api-key`, as before. Someone who has a key and
never installs `ant` sees no difference, other than the "no key"
message mentioning `ant`.

### Errors

- **No key and no `ant`**, or `ant` not logged in: Ctrl+F's message
  says how to log in with `ant`, and, as now, how to set a key.
- **`ant` fails or hangs** (an expired login it can't refresh): as "No
  key", with what `ant` said. It gets a few seconds at most.
- **The API refuses the token** (401): "Claude couldn't be reached",
  with the API's message, suggesting `ant auth login` again.

### README

"Asking for activities" describes `ant auth login` first, as the easy
way, and the key as the alternative.

### Version 1 scope

In: running `ant` for a token, on macOS and Linux, the order above,
the messages, the README.

Not on Windows: Anthropic offers `ant` there only inside WSL, which a
Windows app can't run as a plain program. On Windows the "no key"
message only says how to set a key, and the README says the `ant`
login is for macOS and Linux. To revisit if Anthropic ships a native
Windows `ant`.

*(Deferred)*:

- A login inside SweatTrails itself, as Strava's: that needs an OAuth
  client registered with Anthropic, which may not be offered to apps
  like this one.
- `ANTHROPIC_AUTH_TOKEN`, a ready-made token in the environment, which
  Anthropic's tools take at the same rank as `ANTHROPIC_API_KEY`: cheap,
  but nobody needs it yet.

### What's there already

- `Child` (`src/Lib/Base/Child.h`) runs a program, but can't read its
  stdout yet, nor wait with a time limit: both are needed here.
- `find_program()` finds ffmpeg on the `PATH` and in Homebrew's
  directories (spec 01), for an app opened from the Finder.
- `claude_settings()` (`src/App/Claude.h`) gives no settings without a
  key, and `search_request()` always sends `x-api-key`.

## Open questions

None.

## Architecture

### Running a program for its output (`src/Lib/Base`)

- `Child::Options` gets `pipe_output`: the program's stdout and stderr
  each go to a pipe, and `Child::read_output()` reads both until the
  program closes them, which it does by ending. On POSIX that's a
  `poll()` over the two pipes; on Windows, a thread reads stderr while
  the caller reads stdout. Both ends are close-on-exec / not
  inheritable, as the stdin pipe is.
- A new `Program.h` / `Program.cpp`, platform independent, on top of
  `Child`:
  - `run_program(command, time_limit)` → `std::expected<ProgramOutput,
    LibCError>`, with `ProgramOutput { int exit_code; std::string out;
    std::string err; }`. It starts the program with a stdin pipe that it
    closes at once (`ant` must never wait for a terminal), reads its
    output, and waits. A watchdog `std::jthread` kills the program when
    the time limit passes, which closes its pipes; that's an error,
    "took longer than 5 s". `kill()` is already safe from another
    thread.
  - `find_program()` moves here from `overlay/Render.h`, unchanged: it
    has two users now, and nothing to do with the overlay. Its test
    moves from `OverlayRenderTest` to a new `ProgramTest`.
- Not handled: a program that leaves a child of its own holding the
  pipes open after it's killed. `ant auth print-credentials` doesn't
  start other programs.

### Credentials (`src/App/Claude.h`)

- `ClaudeSettings` keeps `api_key`, now empty for "use `ant`", and gets
  `ant`, the path of the program when there's no key.
  `claude_settings(settings, variable)` returns settings whether or not
  there's a key: the caller decides what no key means.
- `ClaudeAuth { enum class Kind { ApiKey, Token }; std::string secret; }`
  is what one request is sent with. `search_request(settings, question)`
  becomes `search_request(settings, auth, question)`: `x-api-key` for a
  key, `Authorization: Bearer` for a token.
- `claude_auth(settings, run)` gives the key, or runs
  `<ant> auth print-credentials --access-token` through `run` and takes
  stdout, stripped. `run` is a `ProgramRunner`, a `std::function` of the
  command, which is `run_program` with a 5 s limit in the app and a
  fake in the tests. A failure (can't start, exit code other than 0,
  time limit, empty output) is a new `AskError::Kind::NotLoggedIn`, with
  what `ant` said on stderr (or else on stdout, or else its exit code).
- `ask_claude(fetch, run, settings, question)` gets the auth first, on
  the asking thread, so the UI never waits for `ant`. A 401 when asked
  with a token is `Unreachable`, with "Log in again with `ant auth
  login`." after the API's message.
- `no_login_message(ant_said)` gives the "no key" text: how to log in
  with `ant` (not on Windows), and how to set a key, with what `ant`
  said when there is something. Pure, so the tests check it on each
  platform's build.

### The app (`SweatTrails.cpp`)

- `find_ant()`, next to `find_ffmpeg()`: `PATH`, then
  `/opt/homebrew/bin` and `/usr/local/bin`; none on Windows. The
  Homebrew directories become one shared list for both.
- `claude_or_message()` looks for `ant` only when there's no key, and
  shows `no_login_message({ })` when there's neither.
- `notif_claude_answered()` shows `no_login_message(error.message)` for
  `NotLoggedIn`.

## Test plan

- `ChildTest`: `pipe_output` gets stdout and stderr apart, including
  output larger than a pipe's buffer on both at once (no deadlock).
  `FakeProgram` gets a `stdout <text>` step, and `bytes <n>` to write
  `n` bytes to stdout and stderr.
- `ProgramTest` (new): `run_program` returns exit code and output; a
  program that sleeps past the limit is killed and is an error within
  about the limit; stdin is closed (`drain` ends). `find_program`'s
  tests, moved.
- `ClaudeTest`: `claude_settings` without a key gives an empty key;
  `search_request` with a key has `x-api-key` and no `Authorization`,
  with a token the reverse; `claude_auth` with a key never runs the
  runner, with `ant` runs exactly the command and strips the token,
  and each failure is `NotLoggedIn` with `ant`'s message; `ask_claude`
  with a token and a 401 suggests `ant auth login`, with a key it
  doesn't; `no_login_message` mentions `ant` except on Windows.
- Not automated: a real `ant` login against the API. I'll try it by
  hand once, if `ant` is installed here, and say so in the review
  notes.
- The Windows build is cross-compiled and `child_test` and
  `program_test` run under Wine.

## Review notes

Reviewed 2026-12-10. No bugs found. Full run: 98 of 98 pass on macOS.
Not run: Windows under Wine, and a real `ant` login (both as the
Developer said).

1. Suggestion: `run_program` (src/Lib/Base/Program.cpp, the watchdog): a
   program that ends normally just as the limit passes is reported as
   "took longer than", since `too_long` is set whenever the watchdog wakes
   up without a stop request, even if the program has ended by then. It
   needs the two to coincide to the millisecond, and the result is a
   message telling the user to try again, so it's harmless; noted only.
2. Suggestion: `claude_auth` puts `ant`'s stderr, or its stdout when
   stderr is empty and the exit code isn't 0, in a message box as it is.
   Long or multi-line output (a Go stack trace) makes a very large box.
   Cutting it to a line or a few hundred characters would help. The
   stdout fallback is what the spec says, and only happens on a failing
   exit, so a token isn't expected there.
3. Checked, fine: the token goes only into the request's header and
   `ClaudeAuth`; `Http.cpp` logs method, URL and curl's error, never the
   headers; the `Unreadable` warning logs the answer, not the request.
   Child's POSIX pipes: every exit path of `start()` closes all three pipes
   (`fail`), the program's ends are closed after the spawn, all ends are
   close-on-exec, `read_output` handles EINTR, POLLHUP (read gives 0) and a
   second call. Watchdog: `kill()` after `wait()` is covered by `reaped`,
   and the jthread is joined before anything it references goes away.
4. Missing tests, added in test/ProgramTest.cpp: `test_big_output`
   (300000 bytes on both pipes through `run_program`) and
   `test_no_descriptors_leak` (600 runs of a program and of a missing
   program, which would exhaust the descriptors if `start()` leaked).
   Both pass.

Resolved, with Jan:

- 1: fixed in 3be7fb7. The watchdog stops once the program has closed
  its output, and a kill counts only when the program didn't end with
  exit code 0. The race is too narrow for a test to hit.
- 2: fixed in 0b3b266. The box gets `ant`'s first line, cut to 200
  bytes on a character boundary; the whole of it goes to the log.
- The Developer ran child_test, program_test, overlay_render_test and
  claude_test under Wine. Jan tried a real `ant auth login` and Ctrl+F
  without a key, by hand: it works.
