#!/usr/bin/env python3
"""Compile a wire-format schedule into C, so the app ships with a programme.

Why this exists: the app reads `fahrplan/schedule.txt`, and until now that file had to
be pushed onto the watch before the app could show anything. A .uapp is a plain binary
(checked: `file` reports "data", and the SDK's linker writes it directly), so there is
no container to carry a data file in. Compiling the bytes in is the only way for the
programme to be present on first launch, and it is what the fonts already do.

The build runs this, so nobody has to sideload anything: fetch the feed, run the
bridge, run this, build. `scripts/` in CI does exactly that.

Deterministic on purpose - the same feed must produce the same C file, byte for byte,
or an unchanged schedule would still show a diff. Ties into `titles.py`'s rule for the
same reason: a build's output may not depend on when it ran.

Usage
    scripts/embed-schedule.py schedule.txt -o app/Software/Libs/Sources/Generated/ScheduleData.c
    cat schedule.txt | scripts/embed-schedule.py -o ...

Exit codes: 0 written, 1 the input is not a schedule, 2 bad usage.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

#: The first token of the wire format. Anything else is not a schedule and must not be
#: compiled into the app: a silent bad bake is worse than a loud refusal, because the
#: watch would show an empty programme and nothing would say why.
FORMAT_PREFIX = "FAHRPLAN "

#: The app's own cap on what it will parse (`kScheduleFileMax`, 64 KB). Refusing here
#: rather than at runtime means an over-long feed is a build failure with a number in
#: it, not a watch that quietly drops the last talks.
MAX_BYTES = 64 * 1024


def escape(data: str) -> str:
    """Quote `data` as C string-literal lines, safe for any byte.

    Non-printable and non-ASCII bytes become three-digit OCTAL escapes rather than
    \\xNN, because a \\x escape in C consumes every hex digit that follows it: "\\xC3A4"
    is one 16-bit escape, not two bytes. Octal is capped at three digits, so it cannot
    swallow the next character. German titles in the feed are full of this.
    """
    out = []
    for ch in data:
        b = ord(ch)
        if ch == "\n":
            out.append("\\n")
        elif ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif 0x20 <= b <= 0x7E:
            out.append(ch)
        else:
            out.append(f"\\{b:03o}")  # a lone byte >= 0x80, as UTF-8 in the feed
    return "".join(out)


def c_lines(text: str) -> list[str]:
    """One C string literal per wire line.

    This replaced a width-based wrapper, which was WRONG in a way nothing would have
    caught: it appended a newline escape to every emitted piece, so any wire line
    longer than the wrap width gained a spurious `\\n` every 96 characters -
    "...TRACK \\n" "1 Ethics..." instead of "...TRACK 1 Ethics...". The programme still
    parsed (the format is line-oriented and a split line is just a line the app ignores),
    so the app would have shown most of a schedule with some talks simply missing, and
    the exit code was 0 throughout.

    One literal per line has no such failure mode: the text is emitted exactly, and the
    generated file diffs line by line against the feed, which is what makes a review of
    it possible at all.
    """
    return ['    "' + escape(raw) + '\\n"' for raw in text.split("\n")]


def records(text: str) -> dict[str, int]:
    kinds: dict[str, int] = {}
    for line in text.splitlines():
        head = line.split(" ", 1)[0]
        if head:
            kinds[head] = kinds.get(head, 0) + 1
    return kinds


def check_guids(text: str) -> None:
    """Refuse to bake a programme whose talk identities are missing or duplicated.

    The whole reason a talk carries a guid is that a wearer's saved talks are keyed on it.
    Two talks sharing one guid would merge their saved state - the exact silent failure
    this design exists to prevent - and it would surface as a bookmark appearing on a talk
    nobody saved, days later, with nothing in any log to explain it.

    Raising here turns that into a red build. It costs one set of 400 strings, at build
    time, where the feed is the only thing that can be wrong.

    A talk with NO guid is refused too, rather than tolerated. It would be a talk nobody
    can save - and on a real feed it means the parser and the feed disagree about the
    record, which is worth discovering before shipping rather than from a bug report.
    """
    talk_count = records(text).get("TALK", 0)
    if talk_count == 0:
        # The empty programme is valid by design: the app shows "no Fahrplan yet".
        return

    guid_records = [ln for ln in text.splitlines() if ln.startswith("GUID ")]
    if not guid_records:
        # A programme with NO identities at all is valid, not a fault: the source gave
        # none (Halfnarp has no guid, and the feed's code is not unique), so the app keys
        # these talks' saves on their normalised TITLES instead. What must still hold is
        # that every talk HAS a title - a title-less talk is one nobody could save, the
        # same failure a guid-less talk would be in a guid-keyed programme.
        #
        # A MIXED programme (some guids, some not) is still refused below: the maker
        # cannot tell which keying a talk is meant to get.
        for line in text.splitlines():
            if not line.startswith("TALK "):
                continue
            parts = line.split(" ", 5)
            rest = parts[5] if len(parts) > 5 else ""
            title = rest.split(" ", 1)[1] if " " in rest else ""
            if not title.strip():
                raise ValueError("a talk with no title cannot be saved "
                                 "(this programme is title-keyed)")
        return

    by_index: dict[int, str] = {}
    for line in text.splitlines():
        if not line.startswith("GUID "):
            continue
        parts = line.split()
        if len(parts) != 3:
            raise ValueError(f"malformed GUID record: {line!r}")
        try:
            idx = int(parts[1])
        except ValueError:
            raise ValueError(f"GUID record with a non-numeric index: {line!r}") from None
        if idx >= talk_count:
            # Silent before this: the record was simply never looked at, because the
            # missing-guid loop only walks 0..talk_count-1. An index past the end means the
            # bridge and the programme disagree about how talks are numbered, which is the
            # kind of thing that is obvious here and baffling three steps later.
            raise ValueError(
                f"GUID record for talk {idx}, but the programme has only {talk_count} "
                f"talks - the wire and the programme disagree about the indexing"
            )
        guid = parts[2].lower()
        if len(guid) != 32 or any(c not in "0123456789abcdef" for c in guid):
            raise ValueError(f"talk {idx}: not 32 hex characters: {parts[2]!r}")
        if idx in by_index:
            raise ValueError(
                f"two GUID records for talk {idx}: {by_index[idx]} and {guid}"
            )
        by_index[idx] = guid

    missing = [i for i in range(talk_count) if i not in by_index]
    if missing:
        raise ValueError(
            f"{len(missing)} of {talk_count} talks have no GUID record "
            f"(first: talk {missing[0]}). A talk without an identity cannot be saved."
        )

    seen: dict[str, int] = {}
    for idx in sorted(by_index):
        guid = by_index[idx]
        if guid in seen:
            raise ValueError(
                f"talks {seen[guid]} and {idx} share the guid {guid} - "
                f"saving one would save the other"
            )
        seen[guid] = idx


def generate(text: str, source: str) -> str:
    check_guids(text)
    body = "".join(f"{ln}\n" for ln in c_lines(text.rstrip("\n")))
    kinds = records(text)
    summary = "  ".join(f"{k}={v}" for k, v in sorted(kinds.items()))
    return f"""/* Generated by scripts/embed-schedule.py - do not edit.
 *
 * The congress programme, compiled into the app, so a freshly installed watch has a
 * programme with nothing to transfer and nothing to set up.
 *
 *   source:     {source}
 *   bytes:      {len(text)}
 *   records:    {summary}
 *
 * Regenerate with:
 *   scripts/embed-schedule.py <feed.txt> -o app/Software/Libs/Sources/Generated/ScheduleData.c
 *
 * A .uapp is a plain binary with no room for extra files, so this is the only way a
 * programme reaches the wearer with no action on their part: a programme update is an app
 * update. ScheduleStore parses these bytes with the same code path it uses for any
 * programme, so there is one parser and not two.
 */

