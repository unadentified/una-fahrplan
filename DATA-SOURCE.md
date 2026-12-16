# Fahrplan schedule feed

Everything here was verified against the live host on **2026-12-07**, corrected on
**2026-12-12**, re-checked on **2026-12-14**, and corrected again on **2026-12-15** —
which is the day the official export turned out to exist. Nothing is assumed from memory;
every row below has a measured status.

> **2026-12-15: the v2 JSON export IS the feed, and it is the primary source.** The
> programme has been published all along at a path the 2026-12-12 pass never tried:
>
> ```text
> …/congress/2026/schedules/fahrplan.v2.json   200, 1,046,924 B
> ```
>
> `schedules` (plural, no `/fahrplan/` in the middle) is c3voc's v2 export for the hub.
> It carries 204 events, 288 persons, 5 rooms, 7 tracks, 27–30 Dec, the conference's own
> `acronym` (`40c3`) and its `timeZone` — everything the watch needs in one document, with
> a real `guid` per event. `bridge/fahrplan_bridge/events_json.py` reads it and
> `bake-schedule.py --source events-json` selects it; `auto` now tries it FIRST. The
> committed programme was re-baked from it, which is what changed `CONF 26C3` to
> `CONF 40C3`.
>
> The **pretalx** export (`…/fahrplan/schedule/export/schedule.json`) is still **404** for
> 2026, and the correction below was right about that path and wrong about the conclusion:
> "the page is the feed" was an artifact of searching only under `/fahrplan/`.

> **2026-12-12 (superseded by the note above, kept for the history): the pretalx export
> does not exist for 40C3 — the page was read instead.** All three export paths above
> answer **404** for 2026, as do `/schedule.json`, `/schedule.xml`, `/schedule.ics`,
> `pretalx.c3voc.de/40c3/...` and `events.ccc.de/.../hub/api/schedule`, while
> `…/congress/2026/fahrplan/` serves the complete programme (879,446 B, 204 talks, 5
> stages, 27–30 Dec). That page is server-rendered: four resource fetches, no data
> endpoint, no JSON in the DOM. `bridge/fahrplan_bridge/fahrplan_html.py` still reads it
> and it is still the last resort when nothing better is served — it just is not the
> primary any more.

## Endpoints

Base pattern (case matters — `fahrplan`, lowercase):

```text
https://fahrplan.events.ccc.de/congress/<YEAR>/schedules/fahrplan.v2.json      <- the feed
https://fahrplan.events.ccc.de/congress/<YEAR>/fahrplan/schedule/export/schedule.json
https://fahrplan.events.ccc.de/congress/<YEAR>/fahrplan/schedule/export/schedule.xml
https://fahrplan.events.ccc.de/congress/<YEAR>/fahrplan/schedule/export/schedule.xcal
```

Verified responses:

| URL | Result |
|---|---|
| `…/congress/2026/schedules/fahrplan.v2.json` | **200** — 1,046,924 B (2026-12-15); 204 events, 288 persons |
| `…/congress/2026/fahrplan/schedule/export/schedule.json` | **404** (2026-12-15) — the pretalx export is not published |
| `…/congress/2024/schedules/fahrplan.v2.json` | **404** (2026-12-15) — v2 is the 40C3 export, not a retro-fit |
| `…/congress/2024/fahrplan/schedule/export/schedule.json` | **200** — 529,972 B, `$schema: https://c3voc.de/schedule/schema.json`, `generator.name: pretalx` |
| `…/congress/2024/fahrplan/schedule/export/schedule.xml` | **200** |
| `…/congress/2024/Fahrplan/schedule.json` | 301 → `…/2024/fahrplan/schedule.json` → **404** |
| `…/congress/2025/Fahrplan/schedule.json` | **404** |
| `…/congress/2026/Fahrplan/schedule.json` | **404** |

Two things worth knowing:

1. **The old `Fahrplan` path is dead, and it is not where the programme lives.**
   `…/congress/<YEAR>/Fahrplan/…` now 301s to the lowercase `fahrplan` path, which is a
   **pretalx** deployment (the shape `schedule.py` parses). For 40C3 that path has no
   export; the programme is under `…/schedules/`, one directory up and plural, in the v2
   shape `events_json.py` parses.
2. **The feed appears only once the programme is published.** For 40C3 (27–30 Dec 2026)
   it was absent on 2026-12-07, three weeks out. The client must treat "not yet
   published" (HTTP 404) as a normal state, not an error — and a **200 that does not
   parse** as a real failure, never as a programme with talks missing.

The `2024` event reports `acronym: 38c3` — i.e. **the URL year is not the congress
number**. Do not derive one from the other, and do not derive it from the year when a
feed is present: the v2 feed states its own `conference.acronym` and the bridge uppercases
that (`40c3` → `40C3`). The retired `{year}C3` derivation is exactly how the committed
programme came to say `26C3`.

