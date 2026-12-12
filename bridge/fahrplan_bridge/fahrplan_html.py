"""Parse the official 40C3 Fahrplan page into a Schedule.

Why this exists: the pretalx export the bridge was written against
(`.../fahrplan/schedule/export/schedule.json`) is **gone** for 40C3 - it answers 404,
while the programme is published and complete. The 2026 Fahrplan is server-rendered
HTML: no JSON endpoint, no `schedule.xml`, no `.ics`. Checked, not assumed:

    /congress/2026/fahrplan/                      200, 430 KB, programme inline
    /congress/2026/fahrplan/schedule.json         404
    /congress/2026/fahrplan/schedule/export/*     404
    pretalx.c3voc.de/40c3/(schedule|api)/...      404
    performance entries on the page               4 resources, no data fetch

So the page IS the feed. This module reads it.

## What the page gives, and what it does not

Each talk is one `<a class="... event ... fp-track-<slug>">` whose `style` carries the
slot as grid coordinates:

    grid-row-start: slice-2026-12-27_11-00; grid-column: room-0;
    grid-row-end:   slice-2026-12-27_11-30

Inside: `<h3>` title, an optional `<p>` of speakers, a `track-fg` span with the track's
display name, and an `fp-room` span with the room.

It gives **no identity**: no guid, no code, no UUID anywhere on the overview or the
event pages (checked: the only UUIDs on an event page belong to its "related talks"
cards). The app cannot save a talk without a guid, so one is derived:

    guid = uuid5(NAMESPACE_URL, <canonical permalink of the event>)

That is the same UUID-v5 construction the pretalx feed used, and it is stable as long
as the slug is - the slug comes from the title, so a RETITLED talk becomes a different
talk. That is the honest cost of a feed without identity, and it is why the app still
offers its title-keyed migration once instead of silently forgetting saves.

`code` is a parser token, not an identity: the wire format's TALK line has a code field
and the watch's tokeniser cannot skip an empty one without swallowing the first word of
the title. The page publishes no codes, so the first six hex digits of the guid are
used. The app stores the code but never displays it, and nothing keys on it (the feed's
own codes are reused across slots - see SAVED-TALKS.md).
"""

from __future__ import annotations

import datetime as _dt
import html as _html
import re
import urllib.request
import uuid
from typing import Dict, List, Optional, Tuple

from .schedule import Schedule, Talk

#: The page that carries the programme. Not an export - there is none any more.
PAGE_URL = "https://fahrplan.events.ccc.de/congress/{year}/fahrplan/"

#: Congress is in Hamburg; the page publishes wall-clock times with no offset, exactly
#: like the pretalx feed did, so the bridge resolves them with a real tz database.
TIME_ZONE = "Europe/Berlin"

_UA = "una-fahrplan-bake/1"

_EVENT_RE = re.compile(
    r'<a href="(?P<href>/congress/\d{4}/fahrplan/event/(?P<slug>[^/"]+)/)"'
    r'(?P<attrs>.*?)>(?P<body>.*?)</a>',
    re.S,
)
_START_RE = re.compile(r"grid-row-start:\s*slice-(\d{4})-(\d{2})-(\d{2})_(\d{2})-(\d{2})")
_END_RE = re.compile(r"grid-row-end:\s*slice-(\d{4})-(\d{2})-(\d{2})_(\d{2})-(\d{2})")
_COL_RE = re.compile(r"grid-column:\s*room-(\d+)")
_TITLE_RE = re.compile(r"<h3[^>]*>(.*?)</h3>", re.S)
_PEOPLE_RE = re.compile(r'<p class="mt-1[^"]*text-body"[^>]*>(.*?)</p>', re.S)
_TRACK_RE = re.compile(r'<span class="flex-grow font-medium track-fg"[^>]*>(.*?)</span>', re.S)
_ROOM_RE = re.compile(r'<span class="[^"]*fp-room[^"]*"[^>]*>(.*?)</span>', re.S)
_TAG_RE = re.compile(r"<[^>]+>")
_ACRONYM_RE = re.compile(r"\b(\d{2}C3)\b")


class FahrplanHtmlError(ValueError):
    """The page is not a Fahrplan programme we understand."""


def page_url(year: int | str) -> str:
    return PAGE_URL.format(year=year)


