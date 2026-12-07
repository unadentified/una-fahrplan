"""Parse the c3voc / pretalx Fahrplan schedule feed.

Stdlib only, deliberately: this is the phone-side bridge and must run anywhere
Python does, with no install step.

The feed's shape is documented in DATA-SOURCE.md. The one thing to keep in mind
while reading this file is the asymmetry it has to unpick:

    conference.rooms            -> list of room DEFINITIONS
    conference.days[i].rooms    -> OBJECT keyed by room name, values are talk lists

So a talk's room is the dict key, and the talk body repeats it for convenience.
"""

from __future__ import annotations

import json
from dataclasses import dataclass, field
from typing import Any, Dict, Iterable, List, Optional

#: The feed only exists once the programme is published, and its URL year is not
#: the congress number (2024 -> "38c3"), so both are parameters rather than
#: constants baked into a URL.
SCHEDULE_URL = (
    "https://fahrplan.events.ccc.de/congress/{year}/fahrplan/schedule/export/"
    "schedule.json"
)


class ScheduleError(ValueError):
    """The document is not a Fahrplan schedule feed."""


def schedule_url(year: int | str) -> str:
    return SCHEDULE_URL.format(year=year)


@dataclass(frozen=True)
class Talk:
    guid: str
    code: str
    title: str
    room: str
    day: str          # YYYY-MM-DD
    start: str        # HH:MM, local to the conference timezone
    duration: str     # HH:MM:SS
    type: str = ""
    track: str = ""
    language: str = ""
    subtitle: str = ""
    abstract: str = ""
    url: str = ""
    do_not_record: bool = False
    persons: List[str] = field(default_factory=list)

    @property
    def duration_minutes(self) -> int:
        """`duration` as whole minutes, floor. Tolerant of junk -> 0."""
        return hms_to_minutes(self.duration)

    @property
    def starts_at_minute(self) -> int:
        """Minutes past midnight for `start`. Tolerant of junk -> -1."""
        try:
            hh, mm = self.start.split(":")[:2]
            return int(hh) * 60 + int(mm)
        except (ValueError, AttributeError):
            return -1

    def title_for_watch(self, max_chars: int = 22) -> str:
        """Title trimmed to a watch-sized label.

        Truncation is by character count only; a caller that renders should still
        budget by measured pixel width (see the UNA skill's round-layout notes).
        """
        t = " ".join(self.title.split())
        if len(t) <= max_chars:
            return t
        return t[: max(0, max_chars - 1)].rstrip() + "\u2026"


@dataclass
class Schedule:
    acronym: str
    title: str
    start: str
    end: str
    time_zone_name: str
    days: List[str] = field(default_factory=list)          # YYYY-MM-DD, in order
    rooms: List[str] = field(default_factory=list)         # room names, in order
    talks: List[Talk] = field(default_factory=list)        # flattened, ordered
    tracks: List[str] = field(default_factory=list)

    def talks_on(self, day: str) -> List[Talk]:
        return [t for t in self.talks if t.day == day]

    def talks_in(self, room: str) -> List[Talk]:
        return [t for t in self.talks if t.room == room]

    def upcoming_after(self, minute: int, day: Optional[str] = None) -> List[Talk]:
        """Talks starting at or after `minute` past midnight, soonest first.

        With no `day`, the whole programme is searched. Talks with an unparsable
        start are dropped rather than guessed at.
        """
        pool = self.talks if day is None else self.talks_on(day)
        return sorted(
            (t for t in pool if t.starts_at_minute >= minute),
            key=lambda t: (t.day, t.starts_at_minute),
        )


def hms_to_minutes(value: str) -> int:
    """'01:30:00' -> 90. Returns 0 for anything unparsable. Seconds are floored."""
    if not value:
        return 0
    parts = value.split(":")
    try:
        nums = [int(p) for p in parts]
    except (ValueError, TypeError):
        return 0
    while len(nums) < 3:
        nums.append(0)
    h, m, _s = nums[0], nums[1], nums[2]
    return h * 60 + m


def _text(d: Dict[str, Any], key: str, default: str = "") -> str:
    """Never let a JSON null reach a fixed-size string field as 'None'."""
    v = d.get(key)
    return default if v is None else str(v)


def _persons(talk: Dict[str, Any]) -> List[str]:
    out: List[str] = []
    for p in talk.get("persons") or []:
        if isinstance(p, dict):
            name = p.get("public_name") or p.get("name")
            if name:
                out.append(str(name))
        elif p:
            out.append(str(p))
    return out


def parse_schedule(document: str | bytes | Dict[str, Any]) -> Schedule:
    """Parse a schedule.json document into a Schedule.

    Accepts raw text/bytes or an already-decoded dict. Raises ScheduleError if the
    document is not a schedule feed.
    """
    if isinstance(document, (str, bytes)):
        try:
            doc = json.loads(document)
        except json.JSONDecodeError as exc:
            raise ScheduleError(f"not JSON: {exc}") from exc
    else:
        doc = document

    if not isinstance(doc, dict) or "schedule" not in doc:
        raise ScheduleError("missing top-level 'schedule'")
    sched = doc["schedule"]
    conf = sched.get("conference")
    if not isinstance(conf, dict):
        raise ScheduleError("missing 'schedule.conference'")

    out = Schedule(
        acronym=_text(conf, "acronym"),
        title=_text(conf, "title"),
        start=_text(conf, "start"),
        end=_text(conf, "end"),
        time_zone_name=_text(conf, "time_zone_name"),
        rooms=[_text(r, "name") for r in (conf.get("rooms") or []) if isinstance(r, dict)],
        tracks=[_text(t, "name") for t in (conf.get("tracks") or []) if isinstance(t, dict)],
    )

    for day in conf.get("days") or []:
        if not isinstance(day, dict):
            continue
        date = _text(day, "date")
        out.days.append(date)
        rooms = day.get("rooms") or {}
        if isinstance(rooms, dict):
            items: Iterable[tuple[str, Any]] = rooms.items()
        else:  # tolerate a list-of-rooms variant rather than crashing
            items = (("", r) for r in rooms)
        for room_name, talk_list in items:
            for t in talk_list or []:
                if not isinstance(t, dict):
                    continue
                out.talks.append(
                    Talk(
                        guid=_text(t, "guid"),
                        code=_text(t, "code"),
                        title=_text(t, "title"),
                        room=_text(t, "room") or room_name,
                        # A talk's own 'date' is sometimes "" and, when present, carries
                        # the full wall-clock stamp ("2024-12-27T10:30:00+01:00").
                        # Talk.day is contractually YYYY-MM-DD: the emitter resolves the
                        # instant from day + start, so an unstripped stamp reads as an
                        # unreadable start and EVERY talk is silently dropped - a
                        # header-only file that looks like an empty conference.
                        day=(_text(t, "date") or date)[:10],
                        start=_text(t, "start"),
                        duration=_text(t, "duration"),
                        type=_text(t, "type"),
                        track=_text(t, "track"),
                        language=_text(t, "language"),
                        subtitle=_text(t, "subtitle"),
                        abstract=_text(t, "abstract"),
                        url=_text(t, "url"),
                        do_not_record=bool(t.get("do_not_record")),
                        persons=_persons(t),
                    )
                )
    return out
