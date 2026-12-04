# Logging in to Claude without copying a key

Status: Draft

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

- The user installs Anthropic's command line tool, `ant`, and runs
  `ant auth login` once. It opens the browser, the user logs in and
  picks the organization and workspace, and `ant` keeps the login in a
  profile, in `~/.config/anthropic/` (`%APPDATA%\Anthropic` on
  Windows).
- Before each question, SweatTrails runs
  `ant auth print-credentials --access-token`, which prints a
  short-lived token, refreshed by `ant` when it needs to be. The request
  then has `Authorization: Bearer <token>` and
  `anthropic-beta: oauth-2025-04-20` in place of `x-api-key`.
- SweatTrails never stores the token, nor reads `ant`'s files itself:
  how `ant` keeps and refreshes them is its own business, and may
  change.

### Which credential wins

As Anthropic's own tools choose:

1. `ANTHROPIC_API_KEY` in the environment.
2. `"anthropic": { "api_key": "..." }` in `settings.json`.
3. The `ant` login.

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

In: running `ant` for a token, the order above, the messages, the
README.

*(Deferred)*:

- A login inside SweatTrails itself, as Strava's: that needs an OAuth
  client registered with Anthropic, which may not be offered to apps
  like this one.

## Open questions

- Where does SweatTrails look for `ant`: only on the `PATH`? An app
  started from the Finder has a minimal `PATH`, without Homebrew's
  `/opt/homebrew/bin`. Also look there, or a setting
  `"anthropic": { "ant": "/path/to/ant" }`?
- A named profile: `"anthropic": { "profile": "..." }`, passed as
  `--profile`, or only the active one?
- Is the token asked for before every question, or kept until shortly
  before it expires? Running `ant` takes a moment; a question takes
  seconds anyway.
- Windows: does `ant` behave the same there, and is it worth testing
  under Wine?

## Architecture

*Filled in by the Developer.*

## Test plan

*Filled in by the Developer.*

## Review notes

*Filled in by the Reviewer.*
