#!/usr/bin/env python3
"""Compile each talk's abstract into the app, compressed, keyed by talk index.

Why this exists: the Detail screen is the one screen that claims to show a talk in full,
and it has no room for prose. The message pool is 216 bytes and already spent (55 header +
144 title + 12 room + 1 track + 4 credit = 216 exactly). Prose therefore cannot ride the
wire or a message - it has to be baked, like the programme itself.

Why compressed, and why per talk: the 204 abstracts are 131.8 KB raw. The app image is
loaded into RAM, so raw text costs RAM byte for byte: 132 KB would take the image from
376 KB to ~508 KB of a 614,400-byte region and leave the LVGL heap ~100 KB. Deflated at
level 9 the same text is 77.7 KB (59% of raw), leaving ~157 KB.

Per talk, not one stream: one stream is 57.4 KB (44%), but reaching talk 200 means
inflating the 132 KB in front of it. A stream per talk is 77.7 KB and costs a bounded
inflate - the largest single abstract is 3,323 bytes, so the scratch is 4 KB at worst,
and the common case is the 593-byte median.

KEYED BY GUID, NOT BY POSITION. The wire format is not touched: `kScheduleFileMax` stays
64 KiB, `ScheduleStore` parses the same bytes as before, and there is still one parser.
The join is the guid the schedule already carries - 204 of 204 in the committed programme
match the feed one-to-one - so a talk is found the same way a saved talk is. A talk the
feed has no abstract for gets a zero-length record, and the screen says so rather than
showing an empty box.

Deterministic on purpose, like embed-schedule.py: the same feed must produce the same C
file, byte for byte, or an unchanged programme would still show a diff.

Usage
    scripts/embed-abstracts.py --json fahrplan.v2.json \\
        --schedule app/Software/Libs/Sources/Generated/ScheduleData.c \\
        -o app/Software/Libs/Sources/Generated/AbstractData.c

Exit codes: 0 written, 1 the inputs disagree or are unreadable, 2 bad usage.
"""

from __future__ import annotations

import argparse
import html
import json
import re
import sys
import zlib
from pathlib import Path

#: The generated programme, as C: `GUID <idx> <32 hex>` per talk.
GUID_RE = re.compile(r"GUID\s+(\d+)\s+([0-9a-fA-F]{32})")

#: The deflate window the bake uses, as bits. 10 = 1 KiB of history, which is all a
#: talk's abstract needs: the median record is 593 bytes, so almost every back-reference
#: is within 1 KiB anyway. Measured on the committed feed: 1 KiB costs 174 bytes over
#: 32 KiB (79,508 vs 79,334), and it lets the decoder keep a 1 KiB ring instead of a
#: 32 KiB one - which on this watch is RAM, because the image is loaded into RAM.
WINDOW_BITS = 10

#: `unsigned short` bounds the index; refuse rather than silently wrap.
MAX_RECORD = 0xFFFF
MAX_COUNT = 0xFFFF

# --- plain text -------------------------------------------------------------
#
# The feed's abstracts are Markdown: in the committed programme six talks carry `**bold**`,
# seven carry `[text](url)`, one uses bullets and two backticks. Baked as-is they render the
# asterisks and the parentheses on the glass, which is how "the description looks garbled"
# started. Stripping happens HERE, at bake time, not on the watch: the watch has 216 bytes of
# message pool and a 3,360-byte text buffer, and no reason to run a Markdown parser.

_BOLD = re.compile(r"(\*\*|__)(.+?)\1", re.S)
_ITALIC = re.compile(r"(?<![\w*])([*_])(?!\s)(.+?)(?<!\s)\1(?![\w*])", re.S)
_CODE = re.compile(r"`([^`]*)`")
_LINK = re.compile(r"!?\[([^\]]*)\]\((?:[^()]|\([^()]*\))*\)")
_AUTOLINK = re.compile(r"<https?://[^>]*>")
_TAG = re.compile(r"<[a-zA-Z/][^>]*>")
_BULLET = re.compile(r"(?m)^\s{0,3}[-*+]\s+")
_HEADING = re.compile(r"(?m)^\s{0,3}#{1,6}\s*")
_QUOTE = re.compile(r"(?m)^\s{0,3}>\s?")
_RULE = re.compile(r"(?m)^\s{0,3}([-*_])\s*(?:\1\s*){2,}$")


