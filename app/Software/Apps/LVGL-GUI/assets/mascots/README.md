# Mascots: the 40C3 "Citizens"

`bip.svg` is copied verbatim from the official 40C3 style guide package
(`40c3-styleguide-full-latest.zip`, `Assets/Citizens/bip.svg`,
<https://events.ccc.de/congress/2026/infos/styleguide>). The package is **CC0 1.0**,
so it is free to use and to ship inside the app.

bip is a ONE-COLOUR figure (`#75B54B`, the guide's colour 0), which is why it is
stored as an **A8 mask** and tinted at draw time rather than as a colour image:
one byte per pixel instead of three, and the colour comes from `Palette::kPrimary`
so a palette change is still one file. See the SDK's `lvgl_assets.py` on why A8
plus a tint is the idiom for single-colour art.

## Regenerating the mask and its C file

Both steps are run from the SDK root; the generated `images/img_mascot_bip.c` is
committed, so a build needs neither tool.

```sh
# 1. SVG -> a 104x104 alpha mask. 768 dpi renders it 8x and Lanczos downsamples, so
#    the geometry is resolved well before the 104 px it lands on.
#
#    -channel A -threshold 50% then makes the mask BINARY, and that is the step worth
#    understanding. The panel stores TWO bits of alpha, and the tint is applied over
#    black, so the four levels come out as: below 50% coverage nothing at all, 50-99%
#    a dark green (#005500, 2.3:1 - under the 3:1 legibility floor), and only 100%
#    the guide's green. bip is thin line art: at 104 px almost every pixel of a stroke
#    is an edge pixel, so the whole figure would render as the dark, sub-floor green
#    with a few bright streaks. Cutting at 50% instead makes every stroke solid and
#    the figure read as the flat green the guide draws it in - the edges are hard,
#    which is the same trade the panel makes everywhere else.
convert -background none -density 768 bip.svg -resize 104x104 -filter Lanczos \
        -channel A -threshold 50% +channel -depth 8 PNG32:bip.png

# 2. mask -> LVGL image descriptor (the SDK's own converter, LVGLImage.py)
python3 $UNA_SDK/ThirdParty/lvgl/scripts/LVGLImage.py --ofmt C --cf A8 \
        --name img_mascot_bip -o <app>/assets/images <app>/assets/mascots/bip.png
```

The second command is what `Utilities/Scripts/lvgl_assets/lvgl_assets.py` issues
for the `images` entry in [`../assets.json`](../assets.json); running it directly keeps the fonts
out of it, and `lvgl_assets.py` needs `npx` for those. `LVGLImage.py` imports
`lz4` at module load even for A8, which never compresses - a two-line stub on
`PYTHONPATH` is enough if the package is absent.

## What was NOT done to the artwork, and why

The vision review of the first render flagged the face as faint - the eyes and mouth are
about one pixel at 104 px, because bip's facial detail is drawn in fractions of its 138
unit viewBox. Dilating the mask by a pixel was tried and rejected: it nearly doubles the
ink (2260 -> 4395 px) and closes the gaps between the hatch lines, so the figure stops
being the guide's fine hatch and becomes a heavy solid shape. The artwork is official and
CC0; the honest options were to render it as drawn or to redraw it, and redrawing it is
not this app's call to make.

See also: [README](../../../../../../README.md) for the app as a whole, and
[`DEVICE.md`](../../../../../../DEVICE.md) for the panel the artwork is sized for.
