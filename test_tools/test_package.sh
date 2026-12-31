#!/usr/bin/env bash
# Fixture-based package and archive-integrity regression test.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

PROJECT="$TMP/fake project"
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

PATH="$BIN:$PATH" "$PROJECT/tools/package.sh" \
  --build-dir "$PROJECT/build" --expect-target esp32c6

shopt -s nullglob
archives=("$PROJECT"/dist/sensor_pipeline-esp32c6-*.tar.gz)
if [ "${#archives[@]}" -ne 1 ]; then
  echo "FAIL: packaging did not create exactly one target-qualified archive" >&2
  exit 1
fi
python3 "$ROOT/test_tools/test_package_integrity.py" "${archives[0]}"

if PATH="$BIN:$PATH" "$PROJECT/tools/package.sh" \
    --build-dir "$PROJECT/build" --expect-target esp32 \
    > "$TMP/mismatched-target.log" 2>&1; then
  echo "FAIL: packaging accepted a build for another target" >&2
  exit 1
fi
if ! grep -Fq "does not match expected target" "$TMP/mismatched-target.log"; then
  echo "FAIL: target mismatch did not explain the rejection" >&2
  cat "$TMP/mismatched-target.log" >&2
  exit 1
fi

python3 - "$PROJECT/build/flasher_args.json" <<'PY'
import json
import sys

path = sys.argv[1]
with open(path, encoding="utf-8") as handle:
    data = json.load(handle)
data["extra_esptool_args"]["chip"] = "x/../../../outside"
with open(path, "w", encoding="utf-8") as handle:
    json.dump(data, handle)
PY
victim="$TMP/outside-unknown"
mkdir -p "$victim"
printf 'must remain untouched\n' > "$victim/sentinel"
if PATH="$BIN:$PATH" "$PROJECT/tools/package.sh" > "$TMP/unsafe-target.log" 2>&1; then
  echo "FAIL: packaging accepted unsafe target metadata" >&2
  exit 1
fi
if ! grep -Fq "unsafe target" "$TMP/unsafe-target.log"; then
  echo "FAIL: unsafe target failure did not explain the rejection" >&2
  cat "$TMP/unsafe-target.log" >&2
  exit 1
fi
if [ ! -f "$victim/sentinel" ] || ! grep -Fxq "must remain untouched" "$victim/sentinel"; then
  echo "FAIL: unsafe target modified files outside the output directory" >&2
  exit 1
fi

echo "package fixture test passed"
