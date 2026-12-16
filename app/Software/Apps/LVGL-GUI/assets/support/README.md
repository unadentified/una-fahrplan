# Support QR: the About screen's second page

`freiheitsrechte.png` is generated, not drawn by hand, from the one URL the project
chose to put behind the support QR - https://freiheitsrechte.org/wehrhafte-demokratie -
and not from a URL invented here.

A QR is the only form a link can take on this device - the panel has no touch and no
keyboard - and a QR has to encode a real URL, so nothing was drawn until the owner
named one. The payload is his, not this app's to invent.

## Regenerate it

```sh
python3 scripts/make_support_qr.py            # mask + the committed C descriptor
python3 scripts/make_support_qr.py --verify   # read the C back and check it is the QR
```

The first command writes `assets/support/freiheitsrechte.png` and, through the SDK's
`LVGLImage.py --cf A8`, `assets/images/img_support_qr.c`. **That C file is committed**,
so a build needs neither the script nor the `qrcode` package - the same arrangement
[`assets/mascots/README.md`](../mascots/README.md) describes for the Citizens. Needs
`UNA_SDK` set (or the SDK at `~/una-sdk`), `qrcode`, `pillow` and `pypng`;
`LVGLImage.py` imports `lz4` at load even for A8, so the script puts a two-line stub on
`PYTHONPATH`.

## Why the mask is inverted, and why that is the right way round

An A8 mask is drawn by tinting it: alpha 255 takes the tint colour, alpha 0 shows the
screen's black through. A QR wants **dark modules on a light ground**, so the opaque
pixels are the light ones:

| in the symbol | alpha | drawn as |
|---|---|---|
| quiet zone, light modules | 255 | white (`Palette::kText` tint) |
| dark modules | 0 | the screen's black showing through |

Tinting it white in `AboutScreen.cpp` therefore produces a normal dark-on-light QR. The
obvious alternative - opaque dark modules - would only work for a scanner that accepts an
inverted symbol, which is not a thing to bet a link on.

The four-module quiet zone is **inside** the mask rather than padding added at draw time:
most decoders fail without it, and on a round panel it is also what keeps the symbol from
running into the glass.

## Sizing: 123 px, and why not bigger

The URL is 46 bytes, so `qrcode` picks version 4 at error correction M (33x33 modules,
15% recoverable). With the quiet zone that is 41 units, and **3 px per unit** is the
largest integer scale that still fits a heading, a caption and a hint inside the 216 px
circle: 4 px/unit would be 164 px, which cannot fit a full-width row at the top or the
bottom of the circle. Integer scale, no resampling - LVGL draws the mask 1:1, so any
other scale would give modules of 3 and 4 px and blur the grid a scanner reads.

## What was verified

- `--verify`: the committed C is read back, and every one of the 41x41 modules must be
  an exact 3x3 block of a single value (alpha 0 or 255), matching the encoder's matrix.
  That is what proves the chain matrix -> PNG -> `LVGLImage.py` -> C changed nothing.
- The rendered frame was decoded back to the URL with a real scanner (see the commit
  message of the commit that added it: the check that matters is a decoder reading what
  the panel actually draws, not the mask agreeing with itself.

See also: [README](../../../../../../README.md) for the app as a whole, and
[`docs/manual.md`](../../../../../../docs/manual.md#6-about) for the About screen that
draws the QR.
