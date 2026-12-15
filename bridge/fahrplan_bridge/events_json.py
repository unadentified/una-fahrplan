"""Parse the official v2 JSON programme (`fahrplan.v2.json`) into a Schedule.

This is the PRIMARY source. It is the export c3voc publishes for 40C3, it carries
everything the watch needs without joining a second document, and it is the only source
that carries the programme's identity, its speakers, its rooms AND its tracks at once:

    https://fahrplan.events.ccc.de/congress/2026/schedules/fahrplan.v2.json
    -> 200, 1,046,924 B (measured 2026-12-15)

The shape is NOT the pretalx one `schedule.py` was written against. Instead of a
`conference.days[].rooms{}` nesting, it is two FLAT lists that are joined by guid:

    { "$schema", "schedule": { "version", "baseUrl", "conference", "events", "persons" } }

    conference = { acronym, title, start, end, url,
                   rooms:  [ {name, slug, guid} ],
                   tracks: [ {name, slug, colors} ],
                   days:   [ {index, date, start, end} ],
                   timeZone: { name } }

    event  = { guid, title, subtitle, abstract, description, type, languages,
               start, end,                      # ISO 8601 WITH an offset
               room:  {name, slug, guid},
               track: {slug},                   # the SLUG only - the name is in conference
               participants: [ {role, guid, name} ],
               url, slug, image, links, attachments }

    person = { guid, name, biography, avatar, links, url }

Two things this module unpicks so nothing downstream has to:

1. **`events[].track` carries a slug, not a name.** `{"slug": "hardware"}` is useless on
   a 240x240 screen, so the display name is looked up in `conference.tracks`. A slug the
   conference does not declare is kept as-is rather than dropped: an unknown track is a
   feed revision, not a reason to lose the talk's label.

2. **Times carry an offset** (`+01:00`), unlike the pretalx export's bare `"11:30"`. They
   are converted into the conference's own timezone before being split into the wire
   format's `day` + `start` pair, because `wire._epoch` resolves that pair with a tz
   database. Reading the date off the raw string would put a 00:25 talk on the wrong day
   whenever the offset and the local zone disagree.

## What is deliberately NOT taken from the feed

* **The acronym is never derived from the year.** `conference.acronym` is the feed's own
  answer ("40c3"), uppercased for display ("40C3"). The URL year is not the congress
  number - 2024 served `38c3` - and baking `F"{year%100}C3"` is how the committed
  programme came to say `26C3` for a congress the feed calls 40C3. `parse()` accepts a
  `year` argument for interface parity with the other adapters and does not read it.
* **`subtitle`, `description`, `image`, `links`, `attachments`** - none of them is on the
  wire. `abstract` is kept on the Talk because the bridge already carries it; the watch's
  screens do not render prose.
* **`persons[].biography`** - 4 KB of prose for one speaker in the 38C3 material. Only
  the display name crosses over.
"""

from __future__ import annotations

import datetime as _dt
import json
import urllib.error
import urllib.request
from typing import Any, Dict, List, Optional

from .schedule import Schedule, Talk

#: The v2 export. `schedules` (plural) is the path c3voc publishes it under.
EVENTS_URL = "https://fahrplan.events.ccc.de/congress/{year}/schedules/fahrplan.v2.json"

#: Fallback when the feed declares no usable `conference.timeZone.name`. The congress is
#: in Hamburg, so this is CET/CEST - the same zone the pretalx export and the page use.
TIME_ZONE = "Europe/Berlin"

_UA = "una-fahrplan-bake/1"


class EventsJsonError(ValueError):
    """The document is not a v2 programme we understand."""


class EventsJsonNotFound(EventsJsonError):
    """The programme is not published (HTTP 404).

    A DIFFERENT CONDITION from every other failure, and the bake driver treats it
    differently: before the programme is out this URL 404s and that is normal - the
    committed programme stays. A 200 that cannot be parsed is a defect and must stop the
    bake instead, or a rewrite of the export would ship a half-empty programme quietly.
    """


def events_url(year: int | str) -> str:
    return EVENTS_URL.format(year=year)


