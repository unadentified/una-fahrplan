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
# 1. SVG -> a 104x104 alpha mask. 768 dpi renders it 8x, then Lanczos downsamples:
#    the panel has only two bits of alpha, so an edge is better resolved here than
#    left to the renderer.
convert -background none -density 768 bip.svg -resize 104x104 -filter Lanczos \
        -depth 8 PNG32:bip.png

# 2. mask -> LVGL image descriptor (the SDK's own converter, LVGLImage.py)
python3 $UNA_SDK/ThirdParty/lvgl/scripts/LVGLImage.py --ofmt C --cf A8 \
        --name img_mascot_bip -o <app>/assets/images <app>/assets/mascots/bip.png
```

The second command is what `Utilities/Scripts/lvgl_assets/lvgl_assets.py` issues
for the `images` entry in `../assets.json`; running it directly keeps the fonts
out of it, and `lvgl_assets.py` needs `npx` for those. `LVGLImage.py` imports
`lz4` at module load even for A8, which never compresses - a two-line stub on
`PYTHONPATH` is enough if the package is absent.
