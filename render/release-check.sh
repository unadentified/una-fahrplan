#!/bin/bash
# The release gate: one script, five steps, one description of each.
#
#   host     configure the host suite from scratch in a temp directory, build it, run
#            every *_test binary, and fail on the first one that does
#   scripts  the bake driver's suite (scripts/tests) - the code that can overwrite the
#            shipped programme
#   bridge   the parsers, against the real-feed fixtures
#   arm      the watch build (arm-none-eabi) into build/, writing the .uapp to app/OutputLVGL
#   package  scripts/package-app.sh - the zip the app portal accepts
#
# Order matters at the end: the packager reads the .uapp the arm build just produced, so
# packaging runs after it, not before. (This script used to describe "arm build, package,
# host suite" in its header and then run only the first and the third - it never called
# scripts/package-app.sh, and it ran `make` inside a gitignored build directory that does
# not exist on a fresh clone, so `set -e` killed it there. Both are fixed here, which is
# why the header now matches what the body does.)
#
# A step that cannot run is SKIPPED - named, with the reason, and counted in the summary.
# It never claims to have run, and it never claims a pass it did not earn: the summary
# says "3 of 5 steps ran, 2 skipped". `--strict` (what CI uses) turns a skip into a
# failure, so a release job cannot quietly ship without its toolchain.
#
#   bash render/release-check.sh                    # the whole gate
#   bash render/release-check.sh --only host,scripts,bridge
#   bash render/release-check.sh --only arm,package --strict
#
# UNA_SDK is needed by the host suite (the store and message tests link the SDK headers
# and its FakeFileSystem) and by the arm build. It is taken from the environment, else
# from ../una-sdk, else from ~/una-sdk.
#
# BUILD_VERSION, when set, is passed to the arm build's configure - a release takes its
# version from the tag, and the version is a build input, not something this script
# invents.

set -euo pipefail

cd "$(dirname "$0")/.."
REPO=$PWD

ALL_STEPS="host scripts bridge arm package"
WANT=""
STRICT=0
IN_CONTAINER=0
JOBS=$( (command -v nproc >/dev/null && nproc) || echo 4 )

usage() {
    awk 'NR > 1 && /^#/ { sub(/^# ?/, ""); print; next } NR > 1 { exit }' "$0"
    exit "${1:-0}"
}

# ---------------------------------------------------------------- arguments
while [ $# -gt 0 ]; do
    case "$1" in
        --only)
            [ $# -ge 2 ] || { echo "release-check: --only needs a step list (known: $ALL_STEPS)" >&2; exit 2; }
            WANT="${2//,/ }"; shift 2 ;;
        --only=*) WANT="${1#*=}"; WANT="${WANT//,/ }"; shift ;;
        --skip)
            [ $# -ge 2 ] || { echo "release-check: --skip needs a step list (known: $ALL_STEPS)" >&2; exit 2; }
            for s in ${2//,/ }; do WANT="$WANT $(for a in $ALL_STEPS; do [ "$a" = "$s" ] || echo "$a"; done)"; done; shift 2 ;;
        --strict) STRICT=1; shift ;;
        --in-container) IN_CONTAINER=1; shift ;;
        -h|--help) usage 0 ;;
        *) echo "release-check: unknown argument '$1' (try --help)" >&2; exit 2 ;;
    esac
done

if [ -z "$WANT" ]; then
    WANT=$ALL_STEPS
else
    # --skip can produce duplicates; the steps are a set, so run each once, in gate order.
    ordered=""
    for s in $ALL_STEPS; do
        for w in $WANT; do [ "$w" = "$s" ] && { ordered="$ordered $s"; break; }; done
    done
    for w in $WANT; do
        case " $ALL_STEPS " in
            *" $w "*) ;;
            *) echo "release-check: unknown step '$w' (known: $ALL_STEPS)" >&2; exit 2 ;;
        esac
    done
    WANT=$ordered
fi
[ -n "${WANT// /}" ] || { echo "release-check: no steps selected" >&2; exit 2; }

step_wanted() { case " $WANT " in *" $1 "*) return 0 ;; *) return 1 ;; esac; }

# ---------------------------------------------------------------- bookkeeping
SUMMARY=""          # "host:ok host:skipped ..." in gate order
SKIPPED=0
RAN=0
HOST_BUILD=""
ARM_BUILT=0

record() { SUMMARY="$SUMMARY $1:$2"; }
fail()   { echo "FAIL: $*" >&2; exit 1; }
skip()   { local s=$1; shift; echo "SKIP $s: $*"; record "$s" skipped; SKIPPED=$((SKIPPED + 1)); }
ok()     { record "$1" ok; RAN=$((RAN + 1)); }

cleanup() {
    if [ -n "$HOST_BUILD" ]; then rm -rf "$HOST_BUILD"; fi
    return 0
}
trap cleanup EXIT

