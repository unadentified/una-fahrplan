# 40C3 Fahrplan

[![Licence: MIT][licence-badge]](LICENSE)
[![Latest release][release-badge]](https://github.com/unadentified/una-fahrplan/releases)
[![Release app workflow][workflow-badge]](https://github.com/unadentified/una-fahrplan/actions/workflows/release.yml)

Fahrplan puts the 40C3 congress programme on a UNA Watch. The programme is compiled into the
app, so the watch needs no phone and no network, and four buttons are the whole interface.

| | |
|---|---|
| Congress | 40C3, 27–30 December 2026, Hamburg |
| Programme | 204 talks, seven tracks, five rooms, four days |
| Screens | six: Home, List, Talk, Filter, About, Boot |
| Counts checked against the live feed | 2026-12-27 |

<details>
<summary>Contents</summary>

- [What it does](#what-it-does)
- [Screens](#screens)
- [Install](#install)
- [Requirements](#requirements)
- [Build from source](#build-from-source)
- [Tests](#tests)
- [How it works](#how-it-works)
- [Data sources](#data-sources)
- [Privacy](#privacy)
- [Repository layout](#repository-layout)
- [Verifying this document](#verifying-this-document)
- [Licence](#licence)
- [Contributing](#contributing)
- [The congress](#the-congress)
- [The support QR](#the-support-qr)

</details>

## What it does

- **The talk on now, or the next one**, with its room, a progress bar and a countdown that reads
  `in 12 days` before the start and `40 min left` while the talk runs. When several talks run at
  once, Home walks through them by itself, changing every ten seconds.
- **The whole programme** as a list, one talk at a time (two to a page), each with its start
  time; `SELECT` opens one. Talks that have ended are hidden by default.
- **Filters by track, by day, or both**, with the filter in force named in the header; `Hide
  past` is a switch in the filter, ON unless you turn it off to see the whole day.
- **A saved list of your own**, which narrows with the same filters and names the filter that
  hid the rest instead of claiming nothing is saved; with `Saved only` on, Home's headline
  follows your saved talks too, and does not walk between them.
- **No connection needed**: the programme is in the binary.

## Screens

| | |
|---|---|
| ![Home screen: a SAVED talk, its room, the countdown in 12 days](docs/screens/home.png) | ![List screen: the header All tracks 11:00 and the opening ceremony with its start time](docs/screens/list.png) |
| **Home**: the talk on now or next, its room, and the time to the start or the time left | **List**: one row at a time, two to a page, its start time under the title, the active filter and the cursor's time in the header |
| ![Talk screen: a NOT SAVED pill, Day 1, 11:35, a three-line German title, 40 min - inspect and DOWN text](docs/screens/talk.png) | ![Filter screen: the caption FILTER All tracks, the Saved only switch and the Hide past row ON](docs/screens/filter.png) |
| **Talk**: the whole title across two faces, the day and time, the length and the room | **Filter**: Saved only, Hide past, the day, All tracks, the seven tracks, Clear saved and About in one wheel |
| ![About screen page 1: ABOUT, FAHRPLAN, the version and Data: c3voc/pretalx](docs/screens/about.png) | ![Talk text screen: a NOT SAVED pill, 1/6 pager and six lines of the abstract](docs/screens/summary.png) |
| **About**: what the app is, its version and its data source; page 2 is the [support QR](#the-support-qr) | **Talk text**: the abstract, six lines a page, with the page count alone at the top |

### Buttons and hints

The case has four buttons and no touch: `UP` and `DOWN` on the left, `SELECT` and `BACK` on the
right. The arcs around the glass light for the acts a screen offers, and most screens also print
the act in words: `UP filter` and `DOWN day` on Home — `DOWN next` once the congress has
started, while the button skips to the next running talk instead of stepping the day filter;
when there is nothing to skip to (no programme, a gap, one running talk, or after the
congress) the DOWN line is absent and its arc dark — `SELECT pick` on Filter, `DOWN text` on
Talk, `UP support` on About. Filter's two scroll arcs stay dark because the wheel draws its own
handle down the same edge. List prints no strip, and its empty row carries the hint instead
(`SELECT clears D4+track`); Boot has one act and prints nothing for it.

The Talk screen opens with `SELECT` from the list, and `DOWN` opens the talk's text. `BACK`
returns to the previous screen, and leaves the app from Home. Speaker credits are not drawn: the
Detail message has four bytes for them, so the screen omits the line rather than print `...`.
[`docs/manual.md`](docs/manual.md) is the user manual.

## Install

### From a release

Each [release](https://github.com/unadentified/una-fahrplan/releases) carries one zip,
`40C3_Fahrplan_<version>.zip`, holding the `.uapp` the watch runs, its manifest and its icon.
GitHub lists a SHA-256 digest for the asset on the release page, so a download can be checked
before it is unzipped.

Unzip it and install the `.uapp` with the SDK's install tool, which needs Python 3.8 or newer and
pyserial:

```bash
pip install pyserial
python3 Utilities/Scripts/una_watch/una_watch.py install 40C3_Fahrplan_<version>.uapp
```

Run that from the root of an [SDK checkout](https://github.com/UNAWatch/una-sdk).
`Utilities/Scripts/una_watch/una_watch.py` is a script in the SDK, not a package to install. It
copies the app to the watch's USB drive into `Apps/<name>/`, reads the copy back, and restarts
the watch so it finds the app.

The watch needs **Developer** switched on first, under Settings → Device. With Developer on,
anything plugged into the USB port can press buttons and read the screen, so switch it off when
the install is done and keep devices you do not trust off the port. With Developer off the watch
refuses the command and the tool exits with code 5. The SDK's
[watch automation guide](https://github.com/UNAWatch/una-sdk/blob/main/Docs/watch-automation.md)
documents the whole tool.

### Without the tool

The watch mounts as a USB drive and has an `Apps/` directory. Create a folder in it named after
the app, copy the `.uapp` in, eject the drive and power-cycle the watch. This route needs no
Python and no Developer mode.

### From this repository

Build the watch package as below, then install the `.uapp` left in `app/OutputLVGL/` the same
way. Release tags are signed with a key in `.github/keys/`:
[`unadentified-signing.asc`](.github/keys/unadentified-signing.asc) through v1.1.50 and
[`hermes-signing.asc`](.github/keys/hermes-signing.asc) from v1.1.51 on.
[`SECURITY.md`](SECURITY.md#signed-tags) has the import and verify commands.

## Requirements

- **git**, to clone this repository and the SDK.
- **CMake 3.21 or newer** for the simulator and the watch package:
  `app/Software/Apps/LVGL-GUI/simulator/CMakeLists.txt` and
  `app/Software/Apps/FahrplanLVGL-CMake/CMakeLists.txt` both call
  `cmake_minimum_required(VERSION 3.21)`. The host suite asks for 3.10.
- **A C++17 compiler** (`g++` or `clang++`): the host suite and the simulator set
  `CMAKE_CXX_STANDARD 17` and `CMAKE_CXX_STANDARD_REQUIRED ON`.
- **SDL2** (`libsdl2-dev` or the equivalent) for the simulator's window.
- **Python 3.11 to 3.15** for the bake, the embed scripts and the bridge; CI runs 3.13.
  [Why that window](#why-python-311-to-315).
- **`arm-none-eabi-gcc` 13.3** for the watch package, the version STM32CubeIDE 16.0 ships.
  Without it on `PATH`, [`render/release-check.sh`](render/release-check.sh) borrows the
  `xanderhendriks/stm32cubeide:16.0` container through docker; with neither it skips the arm
  build and says so. The container is a fallback, not an equal alternative.
  [Why this compiler](#why-arm-none-eabi).

### Dependencies: a delay, not a pin

This repository pins nothing and ships no lockfile. The policy is a delay: use a version that
has been published for at least five days, so a broken or compromised upload is found by someone
else first. Apply it in your own environment, with whatever your resolver offers — for example
`uv pip install --exclude-newer 2026-12-10`, or install as usual and then ask this repository's
checker what is too new:

```bash
python3 scripts/check-dep-age.py --min-age-days 5
```

The release build applies the same rule rather than a pin, so what CI installs is recent but not
brand new. Nothing here decides a version for you; a lockfile would reproduce one machine's
choice and, worse, stop receiving fixes.

### Why Python 3.11 to 3.15

The window is the set of CPython releases that still receive security fixes, not a claim that
older ones cannot run the code: 3.11 is in security-only maintenance until October 2027, 3.12
until October 2028, 3.13 until October 2029, 3.14 until October 2030 and 3.15 until October
2031. Python 3.10 reached end of life in October 2026 and is not supported. CI runs 3.13
(`python:3.13-slim` in [`release.yml`](.github/workflows/release.yml)), and
[`SECURITY.md`](SECURITY.md#supported-versions) records that the suites also pass on 3.14.

## Build from source

The app builds against the [UNA SDK](https://github.com/UNAWatch/una-sdk). The simulator and the
watch build stop with a fatal error when `UNA_SDK` is unset, so clone the SDK beside this
repository and initialise its LVGL submodule:

```bash
git clone --depth 1 https://github.com/UNAWatch/una-sdk.git
git -C una-sdk submodule update --init --depth 1 ThirdParty/lvgl
export UNA_SDK="$PWD/una-sdk"
```

[`render/release-check.sh`](render/release-check.sh) looks for the SDK in `$UNA_SDK`, then
`./una-sdk`, `../una-sdk` and `~/una-sdk`, so the export matters only for a build run by hand.

### Host suite

The portable core and the message tests, with no cross toolchain and no simulator:

```bash
cmake -S app/Tests/Host -B app/Tests/Host/build
cmake --build app/Tests/Host/build -j"$(nproc)"
for t in app/Tests/Host/build/*_test; do echo "== $t"; ./"$t"; done
```

### Simulator

The real screens, rendered against the SDK's mock kernel at 240 × 240 in an SDL2 window:

```bash
SIM=app/Software/Apps/LVGL-GUI/simulator
ROOT=$PWD
cmake -S "$SIM" -B "$SIM/build"
cmake --build "$SIM/build" -j"$(nproc)"
(cd "$SIM/build/bin" && ./FahrplanLVGLSimulator \
    --script "$ROOT/render/script-40c3.txt" --out "$ROOT/render/out")
```

The `cd` is not optional; [the section below](#why-the-simulator-writes-into-the-source-tree)
explains why.

### The watch package

The watch build needs `arm-none-eabi-gcc`; [`render/release-check.sh`](render/release-check.sh)
is the gate for it. The gate runs the host suite, the bake driver's suite and the bridge suite,
then the arm build and the packaging, in that order, and stops at the first failure. When the
toolchain is not on the host it borrows the SDK's build container through docker; when it can
borrow neither it names the steps it skipped rather than pretending they ran.

[`release.yml`](.github/workflows/release.yml) calls the same script: the three suites on every
pull request, the arm build and the package on every tag, so the gate has one description rather
than two that drift.

### Why `arm-none-eabi`

`arm-none-eabi` is the GNU Arm Embedded toolchain, the one the STM32 ecosystem and STM32CubeIDE
are built around. Each part of the triplet says what the watch is:

- **`arm`**: 32-bit Arm, the instruction set the watch's Cortex-M33 executes. The SDK's
  `una-app.cmake` asks for it explicitly with `-mcpu=cortex-m33 -mthumb -mfpu=fpv5-sp-d16
  -mfloat-abi=hard`.
- **`none`**: no operating system underneath: no syscalls and no dynamic loader. The app is
  linked with `-nostdlib` against the SDK's startup code, its `Sections.ld` and its own
  `libstdc++.a`, with `-fno-exceptions` and `-fno-rtti`, because it is loaded into a kernel that
  already runs.
- **`eabi`**: the Arm embedded ABI, which is what the kernel, the app loader and the rest of the
  firmware are compiled for.

A hosted triplet (`arm-linux-gnueabihf`) would assume Linux underneath and pull in the wrong ABI.
Clang could compile the sources, but the SDK's startup code, linker scripts and prebuilt
`libstdc++.a` are GCC's, and mixing them is how a `.uapp` loads and then faults. The version
matters for the same reason: the build container pins STM32CubeIDE 16.0, and a package built with
another compiler is not the package this repository tested.

### Why the simulator writes into the source tree

`simulator/CMakeLists.txt` sets `CMAKE_RUNTIME_OUTPUT_DIRECTORY`, and the per-configuration
copies of it, to `${CMAKE_CURRENT_SOURCE_DIR}/build/bin`. Every generator and every
configuration therefore writes the executable to the same directory inside the source tree, not
under the `-B` directory. The mock kernel opens its file-system root at
`../../../../../Output/` relative to the working directory
(`Libs/Source/Simulator/Kernel/Kernel.cpp` in the SDK), so the process has to start in
`build/bin` for the app's settings to land in `app/Software/Output/`. The comment in the CMake
file gives the reason for the fixed output path: it keeps that relative path to the mock file
system identical on Linux, on WSL and under a Visual Studio build. That is why the command above
changes directory first and names the script by absolute path.

## Tests

Four layers. The first three are what CI runs on every pull request, and they are also what
`render/release-check.sh` runs before it builds the watch package:

```bash
# 1. the parsers, against real-feed fixtures
python3 -m unittest discover -s bridge/tests -t bridge

# 2. the portable core: service, filters, saved sets, the message copy
cmake -S app/Tests/Host -B app/Tests/Host/build
cmake --build app/Tests/Host/build -j"$(nproc)"
for t in app/Tests/Host/build/*_test; do ./"$t"; done

# 3. the bake driver: the one component that can overwrite the shipped programme
python3 -m unittest discover -s scripts/tests -t scripts

# 4. every button at every depth, in the simulator (slow)
python3 tools/walkthrough.py --depth 2 --out render/walk
```

Or run `bash render/release-check.sh`, which does 1–3 and then the arm build and the packaging,
and prints what each step did, including the steps it could not run and why.

The walkthrough runs in CI as its own job, after the build, and `release` waits for it — so a tag
does not publish an artifact whose every button nobody pressed. The gate is depth 1: every button
once, no dead step and no crash. Depth 2 runs in the same job and its report is attached, not
enforced: it currently finds 24 two-step sequences whose second press changes nothing, and that
list is work to do rather than a reason to ship blind. The job is separate because it needs a
simulator build and SDL2, which the arm container has not.

The feed is fetched once per run, by a job of its own, and both the zip and the simulator are
baked from that one download — so a release never walks one programme and ships another.

Run it by hand the same way. The default runs the simulator in the `una-sim` container; `--native`
runs a simulator built on your own machine instead, which is what CI does:

```bash
python3 tools/walkthrough.py --native --depth 2 --out /tmp/walk
```

## How it works

### The programme is compiled into the app

```text
fahrplan.events.ccc.de ─┐
                        ├─ HTTPS/JSON ─> bridge (compacts to the wire format)
halfnarp.events.ccc.de ─┘                      │
                                               ▼
                      embed-schedule.py ──> ScheduleData.c ──> .uapp
```

The work happens on the build machine: it fetches the feed, the bridge compacts it, and
`scripts/embed-schedule.py` writes it into `ScheduleData.c`; `ScheduleStore` reads that blob at
start-up. Nothing is fetched, parsed or installed on the watch.

This is the opposite of how a training app works, and deliberately. A workout library changes all
the time — new plans, edits, personal targets — so loading a JSON at run time is the right shape
there, and the app pays for parsing and validating whatever it is handed. A congress programme is
published before the event, revised a few times, then fixed. Baking it in buys four things:

- **The same programme for everyone.** Every install of a release carries identical bytes, so a
  defect can be reproduced and a missing talk is a property of the build, not of someone's copy.
- **Something testable.** The suites run against the bytes that ship; there is no untested path
  from a file on flash into the list.
- **A stable start.** No parse at launch, no half-written file after a power cut, no two versions
  to keep in step, and no flash write cycles spent on a programme that will not change.
- **Nothing for the wearer to do.** First launch works, before any phone or cable.

The SDK's [BLE file transfer
service](https://github.com/UNAWatch/una-sdk/blob/main/Docs/BLE-File-Transfer-Service.md) exists
and a companion app could push a file; this app does not use it for the programme, because none
of the four would improve and the app would gain the parsing path it exists without. A new
programme is a new release: the workflow re-bakes the feed, and the Bluetooth channel stays
unused until a day arrives when the programme has to change without one.

#### Checking the talks against your own bake

A release names two things, and they answer different questions.

```bash
curl -sSL -o fahrplan.v2.json \
  https://fahrplan.events.ccc.de/congress/2026/schedules/fahrplan.v2.json
sha256sum fahrplan.v2.json
python3 scripts/bake-schedule.py --source events-json --events fahrplan.v2.json \
  --year 2026 --out /tmp/bake/ScheduleData.c
```

The feed hash says whether you have the same bytes the release was built from; the `programme
digest` the bake prints says whether those bytes were turned into the same talks. If the feed hash
differs, the feed has been revised and the release is older — that is expected. If the feed hash
matches and the digest does not, the code that bakes differs from the tag, and that is the case
worth chasing. Both are one line to compare, which is the point of printing them.

### Two processes, one message protocol

The UNA SDK splits an app into a service process (the data) and one or more GUI processes (the
pixels), exchanging fixed-size messages. The service owns the schedule, the filters and the
saved set; the GUI owns six screens. [`app/ARCHITECTURE.md`](app/ARCHITECTURE.md) is the map: the
layers, the message ids, and the recipe for adding a screen.

The user's own state, the saved talks, lives in `UiSettingsStore`, separately from the
programme, so a programme update cannot lose it.

### How a save is keyed

A save is keyed on identity, not on a programme position. The feed carries a `guid` per talk, and
that is the only key: a talk without a guid cannot be saved, and there is no title fallback. The
guid survives a programme revision, and a revision that drops a talk leaves its guid in the saved
set rather than discarding it. The saved list shows that state as `N saved, gone`, and the
filter's `Clear saved (N)` row is where the user can forget it.

[`app/SAVED-TALKS.md`](app/SAVED-TALKS.md) is the full design, including the one destructive
action in the app, clearing the saved set, and why it asks twice.

## Data sources

The v2 JSON export is the primary source. The build walks a ranked list, so the best programme
available wins:

| # | `--source` | URL | What it gives |
|---|---|---|---|
| 1 | `events-json` | `fahrplan.events.ccc.de/congress/2026/schedules/fahrplan.v2.json` | the official v2 export: guids, speakers, rooms, tracks and the conference acronym. Complete for 40C3: 204 talks, 291 people, 5 rooms, 9 tracks (7 in use), 4 days |
| 2 | `fahrplan` | `fahrplan.events.ccc.de/congress/2026/fahrplan/schedule/export/schedule.json` | the older pretalx export; 404 for 40C3, kept for earlier years |
| 3 | `ics` | `api.events.ccc.de/congress/2026/ical/events/` | the public calendar: real UIDs and no speaker names, which the adapter joins from the page |
| 4 | `fahrplan-html` | `fahrplan.events.ccc.de/congress/2026/fahrplan/` | the server-rendered page: the whole programme, but no identity, because the guid is derived from the permalink |
| 5 | `halfnarp` | `halfnarp.events.ccc.de/-/talkpreferences?format=json` | the programme without usable room names and without identities; 204 records for 40C3, with track names read from the page |

`--source auto` is the default and tries them in that order. It prints every downgrade, so a
fallback is never silent. The two failure modes mean different things: a 404 says the programme
is not published yet, and the bake leaves the committed programme alone and exits 0, so a release
before the programme is out is not a red build; a source that answers 200 and does not parse is a
real failure, and the bake exits 1 rather than ship a programme with talks or speakers missing.
[`DATA-SOURCE.md`](DATA-SOURCE.md) documents every endpoint, its exact shape, the byte sizes it
measured and the date it last checked them.

### Attribution

Titles, abstracts, speaker names and room names are the congress's and the speakers', taken
unchanged from that feed; the MIT licence here covers the code, not that text. The app names its
source on the About screen. Nothing is invented to fill a gap: a talk the feed does not carry does
not appear, and when a speaker withdraws an abstract upstream, the next bake drops it. This app is
a snapshot, not a second copy of record.

## Privacy

Nothing leaves the watch. The app contains no network code, makes no request at run time, has no
account, and carries no analytics, crash reporting or identifiers. A saved talk is stored in the
watch's own settings file as one guid per line, 32 hex characters each; nothing about the wearer
is recorded, and nothing is uploaded.

The programme is a snapshot of the public congress feed, baked into the binary when the build
ran, so it does not update itself and nothing is fetched on the watch. The second page of About
is a QR code drawn from a compiled image: the watch makes no request to draw it, and the link
opens only if someone scans it. [`SECURITY.md`](SECURITY.md) separates that run-time surface from
the build-time one, which parses untrusted feed data.

## Repository layout

| Path | What |
|---|---|
| `bridge/fahrplan_bridge/` | the parsers: the v2 JSON (primary), pretalx JSON, the server-rendered page, Halfnarp, ICS |
| `scripts/` | the bake, the two embeds and the package, plus the title-split, dependency-age, design-check and support-QR scripts |
| `app/Software/Libs/` | the portable core: service, snapshot builder, schedule, saved talks |
| `app/Software/Apps/LVGL-GUI/` | the six screens, the model, the palette |
| `app/Tests/Host/` | the host suite over the portable core |
| `tools/walkthrough.py` | the exhaustive simulator walk: every button, every depth |
| `render/` | the release gate and the canonical render script |
| `docs/` | the user manual, the app-portal listing, the screenshots |
| `DEVICE.md` | the screen and input the UI is designed against |
| `app/ARCHITECTURE.md` | how the two processes and the message protocol fit together |
| `app/SAVED-TALKS.md` | the saved set: identity, storage, clearing |

## Verifying this document

The counts above come from the feed, not from this file. These commands print what to compare:

```bash
# 1. the programme counts, from the live feed (network)
curl -sS https://fahrplan.events.ccc.de/congress/2026/schedules/fahrplan.v2.json \
  | python3 -c 'import json,sys; s=json.load(sys.stdin)["schedule"]; c=s["conference"]; print(len(s["events"]), len(s["persons"]), len(c["rooms"]), len(c["tracks"]), len(c["days"]))'

# 2. the record counts in the committed bake
grep -m1 'records:' app/Software/Libs/Sources/Generated/ScheduleData.c

# 3. the screen files
ls app/Software/Apps/LVGL-GUI/gui/src/screens/*.cpp
```

Command 1 prints `204 291 5 9 4` (the feed defines nine tracks, seven of them in use).
Command 2 prints a line containing `DAY=204`, `PERSON=202`, `ROOM=5`, `TALK=204` and `TRACK=7`.
`PERSON` counts the talks with at least one credited speaker, 202 of 204 because two 40C3 slots
credit nobody, and all of a talk's speakers share its one line; the feed's 291 is distinct
people. Command 3 prints eight files: the six screens, the `Screen`
base and the `ScreenManager`. [`DATA-SOURCE.md`](DATA-SOURCE.md#verifying-this-document) covers
the endpoints and byte sizes in more detail.

## Licence

MIT, see [`LICENSE`](LICENSE). That covers this repository's code; it grants no rights to the UNA
name or logos, which are trademarks of UNA Watch Ltd. Bundled assets keep their own terms: the
fonts ([`Hack-LICENSE.md`](app/Software/Apps/LVGL-GUI/assets/Hack-LICENSE.md),
[`Jersey10-OFL.txt`](app/Software/Apps/LVGL-GUI/assets/Jersey10-OFL.txt),
[`Poppins-OFL.txt`](app/Software/Apps/LVGL-GUI/assets/Poppins-OFL.txt)) and the mascot artwork
([`assets/mascots/README.md`](app/Software/Apps/LVGL-GUI/assets/mascots/README.md), CC0 1.0).

## Contributing

Issues and pull requests are welcome. [`CONTRIBUTING.md`](CONTRIBUTING.md) has the build, test
and bake rules; [`SECURITY.md`](SECURITY.md#reporting-a-vulnerability) says how to report a
vulnerability privately. The programme is baked into the binary, so a schedule correction means
re-running `scripts/bake-schedule.py` rather than editing generated data by hand: the next bake
overwrites it.

## The congress

The app is built for the [40th Chaos Communication Congress](https://events.ccc.de/congress/2026/),
and the programme it carries is the congress's own: this repository claims nothing of it.

## The support QR

The second page of About is a QR code for the
[Gesellschaft für Freiheitsrechte](https://freiheitsrechte.org/) (GFF). The maintainer chose to
carry it, and it is not the congress's; the watch makes no request to draw it, and the link opens
only if someone scans the code. The QR encodes
`https://freiheitsrechte.org/wehrhafte-demokratie`, the URL recorded in
[`assets/support/README.md`](app/Software/Apps/LVGL-GUI/assets/support/README.md).

[licence-badge]: https://img.shields.io/badge/licence-MIT-green.svg
[release-badge]: https://img.shields.io/github/v/release/unadentified/una-fahrplan.svg
[workflow-badge]: https://img.shields.io/github/actions/workflow/status/unadentified/una-fahrplan/release.yml