def fetch(url: Optional[str] = None, timeout: float = 40.0) -> bytes:
    """Fetch the page. Raises FahrplanHtmlError, unlike the bake driver's soft 404."""
    req = urllib.request.Request(url or page_url(2026), headers={"User-Agent": _UA})
    try:
        with urllib.request.urlopen(req, timeout=timeout) as fh:
            return fh.read()
    except Exception as exc:  # noqa: BLE001 - one error type for the caller
        raise FahrplanHtmlError(f"{url or page_url(2026)}: {type(exc).__name__}: {exc}") from exc


def _text(fragment: str) -> str:
    """Tags out, entities in, whitespace collapsed."""
    return re.sub(r"\s+", " ", _html.unescape(_TAG_RE.sub(" ", fragment))).strip()


def _slot(match: re.Match) -> Tuple[str, str]:
    """(YYYY-MM-DD, HH:MM) from a grid coordinate match."""
    y, mo, d, h, mi = match.groups()
    return f"{y}-{mo}-{d}", f"{h}:{mi}"


def _minutes_between(day_a: str, hhmm_a: str, day_b: str, hhmm_b: str) -> int:
    a = _dt.datetime.fromisoformat(f"{day_a}T{hhmm_a}")
    b = _dt.datetime.fromisoformat(f"{day_b}T{hhmm_b}")
    if b < a:                      # a talk that runs past midnight
        b += _dt.timedelta(days=1)
    return int((b - a).total_seconds() // 60)


def parse_page(document: str | bytes, *, year: int | str = 2026) -> Schedule:
    """Parse the Fahrplan page into a Schedule. Raises on a page with no programme."""
    if isinstance(document, bytes):
        document = document.decode("utf-8", "replace")

    talks: List[Talk] = []
    rooms_by_col: Dict[int, str] = {}
    track_order: List[str] = []
    days: List[str] = []

    for match in _EVENT_RE.finditer(document):
        attrs, body, slug = match.group("attrs"), match.group("body"), match.group("slug")

        start_m = _START_RE.search(attrs)
        if start_m is None:            # not a scheduled slot - a "related talk" card, say
            continue
        day, start = _slot(start_m)

        end_m = _END_RE.search(attrs)
        if end_m is not None:
            end_day, end = _slot(end_m)
            minutes = _minutes_between(day, start, end_day, end)
        else:
            minutes = 0

        col_m = _COL_RE.search(attrs)
        col = int(col_m.group(1)) if col_m else -1

        title_m = _TITLE_RE.search(body)
        title = _text(title_m.group(1)) if title_m else ""
        if not title:
            continue

        people_m = _PEOPLE_RE.search(body)
        people = [p.strip() for p in _text(people_m.group(1)).split(",")] if people_m else []
        people = [p for p in people if p]

        track_m = _TRACK_RE.search(body)
        track = _text(track_m.group(1)) if track_m else ""

        room_m = _ROOM_RE.search(body)
        room = _text(room_m.group(1)) if room_m else ""

        if room and col >= 0:
            rooms_by_col.setdefault(col, room)
        if track and track not in track_order:
            track_order.append(track)
        if day not in days:
            days.append(day)

        permalink = f"https://fahrplan.events.ccc.de/congress/{year}/fahrplan/event/{slug}/"
        guid = uuid.uuid5(uuid.NAMESPACE_URL, permalink).hex

        talks.append(
            Talk(
                guid=guid,
                code=guid[:6].upper(),
                title=title,
                room=room,
                day=day,
                start=start,
                # HH:MM:SS - minutes belong in the MIDDLE field; the app's
                # hms_to_minutes reads the last field as seconds.
                duration=f"00:{minutes:02d}:00",
                track=track,
                url=permalink,
                persons=people,
            )
        )

    if not talks:
        raise FahrplanHtmlError(
            "no scheduled talks found - the page is not a programme we understand "
            "(an unpublished year would 404, not parse to nothing)"
        )

    days.sort()
    talks.sort(key=lambda t: (t.day, t.start, t.room, t.title))

    acronym_m = _ACRONYM_RE.search(document)
    acronym = acronym_m.group(1) if acronym_m else "CCC"

    # Conference window: first start to last end, so the app's "is it on" flag is honest.
    last = talks[-1]
    end_minutes = _dt.datetime.fromisoformat(f"{last.day}T{last.start}") + _dt.timedelta(
        minutes=last.duration_minutes
    )

    return Schedule(
        acronym=acronym,
        title=acronym,
        start=f"{talks[0].day}T{talks[0].start}",
        end=end_minutes.strftime("%Y-%m-%dT%H:%M"),
        time_zone_name=TIME_ZONE,
        days=days,
        rooms=[rooms_by_col[c] for c in sorted(rooms_by_col)],
        talks=talks,
        tracks=track_order,
    )
