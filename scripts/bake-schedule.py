#!/usr/bin/env python3
"""Fetch a congress programme, compact it, and compile it into the app.

This is the whole bake in one command, so CI has one thing to call and a reader has one
place to look:

    fetch feed  ->  bridge (parse + emit wire)  ->  embed-schedule.py  ->  .c

Two sources can supply the programme, chosen with --source:

    fahrplan   the official pretalx feed
               (https://fahrplan.events.ccc.de/congress/<YEAR>/fahrplan/.../schedule.json)
               - carries a guid per talk, which the app keys saves on
    halfnarp   the pre-scheduling helper (https://halfnarp.events.ccc.de/), live for 40C3
               while the official feed is 404 - carries NO identity, so the app keys its
               saves on the normalised title
    auto       (the default) prefer the official feed, fall back to Halfnarp when it is
               not published yet

Both sources are read into the same wire format, and the app decides how to key a save
from whether the talks carry identities at all. A programme the feed supplies is
guid-keyed; a Halfnarp programme is title-keyed; and when a guid-keyed programme arrives
after title-keyed saves exist, the app OFFERS to carry them over (see SavedMigration).
Nothing migrates silently.

Not published is a NORMAL outcome, not a failure. The 40C3 feed returned 404 for weeks
before the event, and DATA-SOURCE.md records that the client must treat it that way. So
when nothing is published this leaves the committed programme alone and exits 0.

Usage
    scripts/bake-schedule.py                         # auto: feed, else Halfnarp
    scripts/bake-schedule.py --source fahrplan --year 2026
    scripts/bake-schedule.py --source halfnarp
    scripts/bake-schedule.py --feed local.json       # fahrplan JSON, no network
    scripts/bake-schedule.py --source halfnarp --page page.html --data talks.json
    scripts/bake-schedule.py --check                 # fetch and report, write nothing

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


class BakeFailure(RuntimeError):
    """A source was READABLE but the programme it would produce is defective.

    Not the same thing as "this source is not published", which is a normal outcome and a
    reason to keep the committed programme. This one STOPS the bake: falling through to the
    next source would replace a guid-keyed programme with a title-keyed one, or ship talks
    whose speakers were never read, and both of those look like success in CI.
    """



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


def _from_fahrplan(args, S):
    """(Schedule, label, no_speakers_by_design) or (None, reason, False).

    `reason` is 'HTTP 404' when the year is not published - a normal outcome, not a fault.
    """
    if args.feed:
        print(f"bake-schedule: fahrplan feed from {args.feed}")
        try:
            payload = json.loads(Path(args.feed).read_text(encoding="utf-8"))
            return S.parse_schedule(payload), args.feed, False
        except Exception as e:  # noqa: BLE001
            return None, f"the feed is not a schedule we understand: {e}", False

    url = S.schedule_url(args.year)
    print(f"bake-schedule: fetching {url}")
    raw, why = fetch(url)
    if raw is None:
        return None, why, False
    try:
        return S.parse_schedule(json.loads(raw)), url, False
    except Exception as e:  # noqa: BLE001
        return None, f"the feed is not a schedule we understand: {e}", False


def _from_halfnarp(args, halfnarp):
    """(Schedule, label, no_speakers_by_design) or (None, reason, False).

    The talks come from the JSON the page itself loads; the track-id legend comes from
    the page. Both are documented in bridge/fahrplan_bridge/halfnarp.py.
    """
    if args.page:
        page, page_label = Path(args.page).read_bytes(), args.page
    else:
        page_label = halfnarp.HALFNARP_PAGE_URL
        print(f"bake-schedule: fetching {page_label}")
        try:
            page = halfnarp.fetch(page_label)
        except halfnarp.HalfnarpError as e:
            return None, str(e), False

    if args.data:
        data, label = Path(args.data).read_bytes(), args.data
    else:
        label = halfnarp.HALFNARP_DATA_URL
        print(f"bake-schedule: fetching {label}")
        try:
            data = halfnarp.fetch(label)
        except halfnarp.HalfnarpError as e:
            return None, str(e), False

    try:
        return halfnarp.parse_halfnarp(data, halfnarp.parse_tracks(page)), label, False
    except Exception as e:  # noqa: BLE001
        return None, f"the Halfnarp payload is not one we understand: {e}", False


def _from_fahrplan_html(args):
    """(Schedule, label, no_speakers_by_design) or (None, reason, False).

    The JSON export the bridge was written against is gone for 40C3 (404), while the
    programme is published - so the server-rendered page is the feed. See
    bridge/fahrplan_bridge/fahrplan_html.py for what the page does and does not carry.
    """
    from fahrplan_bridge import fahrplan_html   # local: sys.path is set up in main()

    if args.html:
        label = args.html
        print(f"bake-schedule: fahrplan page from {label}")
        raw = Path(label).read_bytes()
    else:
        label = fahrplan_html.page_url(args.year)
        print(f"bake-schedule: fetching {label}")
        try:
            raw = fahrplan_html.fetch(label)
        except fahrplan_html.FahrplanHtmlError as exc:
            return None, str(exc), False
    try:
        return fahrplan_html.parse_page(raw, year=args.year), label, False
    except fahrplan_html.FahrplanHtmlError as exc:
        return None, str(exc), False


def _from_ics(args):
    """(Schedule, label, no_speakers_by_design) or (None, reason, False).

    The only PUBLIC machine-readable export: the hub's JSON API answers 401 for every
    endpoint, while this calendar carries the hub's real UIDs. Speakers are not in it,
    so the Fahrplan page is read too - but only to join names on (title, day, start).

    TWO DIFFERENT FAILURES OF THAT JOIN, and they must not end the same way:

    * the page is NOT PUBLISHED (404). A year whose programme is not out yet has a
      calendar of events and no overview page. Nothing joins and nothing should: the
      programme is complete for what it is, so this says so out loud and bakes.
    * the page is THERE but this module cannot read it - markup changed, or the parse
      found no events. Then the calendar's talks would ship with ZERO speakers while
      looking like a successful bake, which is exactly the 32,568-byte programme with
      `PERSON 202 -> 0` that this guard exists for. So it STOPS the bake instead of
      falling through to a source that would silently replace the guid-keyed programme.
    """
    from fahrplan_bridge import fahrplan_html, ics   # local: sys.path is set up in main()

    print(f"bake-schedule: fetching {ics.ICS_URL}")
    try:
        raw = Path(args.ics).read_bytes() if args.ics else ics.fetch()
    except (ics.IcsError, OSError) as exc:
        return None, str(exc), False

    persons_from = None
    speakers_by_design = False
    try:
        page = Path(args.html).read_bytes() if args.html else fahrplan_html.fetch()
        persons_from = fahrplan_html.parse_page(page, year=args.year)
    except fahrplan_html.FahrplanHtmlNotFound as exc:
        speakers_by_design = True
        print(f"  speakers: the Fahrplan page is not published yet ({exc})")
        print("  speakers: this programme has NO speakers by design - the calendar "
              "carries none, and there is no page to join them from")
    except fahrplan_html.FahrplanHtmlError as exc:
        raise BakeFailure(
            "the Fahrplan page is there but could not be read "
            f"({exc}); the calendar has no speakers of its own, so baking it now would "
            "ship talks with no speakers and no error"
        ) from exc

    try:
        label = args.ics or ics.ICS_URL
        programme = ics.parse_ics(raw, year=args.year, persons_from=persons_from)
    except (ics.IcsError, OSError) as exc:
        return None, str(exc), speakers_by_design
    return programme, label, speakers_by_design


def _bake(programme, label, args, wire, *, speakers_by_design: bool = False) -> int:
    """Emit the programme and hand it to embed-schedule.py. Returns an exit code."""
    text = wire.emit(programme)
    talks = len(programme.talks)
    persons = sum(1 for line in text.splitlines() if line.startswith("PERSON "))
    print(f"  {talks} talks, {persons} speakers, {len(text)} bytes of wire text")

    # A PROGRAMME WITH TALKS AND NO SPEAKERS IS A BUG, NOT A PROGRAMME. It is what a broken
    # page parse produces, and the count that would prove it stays in the generated file's
    # header where nobody reads it - so the bake refuses to write one. The exception is a
    # source that carries no speakers BY DESIGN, and it has to say so: see _from_ics.
    if talks > 0 and persons == 0:
        if not speakers_by_design:
            print(f"  refusing to bake: {talks} talks but 0 speakers - the source was "
                  f"readable and its speakers were not, which is a parse failure and not "
                  f"a programme ({label})", file=sys.stderr)
            return 1
        print("  no speakers by design for this source - baking anyway, as stated above")
    elif talks > 0 and speakers_by_design:
        print(f"  note: {persons} speakers were joined even though the source was "
              f"expected to carry none")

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
                              str(tmp), "-o", args.out, "--source", label])
    finally:
        tmp.unlink(missing_ok=True)
    return rc


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--source", choices=("auto", "fahrplan", "ics", "fahrplan-html", "halfnarp"),
                    default="auto",
                    help="which programme to bake (default: auto = JSON feed, else the "
                         "Fahrplan page, else Halfnarp)")
    ap.add_argument("--year", type=int, default=None,
                    help=f"congress year (default: ${'CONGRESS_YEAR'} or {DEFAULT_YEAR})")
    ap.add_argument("--feed", help="read the Fahrplan feed from a file instead of the network")
    ap.add_argument("--data", help="read the Halfnarp payload from a file instead of the network")
    ap.add_argument("--page", help="read the Halfnarp page (track legend) from a file")
    ap.add_argument("--html", help="read the Fahrplan page from a file instead of the network")
    ap.add_argument("--ics", help="read the ical export from a file instead of the network")
    ap.add_argument("-o", "--out", default=str(OUT), help="the .c file to write")
    ap.add_argument("--check", action="store_true",
                    help="fetch and report what would change; write nothing")
    args = ap.parse_args(argv)

    sys.path.insert(0, str(BRIDGE))
    from fahrplan_bridge import halfnarp          # noqa: E402  (path is set above)
    from fahrplan_bridge import schedule as S     # noqa: E402
    from fahrplan_bridge import wire              # noqa: E402

    import os
    args.year = args.year or int(os.environ.get("CONGRESS_YEAR") or DEFAULT_YEAR)

    fahrplan_why = None
    try:
        # Order: the pretalx JSON export, then the calendar that carries real UIDs, then
        # the server-rendered page, then Halfnarp. Each step says why it was skipped, so a
        # silent downgrade is visible; a BakeFailure is NOT a skip and ends the run.
        if args.source in ("auto", "fahrplan"):
            programme, label, by_design = _from_fahrplan(args, S)
            if programme is not None:
                return _bake(programme, label, args, wire, speakers_by_design=by_design)
            fahrplan_why = label
            if args.source == "fahrplan":
                if fahrplan_why == "HTTP 404":
                    # The congress has not published yet. Normal; keep what is committed.
                    print("  not published yet (HTTP 404) - keeping the committed programme")
                    return 0
                print(f"  could not fetch: {fahrplan_why}", file=sys.stderr)
                return 1
            print(f"  JSON feed not available ({fahrplan_why}) - trying the ical export")

        if args.source in ("auto", "ics"):
            programme, label, by_design = _from_ics(args)
            if programme is not None:
                return _bake(programme, label, args, wire, speakers_by_design=by_design)
            ics_why = label
            if args.source == "ics":
                print(f"  could not read the ical export: {ics_why}", file=sys.stderr)
                return 1
            print(f"  ical export not readable ({ics_why}) - trying the Fahrplan page")

        if args.source in ("auto", "fahrplan-html"):
            programme, label, by_design = _from_fahrplan_html(args)
            if programme is not None:
                return _bake(programme, label, args, wire, speakers_by_design=by_design)
            page_why = label
            if args.source == "fahrplan-html":
                print(f"  could not read the Fahrplan page: {page_why}", file=sys.stderr)
                return 1
            print(f"  Fahrplan page not readable ({page_why}) - trying Halfnarp")

        programme, label, by_design = _from_halfnarp(args, halfnarp)
        if programme is not None:
            return _bake(programme, label, args, wire, speakers_by_design=by_design)
    except BakeFailure as exc:
        # A source READ and its programme would be wrong. Loud, non-zero, and no fallback:
        # the next source down is a different programme (title-keyed, no identities).
        print(f"bake-schedule: FAILED: {exc}", file=sys.stderr)
        return 1

    if args.source == "auto" and fahrplan_why == "HTTP 404":
        # Nothing is published anywhere. Keep the committed programme rather than fail.
        print(f"  nothing published (fahrplan 404, halfnarp: {label}) - "
              f"keeping the committed programme")
        return 0
    print(f"  could not read the Halfnarp programme: {label}", file=sys.stderr)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