resolve_sdk() {
    if [ -z "${UNA_SDK:-}" ]; then
        # The README clones the SDK into ./una-sdk; a worktree next to a checkout finds it
        # as a sibling; ~/una-sdk is the layout on a dev machine that keeps one.
        for c in ./una-sdk ../una-sdk "$HOME/una-sdk"; do
            if [ -d "$c" ]; then UNA_SDK=$(cd "$c" && pwd); break; fi
        done
    fi
    [ -n "${UNA_SDK:-}" ] || fail "set UNA_SDK to the SDK checkout (tried ./una-sdk, ../una-sdk and ~/una-sdk)"
    [ -d "$UNA_SDK" ] || fail "UNA_SDK=$UNA_SDK is not a directory"
    export UNA_SDK
}

# Some containers mount /tmp noexec, and a test binary that cannot be executed is not a
# test result. Probe with a throwaway script rather than trusting the mount options.
exec_ok() {
    local d=$1
    printf '#!/bin/sh\nexit 0\n' > "$d/.execprobe" 2>/dev/null || return 1
    chmod +x "$d/.execprobe" 2>/dev/null || return 1
    if "$d/.execprobe" >/dev/null 2>&1; then rm -f "$d/.execprobe"; return 0; fi
    rm -f "$d/.execprobe"
    return 1
}

# ---------------------------------------------------------------- 1. host suite
step_host() {
    resolve_sdk
    local base
    if [ -n "${RELEASE_CHECK_BUILD_DIR:-}" ]; then
        base=$RELEASE_CHECK_BUILD_DIR
        rm -rf "$base"; mkdir -p "$base"
    else
        base=$(mktemp -d "${TMPDIR:-/tmp}/fahrplan-host.XXXXXX")
        if ! exec_ok "$base"; then
            # gitignored, and the path the README documents, so a noexec /tmp does not
            # stop the gate - and it is still emptied first, so this is a from-scratch
            # configure, not a `make` over somebody's leftovers.
            echo "note: ${TMPDIR:-/tmp} cannot execute binaries (noexec); building in app/Tests/Host/build"
            rm -rf "$base"
            base="$REPO/app/Tests/Host/build"
            rm -rf "$base"; mkdir -p "$base"
        fi
    fi
    HOST_BUILD=$base

    local log="$HOST_BUILD/.release-check"
    mkdir -p "$log"
    echo "== host: configure $HOST_BUILD"
    cmake -S app/Tests/Host -B "$HOST_BUILD" -DCMAKE_BUILD_TYPE=Debug > "$log/configure.log" 2>&1 \
        || { tail -20 "$log/configure.log" >&2; fail "host suite does not configure (see $log/configure.log)"; }
    echo "== host: build"
    cmake --build "$HOST_BUILD" -j"$JOBS" > "$log/build.log" 2>&1 \
        || { grep -iE 'error:' "$log/build.log" | head -10 >&2; fail "host suite does not build (see $log/build.log)"; }

    local total=0 bad=0 count=0 out line passed failed
    for t in "$HOST_BUILD"/*_test; do
        [ -x "$t" ] || continue
        count=$((count + 1))
        if ! out=$("$t" 2>&1); then
            echo "   FAIL $(basename "$t")"
            printf '%s\n' "$out" | grep -E '^ *FAIL|Results:' | head -6 >&2
            bad=$((bad + 1))
            continue
        fi
        line=$(printf '%s\n' "$out" | grep -o 'Results: [0-9]* passed, [0-9]* failed' | tail -1 || true)
        passed=$(printf '%s' "$line" | sed -n 's/Results: \([0-9]*\) passed.*/\1/p')
        failed=$(printf '%s' "$line" | sed -n 's/.*passed, \([0-9]*\) failed/\1/p')
        [ -n "$passed" ] || { echo "   FAIL $(basename "$t"): no 'Results:' line - the harness did not finish"; bad=$((bad + 1)); continue; }
        [ "$failed" -eq 0 ] || { echo "   FAIL $(basename "$t"): $failed failed"; bad=$((bad + 1)); continue; }
        total=$((total + passed))
        echo "   $(basename "$t"): $passed passed"
    done
    [ "$count" -gt 0 ] || fail "no *_test binaries were built - the host suite built nothing"
    [ "$bad" -eq 0 ] || fail "host suite: $bad of $count binaries failed"
    echo "host suite: $count binaries, $total assertions passed"
    ok host
}

# ---------------------------------------------------------------- 2. bake driver
step_scripts() {
    echo "== scripts: the bake driver's suite"
    python3 -m unittest discover -s scripts/tests -t scripts || fail "scripts/tests failed"
    ok scripts
}

# ---------------------------------------------------------------- 3. bridge
step_bridge() {
    echo "== bridge: the parsers"
    python3 -m unittest discover -s bridge/tests -t bridge || fail "bridge/tests failed"
    ok bridge
}

