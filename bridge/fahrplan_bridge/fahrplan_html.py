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

Each talk is an `<a>` whose `href` is the talk's permalink, carrying a slot as grid
coordinates in its `style` - or, since the page gained its "save to my schedule"
button, in the `style` of the `<div>` that WRAPS the anchor:

    <div data-event-schedule ... style="grid-row-start: slice-2026-12-27_11-00;
                                          grid-column: room-0; ...">
      <a class="contents hover:no-underline text-inherit"
         href="/congress/2026/fahrplan/event/40c3-opening-ceremony/">
        <h3>40C3: Opening Ceremony</h3><p class="... text-body">tomate, LJ</p>
        <span class="... track-fg">Chaos Community Creations</span>
        <span class="... fp-room">access</span>

Inside: `<h3>` title, an optional `<p>` of speakers, a `track-fg` span with the track's
display name, and an `fp-room` span with the room.

THE SHAPE IS NOT STABLE, so the page is WALKED, not prefix-matched. The markup arrived
in two shapes already - `href` first with the slot on the anchor, then `class` first
with `href` on the next line and the slot on the wrapping div - and a regex anchored on
`<a href="` matched NOTHING on the live page. That failure was silent where it mattered
most: the suite passed on an old fixture while the bake shipped a speaker-less
programme. The walker below keys on the event PERMALINK and, failing that, the nearest
open ancestor carrying a slot, so an attribute reordering or an extra wrapper div is
not a parse failure. `tests/test_fahrplan_html.py` holds both shapes.

It gives **no identity**: no guid, no code, no UUID anywhere on the overview or the
event pages (checked: the only UUIDs on an event page belong to its "related talks"
cards). The app cannot save a talk without a guid, so one is derived:

    guid = uuid5(NAMESPACE_URL, <canonical permalink of the event>)

That is the same UUID-v5 construction the pretalx feed used, and it is stable as long
as the slug is - the slug comes from the title, so a RETITLED talk becomes a different
talk. That is the honest cost of a feed without identity: a talk saved before it was
retitled is a different talk afterwards, and the old save stays in the set as
`N saved, gone`.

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
import urllib.error
import urllib.request
import uuid
from html.parser import HTMLParser
from typing import Dict, List, Optional, Tuple

from .schedule import Schedule, Talk

#: The page that carries the programme. Not an export - there is none any more.
PAGE_URL = "https://fahrplan.events.ccc.de/congress/{year}/fahrplan/"

#: Congress is in Hamburg; the page publishes wall-clock times with no offset, exactly
#: like the pretalx feed did, so the bridge resolves them with a real tz database.
TIME_ZONE = "Europe/Berlin"

_UA = "una-fahrplan-bake/1"

#: A talk's permalink path. Per cent-encoding, query and fragment are stripped first, so
#: the pattern does not have to know about them.
_EVENT_PATH_RE = re.compile(r"^/congress/\d{4}/fahrplan/event/(?P<slug>[^/?#]+)/?$")
_START_RE = re.compile(r"grid-row-start:\s*slice-(\d{4})-(\d{2})-(\d{2})_(\d{2})-(\d{2})")
_END_RE = re.compile(r"grid-row-end:\s*slice-(\d{4})-(\d{2})-(\d{2})_(\d{2})-(\d{2})")
_COL_RE = re.compile(r"grid-column:\s*room-(\d+)")
_ACRONYM_RE = re.compile(r"\b(\d{2}C3)\b")

#: The tags that never have a closing tag. They are popped immediately, so the walker's
#: stack is the real ancestor chain.
_VOID_TAGS = frozenset(
    "area base br col embed hr img input link meta source track wbr".split()
)


class FahrplanHtmlError(ValueError):
    """The page is not a Fahrplan programme we understand."""


class FahrplanHtmlNotFound(FahrplanHtmlError):
    """The page is not published (HTTP 404).

    A DIFFERENT CONDITION from every other failure, and the bake driver has to treat it
    differently: a year whose programme is not out yet 404s, and that is normal - the
    committed programme stays. A page that IS there and cannot be read is a bug in this
    module or a change in the markup, and baking from it would ship a wrong programme.
    """


def page_url(year: int | str) -> str:
    return PAGE_URL.format(year=year)


def fetch(url: Optional[str] = None, timeout: float = 40.0) -> bytes:
    """Fetch the page. Raises FahrplanHtmlNotFound on a 404, FahrplanHtmlError otherwise."""
    target = url or page_url(2026)
    req = urllib.request.Request(target, headers={"User-Agent": _UA})
    try:
        with urllib.request.urlopen(req, timeout=timeout) as fh:
            return fh.read()
    except urllib.error.HTTPError as exc:
        if exc.code == 404:
            raise FahrplanHtmlNotFound(f"{target}: HTTP 404 (not published)") from exc
        raise FahrplanHtmlError(f"{target}: HTTP {exc.code}: {exc}") from exc
    except Exception as exc:  # noqa: BLE001 - one error type for the caller
        raise FahrplanHtmlError(f"{target}: {type(exc).__name__}: {exc}") from exc


