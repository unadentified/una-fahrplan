# 40C3 Fahrplan

[![Licence: MIT][licence-badge]](LICENSE)
[![Latest release][release-badge]](https://github.com/unadentified/una-fahrplan/releases)
[![Release app workflow][workflow-badge]](https://github.com/unadentified/una-fahrplan/actions/workflows/release.yml)

A congress schedule app for **UNA Watch** — built for **40C3**, the 40th Chaos Communication
Congress, Hamburg, 27–30 December 2026.

The whole programme — 204 talks across four days, seven tracks and five rooms — on your
wrist, without a phone.

<details>
<summary>Contents</summary>

- [What it does](#what-it-does)
- [Privacy](#privacy)
- [Screens](#screens)
- [Install](#install)
- [Requirements](#requirements)
- [Build from source](#build-from-source)
- [Tests](#tests)
- [How it works](#how-it-works)
- [Data sources](#data-sources)
- [Repository layout](#repository-layout)
- [Licence](#licence)
- [Contributing](#contributing)
- [The congress, and GFF](#the-congress-and-gff)

</details>

## What it does

- **What is on now, and what is next**, at a glance, no scrolling.
- **The whole programme** as a list of two talks at a time, with start times.
- **Filter by track, by day, or both** — the filter in force is always named on screen.
- **Save the talks you will not miss**, and browse just those. The saved list narrows with
  the same filters, and says which filter emptied it rather than claiming you saved nothing.
- **Works offline.** The programme is compiled into the app: nothing to download, no network
  at run time.

## Privacy

Nothing leaves the watch. The app makes no network requests at run time, has no account, and
carries no analytics, no crash reporting and no identifiers. A saved talk is stored in the
watch's own settings as a talk identity and a title; it is not uploaded anywhere. The programme
the app ships with is a snapshot of the publicly published congress feed, baked into the binary
when the build ran.

## Screens

| | |
|---|---|
| ![Home screen: a talk marked SAVED, its room, the countdown All - in 12 days](docs/screens/home.png) | ![List screen: the header All tracks with the time, and a talk with its start time under it](docs/screens/list.png) |
| **Home** — now, next, and how long | **List** — one talk at a time, its start time under it, the time of day in the header |
| ![Talk screen: a NOT SAVED pill, Day 1, 11:35, the whole title and 40 min - inspect](docs/screens/talk.png) | ![Filter screen: the caption FILTER All tracks, the Saved only switch and the Day: all row](docs/screens/filter.png) |
| **Talk** — the whole title; `DOWN` opens the talk's own text, plaintext, baked compressed, five lines a page with a page counter ([text view](docs/screens/summary.png)) | **Filter** — saved switch, day, track |
| ![About screen page 1: ABOUT, FAHRPLAN, the version and Data: c3voc/pretalx](docs/screens/about.png) | ![Talk text screen: a NOT SAVED pill, Day 1, 11:35 · 1/10, and five lines of the abstract](docs/screens/summary.png) |
| **About** — the app and its data (page 1) | **Talk text** — the abstract, paged with `UP`/`DOWN` |

Page 2 of **About** is a support QR for GFF e.V.; About is the last row of the filter, so it
is reached from there. It is the only external thing in the app, it is the maintainer's choice
rather than the congress's, and the watch makes no request to draw it — the link opens only if
someone scans the code.

Four buttons, no touch: `UP` and `DOWN` on the left, `SELECT` and `BACK` on the right. The
arcs light for the acts a screen offers, and most screens also print the act in words:
`UP filter` / `DOWN day` on Home;
`SELECT pick` on Filter, whose scroll arcs stay dark because the wheel's own handle already
says that; `keep` / `not now` on Migration; `UP support` on About. Two screens
print no legend: **List** leaves it to the arcs and to the row's own text (`SELECT clears
D4+track` when the list is empty), and **Boot** has one act and prints nothing for it. The
user manual is [`docs/manual.md`](docs/manual.md).

## Install

**On a watch, from a release.** Each [release](https://github.com/unadentified/una-fahrplan/releases)
carries `40C3_Fahrplan_<version>.zip`: the `.uapp` the watch runs, its manifest and its icon.
Unzip it and install the `.uapp` over USB with the SDK's own tool:

```bash
pip install pyserial
python3 una_watch.py install 40C3_Fahrplan_<version>.uapp
```

`una_watch.py` is one script in the SDK, at `Utilities/Scripts/una_watch/`. It copies the app
over the watch's USB drive into `Apps/<name>/`, reads the copy back, and restarts the watch so
it finds the app. Turn on **Developer** on the watch first (Settings → Device → Developer);
with it on, anything plugged into the port can drive the watch, so unplug what you do not
trust. The SDK's [`Docs/watch-automation.md`](https://github.com/UNAWatch/una-sdk/blob/main/Docs/watch-automation.md)
covers the whole tool.

Without the tool, the same install is a file copy: the watch's USB drive has an `Apps/`
directory, the app is a folder holding its `.uapp`, and the watch finds it on the next start.

**From this repository.** Build it (below), then install the `.uapp` the build leaves in
`app/OutputLVGL/` exactly as above.

Each release asset carries a SHA-256 digest, shown next to the file on the release page; the zip
is produced by [`.github/workflows/release.yml`](.github/workflows/release.yml) from the tagged
commit after the suites passed, and rebuilding that tag runs the same gate. Release tags are
signed, and [`SECURITY.md`](SECURITY.md) carries the public key and the one command that checks
them.

## Requirements

- **git**, to clone this repository and the SDK.
- **cmake 3.21 or newer** for the simulator and the watch package, which both call
  `cmake_minimum_required(VERSION 3.21)`; the host suite configures with 3.10.
- **A C++17 compiler** (`g++` or `clang++`) for the host suite and the simulator; both
  projects set `CMAKE_CXX_STANDARD 17`.
- **SDL2** (`libsdl2-dev` or equivalent) for the simulator.
- **Python 3** for the bake, the embed scripts and the bridge. CI runs 3.13; the code follows
  the interpreters that still receive security fixes, which is 3.11 to 3.15 as of December 2026
  (3.11 is security-only until October 2027 — 3.12 or newer is the better choice).
- **A bare-metal Arm compiler** for the watch package: `arm-none-eabi-gcc` 13.3, the one
  STM32CubeIDE 16.0 ships. Without it on the host the gate borrows **docker** and runs the build
  inside `xanderhendriks/stm32cubeide:16.0`, which carries the same compiler; it is a fallback,
  not an alternative. [Why this compiler](#why-arm-none-eabi).

## Build from source

The app builds against the [UNA SDK](https://github.com/UNAWatch/una-sdk), and both the
simulator and the watch build stop with a fatal error when `UNA_SDK` is unset.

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
SIM=app/Software/Apps/LVGL-GUI/simulator
cmake -S "$SIM" -B "$SIM/build"
cmake --build "$SIM/build" -j"$(nproc)"
"$SIM/build/bin/FahrplanLVGLSimulator" --script render/script-40c3.txt --out render/out
```

The binary is not written where `-B` points, and cannot be: `simulator/CMakeLists.txt` sets
`CMAKE_RUNTIME_OUTPUT_DIRECTORY` — and the per-configuration copies of it — to
`${CMAKE_CURRENT_SOURCE_DIR}/build/bin`, so every generator and every configuration lands in
the same directory inside the source tree. The mock kernel resolves its file-system root
relative to the executable, and one fixed output path is what keeps that path identical on
Linux, on WSL and under a Visual Studio build. An out-of-tree build directory moves the object
files and nothing else, which is why the command above names `…/simulator/build/bin/` rather
than `build-sim/bin/`.

**The watch package** needs the arm-none-eabi toolchain — the container the SDK's own CI
uses (`xanderhendriks/stm32cubeide`). [`render/release-check.sh`](render/release-check.sh) is
the gate: host suite, the bake driver's suite, the bridge suite, then the arm build and the
packaging, in that order, stopping at the first failure. When the toolchain is not on the host
it borrows that container through docker; when it can borrow neither it names the steps it
skipped rather than pretending they ran. [`release.yml`](.github/workflows/release.yml) calls
the same script — the three suites on every pull request, the build and the package on every
tag — so there is one description of the gate rather than two that drift.

### Why `arm-none-eabi`

None of this is specific to the app, and none of it is a fork. `arm-none-eabi` is the GNU Arm
Embedded toolchain — the compiler the STM32 ecosystem, and STM32CubeIDE itself, is built around.
Each part of the triplet says what the watch is:

- **`arm`** — 32-bit Arm, the instruction set the watch's Cortex-M33 executes. The build asks for
  it explicitly: `-mcpu=cortex-m33 -mthumb -mfpu=fpv5-sp-d16 -mfloat-abi=hard`.
- **`none`** — no operating system to link against. There is no libc to make syscalls into and no
  dynamic loader; the app is linked under `-nostdlib` with the SDK's `Sections.ld` and its own
  `libstdc++.a`, with exceptions and RTTI switched off, because it is loaded into a kernel that
  already runs.
- **`eabi`** — the Arm embedded ABI, which is what the kernel, the app loader and the rest of the
  firmware are compiled for.

A hosted triplet (`arm-linux-gnueabihf`) would assume Linux underneath and pull in the wrong ABI;
clang could compile the sources, but the SDK's startup code, linker scripts and prebuilt
`libstdc++.a` are GCC's, so mixing them is how a `.uapp` ends up loading and then faulting. The
version matters for the same reason: the build container pins STM32CubeIDE 16.0, whose compiler
reports `GNU Tools for STM32 13.3.rel1.20240926-1715` (GCC 13.3.1). Use a different one and the
package may build, but it is no longer the package this repository tested.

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

# 4. every button at every depth, in the simulator (slow, needs the container)
python3 tools/walkthrough.py --depth 2 --out render/walk
```

Or run `bash render/release-check.sh`, which does 1–3 and then the arm build and the
packaging, and prints what each step did — including the steps it could not run and why.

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

The watch can receive files whatever app is running: the SDK's
[BLE file transfer service](https://github.com/UNAWatch/una-sdk/blob/main/Docs/BLE-File-Transfer-Service.md)
is a watch-wide feature — it is what moves recordings off the watch — so a companion app could
push a programme file just as easily. That this app does not is therefore a decision about the
programme, not about the watch:

- **A transfer would not be fresher.** The programme changes when a new one is published — before
  the congress, not during it — so a transfer would deliver the same bytes the build already has.
- **A file can arrive half-written.** The write goes to flash, and a flat battery or a power cut
  in the middle leaves part of a programme there. The app would then have to notice that, refuse
  it, and fall back to the copy it had — code that a compiled-in programme never needs.
- **Every write spends flash.** The part tolerates a finite number of write cycles, and a
  programme written from a phone spends some of them for no gain.

With the programme compiled in, none of that exists: there is no file to check, nothing to parse
at start-up, and the app works on first launch before the wearer touches a button.

**The trade-off, stated plainly: a new programme is a new release.** The workflow that re-bakes
the feed and publishes is the update mechanism, and the Bluetooth channel stays unused until a day
arrives when the programme has to change without one.

### Two processes, one message protocol

The UNA SDK splits an app into a service process (the data) and one or more GUI processes (the
pixels), exchanging fixed-size messages. The service owns the schedule, the filters and the
saved set; the GUI owns six screens. [`app/ARCHITECTURE.md`](app/ARCHITECTURE.md) is the map:
the layers, the message ids, and the recipe for adding a screen.

The user's own state — saved talks, preferences — lives in `UiSettingsStore`, separately from
the programme, so a programme update cannot lose it.

### How a save is keyed

A save is keyed on identity, not on a programme position. The Fahrplan feed carries a `guid`
per talk, and that is the only key: a talk without an identity cannot be saved, and there is
no second, fuzzy keying. The guid survives a programme revision, and a revision that drops a
talk leaves its guid in the saved set rather than discarding it. The saved list shows that
state as `N saved, gone`, and the filter's `Clear saved` row is where the user can clear it.
There is no migration offer: the saved set has always been guid-keyed.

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

### Attribution

Titles, abstracts, speaker names and room names are the congress's and the speakers', taken
unchanged from that feed; the MIT licence here covers the code, not that text. The app names its
source on the About screen. Nothing is invented to fill a gap: a talk the feed does not carry
does not appear, and if a speaker withdraws an abstract upstream, the next bake drops it — this
app is a snapshot, not a second copy of record.

## Repository layout

| Path | What |
|---|---|
| `bridge/fahrplan_bridge/` | the parsers: the v2 JSON (primary), pretalx JSON, the server-rendered page, Halfnarp, ICS |
| `scripts/` | the bake and the embed, plus the title and dependency checks |
| `app/Software/Libs/` | the portable core: service, snapshot builder, schedule, saved talks |
| `app/Software/Apps/LVGL-GUI/` | the six screens, the model, the palette |
| `app/Tests/Host/` | the host suite over the portable core |
| `tools/walkthrough.py` | the exhaustive simulator walk: every button, every depth |
| `render/` | the release gate and the canonical render script |
| `docs/` | the user manual, the app-portal listing, the screenshots |
| `DEVICE.md` | the screen and input the UI is designed against |
| `app/ARCHITECTURE.md` | how the two processes and the message protocol fit together |
| `app/SAVED-TALKS.md` | the saved set: identity, storage, migration |

## Licence

MIT — see [`LICENSE`](LICENSE). That covers this repository's code; it grants no rights to the
UNA name or logos, which are trademarks of UNA Watch Ltd. Bundled assets keep their own terms:
the fonts ([`Hack-LICENSE.md`](app/Software/Apps/LVGL-GUI/assets/Hack-LICENSE.md),
`Jersey10-OFL.txt`, `Poppins-OFL.txt`) and the mascot artwork
([`assets/mascots/README.md`](app/Software/Apps/LVGL-GUI/assets/mascots/README.md), CC0 1.0).

## Contributing

Issues and pull requests are welcome. [`CONTRIBUTING.md`](CONTRIBUTING.md) has the build,
test and bake rules; [`SECURITY.md`](SECURITY.md) says how to report a vulnerability
privately. The programme is baked into the binary, so a schedule
correction means re-running the bake (`scripts/bake-schedule.py`) rather than editing data by
hand.

## The congress, and GFF

The app is built for the [40th Chaos Communication Congress](https://events.ccc.de/congress/2026/),
and the programme it carries is the congress's own: this repository claims nothing of it.

The second page of **About** is a QR to the
[Gesellschaft für Freiheitsrechte](https://freiheitsrechte.org/) (GFF). GFF takes fundamental
rights to court — its digital-age work is the part that touches a project like this one:
surveillance, data retention, the claim that a device should talk only to whom its wearer chose.
A watch app can make that point in miniature; GFF makes it where it binds. The link is the
maintainer's choice, not the congress's, and the watch itself makes no request — it opens only
if someone scans the code.

[licence-badge]: https://img.shields.io/badge/licence-MIT-green.svg
[release-badge]: https://img.shields.io/github/v/release/unadentified/una-fahrplan.svg
[workflow-badge]: https://img.shields.io/github/actions/workflow/status/unadentified/una-fahrplan/release.yml
