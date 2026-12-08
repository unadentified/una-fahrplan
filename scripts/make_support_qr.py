#!/usr/bin/env python3
"""
The support QR on the About screen: the payload, and the mask it becomes.

The owner's call, 2026-12-07:

    "Maybe I just gonna do a 'support Freiheitsrechte' and send them to
     https://freiheitsrechte.org/wehrhafte-demokratie"

Why a QR at all: the watch has no touch and no keyboard, so a link cannot be
tapped or typed. A QR is the only form a link can take on this panel, and a QR
has to encode a real URL - which is why nothing was drawn until the owner named
one. It is not his URL and not this app's to invent.

WHAT THIS WRITES

  assets/support/freiheitsrechte.png  - the mask, one byte of alpha per pixel
  assets/images/img_support_qr.c      - the LVGL image descriptor (via LVGLImage.py)

and the second file is committed, so a build needs neither this script nor the
`qrcode` package - exactly the arrangement assets/mascots/README.md describes for
the Citizens.

HOW THE MASK IS BUILT, AND WHY IT IS "INVERTED"

The panel draws an A8 mask by tinting it: alpha 255 takes the tint colour, alpha 0
shows the screen's black background through. A QR needs DARK modules on a LIGHT
ground, so the pixels that must be white are the opaque ones:

    quiet zone + light modules  -> alpha 255  -> drawn white
    dark modules                -> alpha 0    -> screen black shows through

Tint it white (Palette::kText) and the polarity comes out right: a scanner sees a
normal dark-on-light QR. Inverting the mask instead would rely on the scanner
accepting an inverted symbol, which is not a thing to bet a link on.

The quiet zone is the standard four modules and it is part of the mask, not
padding added at draw time - without it most decoders fail, and it is also what
keeps the symbol inside the 216 px circle (see below).

SIZING

The URL is 46 bytes. `qrcode` picks the smallest version that holds it at error
correction M (15% recoverable): version 4, 33x33 modules. With the quiet zone that
is 41 units, and 3 px per unit is 123 px - the largest integer scale whose symbol
plus a heading, a caption and a hint still fits the round glass (4 px/unit would be
164 px, which cannot fit a full-width row at the top or bottom of the circle).
Integer scale and no resampling is not cosmetic: LVGL draws the mask 1:1, so any
other scale would give modules of 3 and 4 px and blur the grid a scanner reads.
"""

import pathlib
import subprocess
import tempfile
import sys

import qrcode

URL = "https://freiheitsrechte.org/wehrhafte-demokratie"
EC = qrcode.constants.ERROR_CORRECT_M
QUIET = 4          # modules, per the QR spec; also what keeps the symbol readable
SCALE = 3          # px per module, an integer on purpose (see SIZING above)
NAME = "img_support_qr"

ROOT = pathlib.Path(__file__).resolve().parent.parent
APP = ROOT / "app" / "Software" / "Apps" / "LVGL-GUI"
PNG = APP / "assets" / "support" / "freiheitsrechte.png"
OUT = APP / "assets" / "images"


def matrix() -> list[list[bool]]:
    """True where the pixel must be drawn (light), False for a dark module."""
    qr = qrcode.QRCode(error_correction=EC, box_size=1, border=QUIET)
    qr.add_data(URL)
    qr.make(fit=True)
    # qrcode's own matrix is True = dark, which is the opposite of what this mask
    # wants, so it is inverted once here rather than in the PNG writer.
    return [[not bool(cell) for cell in row] for row in qr.get_matrix()]


def write_png(rows: list[list[bool]]) -> None:
    from PIL import Image

    units = len(rows)
    size = units * SCALE
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    px = img.load()
    for uy, row in enumerate(rows):
        for ux, light in enumerate(row):
            if not light:
                continue
            for dy in range(SCALE):
                for dx in range(SCALE):
                    px[ux * SCALE + dx, uy * SCALE + dy] = (255, 255, 255, 255)
    PNG.parent.mkdir(parents=True, exist_ok=True)
    img.save(PNG)
    print(f"{PNG}: {size}x{size} px, {units} units x {SCALE} px")


