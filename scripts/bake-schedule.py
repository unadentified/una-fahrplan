#!/usr/bin/env python3
"""Fetch the congress feed, compact it, and compile it into the app.

This is the whole bake in one command, so CI has one thing to call and a reader has one
place to look:

    fetch schedule.json  ->  bridge (parse + emit wire)  ->  embed-schedule.py  ->  .c

Not published is a NORMAL outcome, not a failure. The 40C3 feed returned 404 for weeks
before the event, and `DATA-SOURCE.md` records that the client must treat it that way -
so a 404 leaves the committed programme alone and exits 0. A build that failed whenever
the congress had not published yet would be red for most of the year and would train
everyone to ignore it.

Usage
    scripts/bake-schedule.py                    # the year in --year or $CONGRESS_YEAR
    scripts/bake-schedule.py --year 2026
    scripts/bake-schedule.py --feed local.json  # skip the network (tests, CI dry runs)
    scripts/bake-schedule.py --check            # fetch and report, write nothing

Exit codes: 0 baked or nothing to do, 1 a real failure (bad feed, unreachable host that
is not a 404), 2 bad usage.
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BRIDGE = ROOT / "bridge"
OUT = ROOT / "app" / "Software" / "Libs" / "Sources" / "Generated" / "ScheduleData.c"

#: Where the watcher is told the programme came from, in the generated file's header.
DEFAULT_YEAR = 2026


def fetch(url: str, timeout: float = 30.0):
    """(bytes, None) or (None, reason). A 404 is reported, not raised - see the module doc."""
    req = urllib.request.Request(url, headers={"User-Agent": "una-fahrplan-bake/1"})
    try:
        with urllib.request.urlopen(req, timeout=timeout) as fh:
            return fh.read(), None
    except urllib.error.HTTPError as e:
        return None, f"HTTP {e.code}"
    except Exception as e:  # noqa: BLE001 - report the condition, do not crash the build
        return None, f"{type(e).__name__}: {e}"


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--year", type=int, default=None,
                    help=f"congress year (default: ${'CONGRESS_YEAR'} or {DEFAULT_YEAR})")
    ap.add_argument("--feed", help="read the feed from a file instead of the network")
    ap.add_argument("-o", "--out", default=str(OUT), help="the .c file to write")
    ap.add_argument("--check", action="store_true",
                    help="fetch and report what would change; write nothing")
    args = ap.parse_args(argv)

    sys.path.insert(0, str(BRIDGE))
    from fahrplan_bridge import schedule as S  # noqa: E402  (path is set above)
    from fahrplan_bridge import wire           # noqa: E402

    import os
    year = args.year or int(os.environ.get("CONGRESS_YEAR") or DEFAULT_YEAR)
    url = S.schedule_url(year)

    if args.feed:
        payload = json.loads(Path(args.feed).read_text(encoding="utf-8"))
        print(f"bake-schedule: feed from {args.feed}")
    else:
        print(f"bake-schedule: fetching {url}")
        raw, why = fetch(url)
        if raw is None:
            if why == "HTTP 404":
                # The congress has not published yet. Normal; keep what is committed.
                print(f"  not published yet ({why}) - keeping the committed programme")
                return 0
            print(f"  could not fetch: {why}", file=sys.stderr)
            return 1
        payload = json.loads(raw)

    try:
        programme = S.parse_schedule(payload)
    except Exception as e:  # noqa: BLE001
        print(f"  the feed is not a schedule we understand: {e}", file=sys.stderr)
        return 1

    text = wire.emit(programme)
    print(f"  {programme.talk_count if hasattr(programme, 'talk_count') else len(programme.talks)}"
          f" talks, {len(text)} bytes of wire text")

    if args.check:
        print("  --check: nothing written")
        return 0

    # Hand the text to the existing generator rather than reimplementing it, so there is
    # one definition of what the C looks like.
    tmp = Path(args.out).with_suffix(".txt.tmp")
    tmp.parent.mkdir(parents=True, exist_ok=True)
    tmp.write_text(text, encoding="utf-8")
    try:
        rc = subprocess.call([sys.executable, str(ROOT / "scripts" / "embed-schedule.py"),
                              str(tmp), "-o", args.out,
                              "--source", url if not args.feed else args.feed])
    finally:
        tmp.unlink(missing_ok=True)
    return rc


if __name__ == "__main__":
    raise SystemExit(main())
