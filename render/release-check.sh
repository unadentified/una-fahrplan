#!/bin/bash
# The release gate: arm build, package, host suite. Run from anywhere.
set -e
cd "$(dirname "$0")/.."
: "${UNA_SDK:?set UNA_SDK to the SDK checkout}"
docker run --rm -v "$PWD":/work -v "$UNA_SDK":/una-sdk -w /work/app/Software/Apps/FahrplanLVGL-CMake -e UNA_SDK=/una-sdk \
  xanderhendriks/stm32cubeide:16.0 bash -lc '
set -e
apt-get update -qq 2>/dev/null; apt-get install -y --no-install-recommends cmake python3-pip >/dev/null 2>&1
TOOLS=$(find /opt/st/stm32cubeide_* -type f -name arm-none-eabi-gcc | head -1 | xargs dirname)
MAKEDIR=$(find /opt/st/stm32cubeide_* -type f -name make -not -path "*mpu.linux.toolchain*" | head -1 | xargs dirname)
chmod +x "$TOOLS"/arm-none-eabi-* "$MAKEDIR"/make 2>/dev/null || true
export PATH="$TOOLS:$MAKEDIR:/usr/local/bin:/usr/bin:/bin"
python3 -m pip install --break-system-packages -q pyelftools Pillow 2>&1 | tail -1
cd /work/app/Software/Apps/FahrplanLVGL-CMake && rm -rf build-arm && mkdir build-arm && cd build-arm
cmake .. -DCMAKE_TOOLCHAIN_FILE=/una-sdk/cmake/toolchain-arm-none-eabi.cmake -DUNA_SDK=/una-sdk >/tmp/c.log 2>&1 || { echo CFG_FAIL; exit 1; }
make -j4 >/tmp/b.log 2>&1 || { echo BUILD_FAIL; grep -iE "error:" /tmp/b.log | head -6; exit 1; }
echo "arm ok"
'
cd app/Tests/Host/build
make -j4 >/dev/null 2>&1
fail=0
for t in *_test; do
  ./"$t" >/dev/null 2>&1 || { echo "FAIL $t"; fail=1; }
done
[ $fail -eq 0 ] && echo "host suite: ok" || { echo "host suite: FAILED"; exit 1; }
