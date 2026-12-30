# Programme data: source, shape, and how it is verified

The app ships a programme compiled into its binary. This document is the contract behind that:
which document the programme is taken from, what that document contains, what happens when it is
absent, and how to check that any of this is still true.

**Last verified against the live hosts: 2026-12-30** (endpoints, byte sizes, counts). Every figure
below was measured on that date unless it says otherwise. If you re-run the checks in
[Verifying this document](#verifying-this-document) and something disagrees, this file is wrong and
the feed is right.

| | |
|---|---|
| Feed in use | c3voc v2 JSON export, `schedules/fahrplan.v2.json` |
| 40C3 document | 1,465,790 bytes, 204 events, 293 persons |
| Congress | 40C3, 27–30 December 2026, Hamburg |
| Read by | `bridge/fahrplan_bridge/events_json.py` |
| Selected by | `scripts/bake-schedule.py --source events-json` (and first in `auto`) |

- [Where the programme lives](#where-the-programme-lives)
- [The v2 document](#the-v2-document)
- [The pretalx document (up to 39C3)](#the-pretalx-document-up-to-39c3)
- [Fallback chain and failure semantics](#fallback-chain-and-failure-semantics)
- [How the app consumes this](#how-the-app-consumes-this)
- [Verifying this document](#verifying-this-document)
- [Traps](#traps)
- [Licence and attribution](#licence-and-attribution)
- [Changelog](#changelog)

## Where the programme lives

Two hosts matter, and the paths are not guessable from each other:

```text
fahrplan.events.ccc.de   the programme itself (pretalx deployment, plus the c3voc export)
halfnarp.events.ccc.de   attendee preferences, no programme of its own
```

Case matters: `fahrplan` is lowercase, and `…/Fahrplan/…` only ever redirects to it.

### Endpoints, measured

| URL | Result on 2026-12-30 |
|---|---|
| `fahrplan.events.ccc.de/congress/2026/schedules/fahrplan.v2.json` | **200** — 1,465,790 B, the feed |
| `fahrplan.events.ccc.de/congress/2026/fahrplan/schedule/export/schedule.json` | **404** — no pretalx export for 40C3 |
| `fahrplan.events.ccc.de/congress/2026/fahrplan/schedule/export/schedule.xml` | **404** |
| `fahrplan.events.ccc.de/congress/2026/fahrplan/schedule/export/schedule.xcal` | **404** |
| `fahrplan.events.ccc.de/congress/2024/schedules/fahrplan.v2.json` | **404** — the v2 export starts at 40C3 |
| `fahrplan.events.ccc.de/congress/2024/fahrplan/schedule/export/schedule.json` | **200** — 529,972 B, `generator.name: pretalx` |
| `fahrplan.events.ccc.de/congress/2024/fahrplan/schedule/export/schedule.xml` | **200** |
| `fahrplan.events.ccc.de/congress/2026/Fahrplan/schedule.json` | **404** |

The older `…/congress/2024/schedule.json` and `…/2025/Fahrplan/schedule.json` forms are 404 as
well; they are listed here only so nobody re-tries them.

### Two things the endpoints teach

1. **There are two generations of export.** Up to 39C3 the programme was published as a pretalx
   export (`fahrplan/schedule/export/schedule.json`) nested by day and room. From 40C3 it is a
   single flat v2 document at `schedules/fahrplan.v2.json`. Both are supported; the v2 one is
   tried first.
2. **The document appears when the programme is published, not before.** On 2026-12-07, three
   weeks before the congress, every path answered 404. A 404 is therefore a normal state — "not
   published yet" — and the bake treats it as such; see
   [Fallback chain](#fallback-chain-and-failure-semantics).

## The v2 document

```text
{ "$schema", "schedule": { "version", "baseUrl", "conference", "events"[], "persons"[] } }

conference = { acronym, title, start, end, url,
               rooms:  [ { name, slug, guid } ],      definitions, 5 for 40C3
               tracks: [ { name, slug, colors } ],    definitions, 9 for 40C3
               days:   [ { index, date, start, end } ],
               timeZone: { name } }                   e.g. Europe/Berlin

event      = { type, guid, start, end, title, subtitle, abstract, description, languages,
               room: { name, slug, guid },
               track: { slug },
               participants: [ { role, guid, name } ],
               url, slug, image, links, attachments }

person     = { guid, name, biography, avatar, links, url }
```

Points that decide whether an import is correct:

- **`events` and `persons` are flat lists joined by `guid`.** There is no day→room nesting.
  `event.participants[].guid` is a `person.guid`; that join is what the bridge walks. The
  participant's own `name` is a fallback for a thin `persons` list, not the primary source.
- **`start` and `end` are ISO 8601 with an offset** (`2026-12-27T11:00:00+01:00`). Convert into
  `conference.timeZone.name` *before* splitting off the date. Reading the date from the raw string
  puts a 00:25 talk on the wrong day whenever the offset and the local zone disagree.
- **`event.track` carries a slug only.** `conference.tracks` maps it to a display name. A slug the
  conference does not declare is kept as written rather than dropped.
- **The acronym is the conference's own** (`40c3`), uppercased by the bridge. It is not derivable
  from the URL year — see [Traps](#traps).
- `abstract` is present on every 40C3 event; `subtitle` is `null` on all of them.

### Measured for 40C3 (2026-12-30)

204 events over four days (57 / 64 / 60 / 23), 293 persons, 304 participant entries, 5 rooms
(`access`, `distribute`, `fork`, `inspect`, `modify`), 9 tracks (7 of them used by talks).
Titles run to 132 characters: 24 exceed 92, 68 exceed 70. Two slots credit nobody (the
Junghacker:innentag and Azubi-Tag introductions), so the wire format carries 202 `PERSON`
records for 204 talks while 293 distinct people are credited overall.

## The pretalx document (up to 39C3)

```text
{ "$schema", "generator", "schedule": { url, version, base_url, conference } }

conference = { acronym, title, start, end, daysCount, timeslot_duration, time_zone_name,
               colors, rooms: [ { name, … } ], tracks: [ { name, … } ],
               days: [ { index, date, day_start, day_end,
                         rooms: { "<room name>": [ talk, … ] } } ] }

talk       = { guid, code, id, logo, date, start, duration, room, slug, url, title, subtitle,
               track, type, language, abstract, description, recording_license, do_not_record,
               persons: [ { public_name, … } ], links, feedback_url, origin_url, attachments }
```

The asymmetry is the part people get wrong: **`conference.rooms` is a list of room
definitions**, while **each day's `rooms` is an object keyed by room name** whose values are the
talk lists. A talk does not repeat its room under the day — the key implies it, though each talk
also carries `room`.

- `start` is `"HH:MM"` in `conference.time_zone_name` — no date, no offset. The date comes from
  the enclosing `day.date`.
- `duration` is `"HH:MM:SS"`.
- A talk's own `date` is sometimes `""`; prefer the day's date.

Measured for 38C3: 140 talks over four days in three rooms (`Saal 1`, `Saal GLITCH`,
`Saal ZIGZAG`), tracks including `CCC`, `Security`, `Ethics, Society & Politics`, `Science`,
`Hardware & Making`, `Entertainment`.

## Fallback chain and failure semantics

`--source auto` is the default. It walks the sources best-first and prints every downgrade, so a
run that falls back says so in its own log:

| # | `--source` | Source | What using it costs |
|---|---|---|---|
| 1 | `events-json` | the v2 export | nothing: identity, speakers, rooms, tracks, acronym |
| 2 | `fahrplan` | the pretalx export | 404 for 40C3; fine for earlier years |
| 3 | `ics` | `api.events.ccc.de/…/ical/events/` | real UIDs, no speakers — joined from the page |
| 4 | `fahrplan-html` | the server-rendered page | no identity: the guid is derived from the permalink, so a retitled talk becomes a new talk |
| 5 | `halfnarp` | `halfnarp.events.ccc.de` | no identity at all: saves are keyed on the normalised title |

Two failure modes are deliberately different, because they mean different things:

- **Every source answers 404** → the programme is not published yet. The bake keeps the committed
  programme and exits 0. A release before the programme is out is not a red build.
- **A source answers 200 and does not parse** → a real failure. The bake stops with exit 1 and
  writes nothing, because the next source down is a *different* programme — and at the bottom of
  the list, one with no identities at all.

Halfnarp is a special case worth stating: the page at `/` is a ~7 KB shell with no talks in it.
`halfnarp.js` builds the cards from `GET /-/talkpreferences?format=json`, where each entry is
identified by a six-character `event_id`. That id is not the feed's `code` — in the published 38C3
feed, 340 talks share 331 codes, so `code` is not unique per slot either. A Halfnarp save is
therefore keyed on the normalised title and offered for carry-over when a feed with real guids
arrives; it is never applied silently. See [`app/SAVED-TALKS.md`](app/SAVED-TALKS.md).

## How the app consumes this

The watch has no network stack, so the feed cannot be fetched on the device. The bridge fetches
and compacts it into the wire format, and the bake embeds that into the binary. Any phone-side
companion would have to produce the same form; its layout is in
[`app/ARCHITECTURE.md`](app/ARCHITECTURE.md).

Two consequences follow from "compiled in":

- A programme change is a new build. The app is a snapshot, and it says so on the About screen
  with the date and source of the programme it carries.
- Nothing about the programme is fetched, and nothing about the wearer is transmitted. There is no
  network code in the app at all — see the security model in [`SECURITY.md`](SECURITY.md).

## Verifying this document

The checks are short enough to run before any release:

```bash
BASE=https://fahrplan.events.ccc.de/congress/2026

# 1. The feed exists and is the size claimed
curl -sS "$BASE/schedules/fahrplan.v2.json" -o /tmp/feed.json -w '%{http_code} %{size_download}\n'

# 2. It carries the expected programme
python3 - <<'PY'
import json
s = json.load(open('/tmp/feed.json'))['schedule']
c = s['conference']
print(c['acronym'], c['title'])
print(len(s['events']), 'events', len(s['persons']), 'persons')
print(len(c['rooms']), 'rooms', len(c['tracks']), 'tracks', len(c['days']), 'days')
print(c['timeZone']['name'], c['start'], 'to', c['end'])
PY

# 3. The bake accepts it and produces a programme
python3 scripts/bake-schedule.py --source events-json --check
```

Expected for 40C3: `40c3`, 204 events, 293 persons, 5 rooms, 9 tracks, 4 days,
`Europe/Berlin`, `2026-12-27` to `2026-12-30`. A different date range means a different congress
and this file needs updating; a different event count on the same dates means the programme
changed and the committed schedule should be re-baked.

## Traps

Each of these has cost a wrong build at least once.

- **The URL year is not the congress number.** `…/congress/2024/…` reports `acronym: 38c3`. Never
  derive one from the other, and never derive the acronym from the year: derive it from
  `conference.acronym`, which the v2 feed states. Deriving `{year}C3` is how the committed
  programme once said `26C3`.
- **The pretalx export and the v2 export do not agree on identity.** guids are stable within one
  publication; they are not portable across the two shapes. A saved talk survives a re-bake
  because the guid is unchanged, not because the title is.
- **`code` is not unique.** In the 38C3 feed, 340 talks carry 331 distinct codes.
- **A 200 that does not parse is fatal.** Treating it as "empty programme" ships a build with no
  talks; the bake refuses instead.
- **Offsets are not local time.** See the ISO 8601 note above: split dates only after converting
  into the conference's zone.

## Licence and attribution

The feeds are published by the congress for its own programme; this repository claims no rights
over their contents. What the app carries — titles, abstracts, speaker names, rooms, tracks — is
reproduced unchanged from whichever feed the bake selected, and belongs to the congress and to the
individual speakers. The MIT licence here covers the code only.

A talk missing from the feed is missing from the app, because nothing is written by hand to fill
the gap; a withdrawal upstream reaches the app at the next bake, which is why the app ships the
date and source of its programme rather than pretending to be live. "40C3" and the UNA Watch marks
belong to their owners and are used descriptively.

## Changelog

- **2026-12-30** — feed refreshed: one talk translated into English, "Evidence from open sources: How OSINT documents civilian casualties and destruction in Ukraine, Syria, and Gaza" (previously the German "Beweise aus offenen Quellen: Wie OSINT zivile Opfer und Zerstörung in der Ukraine, Syrien und Gaza dokumentiert"), with its title and abstract both replaced and its `languages` entry now `en`; the Closing Ceremony's speaker credit changed from tomate to Lethe (tomate remains credited on the Opening Ceremony), raising the distinct speakers to 293; no talks added or withdrawn; 204 talks, 293 people (1,465,790 bytes).
- **2026-12-29 (later bake)** — feed refreshed again: three abstracts edited ("Bare-metal GPS: Hello, satellite! Learning signal processing in Python, all the way down to the FPGA" now places ZeSDR's GNSS coverage in the upper L-band rather than on L1, "Hello Again: Brute-Forcing Windows PINs by Exploiting Replay Protected Monotonic Counters" drops the sentence about coordinated vulnerability disclosures, and "Denial, anger and bargaining when mathematics meets the machine" has its line breaks turned into spaces); no talks added or withdrawn; 204 talks, 292 people (1,464,569 bytes).
- **2026-12-29** — feed refreshed: two abstracts edited ("Digital Rite of Passage - a framework for guiding kids into digital life" now ends its framework description with "mutual agreements", and "Two wires, 27 volts, no manual: reverse engineering the BTicino MyHOME bus" was rewritten); no talks added or withdrawn; 204 talks, 292 people (1,453,719 bytes).
- **2026-12-28** — feed refreshed: three abstracts edited ("GENocideAI - a lecture performance" gained a banner for its live chatbot, "Fiat: surrender between humans and machines" was rewritten, "Der Roller, der uns versprochen wurde" was extended); one speaker added (Imogen Heap, credited on "From Ancient Holy Instruments to Doomscrolling and Slop: The Real Musical History of Computing and How to Unfuck the Internet"); 204 talks, 292 people (1,444,195 bytes).
- **2026-12-27 (later bake)** — feed refreshed again: one talk withdrawn ("Packets? Where We're
  Going, We Don't Need Packets"), one retitled ("Sons and True Sons" → "Total Refusal - Sons and
  True Sons"), three abstracts edited (the retitled talk, "Lightning Talks - Tag 2", "An Open
  Book: The Security of the Amazon Kindle"); 204 talks, 291 people (1,404,862 bytes).
- **2026-12-27** — programme re-baked from the live feed: two talks added, one withdrawn, several
  titles, abstracts, slots and rooms edited; 205 talks, 292 people (1,388,426 bytes). Room slugs
  in the feed now carry a number prefix; the plain room names are unchanged.
- **2026-12-15** — v2 export found at `schedules/fahrplan.v2.json` and adopted as the primary
  source; committed programme re-baked from it (`CONF 26C3` → `CONF 40C3`). Earlier passes had
  searched only under `fahrplan/`, concluded no export existed, and fallen back to the HTML page.
- **2026-12-12** — pretalx export paths re-checked and found 404 for 40C3; the HTML page
  documented as the then-current source.
- **2026-12-07** — first verification of the endpoints; nothing published yet, every path 404.

## See also

- [`README.md`](README.md) — the app, its screens, and how the programme is baked in
- [`app/ARCHITECTURE.md`](app/ARCHITECTURE.md) — bridge output to compiled programme
- [`app/SAVED-TALKS.md`](app/SAVED-TALKS.md) — what a save is keyed on, and why identity matters