def write_c() -> None:
    sdk = subprocess.run(
        ["bash", "-lc", "echo ${UNA_SDK:-$HOME/una-sdk}"], capture_output=True, text=True
    ).stdout.strip()
    script = pathlib.Path(sdk) / "ThirdParty" / "lvgl" / "scripts" / "LVGLImage.py"
    if not script.exists():
        sys.exit(f"LVGLImage.py not found under {sdk} - set UNA_SDK")
    cmd = [
        sys.executable, str(script), "--ofmt", "C", "--cf", "A8",
        "--name", NAME, "-o", str(OUT), str(PNG),
    ]
    # LVGLImage.py imports lz4 at module load even for A8, which never compresses.
    # A two-line stub on PYTHONPATH is enough when the package is absent.
    stub = pathlib.Path(tempfile.mkdtemp(prefix="lvgl-lz4-stub-"))
    (stub / "lz4").mkdir(parents=True, exist_ok=True)
    (stub / "lz4" / "__init__.py").write_text("")
    (stub / "lz4" / "block.py").write_text(
        "def compress(*a, **k):\n"
        "    raise NotImplementedError('A8 never compresses')\n"
    )
    env = {"PYTHONPATH": str(stub)}
    import os
    env = {**os.environ, **env}
    print("+", " ".join(cmd))
    subprocess.run(cmd, check=True, env=env)
    print(f"{OUT / (NAME + '.c')} written")


def parse_c() -> bytes:
    """The bytes LVGLImage.py wrote into the committed descriptor."""
    text = (OUT / (NAME + ".c")).read_text()
    body = text.split("= {", 1)[1].split("};", 1)[0]
    values = [v.strip() for v in body.replace("\n", " ").split(",")]
    out = bytearray()
    for v in values:
        if not v:
            continue
        assert v.startswith("0x"), f"unexpected token {v!r}"
        out.append(int(v, 16))
    return bytes(out)


def verify() -> int:
    """Read the committed C back and compare it with the QR it is supposed to be.

    This is the check the mask cannot be trusted without: it proves the whole chain -
    matrix -> PNG -> LVGLImage -> C - is faithful, and that every module landed on an
    exact SCALE x SCALE block of one value (a resampled or misaligned mask would show
    modules of mixed alpha, which is exactly what a scanner cannot read). The QR's own
    correctness is the library's job; this checks that nothing between the library and
    the watch changed it.
    """
    data = parse_c()
    rows = matrix()
    units = len(rows)
    size = units * SCALE
    assert len(data) == size * size, f"{len(data)} bytes, expected {size * size}"

    alphas = set(data)
    if not alphas <= {0x00, 0xFF}:
        print(f"FAIL: {sorted(alphas)} - the mask is not binary")
        return 1

    bad = 0
    for uy in range(units):
        for ux in range(units):
            block = {
                data[(uy * SCALE + dy) * size + ux * SCALE + dx]
                for dy in range(SCALE)
                for dx in range(SCALE)
            }
            if len(block) != 1 or block.pop() != (0xFF if rows[uy][ux] else 0x00):
                bad += 1
    if bad:
        print(f"FAIL: {bad} of {units * units} modules are wrong or mixed")
        return 1

    print(f"OK: {size}x{size} px = {units}x{units} modules x {SCALE} px, all uniform, "
          f"binary alpha, matches the matrix for {URL}")
    return 0


if __name__ == "__main__":
    rows = matrix()
    assert all(len(r) == len(rows) for r in rows), "QR matrix is not square"
    write_png(rows)
    if "--verify" in sys.argv:
        sys.exit(verify())
    if "--png-only" not in sys.argv:
        write_c()
