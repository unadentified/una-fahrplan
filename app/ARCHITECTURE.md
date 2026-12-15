# app/ARCHITECTURE.md — how this app is put together

Two processes and a fixed set of messages between them. The service owns the data; the GUI
owns the pixels; neither can reach into the other. This note is the map. The *why* of the
app's behaviour lives in `../README.md` (the programme), `SAVED-TALKS.md` (the user's
state) and `../DEVICE.md` (the screen it has to fit on).

## The two processes

```
FahrplanSvc  (Libs/Sources)          the data: schedule, filters, saved set, storage
      ▲                    │
      │  SDK::send_msg<T>  │  fixed-size messages, ids in Libs/Header/Messages.hpp
      ▼                    ▲
FahrplanGui  (Apps/LVGL-GUI)         the pixels: nine screens, one wheel, four buttons
```

The split is the SDK's, not ours: an app ships a service process and one or more GUI
processes, and they exchange `SDK::MessageBase` structs through `DualAppComm`. Every field is
a fixed-width integer or a fixed array, because the transport copies bytes, not objects — no
pointers, no `std::string`, no `std::vector` in a message.

**That is why `SnapshotCopy.hpp` exists.** The GUI keeps its own copy of the last `Snapshot`,
written field by field. Add a field to `Snapshot`, forget the copy, and the GUI silently reads
a default. `snapshotcopy_test.cpp` memcmps a filled struct through the copy to catch exactly
that, and it is the reason the test sets every field to a distinct value rather than a zero.

Message ids: requests to the service are `0x01`–`0x0E`, pushes back are `0x10`–`0x16`, and
they must be unique. Two messages that share an id make one press do two things, depending on
which handler reads it first — so `CLEAR_SAVED` and `SET_MIGRATION` hold different ids.

## The layers

`Libs/` is the portable core: no LVGL, no SDK GUI, no screen. It builds and runs on the host,
which is what makes 657 assertions of it testable in about a second.

| File | What it owns |
|---|---|
| `Service.cpp` | the loop: message in, work, message out; the filters and the list mode |
| `SnapshotBuilder.cpp` | the one place that turns data into messages: `Snapshot`, `ListPage`, `Detail` |
| `Schedule.cpp` / `ScheduleStore.cpp` | the programme, and reading it back off the baked blob |
| `UiSettings.cpp` / `UiSettingsStore.cpp` | the user's state: both saved sets, mascots, list mode, filters |
| `SavedTitle.cpp` / `SavedMigration.cpp` | the title key, and the *offered* migration to guids |
| `Guid.cpp` | the identity: 16 bytes, parsed and formatted |
| `TitleSplit.cpp` | headline + lower line, by rules, not a model |
| `NowNext.cpp` / `RelativeTime.cpp` | "on now", and "in 14 days" |

`Apps/LVGL-GUI/gui/` is the shell: `screens/` (one file per screen, all `Screen` subclasses
driven by `ScreenManager`), `model/` (the GUI's copy of the state, and the sends),
`Palette.hpp` (the 40C3 colours quantised to ABGR2222), `TextFit.hpp` (measure, then choose a
face instead of truncating).

`Apps/FahrplanLVGL-CMake/` is the arm build: the same sources, the platform's toolchain, the
`.uapp` packaging.

## The programme is compiled in

`scripts/bake-schedule.py` fetches and compacts the feed, `scripts/embed-schedule.py` writes
it as C into `ScheduleData.c`, and `ScheduleStore` reads that blob at startup. There is no
file to install and no network at run time; a programme update is an app update. The source
endpoints are `../DATA-SOURCE.md`; why the trade is worth making is `../README.md`.

## The user's state

`UiSettings` keeps **two** saved sets, because not every source has an identity to give: a
talk with a guid is saved by guid, one without by its normalised title. `isSavedTalk` is the
only place that choice is made, so a list row, the detail badge and the saved list cannot
disagree about what is saved. `SAVED-TALKS.md` is the full design.

The filters (room, track, day) and the list mode (all / saved) are **session state**: they do
not survive a restart. `UiSettingsStore` persists exactly three things — the mascot switch,
the guid-keyed saves and the title-keyed saves — and nothing else. Room, track and list mode
are plain `Service` members (`Service.hpp`), the day filter is a module-level variable in
`SnapshotBuilder`, and none of them is written anywhere, so a restart comes back with every
filter cleared and the list walking the whole programme. Saved **composes** with the filters
rather than ignoring them: saved answers which talks, the filters answer which part of the
programme.

## The screens

`screens/` holds nine: Home, List, Detail, Speakers, Filter, Settings, About, Migration,
Boot — plus the `Screen` base and the `ScreenManager`. Seven of them print button hints, and
the hints name the buttons the case prints (`UP`, `DOWN`, `SELECT`, `BACK`), never the SDK's
`L1`/`R1`. List and Boot do not: List names SELECT in the row text when the list is empty and
otherwise leaves the act to the lit arcs, and Boot has a single act with no hint for it.

## Tests, in four layers

| Layer | Command | What it proves |
|---|---|---|
| Portable core | `bash render/release-check.sh --only host`, or the cmake commands in `../README.md` | data, filters, saved sets, the message copy — 657 assertions |
| Bake driver | `python3 -m unittest discover -s scripts/tests -t scripts` | the bake, which is the one component that can overwrite the shipped programme |
| Bridge | `python3 -m unittest discover -s bridge/tests -t bridge` | the parsers, against real-feed fixtures |
| Simulator | `python3 tools/walkthrough.py --depth 2` | every button at every depth, and that each press changes the screen |

`render/release-check.sh` is the gate, and it is the only description of it: it runs the first
three, then the arm build and `scripts/package-app.sh`, and names any step it had to skip and
why. The walkthrough is separate because it is slower and needs the simulator image.

## Adding a screen

1. `screens/YourScreen.{hpp,cpp}`, a `Screen` subclass with `onKey` and `onShow`.
2. Register it in `ScreenManager`.
3. If it needs data the GUI does not hold, a request message in `Messages.hpp` and an answer
   from `Service.cpp`. If the GUI can already answer it, read the model instead.

## What is deliberately not here

No logging framework beyond the SDK's, no JSON at run time, no dynamic allocation in the
message path, no touch, no network, and no settings for anything the user cannot change.
Each of those was considered and left out, not forgotten.
