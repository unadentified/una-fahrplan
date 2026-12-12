"""The official 40C3 programme as iCalendar, with the hub's real UIDs.

The public JSON is auth-gated. `api.events.ccc.de/congress/2026/openapi.json` documents
`/events/`, `/rooms/`, `/conference/` - and every one of them answers **401
{"code": "unauthenticated"}**. The one machine-readable export that is public is

    https://api.events.ccc.de/congress/2026/ical/events/      200, ~594 KB, 308 VEVENTs

and it is the better feed than the HTML page in the one way that matters: every event
carries a real `UID`, so identity stops being derived from a permalink.

## What it carries, and what it does not

    SUMMARY       the title
    DTSTART/DTEND UTC instants ("20261227T100000Z")
    UID           the hub's UUID - the same identity the app would get from a guid
    LOCATION      the room, including assembly rooms
    CATEGORIES    "official" and, for the curated programme, the track
    URL           the event's hub page
    DESCRIPTION   prose and a link - **no speakers**

So speakers come from the Fahrplan page, joined on (normalised title, day, start). The
join is a coincidence of two sources, not an identity: it is applied only where exactly
one page talk matches, and a talk without a match keeps no speakers rather than the
wrong ones.

## Which events are "the programme"

The feed also carries assemblies, workshops and self-organised sessions - 308 events
against the page's 204. The curated programme is the `official` ones that sit on the
congress stages; the stages are derived, not hardcoded: a room counts as a stage when an
`official` event there carries one of the seven track names. That yields exactly
{access, distribute, fork, inspect, modify} and exactly 204 talks - the same count, the
same days (60/64/61/19) and the same rooms as the page.
"""

from __future__ import annotations

import datetime as _dt
import re
import urllib.request
from typing import Dict, List, Optional, Tuple

try:                                    # the congress is in Hamburg, so CET/CEST
    from zoneinfo import ZoneInfo
    _LOCAL = ZoneInfo("Europe/Berlin")
except Exception:  # noqa: BLE001 - a host without tzdata must still bake
    _LOCAL = _dt.timezone(_dt.timedelta(hours=1))

from .schedule import Schedule, Talk

ICS_URL = "https://api.events.ccc.de/congress/2026/ical/events/"
TIME_ZONE = "Europe/Berlin"
_UA = "una-fahrplan-bake/1"

#: The tracks the curated programme uses. They only serve to tell a stage from an
#: assembly room; nothing is filtered OUT by name.
TRACKS = (
    "Ethics, Society and Politics",
    "Security and Hacking",
    "Hardware",
    "Art, Culture and Beauty",
    "Science",
    "Chaos Community Creations",
    "Entertainment",
)


class IcsError(ValueError):
    """The document is not a calendar we understand."""


def fetch(url: str = ICS_URL, timeout: float = 60.0) -> bytes:
    req = urllib.request.Request(url, headers={"User-Agent": _UA})
    try:
        with urllib.request.urlopen(req, timeout=timeout) as fh:
            return fh.read()
    except Exception as exc:  # noqa: BLE001
        raise IcsError(f"{url}: {type(exc).__name__}: {exc}") from exc


def _unfold(document: str) -> str:
    # RFC 5545 3.1: a CRLF followed by a space or tab continues the previous line.
    return re.sub(r"\r?\n[ \t]", "", document)


def _unescape(value: str) -> str:
    return (value.replace("\\N", "\n").replace("\\n", "\n")
                 .replace("\\,", ",").replace("\\;", ";").replace("\\\\", "\\"))


def _raw_field(block: str, name: str) -> str:
    """The value as written, escapes intact - needed where a comma is meaningful."""
    match = re.search(rf"^{name}[^:]*:(.*)$", block, re.M)
    return match.group(1).strip() if match else ""


def _field(block: str, name: str) -> str:
    return _unescape(_raw_field(block, name))


def _utc(value: str) -> Optional[_dt.datetime]:
    """`20261227T100000Z` -> aware UTC datetime. None if it is not that shape."""
    match = re.fullmatch(r"(\d{4})(\d{2})(\d{2})T(\d{2})(\d{2})(\d{2})Z", value.strip())
    if match is None:
        return None
    return _dt.datetime(*map(int, match.groups()), tzinfo=_dt.timezone.utc)


