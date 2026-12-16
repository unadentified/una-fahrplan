#!/usr/bin/env python3
"""Fetch a congress programme, compact it, and compile it into the app.

This is the whole bake in one command, so CI has one thing to call and a reader has one
place to look:

    fetch feed  ->  bridge (parse + emit wire)  ->  embed-schedule.py  ->  .c

The adapters, best first:

    events-json  the official v2 export (THE feed since 40C3):
                 https://fahrplan.events.ccc.de/congress/<YEAR>/schedules/fahrplan.v2.json
                 guids, speakers joined by persons[].guid, rooms, tracks, and the
                 conference's own acronym - one document, no cross-source join
    fahrplan     the pre-2026 pretalx export (`.../fahrplan/schedule/export/schedule.json`),
                 kept for older years; 404 for 40C3
    ics          the hub's public calendar: real UIDs, no speakers (joined from the page)
    fahrplan-html the server-rendered page: LAST resort - no identity, so a guid is
                 derived from the permalink
    halfnarp     the pre-scheduling helper (https://halfnarp.events.ccc.de/), which
                 carries NO identity at all, so the app keys its saves on the title

`--source auto` (the default) tries them in that order, so the best programme available
wins and a downgrade is printed rather than silently taken. The v2 JSON first; the page
only when nothing else is published.

A save is keyed on the talk's guid and nothing else, so a source that carries no identity
produces talks the watch cannot save. Halfnarp is that source, and it is the last one
tried; the v2 export carries guids, and the ICS adapter carries real UIDs.

Not published is a NORMAL outcome, not a failure. The 40C3 feed returned 404 for weeks
before the event, and DATA-SOURCE.md records that the client must treat it that way. So
when nothing is published this leaves the committed programme alone and exits 0. A 200
that does not PARSE is the opposite: that is a defect in the feed or in the adapter, and
baking it would ship a programme with talks (and speakers) silently missing.

Usage
    scripts/bake-schedule.py                         # auto: v2 JSON, then the rest
    scripts/bake-schedule.py --source events-json --year 2026
    scripts/bake-schedule.py --source events-json --events local.json   # no network
    scripts/bake-schedule.py --source fahrplan --year 2026
    scripts/bake-schedule.py --source halfnarp
    scripts/bake-schedule.py --feed local.json       # pretalx JSON, no network
    scripts/bake-schedule.py --source halfnarp --page page.html --data talks.json
    scripts/bake-schedule.py --check                 # fetch and report, write nothing

Exit codes: 0 baked or nothing to do, 1 a real failure (bad feed, unreachable host that
is not a 404), 2 bad usage.
"""

from __future__ import annotations

import argparse
import hashlib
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
    next source would replace a programme with real identities by one without any, or ship
    talks whose speakers were never read, and both of those look like success in CI.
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


