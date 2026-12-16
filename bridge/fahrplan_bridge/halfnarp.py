"""Read the Halfnarp scheduling helper's programme as a Schedule.

WHY THIS FILE EXISTS
--------------------
Halfnarp (https://halfnarp.events.ccc.de/) is the CCC's pre-scheduling helper: it
carries a congress's talks before - and independently of - the official Fahrplan feed.
It is the last source tried. For 40C3 the programme is published as the v2 export
(https://fahrplan.events.ccc.de/congress/2026/schedules/fahrplan.v2.json, see
DATA-SOURCE.md), while the older pretalx export path answers HTTP 404.

HOW THE PAGE ACTUALLY WORKS (measured 2026-12-08)
-------------------------------------------------
The page served at "/" is a static SHELL (~7 KB): a header, a legend of `<div
class="track" id="NN"><h2>Name</h2></div>` headings, four static room labels, and
jquery + halfnarp.js. It contains NO talks. `halfnarp.js` builds the talk cards
CLIENT-SIDE on document.ready from a JSON endpoint the page fetches itself:

    GET /-/talkpreferences?format=json      (204 records for 40C3, ~209 KB)

and turns each record into a card whose DOM id is `"event_" + item.event_id`, e.g.
`event_3378LW`. So the `event_XXXXXX` ids exist only AFTER the browser runs, and
`XXXXXX` is the record's `event_id`. A stdlib bridge cannot run jQuery, so this adapter
fetches the SAME JSON the page fetches for the talks, and the page itself for the track
id -> name legend (`track_id` is a bare integer in the JSON).

NO IDENTITY IS INVENTED HERE
----------------------------
Halfnarp supplies no per-talk identity, and this adapter deliberately does not
manufacture one:

- The Fahrplan feed's `guid` (a UUID v5) is unique per logical talk and is the app's
  identity when the feed is the source. Halfnarp has no equivalent.
- The Fahrplan feed's `code` is NOT unique - measured against the published 38C3/2024
  feed, 340 talks share 331 distinct codes, with four codes reused across slots. So a
  code cannot be an identity. Halfnarp's `event_id` may or may not equal the feed's
  code (there is no 40C3 feed to compare it to, and no older Halfnarp to cross-check),
  and even if it did, it would inherit the same reuse hazard.
- Deriving an identity from the code was considered and REJECTED: because codes repeat,
  two different talks would hash to one guid and silently merge their saved state - the
  exact failure the saved-by-identity design exists to prevent.

So a Halfnarp talk carries NO guid (an empty one), and the watch cannot save it: a save
is keyed on the guid, and a talk without one is refused rather than guessed at. The `event_id` is
carried in the TALK line's `code` field only as a non-primary FALLBACK, never as the key.

ROOMS
-----
Halfnarp exposes no usable room name for a talk: the cards carry the room only as a CSS
class (`room1`..`room4`), the page's room labels are position names ("Saal One"), and the
JSON's `room_id` is an unrelated object. So every talk's room is "" and the schedule
declares none - expected, and the wire format tolerates an unknown room (index -1).
"""

from __future__ import annotations

import datetime as _dt
import html as _html
import json
import re
import urllib.request
from typing import Any, Dict, List, Optional

from .schedule import Schedule, Talk

#: The page itself, and the JSON the page loads to build its talk cards. Both are
#: fetched by the bake driver; the parse functions below stay pure so tests need no
#: network.
HALFNARP_PAGE_URL = "https://halfnarp.events.ccc.de/"
HALFNARP_DATA_URL = "https://halfnarp.events.ccc.de/-/talkpreferences?format=json"

#: The conference this adapter reads for. Halfnarp is one deployment per congress, so
#: the acronym is a constant rather than derived from the payload (which does not carry
#: one). "40C3" matches the congress number, as the Fahrplan feed's acronym does.
ACRONYM = "40C3"
TITLE = "The 40C3 halfnarp"
TIME_ZONE = "Europe/Berlin"

#: `<div class="track" id="53"><h2>Security</h2></div>` - the legend only the page has.
#: Anchored on class="track" so the commented-out `.legend track_NNN` block is not
#: mistaken for it, and on a closing `</h2>` so the malformed commented `id="999"`
#: entry (which has none) is skipped.
_TRACK_RE = re.compile(r'<div class="track" id="(\d+)"><h2>(.*?)</h2>', re.S)


class HalfnarpError(ValueError):
    """The document is not a Halfnarp payload we understand."""


def fetch(url: str, timeout: float = 30.0) -> bytes:
    """Fetch `url` and return its bytes, or raise HalfnarpError.

    The page and its data endpoint are both plain GETs with no auth. Unlike the Fahrplan
    feed (whose 404 means "not published yet", a normal state), a Halfnarp failure is a
    real failure.
    """
    req = urllib.request.Request(url, headers={"User-Agent": "una-fahrplan-bake/1"})
    try:
        with urllib.request.urlopen(req, timeout=timeout) as fh:
            return fh.read()
    except Exception as exc:  # noqa: BLE001 - report the condition, do not crash the build
        raise HalfnarpError(f"{url}: {type(exc).__name__}: {exc}") from exc


def load(page_url: str = HALFNARP_PAGE_URL,
         data_url: str = HALFNARP_DATA_URL,
         timeout: float = 30.0) -> Schedule:
    """Fetch the page and its data endpoint, and parse them into a Schedule."""
    page = fetch(page_url, timeout=timeout)
    data = fetch(data_url, timeout=timeout)
    return parse_halfnarp(data, parse_tracks(page))


