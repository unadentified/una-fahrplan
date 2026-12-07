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

Same shape as `una-opengym`, for the same reason: **the watch has no network
stack.** A phone-side bridge fetches and compacts the feed; the watch renders a
fixed-size snapshot of it.

```
fahrplan.events.ccc.de ──HTTPS/JSON──> bridge (Python, this repo)
                                             │  compact, fixed-size
                                             ▼
                                    watch app (.uapp)
```

- `bridge/fahrplan_bridge/schedule.py` — parses the c3voc/pretalx feed
- `DATA-SOURCE.md` — the feed's endpoints and exact shape, all verified live
- `bridge/tests/` — unit tests, including one that parses the **real 38C3 feed**

## Status

| Piece | State |
|---|---|
| Data source, verified against the live host | **done** — `DATA-SOURCE.md` |
| Schedule parser + tests | **done** — 14/14 passing |
| Watch app (UNA SDK) | not started |
| Bridge CLI / transport | not started |

**Known blocker, not an error:** the 40C3 schedule is not published yet — the feed
for 2026 returned 404 on 2026-12-07, three weeks before the event. The client must
treat "not yet published" as a normal state. Development is progressing against the
38C3 feed, which uses the identical format.

## Run the tests

```bash
python3 -m unittest discover -s bridge/tests -t bridge
```