def fetch(url: Optional[str] = None, timeout: float = 60.0) -> bytes:
    """Fetch the document. Raises EventsJsonNotFound on a 404, EventsJsonError otherwise."""
    target = url or events_url(2026)
    req = urllib.request.Request(target, headers={"User-Agent": _UA})
    try:
        with urllib.request.urlopen(req, timeout=timeout) as fh:
            return fh.read()
    except urllib.error.HTTPError as exc:
        if exc.code == 404:
            raise EventsJsonNotFound(f"{target}: HTTP 404 (not published)") from exc
        raise EventsJsonError(f"{target}: HTTP {exc.code}: {exc}") from exc
    except Exception as exc:  # noqa: BLE001 - one error type for the caller
        raise EventsJsonError(f"{target}: {type(exc).__name__}: {exc}") from exc


def _text(value: Any, default: str = "") -> str:
    """Never let a JSON null reach a fixed-size string field as 'None'."""
    return default if value is None else str(value)


def _zone(name: str) -> _dt.tzinfo:
    """The feed's timezone, or UTC when the host cannot resolve the name.

    A host without tzdata must still bake; the declared name travels on to the wire
    either way, so the app can show what it was told.
    """
    try:
        from zoneinfo import ZoneInfo

        return ZoneInfo(name)
    except Exception:  # noqa: BLE001 - no tzdata, or an unknown name
        return _dt.timezone.utc


def _instant(value: Any) -> Optional[_dt.datetime]:
    """An ISO 8601 stamp with an offset -> aware datetime. None if it is not one."""
    if not value or not isinstance(value, str):
        return None
    text = value.strip()
    if text.endswith("Z"):                      # 3.10 has no 'Z' support in fromisoformat
        text = text[:-1] + "+00:00"
    try:
        moment = _dt.datetime.fromisoformat(text)
    except ValueError:
        return None
    if moment.tzinfo is None:                   # a naive stamp is not a slot we can place
        return None
    return moment