def plain(text: str) -> str:
    """Markdown and HTML out, prose in, without changing the words.

    Order matters: links before emphasis (a `[**x**](url)` keeps its bold), tags and
    autolinks before entities are unescaped (so a `&lt;` in the source stays a character),
    and rules before bullets (a `---` is not a list item).
    """
    if not text:
        return ""
    out = _RULE.sub("", text)
    out = _LINK.sub(r"\1", out)
    out = _AUTOLINK.sub("", out)
    out = _TAG.sub("", out)
    out = _BOLD.sub(r"\2", out)
    out = _ITALIC.sub(r"\2", out)
    out = _CODE.sub(r"\1", out)
    out = _HEADING.sub("", out)
    out = _QUOTE.sub("", out)
    out = _BULLET.sub("\u00b7 ", out)
    out = html.unescape(out)
    # Collapse the whitespace the removals left behind, but keep paragraph breaks: a blank
    # line is the only structure a 17-character-wide column can afford.
    out = re.sub(r"[ \t]+", " ", out)
    out = re.sub(r" *\n *", "\n", out)
    # Paragraph breaks survive as ONE blank line: a paragraph run together with the
    # one before it is invisible structure, and the reviewer counted that as part of
    # why the page reads as an undifferentiated block.
    out = re.sub(r"\n{3,}", "\n\n", out)
    return out.strip()


def guids_from_schedule(path: Path) -> list[str]:
    """The programme's talk order, as guids, from the generated C.

    Reading the GENERATED file rather than the live JSON is deliberate: it is the thing
    that actually ships, so if the bake and the app ever disagreed about the order, this
    is where it shows up. Two schedules in one repository cannot drift apart unseen.
    """
    text = path.read_text(encoding="utf-8", errors="replace")
    pairs = [(int(i), g.lower()) for i, g in GUID_RE.findall(text)]
    if not pairs:
        raise ValueError(f"{path}: no GUID records - was this generated by embed-schedule?")
    pairs.sort()
    order = [g for _, g in pairs]
    if [i for i, _ in pairs] != list(range(len(pairs))):
        raise ValueError(f"{path}: GUID indices are not 0..{len(pairs) - 1}")
    if len(set(order)) != len(order):
        raise ValueError(f"{path}: duplicate guids - the schedule is already broken")
    return order


def abstracts_by_guid(path: Path) -> dict[str, str]:
    """`guid -> abstract text`, from the same v2 export the bridge reads."""
    feed = json.loads(path.read_text(encoding="utf-8"))
    events = feed["schedule"]["events"]
    out: dict[str, str] = {}
    for ev in events:
        guid = str(ev.get("guid", "")).replace("-", "").lower()
        if len(guid) != 32:
            continue
        out[guid] = (ev.get("abstract") or "").strip()
    return out


def c_string(data: bytes) -> str:
    """Octal escapes, as in embed-schedule.py.

    A \\x escape in C consumes every hex digit that follows, so binary text written that
    way can silently swallow the next character or the closing quote. Octal is capped at
    three digits and cannot.
    """
    parts = []
    for b in data:
        ch = chr(b)
        if ch == "\\":
            parts.append("\\\\")
        elif ch == '"':
            parts.append('\\"')
        elif 0x20 <= b <= 0x7E:
            parts.append(ch)
        else:
            parts.append(f"\\{b:03o}")
    return "".join(parts)


