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

**Why compiled in rather than shipped beside the app.** The store archive holds exactly
the `.uapp`, `icon.png` and `app-manifest.json` (`Docs/deploy.md`), and a `.uapp` is a
plain binary rather than a container — so there is no channel for a data file, and the
alternative is asking the wearer to sideload one. Compiling it in is what makes the app
useful on first launch with no user action at all.

**The trade-off, stated plainly: a programme update is an app update.** Nothing delivers
a newer schedule at run time, so the CI job that re-bakes the feed and republishes is the
update mechanism. The wearer's own state — saved talks, preferences — lives in
`UiSettingsStore`, separately from the programme, so an update cannot lose it.

- `bridge/fahrplan_bridge/schedule.py` — parses the c3voc/pretalx feed
- `bridge/fahrplan_bridge/titles.py` — splits a talk title into a headline and a lower line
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
