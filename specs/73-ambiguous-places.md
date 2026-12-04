# Ambiguous places when asking for activities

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

Asking for activities (spec 72) near a place whose name is ambiguous
finds the place the user means. Jan asked for runs on "Union St", and
Claude placed it in Aberdeen, where Jan has never been; Jan lives 100 m
from Union St in Kitchener, Ontario. Claude gets nothing about the
user's activities (spec 72's privacy rule), so it can only guess the
best known place by that name.

## Feature

To be worked out with the Analyst. The options so far:

1. **Claude lists candidates, the app picks.** For an ambiguous name,
   Claude answers with several places (Union St in Kitchener, Toronto,
   Aberdeen, ...), and the app keeps those with activities near them.
   Nothing about the activities leaves the machine. Weak spot: there
   are hundreds of Union Streets, and Claude may not list the user's.
2. **A home area in the settings**, such as `"anthropic": { "home":
   "Kitchener, Ontario" }`, sent with the question. The user chooses
   what's shared; it covers the common case, places near home. Needs
   setting up, and doesn't help away from home.
3. **The app works out where the user usually is**, the city or cities
   most activities start in, and sends that. No setup, but it sends
   something about the activities, which spec 72 left out on purpose.

The Developer's recommendation was 1 and 2 together: the setting for
home, the candidates for elsewhere, and with a home set, Claude is told
to list the candidate near it. The explanation would name the place it
chose: "Runs on Union St, Kitchener".

### Version 1 scope

To be decided.

## Open questions

- Which of the options, or which combination?
- With candidates: does the results list say which candidate matched,
  when activities are near more than one?
- With a home setting: is it a name, which Claude places, or a point?
  Is it also asked for when the setting is missing, as Ctrl+F asks for
  the key?
- What does the explanation say when none of the candidates has
  activities near it?

## Architecture

*Filled in by the Developer.*

## Test plan

*Filled in by the Developer.*

## Review notes

*Filled in by the Reviewer.*
