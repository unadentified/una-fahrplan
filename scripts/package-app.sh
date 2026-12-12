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
#
# The archive is written by Python rather than the `zip` binary: the ST build container does
# not necessarily ship `zip`, and a release script that dies on a tool nobody thought about
# only shows up on release day. The same pass validates the manifest, because a package is
# only worth making if its manifest is one the reader will accept.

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
STEM=$(basename "$UAPP" .uapp)          # 40C3_Fahrplan_1.1.2
VERSION="${STEM##*_}"                    # 1.1.2 - the part the manifest mirrors

# The portal requires an icon. It may sit beside the build output or under Resources; the
# app ships its icon at 60x60 and 30x30, so match those names too rather than assuming a
# canonical icon.png exists.
ICON=""
for candidate in "$OUT_DIR/icon.png" app/Resources/icon.png \
                 app/Resources/icon_240x240.png app/Resources/icon_60x60.png \
                 app/Resources/icon_30x30.png; do
    [ -f "$candidate" ] && { ICON="$candidate"; break; }
done
[ -n "$ICON" ] || die "no icon found (looked in '$OUT_DIR' and app/Resources)"

STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT

cp "$UAPP" "$STAGE/"
cp "$MANIFEST" "$STAGE/app-manifest.json"
cp "$ICON" "$STAGE/icon.png"

# STAMP the manifest to the artifact that was actually built.
#
# The committed manifest carries the last released version, and a release build does not
# touch it - so a 1.1.1 build shipped a manifest naming `40C3_Fahrplan_1.0.3.uapp`. The
# portal then rejects the upload with "missing referenced file" for both the binary and
# the icon, which reads like a packaging bug and is really a stale field. The built file
# is the truth here: rewrite the two fields that mirror it, then refuse to write a zip if
# any reference is still unaccounted for.
python3 - "$STAGE" "$(basename "$UAPP")" "$VERSION" <<'PY'
import json, os, sys

stage, binary, version = sys.argv[1], sys.argv[2], sys.argv[3]
path = os.path.join(stage, "app-manifest.json")
with open(path) as fh:
    manifest = json.load(fh)

manifest["binary"] = binary
manifest["appVersion"] = version
manifest["icon"] = "icon.png"

with open(path, "w") as fh:
    json.dump(manifest, fh, indent=2, ensure_ascii=False)
    fh.write("\n")

present = set(os.listdir(stage))
problems = []
for key in ("binary", "icon"):
    name = manifest.get(key) or ""
    if not name or "/" in name:
        problems.append(f"{key} must be a bare filename, got {name!r}")
    elif name not in present:
        problems.append(f"{key} names {name!r}, which is not in the package")
if not manifest.get("id"):
    problems.append("id is empty - the portal cannot match the app")
if problems:
    sys.exit("package-app: " + "; ".join(problems))
print(f"  manifest stamped: binary={binary} appVersion={version}")
PY

# Optional, and included only when the build produced them: the portal shows these on the
# app page, and an empty directory is worse than none.
for extra in previews assets; do
    if [ -d "$OUT_DIR/$extra" ]; then
        cp -r "$OUT_DIR/$extra" "$STAGE/"
    fi
done

mkdir -p "$DIST_DIR"
ZIP="$(cd "$DIST_DIR" && pwd)/${STEM}.zip"     # 40C3_Fahrplan_1.1.2.zip
rm -f "$ZIP"

python3 - "$STAGE" "$ZIP" <<'PY'
import json
import os
import sys
import zipfile

stage, zip_path = sys.argv[1], sys.argv[2]

with open(os.path.join(stage, "app-manifest.json")) as fh:
    manifest = json.loads(fh.read())

# Validate BEFORE writing anything.
#
# These checks used to run after the archive was already on disk, so a manifest missing its
# kernel floor still left a zip behind and then exited non-zero: an artifact that a caller
# could pick up, produced by a run that reported failure. Validate first and write nothing -
# an empty dist directory is a clearer signal than a bad zip.
if manifest.get("manifest_version") != 1:
    sys.exit(f"manifest_version must be 1, got {manifest.get('manifest_version')!r}")
if not manifest.get("minKernelVersion"):
    sys.exit("minKernelVersion is missing - run the SDK resolver with --stamp")

# Belt and braces after the stamp: a mismatch here means the stamp did not run, and a
# warning is not enough - the portal rejects the upload, so fail before writing the zip.
uapps = [f for f in os.listdir(stage) if f.endswith(".uapp")]
if len(uapps) != 1:
    sys.exit(f"expected exactly one .uapp in the package, found {len(uapps)}")
built = os.path.splitext(uapps[0])[0].rsplit("_", 1)[-1]
if manifest.get("appVersion") != built:
    sys.exit(f"manifest appVersion={manifest.get('appVersion')!r} but the .uapp is {built!r}")
if manifest.get("binary") != uapps[0]:
    sys.exit(f"manifest binary={manifest.get('binary')!r} but the package holds {uapps[0]!r}")

with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED) as z:
    for root, _dirs, files in os.walk(stage):
        for name in sorted(files):
            full = os.path.join(root, name)
            z.write(full, os.path.relpath(full, stage))

with zipfile.ZipFile(zip_path) as z:
    for info in z.infolist():
        print(f"  {info.file_size:>9}  {info.filename}")
print(f"  manifest ok: manifest_version=1 minKernelVersion={manifest['minKernelVersion']}")
PY

echo "packaged: $ZIP"
