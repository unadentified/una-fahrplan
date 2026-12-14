# DATA-SOURCE.md — the Fahrplan schedule feed

Everything here was verified against the live host on **2026-12-07**, and the
correction below on **2026-12-12**, and re-checked on **2026-12-14** — the page still
serves 430,849 B and every export path still answers 404. Nothing is assumed from memory.

> **2026-12-12: for 40C3 the export does not exist — the page is the feed.** All three
> export paths above answer **404** for 2026, as do `/schedule.json`, `/schedule.xml`,
> `/schedule.ics`, `pretalx.c3voc.de/40c3/...` and `events.ccc.de/.../hub/api/schedule`,
> while `…/congress/2026/fahrplan/` serves the complete programme (430,849 B, 204 talks,
> 5 stages, 27–30 Dec). That page is server-rendered: four resource fetches, no data
> endpoint, no JSON in the DOM. So the rule below ("do not scrape the HTML") holds for a
> pretalx year and fails for this one - `bridge/fahrplan_bridge/fahrplan_html.py` reads
> the page, and `bake-schedule.py --source fahrplan-html` selects it.

## Endpoints

Base pattern (case matters — `fahrplan`, lowercase):

```
https://fahrplan.events.ccc.de/congress/<YEAR>/fahrplan/schedule/export/schedule.json
https://fahrplan.events.ccc.de/congress/<YEAR>/fahrplan/schedule/export/schedule.xml
https://fahrplan.events.ccc.de/congress/<YEAR>/fahrplan/schedule/export/schedule.xcal
```

Verified responses:

| URL | Result |
|---|---|
| `…/congress/2024/fahrplan/schedule/export/schedule.json` | **200** — 529,972 B, `$schema: https://c3voc.de/schedule/schema.json`, `generator.name: pretalx` |
| `…/congress/2024/fahrplan/schedule/export/schedule.xml` | **200** |
| `…/congress/2024/Fahrplan/schedule.json` | 301 → `…/2024/fahrplan/schedule.json` → **404** |
| `…/congress/2025/Fahrplan/schedule.json` | **404** |
| `…/congress/2026/Fahrplan/schedule.json` | **404** — 40C3's schedule is not published yet |

Two things worth knowing:

1. **The old `Fahrplan` path is dead.** `…/congress/<YEAR>/Fahrplan/…` now 301s to
   the lowercase `fahrplan` path, which is a **pretalx** deployment. The
   `schedule.json` export is the compatible surface *when it exists* — it does not for
   40C3 (see the correction at the top), where the page is all there is.
2. **The feed appears only once the programme is published.** For 40C3
   (27–30 Dec 2026) it was still absent on 2026-12-07, three weeks out. The client
   must treat "not yet published" as a normal state, not an error.

The `2024` event reports `acronym: 38c3` — i.e. **the URL year is not the congress
number**. Do not derive one from the other.

## Shape of the JSON

```
{ "$schema", "generator", "schedule": { url, version, base_url, conference } }

conference = {
  acronym, title, start, end, daysCount, timeslot_duration, time_zone_name,
  colors, rooms: [ {name, …} ], tracks: [ {name, …} ],
  days: [ { index, date, day_start, day_end, rooms: { <room name>: [ talk, … ] } } ]
}
```

Note the asymmetry, which is the easy thing to get wrong: **`conference.rooms` is a
list of room *definitions*, while each day's `rooms` is an *object keyed by room
name*** whose values are the talk lists. A talk does not repeat its room under
`day.rooms` — it is implied by the key, and each talk also carries `room`.

A talk:

```
{ guid, code, id, logo, date, start, duration, room, slug, url, title, subtitle,
  track, type, language, abstract, description, recording_license, do_not_record,
  persons: [ {public_name, …} ], links, feedback_url, origin_url, attachments }
```

- `start` is `"HH:MM"` local to `conference.time_zone_name` (`Europe/Berlin`) —
  **no date, no offset**. The date comes from the enclosing `day.date` (`YYYY-MM-DD`).
- `duration` is `"HH:MM:SS"`.
- `date` on a talk is sometimes `""`; prefer the day's date.

Measured for 38C3: **140 talks** over 4 days and 3 rooms
(`Saal 1`, `Saal GLITCH`, `Saal ZIGZAG`), tracks including `CCC`, `Security`,
`Ethics, Society & Politics`, `Science`, `Hardware & Making`, `Entertainment`.

## Why the watch cannot fetch this itself

The feed is HTTPS + JSON and the watch has no network stack of its own — the same
constraint openGym solves with a phone-side bridge. So: the **bridge** fetches and
compacts the feed, and pushes a fixed-size form to the watch, exactly as
`una-opengym`'s bridge does for plans and sessions.

## The fallback source: Halfnarp

When the feed is not published, the programme can come from Halfnarp instead
(https://halfnarp.events.ccc.de/), and `scripts/bake-schedule.py --source halfnarp` reads
it. Two things measured there on **2026-12-08** are worth recording:

1. The page served at `/` is a static SHELL (~7 KB) with no talks in it. `halfnarp.js`
   builds the talk cards client-side from `GET /-/talkpreferences?format=json`, giving
   each the DOM id `event_<event_id>`, where `event_id` is a six-character code. So a
   stdlib bridge reads that JSON (the adapter does) rather than the shell.
2. **Halfnarp supplies no per-talk identity.** Its `event_id` is not the feed's `code`
   (there is no 40C3 feed to compare, and no older Halfnarp to cross-check), and even if
   it were, `code` is REUSED across slots in pretalx data (340 talks share 331 codes in
   the published 38C3 feed). So a Halfnarp save is keyed on the talk's normalised TITLE,
   and carried over to a guid when the feed arrives — offered, never silent. See
   `app/SAVED-TALKS.md` and `bridge/fahrplan_bridge/halfnarp.py`.

`--source auto` (the default) prefers the official feed and falls back to Halfnarp when
the feed 404s, so CI bakes the best programme available and switches to the feed on its
own the day it publishes.
