# 40C3 Fahrplan

A congress schedule app for **UNA Watch** — built for **40C3**, the 40th Chaos Communication
Congress, Hamburg, 27–30 December 2026.

The whole programme — 204 talks across four days, seven tracks and five rooms — on your
wrist, without a phone.

## What it does

- **What is on now, and what is next**, at a glance, no scrolling.
- **The whole programme** as a list of two talks at a time, with start times.
- **Filter by track, by day, or both** — the filter in force is always named on screen.
- **Save the talks you will not miss**, and browse just those. The saved list narrows with
  the same filters, and says which filter emptied it rather than claiming you saved nothing.
- **Works offline.** The programme is compiled into the app: nothing to download, no network
  at run time.

## Screens

| | |
|---|---|
| ![Home](docs/screens/home.png) | ![List](docs/screens/list.png) |
| **Home** — now, next, and how long | **List** — two at a time, cursor time in the header |
| ![Talk](docs/screens/talk.png) | ![Filter](docs/screens/filter.png) |
| **Talk** — the whole title (144 characters, the longest talk is 132); a list row ellipsises | **Filter** — saved switch, day, track |
| ![Settings](docs/screens/settings.png) | ![About](docs/screens/about.png) |
| **Settings** — mascots, and the way to About | **About** — the app and its data (page 1); a support QR for GFF e.V. (page 2) |

Four buttons, no touch: `UP` and `DOWN` on the left, `SELECT` and `BACK` on the right. Every
screen prints what its buttons do beside the button they refer to. The user manual is
[`docs/manual.md`](docs/manual.md).

## Install

