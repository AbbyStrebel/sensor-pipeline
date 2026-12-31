#!/usr/bin/env bash
# Fixture-based package and archive-integrity regression test.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

PROJECT="$TMP/fake project's space"
BIN="$TMP/bin"
mkdir -p \
  "$PROJECT/tools" \
  "$PROJECT/build/bootloader" \
  "$PROJECT/build/partition_table" \
  "$BIN"
cp "$ROOT/tools/package.sh" "$PROJECT/tools/package.sh"
chmod +x "$PROJECT/tools/package.sh"

cat > "$PROJECT/build/flasher_args.json" <<'JSON'
{
  "flash_files": {
    "0x0": "bootloader/bootloader.bin",
    "0x8000": "partition_table/partition-table.bin",
    "0x10000": "sensor_pipeline.bin"
  },
  "flash_settings": {
    "flash_mode": "dio",
    "flash_freq": "80m",
    "flash_size": "4MB"
  },
  "app": {
    "file": "sensor_pipeline.bin"
  },
  "extra_esptool_args": {
    "chip": "esp32c6"
  }
}
JSON

printf 'fixture bootloader\n' > "$PROJECT/build/bootloader/bootloader.bin"
printf 'fixture partition table\n' > "$PROJECT/build/partition_table/partition-table.bin"
printf 'fixture application\n' > "$PROJECT/build/sensor_pipeline.bin"
printf 'fixture ELF\n' > "$PROJECT/build/sensor_pipeline.elf"
printf 'fixture map\n' > "$PROJECT/build/sensor_pipeline.map"

cat > "$BIN/idf.py" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
if [ "${1:-}" != "--version" ]; then
  echo "unexpected fake idf.py arguments" >&2
  exit 2
fi
printf 'ESP-IDF fixture-v5.5\n'
EOF
chmod +x "$BIN/idf.py"

shopt -s nullglob
validate_archive() {
  local output_dir="$1"
  local archives=("$output_dir"/sensor_pipeline-esp32c6-*.tar.gz)
  if [ "${#archives[@]}" -ne 1 ]; then
    echo "FAIL: packaging did not create exactly one target-qualified archive in $output_dir" >&2
    exit 1
  fi
  python3 "$ROOT/test_tools/test_package_integrity.py" "${archives[0]}"
}

# Prebuilt mode accepts argument-safe build and output paths and binds the target.
PREBUILT_OUT="$TMP/prebuilt output's archive"
PATH="$BIN:$PATH" "$PROJECT/tools/package.sh" \
  --build-dir "$PROJECT/build" --expect-target esp32c6 "$PREBUILT_OUT"
validate_archive "$PREBUILT_OUT"

# Keep the original no-argument and positional-output local interfaces working.
PATH="$BIN:$PATH" "$PROJECT/tools/package.sh"
validate_archive "$PROJECT/dist"
POSITIONAL_OUT="$TMP/legacy positional output"
PATH="$BIN:$PATH" "$PROJECT/tools/package.sh" "$POSITIONAL_OUT"
validate_archive "$POSITIONAL_OUT"

# A target mismatch must not replace existing output or produce an archive.
MISMATCH_OUT="$TMP/mismatched target output"
mkdir -p "$MISMATCH_OUT"
printf 'must remain untouched\n' > "$MISMATCH_OUT/sentinel"
if PATH="$BIN:$PATH" "$PROJECT/tools/package.sh" \
    --build-dir "$PROJECT/build" --expect-target esp32 "$MISMATCH_OUT" \
    > "$TMP/mismatched-target.log" 2>&1; then
  echo "FAIL: packaging accepted a build for another target" >&2
  exit 1
fi
if ! grep -Fq "does not match expected target" "$TMP/mismatched-target.log"; then
  echo "FAIL: target mismatch did not explain the rejection" >&2
  cat "$TMP/mismatched-target.log" >&2
  exit 1
fi
if ! grep -Fxq "must remain untouched" "$MISMATCH_OUT/sentinel" ||
    compgen -G "$MISMATCH_OUT/*.tar.gz" > /dev/null; then
  echo "FAIL: target mismatch modified or produced output" >&2
  exit 1
fi

# Every required firmware/debug file must exist before output is created.
INCOMPLETE_BUILD="$TMP/incomplete build"
INCOMPLETE_OUT="$TMP/incomplete output"
cp -a "$PROJECT/build" "$INCOMPLETE_BUILD"
rm "$INCOMPLETE_BUILD/sensor_pipeline.map"
if PATH="$BIN:$PATH" "$PROJECT/tools/package.sh" \
    --build-dir "$INCOMPLETE_BUILD" --expect-target esp32c6 "$INCOMPLETE_OUT" \
    > "$TMP/incomplete.log" 2>&1; then
  echo "FAIL: packaging accepted an incomplete build tree" >&2
  exit 1
fi
if ! grep -Fq "required build file not found" "$TMP/incomplete.log" ||
    [ -e "$INCOMPLETE_OUT" ]; then
  echo "FAIL: incomplete build did not fail before creating output" >&2
  cat "$TMP/incomplete.log" >&2
  exit 1
fi

# Unsafe target and app metadata must fail before touching output paths.
UNSAFE_TARGET_BUILD="$TMP/unsafe target build"
UNSAFE_TARGET_OUT="$TMP/unsafe target output"
cp -a "$PROJECT/build" "$UNSAFE_TARGET_BUILD"
python3 - "$UNSAFE_TARGET_BUILD/flasher_args.json" <<'PY'
import json
import sys

path = sys.argv[1]
with open(path, encoding="utf-8") as handle:
    data = json.load(handle)
data["extra_esptool_args"]["chip"] = "x/../../../outside"
with open(path, "w", encoding="utf-8") as handle:
    json.dump(data, handle)
PY
if PATH="$BIN:$PATH" "$PROJECT/tools/package.sh" \
    --build-dir "$UNSAFE_TARGET_BUILD" "$UNSAFE_TARGET_OUT" \
    > "$TMP/unsafe-target.log" 2>&1; then
  echo "FAIL: packaging accepted unsafe target metadata" >&2
  exit 1
fi
if ! grep -Fq "unsafe target" "$TMP/unsafe-target.log" ||
    [ -e "$UNSAFE_TARGET_OUT" ]; then
  echo "FAIL: unsafe target did not fail before creating output" >&2
  cat "$TMP/unsafe-target.log" >&2
  exit 1
fi

UNSAFE_APP_BUILD="$TMP/unsafe app build"
UNSAFE_APP_OUT="$TMP/unsafe app output"
cp -a "$PROJECT/build" "$UNSAFE_APP_BUILD"
python3 - "$UNSAFE_APP_BUILD/flasher_args.json" <<'PY'
import json
import sys

path = sys.argv[1]
with open(path, encoding="utf-8") as handle:
    data = json.load(handle)
data["app"]["file"] = "../../outside.bin"
with open(path, "w", encoding="utf-8") as handle:
    json.dump(data, handle)
PY
if PATH="$BIN:$PATH" "$PROJECT/tools/package.sh" \
    --build-dir "$UNSAFE_APP_BUILD" "$UNSAFE_APP_OUT" \
    > "$TMP/unsafe-app.log" 2>&1; then
  echo "FAIL: packaging accepted unsafe app metadata" >&2
  exit 1
fi
if ! grep -Fq "unsafe app file" "$TMP/unsafe-app.log" ||
    [ -e "$UNSAFE_APP_OUT" ]; then
  echo "FAIL: unsafe app metadata did not fail before creating output" >&2
  cat "$TMP/unsafe-app.log" >&2
  exit 1
fi

echo "package fixture test passed"