def _duration(a: _dt.datetime, b: _dt.datetime) -> str:
    """(end - start) as HH:MM:SS. A negative or absurd span reads as zero minutes."""
    minutes = int((b - a).total_seconds() // 60)
    if minutes < 0:
        minutes = 0
    hours, mins = divmod(minutes, 60)
    return f"{hours:02d}:{mins:02d}:00"


def _people_by_guid(document: Dict[str, Any]) -> Dict[str, str]:
    """person guid -> display name, from the top-level `persons` list.

    `name` is the only name the v2 people list carries (`public_name` was the pretalx
    field). The biography is deliberately not read.
    """
    out: Dict[str, str] = {}
    for person in document.get("persons") or []:
        if not isinstance(person, dict):
            continue
        guid = _text(person.get("guid")).strip().lower()
        name = _text(person.get("name")).strip()
        if guid and name:
            out[guid] = name
    return out


def _speakers(event: Dict[str, Any], people: Dict[str, str]) -> List[str]:
    """The event's participants, in the order the feed lists them.

    Joined to `persons` by guid, because that is the identity the two lists share. The
    role is NOT used to filter or reorder: the feed is the authority on who is credited
    and in what order, and a `MODERATOR` listed first is how the programme means it to
    read. A participant whose guid names nobody in `persons` still gets the name the
    event itself carries, so a thin `persons` list cannot empty a talk; a participant
    with neither is dropped rather than credited as an empty string.
    """
    out: List[str] = []
    seen = set()
    for participant in event.get("participants") or []:
        if not isinstance(participant, dict):
            continue
        guid = _text(participant.get("guid")).strip().lower()
        name = people.get(guid) or _text(participant.get("name")).strip()
        if not name:
            continue
        key = guid or name.casefold()
        if key in seen:
            continue
        seen.add(key)
        out.append(name)
    return out


def parse(document: bytes | str | Dict[str, Any], *, year: int | str | None = None) -> Schedule:
    """Parse a `fahrplan.v2.json` document into a Schedule.

    `year` is accepted for interface parity with the other adapters and is NOT used: the
    acronym comes from the feed, never from the year (see the module docstring).

    Raises EventsJsonError when the document is not a v2 programme we understand. That
    includes a TRUNCATED body: `json.loads` refuses it, and nothing partial is returned -
    a half-parsed feed would bake as a programme with talks silently missing.
    """
    if isinstance(document, (str, bytes, bytearray)):
        try:
            doc = json.loads(document)
        except (json.JSONDecodeError, UnicodeDecodeError) as exc:
            raise EventsJsonError(f"not JSON: {exc}") from exc
    else:
        doc = document

    if not isinstance(doc, dict) or not isinstance(doc.get("schedule"), dict):
        raise EventsJsonError("missing top-level 'schedule'")
    sched = doc["schedule"]

    conference = sched.get("conference")
    if not isinstance(conference, dict):
        raise EventsJsonError("missing 'schedule.conference'")

    events = sched.get("events")
    if not isinstance(events, list):
        raise EventsJsonError("missing 'schedule.events' list")
    persons = sched.get("persons")
    if not isinstance(persons, list):
        raise EventsJsonError("missing 'schedule.persons' list")

    people = _people_by_guid(sched)

    zone_name = _text((conference.get("timeZone") or {}).get("name")).strip() or TIME_ZONE
    tz = _zone(zone_name)

    track_names = {
        _text(t.get("slug")).strip(): _text(t.get("name")).strip()
        for t in (conference.get("tracks") or [])
        if isinstance(t, dict) and t.get("slug")
    }

    talks: List[Talk] = []
    for event in events:
        if not isinstance(event, dict):
            continue
        start = _instant(event.get("start"))
        end = _instant(event.get("end"))
        if start is None or end is None:
            continue                       # undated entries cannot be placed at all
        title = _text(event.get("title")).strip()
        guid = _text(event.get("guid")).strip()
        if not title or not guid:
            continue                       # no title or no identity: not a talk we can show

        local_start = start.astimezone(tz)
        local_end = end.astimezone(tz)

        room = _text((event.get("room") or {}).get("name")).strip()
        if not room:
            room = _text((event.get("room") or {}).get("slug")).strip()

        slug = _text((event.get("track") or {}).get("slug")).strip()
        track = track_names.get(slug, slug)

        languages = [l for l in (event.get("languages") or []) if isinstance(l, str) and l]

        talks.append(
            Talk(
                guid=guid,
                # The feed publishes no code, and the watch's line parser needs a non-empty
                # token there. Same derivation the page adapter uses: the first six hex
                # digits of the guid. Nothing keys on it (see SAVED-TALKS.md).
                code=guid.replace("-", "")[:6].upper(),
                title=title,
                room=room,
                day=local_start.strftime("%Y-%m-%d"),
                start=local_start.strftime("%H:%M"),
                duration=_duration(start, end),
                type=_text(event.get("type")).strip(),
                track=track,
                language=languages[0] if languages else "",
                subtitle=_text(event.get("subtitle")).strip(),
                abstract=_text(event.get("abstract")).strip(),
                url=_text(event.get("url")).strip(),
                persons=_speakers(event, people),
            )
        )

    if not talks:
        raise EventsJsonError(
            "no talks with a title, a guid and a start - this is not a programme "
            "(an unpublished year would 404, not parse to nothing)"
        )

    talks.sort(key=lambda t: (t.day, t.start, t.room, t.title))

    days = sorted({t.day for t in talks})

    # Rooms in the order the CONFERENCE declares them (stable for a given feed, and the
    # order the card page uses), plus any room a talk names that the conference does not -
    # sorted, so the result does not depend on document order of the events.
    used_rooms = {t.room for t in talks if t.room}
    declared_rooms = [
        _text(r.get("name")).strip() or _text(r.get("slug")).strip()
        for r in (conference.get("rooms") or [])
        if isinstance(r, dict)
    ]
    rooms = [r for r in dict.fromkeys(declared_rooms) if r in used_rooms]
    rooms += sorted(used_rooms - set(rooms))

    used_tracks = {t.track for t in talks if t.track}
    tracks = [track_names[s] for s in track_names if track_names[s] in used_tracks]
    tracks += sorted(used_tracks - set(tracks))

    acronym = _text(conference.get("acronym")).strip().upper()

    # The window the app reads as "is the conference happening": the programme's own
    # extent, first talk to last end. The feed's `conference.start`/`end` are UTC-stamped
    # and disagree with the wall-clock talks by half an hour here, so they are not used
    # for it - a talk the watch can show must be inside the window that says it is on.
    first, last = talks[0], talks[-1]
    end_minutes = last.duration_minutes
    end_dt = _dt.datetime.fromisoformat(f"{last.day}T{last.start}") + _dt.timedelta(
        minutes=end_minutes
    )

    return Schedule(
        acronym=acronym,
        title=_text(conference.get("title")).strip() or acronym,
        start=f"{first.day}T{first.start}",
        end=end_dt.strftime("%Y-%m-%dT%H:%M"),
        time_zone_name=zone_name,
        days=days,
        rooms=rooms,
        talks=talks,
        tracks=tracks,
    )
