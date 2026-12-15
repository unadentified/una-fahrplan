"""Emit the watch's line-oriented wire format from a parsed Schedule.

The format is specified in the app's `Schedule.hpp`, and one line of that spec
drives every decision here:

    unknown record types are ignored, so a newer bridge can add fields without
    breaking an older watch

That is a promise about RECORD TYPES, not about fields on an existing record. So the
display time is a new record (`WHEN`) rather than a seventh field on `TALK`: a
six-token `TALK` line whose title is "the remainder of the line" would silently swallow
a leading time into the title on a watch that had not been updated, and a title is
exactly the string nobody would notice was wrong.

Times are epoch seconds, converted HERE and not on the watch. The feed publishes local
wall-clock times ("11:30") with one conference-wide timezone and no offset, so
resolving them to instants needs a real tz database and DST rules - which the watch
does not have and cannot afford. Python's stdlib has both.
"""

from __future__ import annotations

import datetime as _dt
from typing import List
from zoneinfo import ZoneInfo, ZoneInfoNotFoundError

from .schedule import Schedule, Talk

#: Record type, version. Matches the app's parser.
FORMAT_VERSION = "FAHRPLAN 1"


class WireError(ValueError):
    """The schedule cannot be expressed in the wire format."""


def _zone(schedule: Schedule) -> _dt.tzinfo:
    """The conference timezone, or UTC if the feed names one we don't know.

    Falling back rather than failing is deliberate: a wrong-by-an-hour programme is
    worse than a UTC-labelled one, but a bridge that refuses to run because of an
    unrecognised tz name is worse than both. The name is carried into the CONF line
    either way, so the app can show what it was told.
    """
    name = (schedule.time_zone_name or "").strip()
    if not name:
        return _dt.timezone.utc
    try:
        return ZoneInfo(name)
    except (ZoneInfoNotFoundError, ValueError):
        return _dt.timezone.utc


def _epoch(day: str, hhmm: str, tz: _dt.tzinfo) -> int:
    """Local wall-clock date+time in `tz` -> epoch seconds.

    Returns 0 for anything unparsable. A talk with no readable start is dropped by the
    caller rather than emitted at the epoch, because 1970 sorts before every real talk
    and would become the "current" one.
    """
    if not day or not hhmm:
        return 0
    try:
        d = _dt.date.fromisoformat(day.strip())
        parts = hhmm.strip().split(":")
        h, m = int(parts[0]), int(parts[1])
    except (ValueError, IndexError, AttributeError):
        return 0
    if not (0 <= h <= 23 and 0 <= m <= 59):
        return 0
    local = _dt.datetime(d.year, d.month, d.day, h, m, tzinfo=tz)
    return int(local.timestamp())


def _display(hhmm: str) -> str:
    """The clock time as the watch should show it: '11:30', zero-padded, ASCII.

    Kept as a string rather than re-derived on the watch: the watch has no timezone
    database, and a generated font cannot render what it was not built with.
    """
    try:
        parts = hhmm.strip().split(":")
        return f"{int(parts[0]):02d}:{int(parts[1]):02d}"
    except (ValueError, IndexError, AttributeError):
        return ""


def _fold_title(text: str) -> str:
    """Fold the title to the ASCII the watch's generated font can actually draw.

    The fonts cover roughly 0x20-0x7E, so an umlaut renders as a missing-glyph box.
    Doing it here rather than at render time is the only version that is cheap: the
    watch would have to carry a UTF-8 decoder and a translation table.
    """
    table = {
        "\u00e4": "ae", "\u00f6": "oe", "\u00fc": "ue",
        "\u00c4": "Ae", "\u00d6": "Oe", "\u00dc": "Ue",
        "\u00df": "ss",
        "\u2018": "'", "\u2019": "'", "\u201c": '"', "\u201d": '"',
        "\u2013": "-", "\u2014": "-", "\u2026": "...",
        "\u00a0": " ",
    }
    out = "".join(table.get(ch, ch) for ch in text)
    # Anything still outside printable ASCII becomes '?', so a stray symbol cannot
    # desynchronise the line or draw a box.
    return "".join(ch if 0x20 <= ord(ch) <= 0x7E else "?" for ch in out)


#: The longest speaker string a PERSON line carries. Three names joined still fit; the
#: point is a ceiling on the feed, not a design target - the watch draws a name, not a CV.
kSpeakersMax = 64


def _speakers(talk: Talk) -> str:
    """A talk's speakers as one display string, or "" when it names none.

    `Talk.persons` is already display names: schedule.py takes `public_name` (falling
    back to `name`) from each entry and never the biography - which in the repo's own
    38C3 fixture runs to 4,436 characters for a single speaker.
    """
    joined = ", ".join(n for n in (_one_line(p) for p in talk.persons) if n)
    return joined[:kSpeakersMax].rstrip()


#: The longest title the watch keeps. Mirrors `kTitleMax` in
#: app/Software/Libs/Header/Limits.hpp, where the number is decided and argued; a test below
#: reads that header and fails if the two drift apart.
#:
#: It used to be 92, and the bridge had no ceiling of its own: 24 of the committed
#: programme's 204 titles are longer than that, arrived at the watch's parser whole, and were
#: cut THERE, silently, at the exact place the Detail screen claims to show a talk in full.
#: So the bridge bounds the title itself, at the watch's own ceiling, and marks the cut.
kTITLE_MAX = 144