# ---------------------------------------------------------------- 4. arm build
arm_configure_and_build() {
    # The linker writes a map file into the app OUTPUT_PATH (app/OutputLVGL). That path is
    # gitignored, so it does not exist on a fresh checkout and the link fails with
    # "cannot open map file ...: No such file or directory" - after compiling everything,
    # which is a slow way to learn it. The packager reads the .uapp from the same place.
    mkdir -p app/OutputLVGL
    local args=()
    [ -n "${BUILD_VERSION:-}" ] && args+=(-DBUILD_VERSION="$BUILD_VERSION")
    echo "== arm: configure build/ ${BUILD_VERSION:+(version $BUILD_VERSION)}"
    cmake -S app/Software/Apps/FahrplanLVGL-CMake -B build "${args[@]}" > build.configure.log 2>&1 \
        || { tail -20 build.configure.log >&2; fail "arm build does not configure (see build.configure.log)"; }
    echo "== arm: build"
    cmake --build build -j"$JOBS" > build.build.log 2>&1 \
        || { grep -iE 'error:' build.build.log | head -10 >&2; fail "arm build failed (see build.build.log)"; }
    local uapp
    uapp=$(find app/OutputLVGL -maxdepth 2 -name '*.uapp' -type f | head -1)
    [ -n "$uapp" ] || fail "the arm build finished but produced no .uapp in app/OutputLVGL"
    echo "arm build: $uapp"
}

# The SDK's own build image, borrowed for the toolchain. It is re-invoked with this same
# script so the arm build has one description: the container only supplies the compiler.
arm_in_container() {
    command -v docker >/dev/null 2>&1 || return 1
    resolve_sdk
    echo "== arm: no arm-none-eabi-gcc here - using the SDK's build image"
    docker run --rm -v "$REPO":/work -v "$UNA_SDK":/una-sdk -w /work \
        -e UNA_SDK=/una-sdk -e BUILD_VERSION="${BUILD_VERSION:-}" \
        xanderhendriks/stm32cubeide:16.0 bash -lc '
set -e
apt-get update -qq 2>/dev/null; apt-get install -y --no-install-recommends cmake python3-pip >/dev/null 2>&1
TOOLS=$(find /opt/st/stm32cubeide_* -type f -name arm-none-eabi-gcc | head -1 | xargs dirname)
MAKEDIR=$(find /opt/st/stm32cubeide_* -type f -name make -not -path "*mpu.linux.toolchain*" | head -1 | xargs dirname)
chmod +x "$TOOLS"/arm-none-eabi-* "$MAKEDIR"/make 2>/dev/null || true
export PATH="$TOOLS:$MAKEDIR:/usr/local/bin:/usr/bin:/bin"
python3 -m pip install --break-system-packages -q pyelftools Pillow 2>&1 | tail -1
bash /work/render/release-check.sh --only arm --in-container
' || fail "arm build failed inside the SDK's build image"
}

step_arm() {
    if command -v arm-none-eabi-gcc >/dev/null 2>&1; then
        arm_configure_and_build
        ARM_BUILT=1
        ok arm
    elif [ "$IN_CONTAINER" -eq 1 ]; then
        skip arm "no arm-none-eabi-gcc on PATH even inside the build image"
    elif arm_in_container; then
        ARM_BUILT=1
        ok arm
    else
        skip arm "no arm-none-eabi-gcc on PATH and no docker to borrow the SDK's build image"
    fi
}

# ---------------------------------------------------------------- 5. package
step_package() {
    if [ "$ARM_BUILT" -ne 1 ] && step_wanted arm; then
        # Packaging whatever app/OutputLVGL happens to hold would ship a binary this run
        # did not build. The arm step was asked for and could not run, so there is
        # nothing to package that this gate can vouch for.
        skip package "the arm build did not run, so there is no .uapp this gate built"
        return
    fi
    echo "== package: scripts/package-app.sh"
    ./scripts/package-app.sh app/OutputLVGL dist || fail "packaging failed"
    ok package
}

# ---------------------------------------------------------------- run
echo "release gate: $(echo $WANT | tr ' ' ',')  (repo $REPO)"

for s in $WANT; do
    "step_$s"
done

echo
echo "release gate summary:"
for s in $WANT; do
    state=missing
    for e in $SUMMARY; do
        if [ "${e%%:*}" = "$s" ]; then state=${e#*:}; break; fi
    done
    printf '  %-8s %s\n' "$s" "$state"
done
echo "  $RAN of $(echo $WANT | wc -w) steps ran, $SKIPPED skipped"

if [ "$SKIPPED" -gt 0 ] && [ "$STRICT" -eq 1 ]; then
    echo "FAIL: $SKIPPED step(s) skipped under --strict" >&2
    exit 1
fi
exit 0
