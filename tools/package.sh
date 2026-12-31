#!/usr/bin/env bash
# Package a complete, flashable, verifiable firmware bundle from a build/.
#
# Produces dist/<name>/ containing:
#   - bootloader.bin, partition-table.bin, <app>.bin  (the flashable set)
#   - flash_args, flasher_args.json                   (offsets + flash settings)
#   - <app>.elf, <app>.map                            (debug symbols / memory map)
#   - LICENSE                                          (Apache-2.0 license)
#   - SHA256SUMS                                       (integrity)
#   - manifest.json                                   (build metadata / traceability)
#   - flash.sh                                        (one-command flash helper)
# ...and a dist/<name>.tar.gz of that directory.
#
# Usage: tools/package.sh [--build-dir DIR] [--expect-target TARGET] [output_dir]
#   Requires a prior `idf.py build`. Default build dir is ./build and default
#   output_dir is ./dist. CI uses --build-dir with downloaded build artifacts.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="$ROOT/build"
EXPECTED_TARGET=""
while [ "$#" -gt 0 ]; do
  case "$1" in
    --build-dir)
      [ "$#" -ge 2 ] || { echo "error: --build-dir requires a directory" >&2; exit 2; }
      BUILD="$2"
      shift 2
      ;;
    --expect-target)
      [ "$#" -ge 2 ] || { echo "error: --expect-target requires a target" >&2; exit 2; }
      EXPECTED_TARGET="$2"
      shift 2
      ;;
    --*)
      echo "usage: $0 [--build-dir DIR] [--expect-target TARGET] [output_dir]" >&2
      exit 2
      ;;
    *)
      break
      ;;
  esac
done
[ "$#" -le 1 ] || { echo "usage: $0 [--build-dir DIR] [--expect-target TARGET] [output_dir]" >&2; exit 2; }
OUT_BASE="${1:-$ROOT/dist}"

FA_JSON="$BUILD/flasher_args.json"
PROVENANCE_JSON="$BUILD/build_provenance.json"
LICENSE_FILE="$ROOT/LICENSE"
if [ ! -f "$FA_JSON" ]; then
  echo "error: $FA_JSON not found. Run 'idf.py build' first." >&2
  exit 1
fi
for required_input in "$PROVENANCE_JSON" "$LICENSE_FILE"; do
  if [ ! -f "$required_input" ] || [ -L "$required_input" ]; then
    echo "error: required regular file not found: $required_input" >&2
    exit 1
  fi
done

# Derive and validate names/metadata before creating or replacing any output.
# Pass metadata paths as arguments so spaces and quotes stay data.
if ! METADATA="$(python3 - "$FA_JSON" "$PROVENANCE_JSON" <<'PY'
import json
from pathlib import PurePosixPath
import re
import sys

path = sys.argv[1]
provenance_path = sys.argv[2]
safe_segment = re.compile(r"[A-Za-z0-9._+-]+")
safe_offset = re.compile(r"(?:0x)?[0-9A-Fa-f]+")
idf_version_pattern = re.compile(
    r"v?[0-9]+\.[0-9]+(?:\.[0-9]+)?(?:[-+][0-9A-Za-z][0-9A-Za-z._+-]*)?"
)


def fail(message):
    print(f"error: {message} in {path}", file=sys.stderr)
    raise SystemExit(1)


def safe_name(value):
    return (
        isinstance(value, str)
        and value not in ("", ".", "..")
        and safe_segment.fullmatch(value)
    )


def safe_relative(value):
    if not isinstance(value, str) or not value or "\\" in value:
        return False
    candidate = PurePosixPath(value)
    return (
        not candidate.is_absolute()
        and all(part not in ("", ".", "..") for part in candidate.parts)
        and all(safe_segment.fullmatch(part) for part in candidate.parts)
    )


try:
    with open(path, encoding="utf-8") as handle:
        data = json.load(handle)
except (OSError, UnicodeError, json.JSONDecodeError) as error:
    fail(f"cannot read build metadata: {error}")
if not isinstance(data, dict):
    fail("build metadata must be a JSON object")

app = data.get("app")
app_file = app.get("file") if isinstance(app, dict) else None
if not safe_relative(app_file) or not app_file.endswith(".bin"):
    fail("unsafe app file")
