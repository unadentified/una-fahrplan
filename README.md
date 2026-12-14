# una-fahrplan

A **Fahrplan** (congress schedule) app for UNA Watch — built for **40C3**, the 40th
Chaos Communication Congress, Hamburg, 27–30 December 2026.

## The idea

The congress programme runs to 204 talks across four days, seven tracks and five rooms, and
the printed/phone schedule is useless when your hands are busy or your phone is in
your bag. The watch should answer two questions with one glance and no scrolling:

- **What's on now, and what's next?**
- **Where do I need to be, and when?**

## Architecture

**The programme is compiled into the app.** The build fetches the programme — from the
official pretalx feed, or from **Halfnarp** while that feed is unpublished — the bridge
compacts it, and `scripts/embed-schedule.py` writes the bytes into the binary as C. The
watch reads its own copy: nothing to push, nothing to sideload, no network stack at run
time.

```
fahrplan.events.ccc.de ─┐
                        ├─HTTPS/JSON─> bridge (compacts to the wire format)
halfnarp.events.ccc.de ─┘                      │
                                               ▼
                      embed-schedule.py ──> ScheduleData.c ──> .uapp
```

**Why compiled in rather than shipped beside the app.** The channel exists — the watch
implements a **BLE File Transfer Service** (`Docs/BLE-File-Transfer-Service.md`, Adafruit
BFT protocol `0xFEBB` with UNA's fast-transfer extensions), so a companion app *can* push a
file at run time. Using it for the programme would buy nothing, though: the programme is
fixed for the run, so a transferred copy would be a filesystem write the app must then
trust, parse and keep in step — on flash that erases slowly, wears with cycles, and can be
caught mid-write by a power cut. Compiling the bytes into the binary skips the filesystem
entirely, and is what makes the app useful on first launch with no user action at all.

An earlier version of this file claimed there was no data channel at all. That was wrong,
and the wrongness mattered: it ruled the FTS out of consideration for the wearer's own data
as well.

**The trade-off, stated plainly: a programme update is an app update.** Nothing in the app
fetches a newer schedule at run time, so the CI job that re-bakes the feed and republishes is
the update mechanism. The FTS could deliver a file, but the app has no reason to prefer a
writable copy over its own compiled bytes: a file can be out of step with the binary that
parses it, and cannot be reasoned about at compile time. If the schedule ever needs to change
without an app release, that is the moment to use the channel — not before.

The wearer's own state — saved talks, preferences — lives in
`UiSettingsStore`, separately from the programme, so an update cannot lose it.

**How a save is keyed.** A save is keyed on identity, not on a programme position. The
official feed carries a `guid` per talk, and that is the identity. Halfnarp has none to
give — its `event_id` is not unique — so a Halfnarp save is a deliberately *draft*
surface, keyed on the talk's **normalised title**, with no identity invented for it. When a
guid-bearing programme later arrives, the two are reconciled by an **offered** migration:
the wearer is asked, in one press, before any title-keyed save is rewritten as a guid, and
a save that matches nothing is shown, never dropped. A title match is fuzzy, and the
cross-source equivalence — that a Halfnarp title and a feed guid name the same talk — is
**unproven**; no 40C3 feed exists to check it against. `app/SAVED-TALKS.md` is the full
design.

- `bridge/fahrplan_bridge/schedule.py` — parses the c3voc/pretalx feed
- `bridge/fahrplan_bridge/halfnarp.py` — the second source: reads Halfnarp's programme,
  and gives each talk no identity rather than inventing one
- `scripts/bake-schedule.py` — the bake driver; `--source {auto,fahrplan,fahrplan-html,ics,halfnarp}`
- `scripts/embed-schedule.py` — the wire text, as C
- `DATA-SOURCE.md` — both sources' endpoints and exact shapes, all verified live
- `bridge/tests/` — unit tests, including one that parses the **real 38C3 feed**

## Status

| Piece | State |
|---|---|
| Data source, verified against the live host | **done** — `DATA-SOURCE.md` |
| Schedule parser + tests | **done** — bridge suite green, against real-feed fixtures |
| Title splitter, headline + lower line | **done** — rules, not a model; `bridge/fahrplan_bridge/titles.py` |
| Watch app (UNA SDK) | **shipped** — nine screens; 657 host assertions; a tag builds the `.uapp` |
| Programme compiled in, no sideloading | **done** — `scripts/embed-schedule.py`, verified byte-for-byte |
| Saved talks — identity, filters, clearing | **done** — `app/SAVED-TALKS.md` |
| Second source: Halfnarp, while the feed is unpublished | **done** — `bridge/fahrplan_bridge/halfnarp.py`, 204 talks for 40C3 (no rooms, correctly) |
| Re-bake + republish when the feed changes | **the CI job** — see `.github/workflows/release.yml` |

**Known blocker, not an error:** the 40C3 pretalx export is not published — every
`…/congress/2026/fahrplan/schedule/export/*` path returned 404 when re-checked on
2026-12-14, three weeks out — while the server-rendered page
`…/congress/2026/fahrplan/` serves the complete programme (430,849 B, 204 talks). The client
treats "not yet published" as a normal state, and the build reads whichever is there
(`DATA-SOURCE.md`). Development also runs against the 38C3 feed, which uses the identical
JSON format.

## The screens

| | |
|---|---|
| ![Home](docs/screens/home.png) | ![List](docs/screens/list.png) |
| **Home** — now, next, and how long | **List** — two at a time, cursor time in the header |
| ![Talk](docs/screens/talk.png) | ![Filter](docs/screens/filter.png) |
| **Talk** — the whole title, never cut | **Filter** — saved switch, day, track |
| ![Settings](docs/screens/settings.png) | ![About](docs/screens/about.png) |
| **Settings** — mascots, and the way to About | **About** — what it is, where the data is from |

## Where the pieces are

| Path | What |
|---|---|
| `bridge/fahrplan_bridge/` | the parsers: pretalx JSON, the server-rendered page, Halfnarp, ICS |
| `scripts/` | the bake (`bake-schedule.py`) and the embed (`embed-schedule.py`), plus the title and dep checks |
| `app/Software/Libs/` | the portable core: service, snapshot builder, schedule, saved talks |
| `app/Software/Apps/LVGL-GUI/` | the nine screens, the model, the palette |
| `app/Tests/Host/` | the host suite over the portable core |
| `tools/walkthrough.py` | the exhaustive simulator walk: every button, every depth |
| `render/release-check.sh` | the gate: arm build, package, host suite |
| `docs/manual.md` | the wearer's manual |
| `docs/marketplace.md` | the app-portal listing |
| `DEVICE.md` | the screen and input the UI is designed against |
| `app/ARCHITECTURE.md` | how the two processes and the message protocol fit together |
| `app/SAVED-TALKS.md` | the saved set: identity, storage, migration |

## Run the tests

```bash
# the parsers, against real-feed fixtures
python3 -m unittest discover -s bridge/tests -t bridge

# the portable core: service, filters, saved sets, the message copy
cd app/Tests/Host/build && make && for t in *_test; do ./"$t"; done

# every button at every depth, in the simulator (from the repo root)
python3 tools/walkthrough.py --depth 2 --out render/walk
```

The last one is separate from the first two because it needs the simulator container and
takes minutes. `render/release-check.sh` runs the first two plus the arm build and the
packaging.