const char fahrplan_schedule_baked[] =
{body}    ;

/* sizeof - 1: the array carries a NUL from the literal, and the parser is given the
 * text length, not the array size. Off by one here drops the last character of the
 * programme.
 *
 * A C cast, not static_cast: this file is compiled as C (it is a .c under Sources/),
 * and the name is deliberately .c rather than .cpp because C gives a file-scope
 * `const` array EXTERNAL linkage while C++ would make it internal - and the extern
 * declaration in ScheduleStore.cpp would then never resolve. */
const unsigned int fahrplan_schedule_baked_len =
    (unsigned int)(sizeof(fahrplan_schedule_baked)) - 1u;
"""


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("feed", nargs="?", help="wire-format schedule; default is stdin")
    ap.add_argument("-o", "--out", required=True, help="the .c file to write")
    ap.add_argument("--source", default=None,
                    help="what to record as the origin (default: the input path)")
    args = ap.parse_args(argv)

    text = Path(args.feed).read_text(encoding="utf-8") if args.feed else sys.stdin.read()

    if not text.strip():
        print("embed-schedule: input is empty - refusing to bake an empty programme",
              file=sys.stderr)
        return 1
    if not text.lstrip().startswith(FORMAT_PREFIX):
        first = text.lstrip().split("\n", 1)[0][:40]
        print(f"embed-schedule: not a schedule (expected it to start with "
              f"{FORMAT_PREFIX!r}, got {first!r})", file=sys.stderr)
        return 1
    if len(text.encode("utf-8")) > MAX_BYTES:
        print(f"embed-schedule: {len(text)} bytes exceeds the app's {MAX_BYTES} cap",
              file=sys.stderr)
        return 1

    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(generate(text, args.source or args.feed or "<stdin>"), encoding="utf-8")

    kinds = records(text)
    print(f"embed-schedule: {out}  {len(text)} bytes  " +
          "  ".join(f"{k}={v}" for k, v in sorted(kinds.items())))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