def _text(fragment: str) -> str:
    """Whitespace collapsed. Tags are already gone: the walker collects text, not markup."""
    return re.sub(r"\s+", " ", _html.unescape(fragment)).strip()


class _Walker(HTMLParser):
    """Collect one record per event anchor, with the slot of its nearest slotted ancestor.

    Keyed on the PERMALINK rather than on an attribute order, because the page has already
    been served with `href` first and with `class` first. The slot is read from the anchor
    when it is there (the shape the module was written against) and from the nearest open
    ancestor otherwise (the shape the page serves now, where a wrapper div holds it).
    """

    #: The pieces of a talk's card, by the class that marks them. `text-body` is matched as
    #: a whole token - `text-body-subtle` is the room's class and must not be mistaken for
    #: the speakers' paragraph.
    _FIELDS = (
        ("title", "tag", "h3"),
        ("people", "class", "text-body"),
        ("track", "class", "track-fg"),
        ("room", "class", "fp-room"),
    )

    def __init__(self) -> None:
        super().__init__(convert_charrefs=True)
        self.stack: List[dict] = []
        self.events: List[dict] = []
        self._field: Optional[Tuple[str, int]] = None
        self._buffer: List[str] = []

    # -- the ancestor chain -------------------------------------------------
    def _open_event(self) -> Optional[dict]:
        for frame in reversed(self.stack):
            if frame.get("event") is not None:
                return frame["event"]
        return None

    def handle_starttag(self, tag, attrs):
        attr = {k: (v or "") for k, v in attrs}
        depth = len(self.stack) + 1
        frame = {"tag": tag, "depth": depth}
        style = attr.get("style", "")
        if "grid-row-start" in style:
            frame["slot"] = style

        if tag == "a":
            path = attr.get("href", "").split("?")[0].split("#")[0]
            match = _EVENT_PATH_RE.match(path)
            if match:
                slot = style if "grid-row-start" in style else None
                if slot is None:
                    # The wrapper div, the common case on the live page. The stack holds
                    # open elements only, so this cannot pick up a finished card's slot.
                    for ancestor in reversed(self.stack):
                        if "slot" in ancestor:
                            slot = ancestor["slot"]
                            break
                frame["event"] = {
                    "slug": match.group("slug"),
                    "slot": slot,
                    "parts": {name: [] for name, _, _ in self._FIELDS},
                }

        self.stack.append(frame)
        if tag in _VOID_TAGS:
            self.stack.pop()
            return

        if self._open_event() is not None and self._field is None:
            classes = set(attr.get("class", "").split())
            for name, kind, needle in self._FIELDS:
                hit = (tag == needle) if kind == "tag" else (needle in classes)
                if hit:
                    # `text-body` marks a <p>; a span with that class is not the speakers.
                    if kind == "class" and tag not in ("p", "span"):
                        continue
                    self._field = (name, depth)
                    self._buffer = []
                    break

    def handle_endtag(self, tag):
        while self.stack:
            frame = self.stack.pop()
            if self._field is not None and frame["depth"] == self._field[1]:
                name = self._field[0]
                event = frame.get("event") or self._open_event()
                if event is not None:
                    event["parts"][name].append("".join(self._buffer))
                self._field, self._buffer = None, []
            if frame.get("event") is not None:
                self.events.append(frame["event"])
            if frame["tag"] == tag:
                break

    def handle_data(self, data):
        if self._field is not None:
            self._buffer.append(data)

    # An unclosed tag at EOF leaves records on the stack; they are as real as any other.
    def finish(self) -> List[dict]:
        self.close()
        while self.stack:
            frame = self.stack.pop()
            if frame.get("event") is not None:
                self.events.append(frame["event"])
        return self.events


def _read_events(document: str | bytes) -> List[dict]:
    """Every event card on the page, in document order, scheduled or not."""
    if isinstance(document, bytes):
        document = document.decode("utf-8", "replace")
    walker = _Walker()
    walker.feed(document)
    return walker.finish()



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

    for event in _read_events(document):
        slot = event["slot"]
        if slot is None:               # not a scheduled slot - a "related talk" card, say
            continue
        start_m = _START_RE.search(slot)
        if start_m is None:
            continue
        day, start = _slot(start_m)

        end_m = _END_RE.search(slot)
        if end_m is not None:
            end_day, end = _slot(end_m)
            minutes = _minutes_between(day, start, end_day, end)
        else:
            minutes = 0

        col_m = _COL_RE.search(slot)
        col = int(col_m.group(1)) if col_m else -1

        parts = event["parts"]
        title = _text("".join(parts["title"]))
        if not title:
            continue

        people = [p.strip() for p in _text("".join(parts["people"])).split(",")]
        people = [p for p in people if p]

        track = _text("".join(parts["track"]))
        room = _text("".join(parts["room"]))
        slug = event["slug"]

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
