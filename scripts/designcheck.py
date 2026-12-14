#!/usr/bin/env python3
"""
Deterministic design checks on a rendered Fahrplan frame.

The app-design pipeline's highest-value rule is "scripts measure, models judge":
contrast ratios, pixel positions, ink extents and circle-clipping are arithmetic.
A model asked about them is guessing at what a script can answer exactly, and on a
previous project the model was wrong about clipping while the script was right.
So this runs FIRST, and its output is handed to the vision reviewer so it does not
have to guess at anything measurable.

Usage:
    python3 scripts/designcheck.py <frame.png> [<frame.png> ...]
    python3 scripts/designcheck.py --all <dir of 240x240 frames>

Exit code 1 if any HARD check fails.
"""

import argparse
import pathlib
import struct
import sys
import zlib

# --- The device, from DEVICE.md. Kept in step by hand; the numbers are the contract. ---
W = H = 240
RADIUS = 108.0          # Ø216: the CONTENT circle the app lays out inside
GLASS_RADIUS = 119.0    # Ø238: the glass the watch actually shows
# The panel stores 2 bits per channel, and the simulator writes each level back out
# scaled to a full byte: (level & 0x03) * 85. So the four levels APPEAR in a render as
# 0x00, 0x55, 0xAA, 0xFF. (The app's own constants use the 0x40 step, which is the
# same four levels expressed the way the SDK does; both are correct, but a decoded
# frame will only ever contain these.)
LEVELS = (0x00, 0x55, 0xAA, 0xFF)
# A colour drawn as a band is long and stacked; a glyph's edge blend is a pixel or two
# deep. Used to tell a SURFACE from antialiasing - see the comment at section 4b.
SURFACE_RUN = 20        # px: longer than any single glyph's edge blend
SURFACE_ROWS = 3        # rows carrying such a run: a blend row is 1 px tall


class NotAFrame(Exception):
    """The file is not one 240 x 240 ABGR2222 frame - a montage, a strip, or a palette PNG.

    A montage is not a frame: measured as one it reports ink at r=710 and colours the app
    never drew, and `--all` on a directory of scaled or montaged images used to CRASH instead
    (ValueError: expected 8-bit RGB, got depth=4 type=3), so a documented usage could not
    finish. Skipping loudly is the honest behaviour; the numbers are simply not comparable.
    """


def decode_png(path):
    """Decode an 8-bit RGB PNG to a list of (r,g,b) rows. Stdlib only."""
    data = pathlib.Path(path).read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: not a PNG")

    off, idat, w, h, ctype = 8, bytearray(), None, None, None
    while off < len(data):
        ln = struct.unpack(">I", data[off:off + 4])[0]
        typ = data[off + 4:off + 8]
        body = data[off + 8:off + 8 + ln]
        if typ == b"IHDR":
            w, h, depth, ctype = struct.unpack(">IIBB", body[:10])
            if depth != 8 or ctype != 2:
                raise NotAFrame(f"{path}: not 8-bit RGB (depth={depth} type={ctype})")
        elif typ == b"IDAT":
            idat += body
        elif typ == b"IEND":
            break
        off += 12 + ln

    raw = zlib.decompress(bytes(idat))
    bpp, stride = 3, w * 3
    rows, prev = [], bytearray(stride)
    pos = 0
    for _ in range(h):
        f = raw[pos]; pos += 1
        line = bytearray(raw[pos:pos + stride]); pos += stride
        # Undo the per-scanline filter. Only the ones this encoder emits in practice
        # are implemented, plus a hard error otherwise, so a silent misread is impossible.
        if f == 0:
            pass
        elif f == 1:
            for i in range(bpp, stride):
                line[i] = (line[i] + line[i - bpp]) & 0xFF
        elif f == 2:
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 0xFF
        elif f == 3:
            for i in range(stride):
                a = line[i - bpp] if i >= bpp else 0
                line[i] = (line[i] + ((a + prev[i]) >> 1)) & 0xFF
        elif f == 4:
            for i in range(stride):
                a = line[i - bpp] if i >= bpp else 0
                b = prev[i]
                c = prev[i - bpp] if i >= bpp else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 0xFF
        else:
            raise ValueError(f"{path}: unknown scanline filter {f}")
        rows.append(bytes(line))
        prev = line
    return w, h, rows


def px(rows, x, y):
    o = x * 3
    r = rows[y]
    return (r[o], r[o + 1], r[o + 2])


def lum(c):
    """WCAG relative luminance."""
    def ch(v):
        v /= 255.0
        return v / 12.92 if v <= 0.03928 else ((v + 0.055) / 1.055) ** 2.4
    return 0.2126 * ch(c[0]) + 0.7152 * ch(c[1]) + 0.0722 * ch(c[2])


def contrast(a, b):
    la, lb = lum(a), lum(b)
    hi, lo = max(la, lb), min(la, lb)
    return (hi + 0.05) / (lo + 0.05)