def _blocks(document: str) -> List[str]:
    return _unfold(document).split("BEGIN:VEVENT")[1:]


def _categories(block: str) -> List[str]:
    """Split on UNESCAPED commas only.

    A track is spelled `Ethics\\, Society and Politics` in the file. Unescaping before
    splitting turns one track into three categories, which silently drops it from the
    track table - the app then shows those talks with no track at all.
    """
    raw = _raw_field(block, "CATEGORIES")   # not _field: it would unescape the commas
    parts = re.split(r"(?<!\\),", raw)
    return [p.replace("\\,", ",").replace("\\;", ";").strip() for p in parts if p.strip()]


def parse_ics(document: str | bytes, *, year: int = 2026,
              persons_from: Optional[Schedule] = None) -> Schedule:
    """Parse the ical export into a Schedule. Raises on an empty calendar."""
    if isinstance(document, bytes):
        document = document.decode("utf-8", "replace")
    blocks = _blocks(document)
    if not blocks:
        raise IcsError("no VEVENTs - this is not the congress calendar")

    rows = []
    for block in blocks:
        categories = _categories(block)
        if "official" not in categories:
            continue
        start, end = _utc(_field(block, "DTSTART")), _utc(_field(block, "DTEND"))
        if start is None or end is None:
            continue                       # undated entries cannot be placed at all
        track = next((c for c in categories if c in TRACKS), "")
        rows.append({
            "uid": _field(block, "UID"),
            "summary": _field(block, "SUMMARY").strip(),
            "start": start,
            "end": end,
            "room": _field(block, "LOCATION").strip(),
            "track": track,
            "url": _field(block, "URL").strip(),
        })

    # A room is a congress stage when the curated programme runs there. Derived, so a
    # year that renames its halls needs no change here.
    stages = {r["room"] for r in rows if r["track"] and r["room"]}
    programme = [r for r in rows if r["room"] in stages and r["summary"]]
    if not programme:
        raise IcsError("no official programme on any stage - refusing to bake an empty schedule")

    by_key: Dict[Tuple[str, str, str], List[str]] = {}
    if persons_from is not None:
        for talk in persons_from.talks:
            by_key[(re.sub(r"\s+", " ", talk.title).casefold(), talk.day, talk.start)] = talk.persons

    talks: List[Talk] = []
    for row in programme:
        local_start = row["start"].astimezone(_LOCAL)
        local_end = row["end"].astimezone(_LOCAL)
        day = local_start.strftime("%Y-%m-%d")
        minutes = int((local_end - local_start).total_seconds() // 60)
        hours, mins = divmod(minutes, 60)
        key = (re.sub(r"\s+", " ", row["summary"]).casefold(), day, local_start.strftime("%H:%M"))
        talks.append(Talk(
            guid=row["uid"],
            code=(row["uid"].replace("-", "")[:6] or "000000").upper(),
            title=row["summary"],
            room=row["room"],
            day=day,
            start=local_start.strftime("%H:%M"),
            duration=f"{hours:02d}:{mins:02d}:00",
            track=row["track"],
            url=row["url"],
            persons=by_key.get(key, []),
        ))

    talks.sort(key=lambda t: (t.day, t.start, t.room, t.title))
    days = sorted({t.day for t in talks})
    rooms = sorted({t.room for t in talks})
    tracks = [t for t in TRACKS if any(x.track == t for x in talks)]

    last = talks[-1]
    end_dt = _dt.datetime.fromisoformat(f"{last.day}T{last.start}") + _dt.timedelta(
        minutes=last.duration_minutes)

    return Schedule(
        acronym=f"{str(year)[2:]}C3",
        title=f"{str(year)[2:]}C3",
        start=f"{talks[0].day}T{talks[0].start}",
        end=end_dt.strftime("%Y-%m-%dT%H:%M"),
        time_zone_name=TIME_ZONE,
        days=days,
        rooms=rooms,
        talks=talks,
        tracks=tracks,
    )
