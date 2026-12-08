#!/usr/bin/env bash
# Packs the zip the UNA app portal accepts.
#
# The portal takes one archive per version, and the SDK's deploy doc lists what belongs in
# it: the .uapp, the manifest, the icon, and optionally previews/assets. This script
# reproduces that layout from the build output, so the release artifact is the thing you
# upload rather than something you assemble by hand each time.
#
#   ./scripts/package-app.sh [build-output-dir] [dist-dir]
#
# The app-manifest.json lives in app/ and is copied in; minKernelVersion is stamped into it
# by the SDK resolver during CI, not by this script.

set -euo pipefail

OUT_DIR="${1:-app/OutputLVGL}"
DIST_DIR="${2:-dist}"
MANIFEST="app/app-manifest.json"

die() { echo "package-app: $*" >&2; exit 1; }

[ -d "$OUT_DIR" ] || die "no build output at '$OUT_DIR' - build the app first"
[ -f "$MANIFEST" ] || die "no manifest at '$MANIFEST'"

# The .uapp is what the watch runs. Its name carries the version, so refuse to guess
# between several rather than shipping the wrong one.
mapfile -t UAPPS < <(find "$OUT_DIR" -maxdepth 2 -name '*.uapp' -type f | sort)
[ "${#UAPPS[@]}" -gt 0 ] || die "no .uapp under '$OUT_DIR'"
[ "${#UAPPS[@]}" -eq 1 ] || die "${#UAPPS[@]} .uapp files under '$OUT_DIR' - expected one:
$(printf '  %s\n' "${UAPPS[@]}")"

UAPP="${UAPPS[0]}"
VERSION=$(basename "$UAPP" .uapp)

# The icon is required by the portal. It may be beside the output or under Resources.
ICON=""
for candidate in "$OUT_DIR/icon.png" app/Resources/icon.png app/Resources/icon_240x240.png; do
    [ -f "$candidate" ] && { ICON="$candidate"; break; }
done
[ -n "$ICON" ] || die "no icon.png found (looked in '$OUT_DIR' and app/Resources)"

STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT

cp "$UAPP" "$STAGE/"
cp "$MANIFEST" "$STAGE/app-manifest.json"
cp "$ICON" "$STAGE/icon.png"

# Optional, and included only when the build produced them: the portal shows these on the
# app page, and an empty directory is worse than none.
for extra in previews assets; do
    if [ -d "$OUT_DIR/$extra" ]; then
        cp -r "$OUT_DIR/$extra" "$STAGE/"
    fi
done

mkdir -p "$DIST_DIR"
ZIP="$DIST_DIR/${VERSION}.zip"
rm -f "$ZIP"
( cd "$STAGE" && zip -r -q "$OLDPWD/$ZIP" . )

echo "packaged: $ZIP"
unzip -l "$ZIP" | tail -n +2 | head -n -2

# What the wearer's phone checks: the manifest must be strict JSON with the version the
# reader was built for. Cheap to verify here, expensive to discover after an upload.
python3 - "$ZIP" <<'PY'
import json, sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as z:
    m = json.loads(z.read("app-manifest.json"))
if m.get("manifest_version") != 1:
    sys.exit(f"manifest_version must be 1, got {m.get('manifest_version')!r}")
if not m.get("minKernelVersion"):
    sys.exit("minKernelVersion is missing - run the SDK resolver with --stamp")
print(f"manifest ok: manifest_version=1 minKernelVersion={m['minKernelVersion']}")
PY
