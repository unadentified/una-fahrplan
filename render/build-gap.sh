#!/bin/bash
set -e
cd ~/projects/una-fahrplan
docker run --rm -v "$PWD":/work -v /home/hermes/una-sdk:/una-sdk:ro -e UNA_SDK=/una-sdk una-sim bash -lc '
cd /work/app/Software/Apps/LVGL-GUI/simulator
cmake --build build -j4 2>&1 | grep -iE "error:" | head -3
rm -rf /work/render/gap && mkdir -p /work/render/gap
SDL_VIDEODRIVER=dummy build/bin/FahrplanLVGLSimulator --script /work/render/script-manual.txt --headless --out /work/render/gap >/dev/null 2>&1
echo built
'