## Shape of the v2 JSON (the feed since 40C3)

```text
{ "$schema", "schedule": { "version", "baseUrl", "conference", "events"[…], "persons"[…] } }

conference = { acronym, title, start, end, url,
               rooms:  [ {name, slug, guid} ],        <- definitions, 5 for 40C3
               tracks: [ {name, slug, colors} ],      <- definitions, 7 for 40C3
               days:   [ {index, date, start, end} ],
               timeZone: { name } }                   <- e.g. Europe/Berlin

event = { type, guid, start, end, title, subtitle, abstract, description, languages,
          room:  { name, slug, guid },
          track: { slug },                            <- SLUG ONLY; the name is in conference
          participants: [ { role, guid, name } ],
          url, slug, image, links, attachments }

person = { guid, name, biography, avatar, links, url }
```

- `events` and `persons` are FLAT lists joined by `guid` — no `days[].rooms{}` nesting.
  `event.participants[].guid` is a `person.guid`, and that is the join the bridge makes;
  the participant's own `name` is only a fallback for a thin `persons` list.
- `start`/`end` are **ISO 8601 with an offset** (`2026-12-27T11:00:00+01:00`). The bridge
  converts them into `conference.timeZone.name` before splitting them into the wire
  format's `day` + `start`; reading the date off the raw string puts a 00:25 talk on the
  wrong day whenever the offset and the local zone disagree.
- `event.track` is a slug (`hardware`), and `conference.tracks` maps it to a display name
  (`Hardware`). A slug the conference does not declare is kept as-is rather than dropped.
- `abstract` is present on all 204 events; `subtitle` is `null` on all of them for 40C3.

Measured for 40C3 (2026-12-15): **204 events, 288 persons, 300 participant entries, 5
rooms** (`access`, `distribute`, `fork`, `inspect`, `modify`), **7 tracks**, **4 days**
(57/66/59/22 talks). Titles run to **132 characters**; 24 are longer than 92 and 69 longer
than 70. Two slots ("Junghacker:innentag Einführung", "Azubi-Tag Einführung") credit
nobody, so the wire carries 202 `PERSON` records for 204 talks while 288 distinct people
are credited across the programme.

## Shape of the pretalx JSON (pre-2026 years)

```text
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

```text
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

The feed is HTTPS + JSON and the watch has no network stack of its own. So the **bridge**
fetches and compacts the feed, and produces a fixed-size form the watch can consume — the
shape any phone-side companion would have to produce as well.

## The fallback sources, in the order `auto` tries them

`--source auto` (the default) walks the sources best-first and prints each downgrade, so a
run that falls back is visible in the log rather than silent:

| # | `--source` | What it is | What it costs when used |
|---|---|---|---|
| 1 | `events-json` | the v2 export above (**primary**) | nothing: identity, speakers, rooms, tracks, acronym |
| 2 | `fahrplan` | the pretalx export (pre-2026 years) | 404 for 40C3 |
| 3 | `ics` | `api.events.ccc.de/…/ical/events/` | real UIDs, no speakers — joined from the page |
| 4 | `fahrplan-html` | the server-rendered page (**last resort**) | no identity: a guid is derived from the permalink, so a retitled talk becomes a new talk |
| 5 | `halfnarp` | https://halfnarp.events.ccc.de/ | no identity at all: saves are keyed on the title |

Two things measured at Halfnarp on **2026-12-08** are worth recording:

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

A 404 anywhere in that walk is "not published yet": when every source 404s the bake keeps
the committed programme and exits 0, so a release before the programme is out is not a red
build. A source that answers **200 and cannot be parsed** is the opposite — it stops the
bake with exit 1 and writes nothing, because the next source down is a different
programme (and, at the bottom of the list, one with no identities at all).

## Licence and attribution

The feeds are published by the congress for its own programme; this repository claims no rights
over their contents. What the app carries — titles, abstracts, speaker names, rooms, tracks — is
reproduced unchanged from whichever feed the bake selected, and belongs to the congress and to
the individual speakers. The MIT licence in this repository covers the code only.

Consequences worth stating plainly: a talk missing from the feed is missing from the app, because
nothing is written by hand to fill the gap; and a withdrawal upstream reaches the app at the next
bake, which is also why the app ships the date and source of its programme rather than pretending
to be live. The "40C3" name and the UNA Watch marks belong to their owners and are used
descriptively.

## See also

- [README.md](README.md) — the app, its screens and the way the programme is baked in
- [app/ARCHITECTURE.md](app/ARCHITECTURE.md) — how the bridge output becomes the compiled programme
- [app/SAVED-TALKS.md](app/SAVED-TALKS.md) — what a save is keyed on, and why identity matters
