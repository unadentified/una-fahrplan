# una-fahrplan

A **Fahrplan** (congress schedule) app for UNA Watch — built for **40C3**, the 40th
Chaos Communication Congress, Hamburg, 27–30 December 2026.

## The idea

The congress programme runs to ~140 talks across several stages over four days, and
the printed/phone schedule is useless when your hands are busy or your phone is in
your bag. The watch should answer two questions with one glance and no scrolling:

- **What's on now, and what's next?**
- **Where do I need to be, and when?**

## Architecture

**The programme is compiled into the app.** The build fetches the feed, the bridge
compacts it, and `scripts/embed-schedule.py` writes the bytes into the binary as C. The
watch reads its own copy: nothing to push, nothing to sideload, no network stack at run
time.

```
fahrplan.events.ccc.de ──HTTPS/JSON──> bridge (compacts to the wire format)
                                             │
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

- `bridge/fahrplan_bridge/schedule.py` — parses the c3voc/pretalx feed
- `scripts/embed-schedule.py` — the wire text, as C
- `DATA-SOURCE.md` — the feed's endpoints and exact shape, all verified live
- `bridge/tests/` — unit tests, including one that parses the **real 38C3 feed**

## Status

| Piece | State |
|---|---|
| Data source, verified against the live host | **done** — `DATA-SOURCE.md` |
| Schedule parser + tests | **done** — bridge suite green, against real-feed fixtures |
| Title splitter, headline + lower line | **done** — rules, not a model; `bridge/fahrplan_bridge/titles.py` |
| Watch app (UNA SDK) | **built** — eight screens; host suite green; the arm build packages a `.uapp` |
| Programme compiled in, no sideloading | **done** — `scripts/embed-schedule.py`, verified byte-for-byte |
| Re-bake + republish when the feed changes | **the CI job** — see `.github/workflows/release.yml` |

**Known blocker, not an error:** the 40C3 schedule is not published yet — the feed
for 2026 returned 404 on 2026-12-07, three weeks before the event. The client must
treat "not yet published" as a normal state. Development is progressing against the
38C3 feed, which uses the identical format.

## Run the tests

```bash
python3 -m unittest discover -s bridge/tests -t bridge
```