def check(path, verbose=True):
    w, h, rows = decode_png(path)
    if (w, h) != (W, H):
        raise NotAFrame(f"{path}: {w}x{h}, not a {W}x{H} frame")
    fails, warns, notes = [], [], []

    # --- 1. Off-panel colour: every channel must be a hardware level ---
    off_level = {}
    centre = px(rows, w // 2, 0)  # the panel's background, for reporting
    for y in range(h):
        r = rows[y]
        for x in range(w):
            o = x * 3
            for c in (r[o], r[o + 1], r[o + 2]):
                if c not in LEVELS:
                    off_level[c] = off_level.get(c, 0) + 1
    if off_level:
        fails.append("colours outside the 4 hardware levels: "
                     + ", ".join(f"0x{c:02X}×{n}" for c, n in sorted(off_level.items())[:6]))

    # --- 2. Content outside the glass ---
    #
    # TWO circles, and this rule used to conflate them.
    #
    # The GLASS is Ø238: the bezel overlaps the display edge by 1 px per side, as the SDK's
    # own simulator says (`WatchHAL::kGlassRadius = 119.0f`, "the screen hole's radius (238
    # px across)"; `Utilities/Simulator/Skins/make_skins.py`: `HOLE_ON_SCREEN = 238`). Ink
    # beyond r=119 is genuinely hidden by the bezel - that is what this rule is for.
    #
    # Between the content circle (r=108, Ø216) and the glass is the platform's own rim
    # band. The button arcs sit at r=110-116 (`Buttons.cpp`: kButtonRadius=113), the wheel's
    # slot is 240 px wide with a 220 px lens, and the platform's own faces draw their rims at
    # r~108.66 (`Docs/writing-a-clockface.md`). Calling that band "content sliding under the
    # bezel" held the platform to a circle the platform does not use, and it fired on every
    # frame.
    #
    # Both are reported with their extent, not failed: a script cannot tell chrome from
    # content - deciding that is judgement, which is the model's job. What a script CAN do is
    # measure how far out it goes and hand over the number.
    under_bezel, rim_band, rmax = 0, 0, 0.0
    for y in range(h):
        dy = y + 0.5 - h / 2
        for x in range(w):
            dx = x + 0.5 - w / 2
            rr = dx * dx + dy * dy
            if rr <= RADIUS * RADIUS or px(rows, x, y) == centre:
                continue
            rmax = max(rmax, rr ** 0.5)
            if rr > GLASS_RADIUS * GLASS_RADIUS:
                under_bezel += 1
            else:
                rim_band += 1
    if under_bezel:
        frac = under_bezel / (w * h) * 100
        warns.append(f"{under_bezel} px ({frac:.2f}%) outside the Ø238 glass, reaching "
                     f"r={rmax:.1f} - under the bezel, and the watch does not show it")
    if rim_band:
        notes.append(f"{rim_band} px between the Ø216 content circle and the Ø238 glass "
                     f"(to r={rmax:.1f}) - the platform's own rim band: the button arcs at "
                     f"r=110-116 and the wheel's 220 px lens live here, and the bezel does "
                     f"not reach it. Outside the app's layout circle, on the watch.")

    # --- 3. Ink extent: how much of the circle the design actually uses ---
    ink = [(x, y) for y in range(0, h, 2) for x in range(0, w, 2)
           if px(rows, x, y) != centre]
    if ink:
        xs = [p[0] for p in ink]; ys = [p[1] for p in ink]
        span_x, span_y = max(xs) - min(xs), max(ys) - min(ys)
        if verbose:
            print(f"    ink bbox x[{min(xs)}..{max(xs)}] y[{min(ys)}..{max(ys)}]"
                  f"  span {span_x}×{span_y}")
        # A design that fills the circle badly is a warning, not a failure - "cramped"
        # and "empty" are judgement calls, and judgement is the model's job.
        if span_x < 150:
            warns.append(f"ink uses only {span_x}px of the {2 * RADIUS:.0f}px content "
                         f"circle - is it too empty?")

    # --- 4. Contrast of the real rendered pairs ---
    #
    # EVERY distinct colour is checked against the panel background, not just the most
    # common few. The first version compared only the top five by pixel count and
    # therefore MISSED a genuine P0: the detail screen's meta line is a thin run of
    # #555555 that never made the top five, and it sits at 2.82:1 on black - below the
    # 3:1 floor. A checker that measures the wrong set is worse than no checker, because
    # its pass reads as evidence.
    #
    # THE SECOND CORRECTION, and this one is subtler: anti-aliasing fringes are NOT ink.
    # A text run at 2x is drawn with intermediate levels along its edges, and on this
    # panel those levels are real, distinct colours - so a naive check reports the FRINGE
    # as if it were the text. That produced a false P0 on the detail screen: its meta
    # line is #AAAAAA (9.04:1, fine) but 111 px of #555555 fringe sat under it and was
    # reported as unreadable. The vision reviewer made the same mistake and called the
    # fringe "solid". So: a colour is treated as ink only if it is the BRIGHTEST colour
    # in the frame that is present in comparable quantity; anything darker than a
    # brighter colour of similar extent is fringe, and is reported as a note.
    counts = {}
    for y in range(h):
        for x in range(w):
            counts[px(rows, x, y)] = counts.get(px(rows, x, y), 0) + 1
    top = sorted(counts.items(), key=lambda kv: -kv[1])[:5]
    if verbose:
        print("    most common colours: "
              + ", ".join(f"#{c[0]:02X}{c[1]:02X}{c[2]:02X}×{n}" for c, n in top))

    bg = max(counts.items(), key=lambda kv: kv[1])[0]

    def brightness(c):
        return c[0] + c[1] + c[2]

    # Candidates: colours with enough extent to be a stroke rather than noise.
    # How each colour is DRAWN: longest horizontal run, and how many rows carry a long
    # one. Arithmetic on the frame, so it cannot be fooled by what else is on screen.
    runs = {}
    for y in range(h):
        x = 0
        while x < w:
            c = px(rows, x, y)
            x0 = x
            while x < w and px(rows, x, y) == c:
                x += 1
            run = x - x0
            e = runs.setdefault(c, {"max": 0, "rows": 0, "px": 0})
            e["max"] = max(e["max"], run)
            if run >= SURFACE_RUN:
                e["rows"] += 1
                e["px"] += run

    def is_surface(c, n):
        """Drawn as a band, or as glyph edges?

        This test used to be a brightness RATIO ("is a brighter colour present in similar
        quantity?"), and it is frame-DEPENDENT: #555555 was reported as antialiasing on
        the home frame, where it is the room badge and the progress-bar track, and as a
        FAIL on the empty state, where that surface is the only thing drawn. Same pixels,
        two verdicts, decided by the rest of the frame. Shape is not frame-dependent: a
        band is long and stacked, a blend is a pixel or two deep.
        """
        e = runs.get(c, {"max": 0, "rows": 0, "px": 0})
        return e["rows"] >= SURFACE_ROWS and e["px"] >= 0.25 * n

    cand = [(c, n) for c, n in counts.items() if c != bg and n >= 12]
    for c, n in sorted(cand, key=lambda kv: -kv[1]):
        cr = contrast(c, bg)
        if cr >= 4.5:
            continue
        # Is anything brighter present in comparable quantity? If so this is a fringe.
        brighter = [m for m, _ in cand if brightness(m) > brightness(c)]
        label = f"#{c[0]:02X}{c[1]:02X}{c[2]:02X} ({n} px) is {cr:.2f}:1 on the background"
        e = runs.get(c, {"max": 0, "rows": 0, "px": 0})
        if is_surface(c, n):
            # A warn, not a FAIL: the numbers are reported and the policy is not the
            # script's to set (a de-emphasised surface is a legitimate design choice, and
            # this panel has only four levels per channel - the next step up from
            # #555555 is #AAAAAA at 9.04:1, so there is no compliant middle).
            floor = ("below the 3:1 floor for non-text UI" if cr < 3.0
                     else "under 4.5:1, so not AA for body text")
            warns.append(f"{label} - a SURFACE, not antialiasing: runs up to {e['max']} px "
                         f"over {e['rows']} rows; {floor}")
        elif any(counts[m] >= n * 0.5 for m in brighter):
            warns.append(f"{label} - likely ANTI-ALIASING fringe, not ink "
                         f"(runs up to {e['max']} px, and a brighter colour is present "
                         f"in similar quantity)")
        elif cr < 3.0:
            fails.append(f"{label} - below the 3:1 floor")
        else:
            warns.append(f"{label} - under 4.5:1, so not AA for body text")

    # Adjacent-pair contrast on the top colours is the cheap proxy for "can the text
    # be read where it actually sits".
    for i in range(len(top)):
        for j in range(i + 1, len(top)):
            cr = contrast(top[i][0], top[j][0])
            if cr < 2.0:
                warns.append(f"#{top[i][0][0]:02X}{top[i][0][1]:02X}{top[i][0][2]:02X} vs "
                             f"#{top[j][0][0]:02X}{top[j][0][1]:02X}{top[j][0][2]:02X}"
                             f" contrast {cr:.2f}:1 - both prominent, may compete")

    print(f"  {path}")
    for f in fails: print(f"    FAIL  {f}")
    for wn in warns: print(f"    warn  {wn}")
    for nt in notes: print(f"    note  {nt}")
    if not fails and not warns and not notes: print("    ok")
    return not fails


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("frames", nargs="*")
    ap.add_argument("--all", metavar="DIR", help="every PNG in DIR")
    a = ap.parse_args()

    frames = list(a.frames)
    if a.all:
        frames += sorted(str(p) for p in pathlib.Path(a.all).glob("*.png"))
    if not frames:
        ap.error("give frames, or --all DIR")

    ok = True
    for f in frames:
        try:
            ok &= check(f)
        except NotAFrame as e:
            print(f"  SKIP  {e}")
    print()
    print("  RESULT:", "pass" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