app_name = PurePosixPath(app_file).name[:-4]
if not safe_name(app_name):
    fail("unsafe app name")

extra_args = data.get("extra_esptool_args", {})
target = extra_args.get("chip", "esp32") if isinstance(extra_args, dict) else None
if not safe_name(target):
    fail("unsafe target")

settings = data.get("flash_settings")
if not isinstance(settings, dict) or any(
    not isinstance(settings.get(key), str)
    or not safe_segment.fullmatch(settings[key])
    for key in ("flash_mode", "flash_freq", "flash_size")
):
    fail("unsafe flash settings")

flash_files = data.get("flash_files")
if not isinstance(flash_files, dict) or not flash_files:
    fail("flash_files must be a non-empty object")
for offset, filename in flash_files.items():
    if not isinstance(offset, str) or not safe_offset.fullmatch(offset):
        fail("unsafe flash offset")
    if not safe_relative(filename) or not filename.endswith(".bin"):
        fail("unsafe flash file")
expected_files = {"bootloader.bin", "partition-table.bin", f"{app_name}.bin"}
actual_files = {PurePosixPath(filename).name for filename in flash_files.values()}
if actual_files != expected_files:
    fail("flash_files does not name the complete distributable firmware set")

try:
    with open(provenance_path, encoding="utf-8") as handle:
        provenance = json.load(handle)
except (OSError, UnicodeError, json.JSONDecodeError) as error:
    fail(f"cannot read build provenance {provenance_path}: {error}")
if not isinstance(provenance, dict):
    fail("build provenance must be a JSON object")
if set(provenance) != {"schema_version", "project", "target", "idf_version"}:
    fail("build provenance does not match the required schema")
if (not isinstance(provenance["schema_version"], int)
        or isinstance(provenance["schema_version"], bool)
        or provenance["schema_version"] != 1):
    fail("unsupported build provenance schema_version")
if provenance["project"] != app_name:
    fail("build provenance project does not match build metadata")
if provenance["target"] != target:
    fail("build provenance target does not match build metadata")
idf_version = provenance["idf_version"]
if not isinstance(idf_version, str) or idf_version_pattern.fullmatch(idf_version) is None:
    fail("invalid build provenance idf_version")

print(f"{app_name}\t{target}\t{idf_version}")
PY
)"; then
  exit 1
fi
IFS=$'\t' read -r APP_NAME TARGET IDF_VERSION <<< "$METADATA"

if [ -n "$EXPECTED_TARGET" ] && [ "$TARGET" != "$EXPECTED_TARGET" ]; then
  echo "error: build target $TARGET does not match expected target $EXPECTED_TARGET" >&2
  exit 1
fi

REQUIRED_BUILD_FILES=(
  "$BUILD/bootloader/bootloader.bin"
  "$BUILD/partition_table/partition-table.bin"
  "$BUILD/${APP_NAME}.bin"
  "$BUILD/${APP_NAME}.elf"
  "$BUILD/${APP_NAME}.map"
)
for required_file in "${REQUIRED_BUILD_FILES[@]}"; do
  if [ ! -f "$required_file" ]; then
    echo "error: required build file not found: $required_file" >&2
    exit 1
  fi
done

GIT_COMMIT="$(git -C "$ROOT" rev-parse HEAD 2>/dev/null || echo unknown)"
GIT_REF="$(git -C "$ROOT" describe --tags --always --dirty 2>/dev/null || echo unknown)"
BUILD_TIME="$(date -u +%Y-%m-%dT%H:%M:%SZ)"

OUT="$OUT_BASE/${APP_NAME}-${TARGET}-${GIT_REF}"
TARBALL="$OUT_BASE/${APP_NAME}-${TARGET}-${GIT_REF}.tar.gz"
python3 - "$OUT_BASE" "$OUT" "$TARBALL" <<'PY'
from pathlib import Path
import sys

base = Path(sys.argv[1]).resolve()
for label, value in (("output directory", sys.argv[2]), ("tarball", sys.argv[3])):
    path = Path(value).resolve()
    try:
        path.relative_to(base)
    except ValueError:
        print(f"error: {label} resolves outside output directory: {value}", file=sys.stderr)
        sys.exit(1)
    if path == base:
        print(f"error: {label} resolves to output directory: {value}", file=sys.stderr)
        sys.exit(1)