def _title(text: str) -> str:
    """A talk's title: folded for the watch's font, and bounded to what the watch can keep.

    The cut is MARKED with the same trailing dots the watch writes, so a title too long for
    the message says so in the data rather than looking complete.
    """
    folded = _one_line(text)
    if len(folded) <= kTITLE_MAX:
        return folded
    return folded[: kTITLE_MAX - 3] + "..."


def _one_line(text: str) -> str:
    """Collapse whitespace, then fold: the record format is line-oriented and the title
    is the remainder of its line, so an embedded newline would forge a record.

    Order matters. Collapsing FIRST turns a newline into a space; folding first maps it
    to '?' and leaves a question mark in the middle of a legitimate title. Both are
    safe - neither can forge a record - but only one is readable.
    """
    return _fold_title(" ".join(text.split()))


def emit(schedule: Schedule) -> str:
    """Serialise `schedule` to the watch wire format.

    Rooms and tracks are indexed rather than named on each TALK line, so a talk that
    references room 3 costs one digit, not the room's name twenty times over. Indexes
    are assigned in the order the feed lists them, which is stable for a given feed.
    """
    tz = _zone(schedule)

    room_idx = {name: i for i, name in enumerate(dict.fromkeys(schedule.rooms))}
    track_idx = {name: i for i, name in enumerate(dict.fromkeys(schedule.tracks))}

    lines: List[str] = [FORMAT_VERSION]

    conf_start = _epoch(schedule.start[:10], schedule.start[11:16], tz) if len(schedule.start) >= 16 else 0
    conf_end = _epoch(schedule.end[:10], schedule.end[11:16], tz) if len(schedule.end) >= 16 else 0
    # A CONF line with no usable window is worse than none: the app treats the window
    # as "the conference is happening", and 0..0 would read as "long over".
    if conf_start and conf_end and conf_end > conf_start:
        lines.append(f"CONF {_one_line(schedule.acronym)} {conf_start} {conf_end} "
                     f"{_one_line(schedule.time_zone_name)}")

    for name, i in room_idx.items():
        lines.append(f"ROOM {i} {_one_line(name)}")
    for name, i in track_idx.items():
        lines.append(f"TRACK {i} {_one_line(name)}")

    kept: List[Talk] = []
    for talk in schedule.talks:
        if _epoch(talk.day, talk.start, tz) == 0:
            continue                       # unreadable start: dropped, not guessed
        kept.append(talk)

    for talk in kept:
        start = _epoch(talk.day, talk.start, tz)
        mins = talk.duration_minutes
        r = room_idx.get(talk.room, -1)
        t = track_idx.get(talk.track, -1)
        code = _one_line(talk.code)
        title = _title(talk.title)
        lines.append(f"TALK {start} {mins} {r} {t} {code} {title}")

    # The display times, in their own record type so a watch that predates them
    # ignores them instead of misreading a title. Index refers to the talk's position
    # in the TALK sequence above.
    for i, talk in enumerate(kept):
        shown = _display(talk.start)
        if shown:
            lines.append(f"WHEN {i} {shown}")

    # The talk's identity, in its own record type for the same reason as WHEN: an index
    # refers to the talk's position in the sequence above, so a watch that predates this
    # record has talks it cannot SAVE rather than talks whose fields have all shifted.
    #
    # Dashes stripped, because they carry no identity - the watch accepts them either way,
    # and 4 characters saved on each of 140 talks is 560 bytes of a programme that is
    # compiled into the app. The feed's form is the canonical dashed one; this is the
    # canonical PACKED one, and they parse to the same 16 bytes.
    for i, talk in enumerate(kept):
        guid = _one_line(talk.guid).replace("-", "")
        if guid:
            lines.append(f"GUID {i} {guid}")

    # The conference DAY each talk falls on, 1-based, in its own record for the same
    # reason `WHEN` is one: a seventh field on TALK would be swallowed into the title by
    # an older reader, whereas an unknown RECORD is ignored and that is the right
    # treatment. On a four-day conference "11:30" alone cannot say which day it means,
    # and the watch cannot derive it - turning an epoch into a local date needs the tz
    # database it does not have. Only sent when the programme has more than one day,
    # because on a single-day one the number is noise on every screen.
    if len(schedule.days) > 1:
        day_no = {d: n + 1 for n, d in enumerate(schedule.days)}
        for i, talk in enumerate(kept):
            n = day_no.get(talk.day)
            if n:
                lines.append(f"DAY {i} {n}")

    # The speakers, on their own record type for the same reason as WHEN: a watch that
    # predates this line ignores it rather than misreading a title - and a name folded
    # into a TALK field would be exactly as invisible when it went wrong. The index
    # refers to the talk's position in the TALK sequence above, as WHEN's does.
    for i, talk in enumerate(kept):
        names = _speakers(talk)
        if names:
            lines.append(f"PERSON {i} {names}")

    return "\n".join(lines) + "\n"