def parse_tracks(page_html: str | bytes) -> Dict[int, str]:
    """Map `track_id` -> track name from the page's legend.

    Only the page carries the names; the JSON carries the bare integer. Returns {} for a
    shell with no legend, which leaves talks with no track rather than a wrong one.
    """
    if isinstance(page_html, bytes):
        page_html = page_html.decode("utf-8", "replace")
    out: Dict[int, str] = {}
    for m in _TRACK_RE.finditer(page_html):
        name = _html.unescape(re.sub(r"<[^>]+>", "", m.group(2))).strip()
        if name:
            out[int(m.group(1))] = name
    return out


def _hms(seconds: Any) -> str:
    """Whole seconds -> 'HH:MM:SS'. Unparsable -> '' (the wire treats that as 0 min)."""
    try:
        total = int(seconds)
    except (TypeError, ValueError):
        return ""
    if total < 0:
        return ""
    h, rem = divmod(total, 3600)
    m, s = divmod(rem, 60)
    return f"{h:02d}:{m:02d}:{s:02d}"


def _iso_day_start(value: Any) -> tuple[str, str]:
    """'2026-12-29T11:30:00+01:00' -> ('2026-12-29', '11:30'); junk -> ('', '').

    Takes the wall-clock the record already carries, with its offset, rather than
    re-resolving it. Talk.day is contractually YYYY-MM-DD (see schedule.py), so slicing
    here - not passing the stamp through - is what keeps emit's start guard from dropping
    every talk.
    """
    v = str(value or "")
    if len(v) >= 16 and v[10] == "T" and v[13] == ":":
        return v[:10], v[11:16]
    return "", ""


def parse_halfnarp(document: str | bytes | List[Dict[str, Any]],
                   track_names: Optional[Dict[int, str]] = None) -> Schedule:
    """Parse the `/-/talkpreferences` payload into a Schedule.

    `document` is the JSON text/bytes the page fetches, or an already-decoded list.
    `track_names` is parse_tracks(page); without it talks carry no track rather than a
    guess. Raises HalfnarpError if the payload is not a list of talk records.

    Every talk's `guid` is "" - Halfnarp has no identity to give, and none is invented
    (see the module doc). `code` carries the `event_id` as a non-primary fallback only.
    """
    if isinstance(document, (str, bytes)):
        try:
            records = json.loads(document)
        except json.JSONDecodeError as exc:
            raise HalfnarpError(f"not JSON: {exc}") from exc
    else:
        records = document
    if not isinstance(records, list):
        raise HalfnarpError("expected a list of talk records")

    track_names = track_names or {}
    out = Schedule(
        acronym=ACRONYM,
        title=TITLE,
        start="",
        end="",
        time_zone_name=TIME_ZONE,
        rooms=[],                       # Halfnarp has no usable room name; see the module doc
        tracks=[name for _id, name in sorted(track_names.items())],
    )

    days: List[str] = []
    starts: List[str] = []
    ends: List[str] = []
    for rec in records:
        if not isinstance(rec, dict):
            continue
        event_id = str(rec.get("event_id") or "").strip()
        day, start = _iso_day_start(rec.get("start_time"))
        speaker = str(rec.get("speaker_names") or "").strip()
        track_id = rec.get("track_id")
        try:
            track = track_names.get(int(track_id), "")   # type: ignore[arg-type]
        except (TypeError, ValueError):
            track = ""
        out.talks.append(
            Talk(
                # No identity: Halfnarp gives none and we must not invent one. A save is
                # keyed on the guid, so these talks cannot be saved on the watch.
                guid="",
                # The event id, as a FALLBACK identifier only - never the key. It is not
                # assumed to equal the feed's `code`, and the feed's code is reused across
                # slots anyway, so neither can be an identity.
                code=event_id,
                title=str(rec.get("title") or ""),
                room="",
                day=day,
                start=start,
                duration=_hms(rec.get("duration")),
                track=track,
                language=str(rec.get("language") or ""),
                abstract=str(rec.get("abstract") or ""),
                # Kept as ONE element: the field is already the joined display string,
                # and splitting on ", " would corrupt a name that contains one. wire.py
                # re-joins with ", ", so storing it whole round-trips exactly.
                persons=[speaker] if speaker else [],
            )
        )
        if day and day not in days:
            days.append(day)
        if day and start:
            starts.append(f"{day}T{start}:00+01:00")
            end = _plus_duration(day, start, rec.get("duration"))
            if end:
                ends.append(end)

    out.days = sorted(days)
    # The conference window, as best the talks can say: earliest start, latest end. The
    # wire drops the CONF line when the window is empty, so a bad derivation costs the
    # header, not the programme.
    out.start = min(starts) if starts else ""
    out.end = max(ends) if ends else ""
    return out


def _plus_duration(day: str, start: str, duration: Any) -> str:
    """'YYYY-MM-DD','HH:MM',seconds -> the end instant as ISO text, or ''."""
    try:
        begin = _dt.datetime.strptime(f"{day} {start}", "%Y-%m-%d %H:%M")
        return (begin + _dt.timedelta(seconds=int(duration))).strftime("%Y-%m-%dT%H:%M:00+01:00")
    except (TypeError, ValueError):
        return ""
