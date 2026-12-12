#!/usr/bin/env bash
# Render the 40C3 programme screens in the simulator.
set -e
BIN=/work/app/Software/Apps/LVGL-GUI/simulator/build/bin/FahrplanLVGLSimulator
OUT=/work/render/out40c3
rm -rf "$OUT"; mkdir -p "$OUT"
SDL_VIDEODRIVER=dummy "$BIN" --script /work/render/script-40c3.txt --headless --out "$OUT" >/dev/null 2>&1
ls -1 "$OUT"/*.png | wc -l
