# How this app is put together

Two processes and a fixed set of messages between them. The service owns the data; the GUI
owns the pixels; neither can reach into the other. This note is the map. The *why* of the
app's behaviour lives in [`../README.md`](../README.md) (the programme),
[`SAVED-TALKS.md`](SAVED-TALKS.md) (the user's state) and [`../DEVICE.md`](../DEVICE.md)
(the screen it has to fit on).

## The two processes

```text
FahrplanSvc  (Libs/Sources)          the data: schedule, filters, saved set, storage
      ▲                    │
      │  SDK::send_msg<T>  │  fixed-size messages, ids in Libs/Header/Messages.hpp
      ▼                    ▲
FahrplanGui  (Apps/LVGL-GUI)         the pixels: six screens, one wheel, four buttons
```

The split is the SDK's, not ours: an app ships a service process and one or more GUI
processes, and they exchange `SDK::MessageBase` structs through `DualAppComm`. Every field is
a fixed-width integer or a fixed array, because the transport copies bytes, not objects — no
pointers, no `std::string`, no `std::vector` in a message.

**That is why `SnapshotCopy.hpp` exists.** The GUI keeps its own copy of the last `Snapshot`,
written field by field. Add a field to `Snapshot`, forget the copy, and the GUI silently reads
a default. `snapshotcopy_test.cpp` memcmps a filled struct through the copy to catch exactly
that, and it is the reason the test sets every field to a distinct value rather than a zero.

Message ids: requests to the service are `0x01`–`0x0E`, pushes back are `0x10`–`0x15`, and
they must be unique. Two messages that share an id make one press do two things, depending on
which handler reads it first — so `SET_LIST_MODE` and `USER_ACTIVE` hold different ids, for
example. There are two id gaps where the retired migration pair used to be; ids are not reused.

## The layers

`Libs/` is the portable core: no LVGL, no SDK GUI, no screen. It builds and runs on the host,
which is what makes 657 assertions of it testable in about a second.

| File | What it owns |
|---|---|
| `Service.cpp` | the loop: message in, work, message out; the filters and the list mode |
| `SnapshotBuilder.cpp` | the one place that turns data into messages: `Snapshot`, `ListPage`, `Detail` |
| `Schedule.cpp` / `ScheduleStore.cpp` | the programme, and reading it back off the baked blob |
| `UiSettings.cpp` / `UiSettingsStore.cpp` | the user's state: saved guids, list mode, filters, the mascot switch (now stored but no longer reachable: the Settings screen is gone) |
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
endpoints are [`../DATA-SOURCE.md`](../DATA-SOURCE.md); why the trade is worth making is
[`../README.md`](../README.md).

### The talk's text, next to it

`scripts/embed-abstracts.py` compiles each talk's abstract into `AbstractData.c` too: one raw
DEFLATE stream per talk, joined to the programme by guid at bake time so the wire format does
not change and `kScheduleFileMax` stays 64 KiB. 132.6 KB of prose becomes 80.1 KB.

`AbstractStore` inflates one record on demand with uzlib's `tinflate` (1.5 KB of code, a 1 KiB
ring, both `.bss`), because the message pool is spent: 55 + 144 + 12 + 1 + 4 = 216 bytes
exactly. The window is 1 KiB and the generated file records that, because a stream reaching
further back than the ring is a build mismatch, not bad data - it is reported as
`WindowMismatch` and asserted in the gate. Index entry N **is** talk N: the bake resolved
identity, so a lookup is an array read, not a search.

Cost, stated because the image loads into RAM and code is RAM here: ~80 KB of text replaces
none of the 216-byte pool, and the store adds ~5.7 KB of `.bss`. The alternative - raw text -
is 132 KB and leaves too little heap.

## The user's state

`UiSettings` keeps **one** saved set, keyed on the talk's guid. A guid not in the current
programme is kept, not discarded: the saved list reports `N saved, gone` and the filter's
Clear saved row clears it. [`SAVED-TALKS.md`](SAVED-TALKS.md) is the full design.

The filters (room, track, day) and the list mode (all / saved) are **session state**: they do
not survive a restart. `UiSettingsStore` persists exactly two things — the mascot switch and
the guid-keyed saves — and nothing else. Room, track and list mode
are plain `Service` members (`Service.hpp`), the day filter is a module-level variable in
`SnapshotBuilder`, and none of them is written anywhere, so a restart comes back with every
filter cleared and the list walking the whole programme. Saved **composes** with the filters
rather than ignoring them: saved answers which talks, the filters answer which part of the
programme.

## The screens

`screens/` holds six: Home, List, Detail, Filter, About, Boot — plus
the `Screen` base and the `ScreenManager`. Four of them print button hints — Home, Detail,
Filter and About — and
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

## See also

- [README.md](../README.md) — what the app is, its screens and how it is built
- [SAVED-TALKS.md](SAVED-TALKS.md) — the saved set: identity, storage, clearing
- [DATA-SOURCE.md](../DATA-SOURCE.md) — the feed, its endpoints and its fallbacks
- [DEVICE.md](../DEVICE.md) — the screen and input the UI is designed against
- [docs/manual.md](../docs/manual.md) — the user manual