Releases carry the package the UNA app portal accepts: download the `.zip` from
[Releases](https://github.com/unadentified/una-fahrplan/releases), then upload it at
[apps.unawatch.com](https://apps.unawatch.com) on the app's **Version** tab.

## Build from source

The app builds against the [UNA SDK](https://github.com/UNAWatch/una-sdk).

```bash
git clone --depth 1 https://github.com/UNAWatch/una-sdk.git
git -C una-sdk submodule update --init --depth 1 ThirdParty/lvgl
export UNA_SDK="$PWD/una-sdk"
```

**Host tests** — the portable core, no cross toolchain needed, seconds to run:

```bash
cmake -S app/Tests/Host -B app/Tests/Host/build
cmake --build app/Tests/Host/build -j"$(nproc)"
for t in app/Tests/Host/build/*_test; do echo "== $t"; ./"$t"; done
```

**Simulator** — needs SDL2 (`libsdl2-dev` or equivalent) and renders the real screens at
240 × 240:

```bash
cmake -S app/Software/Apps/LVGL-GUI/simulator -B build-sim
cmake --build build-sim -j"$(nproc)"
build-sim/bin/FahrplanLVGLSimulator --script render/script-40c3.txt --out render/out
```

**The watch package** needs the arm-none-eabi toolchain — the container the SDK's own CI
uses (`xanderhendriks/stm32cubeide`). [`render/release-check.sh`](render/release-check.sh)
runs the whole gate (host suite, arm build, packaging), and
[`.github/workflows/release.yml`](.github/workflows/release.yml) does the same on every tag
and attaches the zip to the release.

## How it works

### The programme is compiled into the app

```text
fahrplan.events.ccc.de ─┐
                        ├─ HTTPS/JSON ─> bridge (compacts to the wire format)
halfnarp.events.ccc.de ─┘                      │
                                               ▼
                      embed-schedule.py ──> ScheduleData.c ──> .uapp
```

The build fetches the programme, compacts it, and `scripts/embed-schedule.py` writes it into
the binary as C. The watch reads its own copy: nothing to push, nothing to sideload, no
network stack at run time.

The watch does implement a **BLE File Transfer Service**, so a companion app *could* push a
file at run time. For the programme it would buy nothing: the programme is fixed for the run,
and a transferred copy is a filesystem write the app has to trust, parse and keep in step —
on flash that wears with cycles and can be caught mid-write by a power cut. Compiling the
bytes in skips the filesystem entirely and makes the app useful on first launch with no user
action at all.

The trade-off, stated plainly: **a programme update is an app update.** Nothing fetches a
newer schedule at run time, so the CI job that re-bakes the feed and republishes is the
update mechanism. The file channel stays available for the day the programme needs to change
without a release — not before.

### Two processes, one message protocol

The UNA SDK splits an app into a service process (the data) and one or more GUI processes (the
pixels), exchanging fixed-size messages. The service owns the schedule, the filters and the
saved set; the GUI owns nine screens. [`app/ARCHITECTURE.md`](app/ARCHITECTURE.md) is the map:
the layers, the message ids, and the recipe for adding a screen.

The user's own state — saved talks, preferences — lives in `UiSettingsStore`, separately from
the programme, so a programme update cannot lose it.

### How a save is keyed

A save is keyed on identity, not on a programme position. The official feed carries a `guid`
per talk, and that is the identity. Halfnarp has none to give — its `event_id` is not unique —
so a Halfnarp save is keyed on the talk's **normalised title**, with no identity invented for
it. When a guid-bearing programme later arrives, the two are reconciled by an **offered**
migration: the user is asked, in one press, before any title-keyed save is rewritten as a
guid, and a save that matches nothing is shown, never dropped. A title match is fuzzy, and
that a Halfnarp title and a feed guid name the same talk is **unproven** — no 40C3 feed exists
yet to check it against.

[`app/SAVED-TALKS.md`](app/SAVED-TALKS.md) is the full design, including the one destructive
action in the app — clearing the saved set — and why it asks twice.

## Data sources

The **v2 JSON export is the primary source**, and the build walks a ranked list so the best
programme available wins:

| Rank | Source | What it gives | Status |
|---|---|---|---|
| 1 | `fahrplan.events.ccc.de/…/schedules/fahrplan.v2.json` | the official v2 export: guids, speakers, rooms, tracks, the conference acronym | **primary** — complete for 40C3: 204 talks, 288 people, 5 rooms, 7 tracks, 4 days |
| 2 | `…/fahrplan/schedule/export/schedule.json` | the older pretalx export | **404** for 40C3; kept for pre-2026 years |
| 3 | `api.events.ccc.de/…/ical/events/` | the public calendar: real UIDs, no speakers | usable; speakers joined from the page |
| 4 | `…/congress/2026/fahrplan/` | the server-rendered page — **the last resort it now is** | complete programme, but no identity: a guid is derived from the permalink |
| 5 | `halfnarp.events.ccc.de` | the programme without rooms, and without identities | complete for 40C3: 204 talks |

`--source auto` (the default) tries them in that order and prints every downgrade, so a fallback
is never silent. A 404 is treated as a normal state — the build leaves the committed programme
alone and exits successfully, so a release before the programme is published is not a red build —
while a source that answers **200 and does not parse** fails the build instead of baking a
programme with talks or speakers missing. [`DATA-SOURCE.md`](DATA-SOURCE.md) documents every
endpoint, its exact shape, and the date it was last verified against the live host.

## Repository layout

| Path | What |
|---|---|
| `bridge/fahrplan_bridge/` | the parsers: the v2 JSON (primary), pretalx JSON, the server-rendered page, Halfnarp, ICS |
| `scripts/` | the bake and the embed, plus the title and dependency checks |
| `app/Software/Libs/` | the portable core: service, snapshot builder, schedule, saved talks |
| `app/Software/Apps/LVGL-GUI/` | the nine screens, the model, the palette |
| `app/Tests/Host/` | the host suite over the portable core |
| `tools/walkthrough.py` | the exhaustive simulator walk: every button, every depth |
| `render/` | the release gate and the canonical render script |
| `docs/` | the user manual, the app-portal listing, the screenshots |
| `DEVICE.md` | the screen and input the UI is designed against |
| `app/ARCHITECTURE.md` | how the two processes and the message protocol fit together |
| `app/SAVED-TALKS.md` | the saved set: identity, storage, migration |

## Tests

Three layers. The first two are what CI runs on every pull request:

```bash
# 1. the parsers, against real-feed fixtures
python3 -m unittest discover -s bridge/tests -t bridge

# 2. the portable core: service, filters, saved sets, the message copy
cmake -S app/Tests/Host -B app/Tests/Host/build
cmake --build app/Tests/Host/build -j"$(nproc)"
for t in app/Tests/Host/build/*_test; do ./"$t"; done

# 3. every button at every depth, in the simulator (slow, needs the container)
python3 tools/walkthrough.py --depth 2 --out render/walk
```

## Licence

MIT — see [`LICENSE`](LICENSE). That covers this repository's code; it grants no rights to the
UNA name or logos, which are trademarks of UNA Watch Ltd. Bundled assets keep their own terms:
the fonts ([`Hack-LICENSE.md`](app/Software/Apps/LVGL-GUI/assets/Hack-LICENSE.md),
`Jersey10-OFL.txt`, `Poppins-OFL.txt`) and the mascot artwork
([`assets/mascots/README.md`](app/Software/Apps/LVGL-GUI/assets/mascots/README.md), CC0 1.0).

## Contributing

Issues and pull requests are welcome. The programme is baked into the binary, so a schedule
correction means re-running the bake (`scripts/bake-schedule.py`) rather than editing data by
hand.