def _from_events_json(args):
    """(Schedule, label, no_speakers_by_design) or (None, reason, False).

    The PRIMARY source: c3voc's v2 export. It is one self-contained document - guid, room,
    track, speakers and the conference acronym all come from it, so nothing has to be
    joined across two sources.

    `reason` starting with a 404 means the programme is not published yet, which is a
    normal pre-event state. A body that ARRIVES and cannot be parsed is not that: it is a
    rewrite of the export or a defect in the adapter, and falling through to the next
    source would quietly replace a programme with real identities by one without any. So it
    raises BakeFailure, exactly like an unreadable Fahrplan page does in _from_ics.
    """
    from fahrplan_bridge import events_json   # local: sys.path is set up in main()

    if args.events:
        # The header names the FEED, not the path the file happens to sit at: two people who
        # downloaded the same export must bake the same bytes, or the digest that makes
        # their bakes comparable would differ by a temp directory.
        label = events_json.events_url(args.year)
        print(f"bake-schedule: v2 JSON programme from {args.events} (source: {label})")
        raw = Path(args.events).read_bytes()
    else:
        label = events_json.events_url(args.year)
        print(f"bake-schedule: fetching {label}")
        try:
            raw = events_json.fetch(label)
        except events_json.EventsJsonNotFound as exc:
            return None, str(exc), False      # not published: normal, keep what we have
        except events_json.EventsJsonError as exc:
            return None, str(exc), False      # transport fault: a skip, not a defect

    try:
        return events_json.parse(raw), label, False
    except events_json.EventsJsonError as exc:
        raise BakeFailure(
            f"the v2 JSON feed is there but could not be read ({exc}); baking the next "
            "source down would replace a guid-keyed programme with one that has no "
            "identities at all"
        ) from exc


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
    person_records = sum(1 for line in text.splitlines() if line.startswith("PERSON "))
    # DISTINCT PEOPLE, not PERSON records: the wire carries one PERSON line per talk, so
    # the record count is a ceiling of `talks` and says nothing about how many speakers the
    # programme actually credits. The feed's own `persons` list is the honest number, and
    # that is what this reports - it is the figure a reader compares with the feed.
    speakers = len({name for talk in programme.talks for name in talk.persons})
    print(f"  {talks} talks, {speakers} speakers, {person_records} PERSON records, "
          f"{len(text)} bytes of wire text")

    # A PROGRAMME WITH TALKS AND NO SPEAKERS IS A BUG, NOT A PROGRAMME. It is what a broken
    # page parse produces, and the count that would prove it stays in the generated file's
    # header where nobody reads it - so the bake refuses to write one. The exception is a
    # source that carries no speakers BY DESIGN, and it has to say so: see _from_ics.
    if talks > 0 and speakers == 0:
        if not speakers_by_design:
            print(f"  refusing to bake: {talks} talks but 0 speakers - the source was "
                  f"readable and its speakers were not, which is a parse failure and not "
                  f"a programme ({label})", file=sys.stderr)
            return 1
        print("  no speakers by design for this source - baking anyway, as stated above")
    elif talks > 0 and speakers_by_design:
        print(f"  note: {speakers} speakers were joined even though the source was "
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
    if rc != 0:
        return rc
    rc = _bake_abstracts(programme, args, label)
    if rc == 0:
        # A NAME FOR THE BAKED PROGRAMME, not for the feed. Two people who fetched the same
        # bytes and ran the same script get the same digest; a different one means either a
        # different feed or a different tree, and the feed hash in the release tells them
        # which. Printed last, so a reader can copy one line and compare it.
        print(f"  programme digest: {_digest(args.out)}")
    return rc


def _digest(out: str) -> str:
    """sha256 over the two files this bake writes, in a fixed order."""
    h = hashlib.sha256()
    for path in (Path(out), Path(out).with_name("AbstractData.c")):
        h.update(path.read_bytes())
    return h.hexdigest()[:16]


def _bake_abstracts(programme, args, label: str) -> int:
    """Write the talks' text beside the programme, from the SAME programme object.

    Not a second fetch and not a second parse: `Talk.abstract` is already carried by the
    bridge, and the order of `programme.talks` is the order of the wire's GUID records - the
    order the app indexes by. Two files baked from two reads of one feed is exactly the drift
    this avoids.

    A programme with no text at all still writes the file, empty: leaving a previous
    AbstractData.c behind would leave an index longer than the programme it describes, and
    entry N would point at text for a talk that no longer exists.
    """
    # Loaded by PATH, not imported by name: the file is embed-abstracts.py, and a hyphen is
    # not importable. Calling it as a subprocess would be the alternative, but it would need
    # the feed again, and the whole point is that this runs from the programme already parsed.
    import importlib.util

    spec = importlib.util.spec_from_file_location(
        "embed_abstracts", ROOT / "scripts" / "embed-abstracts.py")
    if spec is None or spec.loader is None:
        print("  abstracts: cannot load scripts/embed-abstracts.py", file=sys.stderr)
        return 1
    ea = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(ea)

    order = [t.guid.replace("-", "").lower() for t in programme.talks]
    texts = {g: t.abstract for g, t in zip(order, programme.talks)}
    try:
        text, stats = ea.generate(order, texts, label)
    except ValueError as exc:
        print(f"  abstracts: {exc}", file=sys.stderr)
        return 1

    out = Path(args.out).with_name("AbstractData.c")
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(text, encoding="utf-8")
    # A programme with no text at all divides by zero here, and that case is real: a feed
    # that published nothing still bakes.
    pct = (stats["packed"] * 100.0 / stats["raw"]) if stats["raw"] else 0.0
    print(f"  abstracts: {stats['talks']} talks, {stats['raw']} -> {stats['packed']} bytes "
          f"({pct:.0f}% of raw), {stats['empty']} without")
    return 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--source",
                    choices=("auto", "events-json", "fahrplan", "ics", "fahrplan-html",
                             "halfnarp"),
                    default="auto",
                    help="which programme to bake (default: auto = the v2 JSON, then the "
                         "legacy export, the ical export, the Fahrplan page, Halfnarp)")
    ap.add_argument("--year", type=int, default=None,
                    help=f"congress year (default: ${'CONGRESS_YEAR'} or {DEFAULT_YEAR})")
    ap.add_argument("--events", help="read the v2 JSON programme from a file instead of the network")
    ap.add_argument("--feed", help="read the pretalx Fahrplan feed from a file instead of the network")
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

    # Best first. The v2 export is the official programme and carries everything; each step
    # down loses something (identity, then rooms, then speakers), so the order is a quality
    # order and the page is the last resort it now is.
    # (--source name, what the log calls it, how to read it)
    attempts = [
        ("events-json", "v2 JSON feed", lambda: _from_events_json(args)),
        ("fahrplan", "pretalx JSON feed", lambda: _from_fahrplan(args, S)),
        ("ics", "ical export", lambda: _from_ics(args)),
        ("fahrplan-html", "Fahrplan page", lambda: _from_fahrplan_html(args)),
        ("halfnarp", "Halfnarp programme", lambda: _from_halfnarp(args, halfnarp)),
    ]
    if args.source != "auto":
        attempts = [a for a in attempts if a[0] == args.source]

    published = False
    reason = "no source was tried"
    name = attempts[0][1]
    try:
        for _source, name, take in attempts:
            programme, label, by_design = take()
            if programme is not None:
                return _bake(programme, label, args, wire, speakers_by_design=by_design)
            reason = label
            if args.source != "auto":
                if "404" in label:
                    # The congress has not published yet. Normal; keep what is committed.
                    print(f"  not published yet ({label}) - keeping the committed programme")
                    return 0
                print(f"  could not read the {name}: {label}", file=sys.stderr)
                return 1
            print(f"  {name} not available ({label}) - trying the next source")
            if "404" in label:
                published = True
    except BakeFailure as exc:
        # A source READ and its programme would be wrong. Loud, non-zero, and no fallback:
        # the next source down is a different programme, with no identities at all.
        print(f"bake-schedule: FAILED: {exc}", file=sys.stderr)
        return 1

    if args.source == "auto" and published:
        # Nothing is published anywhere. Keep the committed programme rather than fail.
        print(f"  nothing published - keeping the committed programme "
              f"(last source said: {reason})")
        return 0
    print(f"  could not read the {name}: {reason}", file=sys.stderr)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
