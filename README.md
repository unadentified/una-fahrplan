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
| **Talk** — the whole title (144 characters, the longest talk is 132); `DOWN` opens the talk's own text, baked compressed, paged ([text view](docs/screens/summary.png)) | **Filter** — saved switch, day, track |
| ![Settings](docs/screens/settings.png) | ![About](docs/screens/about.png) |
| **Settings** — mascots, and the way to About | **About** — the app and its data (page 1); a support QR for GFF e.V. (page 2) |

Four buttons, no touch: `UP` and `DOWN` on the left, `SELECT` and `BACK` on the right. The
arcs light for the acts a screen offers, and most screens also print the act in words:
`UP filter` / `DOWN day` on Home; `UP filter` / `SELECT toggle` / `DOWN open` on Settings;
`SELECT pick` on Filter, whose scroll arcs stay dark because the wheel's own handle already
says that; `keep` / `not now` on Migration; `BACK to talk` on Speakers; `UP support` /
`UP about` on About; `UP speakers` on Detail, for as long as that hint is up. Two screens
print no legend: **List** leaves it to the arcs and to the row's own text (`SELECT clears
D4+track` when the list is empty), and **Boot** has one act and prints nothing for it. The
user manual is [`docs/manual.md`](docs/manual.md).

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
saved set; the GUI owns eight screens. [`app/ARCHITECTURE.md`](app/ARCHITECTURE.md) is the map:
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

## Repository layout

| Path | What |
|---|---|
| `bridge/fahrplan_bridge/` | the parsers: the v2 JSON (primary), pretalx JSON, the server-rendered page, Halfnarp, ICS |
| `scripts/` | the bake and the embed, plus the title and dependency checks |
| `app/Software/Libs/` | the portable core: service, snapshot builder, schedule, saved talks |
| `app/Software/Apps/LVGL-GUI/` | the eight screens, the model, the palette |
| `app/Tests/Host/` | the host suite over the portable core |
| `tools/walkthrough.py` | the exhaustive simulator walk: every button, every depth |
| `render/` | the release gate and the canonical render script |
| `docs/` | the user manual, the app-portal listing, the screenshots |
| `DEVICE.md` | the screen and input the UI is designed against |
| `app/ARCHITECTURE.md` | how the two processes and the message protocol fit together |
| `app/SAVED-TALKS.md` | the saved set: identity, storage, migration |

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