PY
rm -rf "$OUT"
mkdir -p "$OUT"

# --- Copy the flashable set (flattened filenames) + offsets/settings files ---
cp "$BUILD/bootloader/bootloader.bin"                 "$OUT/bootloader.bin"
cp "$BUILD/partition_table/partition-table.bin"       "$OUT/partition-table.bin"
cp "$BUILD/${APP_NAME}.bin"                            "$OUT/${APP_NAME}.bin"
cp "$FA_JSON"                                          "$OUT/flasher_args.json"

# Generate a bundle-local flash_args using FLATTENED filenames (the build's
# flash_args references subdirs like bootloader/bootloader.bin, but we flatten
# everything into the bundle root, so rewrite the paths to match).
python3 - "$FA_JSON" "$APP_NAME" > "$OUT/flash_args" <<'PY'
import json, sys
fa, app = sys.argv[1], sys.argv[2]
d = json.load(open(fa))
s = d["flash_settings"]
# First line: flash settings, mirroring IDF's flash_args format.
print(f"--flash-mode {s['flash_mode']} --flash-freq {s['flash_freq']} --flash-size {s['flash_size']}")
# Map each original (possibly nested) file to its flattened basename.
import os
for offset, path in d["flash_files"].items():
    print(f"{offset} {os.path.basename(path)}")
PY
# --- Debug artifacts and license ---
cp "$BUILD/${APP_NAME}.elf"                            "$OUT/${APP_NAME}.elf"
cp "$BUILD/${APP_NAME}.map"                            "$OUT/${APP_NAME}.map"
cp "$LICENSE_FILE"                                     "$OUT/LICENSE"

# --- flash.sh: one-command flash helper (reads flash_args) ---
cat > "$OUT/flash.sh" <<EOF
#!/usr/bin/env bash
# Flash this bundle to an ESP32. Usage: ./flash.sh [PORT]
# Requires esptool (pip install esptool, or from ESP-IDF).
set -euo pipefail
PORT="\${1:-/dev/ttyUSB0}"
cd "\$(dirname "\$0")"
echo "Flashing ${APP_NAME} (${GIT_REF}) to \$PORT ..."
exec esptool --chip ${TARGET} -p "\$PORT" -b 460800 \
  --before default-reset --after hard-reset write-flash \
  @flash_args
EOF
chmod +x "$OUT/flash.sh"

# --- manifest.json (build metadata + payload sizes/sha) ---
python3 - "$OUT" "$APP_NAME" "$TARGET" "$GIT_COMMIT" "$GIT_REF" "$IDF_VERSION" "$BUILD_TIME" <<'PY'
import json, os, sys, hashlib
out, app, target, commit, ref, idf, ts = sys.argv[1:8]
def sha256(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for chunk in iter(lambda: f.read(8192), b''):
            h.update(chunk)
    return h.hexdigest()
files = {}
for name in sorted(os.listdir(out)):
    p = os.path.join(out, name)
    if os.path.isfile(p) and name not in ('manifest.json', 'SHA256SUMS'):
        files[name] = {"size": os.path.getsize(p), "sha256": sha256(p)}
manifest = {
    "project": app,
    "target": target,
    "git_commit": commit,
    "git_ref": ref,
    "idf_version": idf,
    "build_time_utc": ts,
    "files": files,
}
with open(os.path.join(out, "manifest.json"), "w") as f:
    json.dump(manifest, f, indent=2)
    f.write("\n")
print("wrote manifest.json with", len(files), "files")
PY

# --- Checksums (over every distributable file except SHA256SUMS itself) ---
(
  cd "$OUT"
  for file in *; do
    if [ -f "$file" ] && [ "$file" != SHA256SUMS ]; then
      sha256sum "$file"
    fi
  done > SHA256SUMS
)

# --- Tarball ---
tar -C "$OUT_BASE" -czf "$TARBALL" "$(basename "$OUT")"

echo
echo "Bundle:  $OUT"
echo "Tarball: $TARBALL"
echo "Contents:"
ls -1 "$OUT" | sed 's/^/  /'