def generate(order: list[str], texts: dict[str, str], source: str) -> tuple[str, dict]:
    if len(order) > MAX_COUNT:
        raise ValueError(f"{len(order)} talks exceeds the index's {MAX_COUNT}")

    records = []
    blob = bytearray()
    raw_total = 0
    for idx, guid in enumerate(order):
        raw = plain(texts.get(guid, "")).encode("utf-8")
        # Raw deflate (no zlib header): uzlib's tinflate inflates it, and the 6-byte
        # wrapper would be paid 204 times for nothing.
        c = zlib.compressobj(9, zlib.DEFLATED, -WINDOW_BITS)
        packed = c.compress(raw) + c.flush()
        if len(packed) > MAX_RECORD or len(raw) > MAX_RECORD:
            raise ValueError(
                f"talk {idx} ({guid}): {len(raw)} -> {len(packed)} bytes exceeds the "
                f"u16 record; the index needs widening before this feed can be baked"
            )
        records.append((len(blob), len(packed), len(raw)))
        blob += packed
        raw_total += len(raw)

    stats = {
        "talks": len(order),
        "raw": raw_total,
        "packed": len(blob),
        "empty": sum(1 for _, cl, _ in records if cl == 0),
    }

    body = []
    if not records:
        # An empty programme (the feed published nothing) still needs a valid array: a C
        # array with an empty initialiser does not compile, and the app is built on every
        # commit whether or not a programme was available that day.
        body.append("/* no talks: nothing baked */\n    0")
    for idx, (off, cl, rl) in enumerate(records):
        if cl == 0:
            body.append(f"/* talk {idx:3}: no abstract */")
            continue
        chunk = bytes(blob[off:off + cl])
        # 64 bytes per literal: long enough to keep the file compact, short enough that a
        # feed change shows as a few diff lines rather than one enormous one.
        lines = [chunk[i:i + 64] for i in range(0, len(chunk), 64)]
        body.append(f'/* talk {idx:3}: {rl:5} -> {cl:4} */')
        for ln in lines:
            body.append(f'    "{c_string(ln)}"')

    index = ",\n".join(
        f"    {{{off}u, {cl}u, {rl}u}}" for off, cl, rl in records
    )

    return f"""/* Generated by scripts/embed-abstracts.py - do not edit.
 *
 * Each talk's abstract, deflated (raw, level 9), one stream per talk so a screen can
 * inflate the one it is about to draw and nothing else. Indexed by the talk's place in
 * the programme, which is the same order as the GUID records in ScheduleData.c.
 *
 *   source:     {source}
 *   talks:      {stats['talks']}
 *   text:       {stats['raw']} bytes raw -> {stats['packed']} packed
 *   no abstract:{stats['empty']}
 *
 * The app reads this through AbstractStore, which inflates one record into a caller's
 * buffer with tinfl. Nothing here is parsed at boot: a talk's prose costs RAM only while
 * the Detail screen is showing it.
 */

const unsigned char fahrplan_abstract_blob[] = {{
{chr(10).join(body)}
}};

const unsigned int fahrplan_abstract_blob_len =
    (unsigned int)(sizeof(fahrplan_abstract_blob)) - 1u;

struct FahrplanAbstractRecord {{
    unsigned int   off;   /* byte offset into the blob */
    unsigned short clen;  /* packed length, 0 when the feed had no abstract */
    unsigned short rlen;  /* inflated length */
}};

const struct FahrplanAbstractRecord fahrplan_abstract_index[] = {{
{index}
}};

const unsigned int fahrplan_abstract_count =
    (unsigned int)(sizeof(fahrplan_abstract_index) / sizeof(fahrplan_abstract_index[0]));

/* The deflate window the streams were baked with, as bits: the decoder's ring must be
 * at least 2^this, and the test that decodes all of them asserts it. Smaller than the
 * bake here means TINF_DICT_ERROR at run time, not a wrong string. */
const unsigned int fahrplan_abstract_window_bits = {WINDOW_BITS}u;
""", stats


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--json", required=True, help="the v2 export the programme was baked from")
    ap.add_argument("--schedule", required=True, help="Generated/ScheduleData.c")
    ap.add_argument("-o", "--out", required=True, help="the .c file to write")
    ap.add_argument("--source", default=None,
                    help="what to record as the origin (default: the .json's name)")
    args = ap.parse_args(argv)

    try:
        order = guids_from_schedule(Path(args.schedule))
        texts = abstracts_by_guid(Path(args.json))
    except (OSError, ValueError, KeyError, json.JSONDecodeError) as exc:
        print(f"embed-abstracts: {exc}", file=sys.stderr)
        return 1

    missing = [g for g in order if g not in texts]
    if missing:
        print(f"embed-abstracts: {len(missing)} talks in the programme are not in the "
              f"feed (first: {missing[0]}); refusing to bake text that cannot be "
              f"attributed", file=sys.stderr)
        return 1

    try:
        text, stats = generate(order, texts, args.source or Path(args.json).name)
    except ValueError as exc:
        print(f"embed-abstracts: {exc}", file=sys.stderr)
        return 1

    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(text, encoding="utf-8")
    print(f"embed-abstracts: {out}  {stats['talks']} talks  "
          f"{stats['raw']} -> {stats['packed']} bytes  "
          f"({stats['packed'] / stats['raw']:.0%} of raw)  {stats['empty']} without")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
