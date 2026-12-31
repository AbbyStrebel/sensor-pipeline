#!/usr/bin/env bash
# Fixture-based package and archive-integrity regression test.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

PROJECT="$TMP/fake project's space"
BIN="$TMP/bin"
mkdir -p "$PROJECT/tools" "$BIN"
cp "$ROOT/tools/package.sh" "$PROJECT/tools/package.sh"
cp "$ROOT/LICENSE" "$PROJECT/LICENSE"
chmod +x "$PROJECT/tools/package.sh"

create_build() {
  local build="$1"
  local target="$2"
  local idf_version="$3"
  mkdir -p "$build/bootloader" "$build/partition_table"
  cat > "$build/flasher_args.json" <<JSON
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
    "chip": "$target"
  }
}
JSON
  cat > "$build/build_provenance.json" <<JSON
{
  "schema_version": 1,
  "project": "sensor_pipeline",
  "target": "$target",
  "idf_version": "$idf_version"
}
JSON
  printf 'fixture bootloader for %s\n' "$target" > "$build/bootloader/bootloader.bin"
  printf 'fixture partition table for %s\n' "$target" > "$build/partition_table/partition-table.bin"
  printf 'fixture application for %s\n' "$target" > "$build/sensor_pipeline.bin"
  printf 'fixture ELF for %s\n' "$target" > "$build/sensor_pipeline.elf"
  printf 'fixture map for %s\n' "$target" > "$build/sensor_pipeline.map"
}

create_build "$PROJECT/build" esp32c6 5.5-dev
create_build "$PROJECT/build-esp32" esp32 v5.5.7

# Packaging must not consult an ambient idf.py for provenance.
cat > "$BIN/idf.py" <<EOF
#!/usr/bin/env bash
printf 'invoked\n' > '$TMP/idf-invoked'
echo 'FAIL: package.sh invoked ambient idf.py' >&2
exit 99
EOF
chmod +x "$BIN/idf.py"

shopt -s nullglob
archive_for() {
  local output_dir="$1"
  local target="$2"
  local archives=("$output_dir"/sensor_pipeline-"$target"-*.tar.gz)
  if [ "${#archives[@]}" -ne 1 ]; then
    echo "FAIL: packaging did not create exactly one $target archive in $output_dir" >&2
    exit 1
  fi
  printf '%s\n' "${archives[0]}"
}

validate_archive() {
  local output_dir="$1"
  local target="$2"
  python3 "$ROOT/test_tools/test_package_integrity.py" \
    "$(archive_for "$output_dir" "$target")"
}

# Prebuilt mode accepts argument-safe paths, binds each target, and packages
# stable and development ESP-IDF version forms from same-build provenance.
PREBUILT_C6_OUT="$TMP/prebuilt c6 output's archive"
PATH="$BIN:$PATH" "$PROJECT/tools/package.sh" \
  --build-dir "$PROJECT/build" --expect-target esp32c6 "$PREBUILT_C6_OUT"
validate_archive "$PREBUILT_C6_OUT" esp32c6

PREBUILT_ESP32_OUT="$TMP/prebuilt esp32 output"
PATH="$BIN:$PATH" "$PROJECT/tools/package.sh" \
  --build-dir "$PROJECT/build-esp32" --expect-target esp32 "$PREBUILT_ESP32_OUT"
validate_archive "$PREBUILT_ESP32_OUT" esp32

# Keep the no-argument and positional-output local interfaces working.
PATH="$BIN:$PATH" "$PROJECT/tools/package.sh"
validate_archive "$PROJECT/dist" esp32c6
POSITIONAL_OUT="$TMP/legacy positional output"
PATH="$BIN:$PATH" "$PROJECT/tools/package.sh" "$POSITIONAL_OUT"
validate_archive "$POSITIONAL_OUT" esp32c6

if [ -e "$TMP/idf-invoked" ]; then
  echo "FAIL: packaging invoked ambient idf.py" >&2
  exit 1
fi

expect_package_failure() {
  local case_name="$1"
  local expected_message="$2"
  local build="$3"
  local expected_target="$4"
  local output="$TMP/failure-$case_name"
  local log="$TMP/failure-$case_name.log"
  mkdir -p "$output"
  printf 'must remain untouched\n' > "$output/sentinel"
  if PATH="$BIN:$PATH" "$PROJECT/tools/package.sh" \
      --build-dir "$build" --expect-target "$expected_target" "$output" \
      > "$log" 2>&1; then
    echo "FAIL: packaging accepted $case_name" >&2
    exit 1
  fi
  if ! grep -Fq "$expected_message" "$log"; then
    echo "FAIL: $case_name did not explain the rejection" >&2
    cat "$log" >&2
    exit 1
  fi
  if ! grep -Fxq "must remain untouched" "$output/sentinel" ||
      compgen -G "$output/*.tar.gz" > /dev/null; then
    echo "FAIL: $case_name modified or produced output" >&2
    exit 1
  fi
}

# The expected-target guard rejects cross-target substitution before output.
expect_package_failure target-mismatch \
  "does not match expected target" "$PROJECT/build" esp32

# Every required firmware/debug file must exist before output is replaced.
INCOMPLETE_BUILD="$TMP/incomplete build"
cp -a "$PROJECT/build" "$INCOMPLETE_BUILD"
rm "$INCOMPLETE_BUILD/sensor_pipeline.map"
expect_package_failure incomplete-build \
  "required build file not found" "$INCOMPLETE_BUILD" esp32c6

# Unsafe flasher metadata still fails before touching output paths.
UNSAFE_TARGET_BUILD="$TMP/unsafe target build"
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
expect_package_failure unsafe-target "unsafe target" "$UNSAFE_TARGET_BUILD" esp32c6

UNSAFE_APP_BUILD="$TMP/unsafe app build"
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
expect_package_failure unsafe-app "unsafe app file" "$UNSAFE_APP_BUILD" esp32c6

# Provenance is mandatory, regular, exact-schema, consistent, and non-placeholder.
ABSENT_PROVENANCE_BUILD="$TMP/absent provenance build"
cp -a "$PROJECT/build" "$ABSENT_PROVENANCE_BUILD"
rm "$ABSENT_PROVENANCE_BUILD/build_provenance.json"
expect_package_failure absent-provenance \
  "required regular file not found" "$ABSENT_PROVENANCE_BUILD" esp32c6

NONREGULAR_PROVENANCE_BUILD="$TMP/nonregular provenance build"
cp -a "$PROJECT/build" "$NONREGULAR_PROVENANCE_BUILD"
rm "$NONREGULAR_PROVENANCE_BUILD/build_provenance.json"
ln -s "$PROJECT/build/build_provenance.json" \
  "$NONREGULAR_PROVENANCE_BUILD/build_provenance.json"
expect_package_failure nonregular-provenance \
  "required regular file not found" "$NONREGULAR_PROVENANCE_BUILD" esp32c6

MALFORMED_PROVENANCE_BUILD="$TMP/malformed provenance build"
cp -a "$PROJECT/build" "$MALFORMED_PROVENANCE_BUILD"
printf '{ malformed\n' > "$MALFORMED_PROVENANCE_BUILD/build_provenance.json"
expect_package_failure malformed-provenance \
  "cannot read build provenance" "$MALFORMED_PROVENANCE_BUILD" esp32c6

mutate_provenance() {
  local build="$1"
  local field="$2"
  local value="$3"
  python3 - "$build/build_provenance.json" "$field" "$value" <<'PY'
import json
import sys

path, field, value = sys.argv[1:]
with open(path, encoding="utf-8") as handle:
    data = json.load(handle)
data[field] = value
with open(path, "w", encoding="utf-8") as handle:
    json.dump(data, handle)
PY
}

PLACEHOLDER_PROVENANCE_BUILD="$TMP/placeholder provenance build"
cp -a "$PROJECT/build" "$PLACEHOLDER_PROVENANCE_BUILD"
mutate_provenance "$PLACEHOLDER_PROVENANCE_BUILD" idf_version unknown
expect_package_failure placeholder-provenance \
  "invalid build provenance idf_version" "$PLACEHOLDER_PROVENANCE_BUILD" esp32c6

PROJECT_MISMATCH_BUILD="$TMP/project mismatch build"
cp -a "$PROJECT/build" "$PROJECT_MISMATCH_BUILD"
mutate_provenance "$PROJECT_MISMATCH_BUILD" project another_project
expect_package_failure project-mismatch \
  "project does not match" "$PROJECT_MISMATCH_BUILD" esp32c6

PROVENANCE_TARGET_MISMATCH_BUILD="$TMP/provenance target mismatch build"
cp -a "$PROJECT/build" "$PROVENANCE_TARGET_MISMATCH_BUILD"
mutate_provenance "$PROVENANCE_TARGET_MISMATCH_BUILD" target esp32
expect_package_failure provenance-target-mismatch \
  "target does not match" "$PROVENANCE_TARGET_MISMATCH_BUILD" esp32c6

BAD_SCHEMA_BUILD="$TMP/bad schema build"
cp -a "$PROJECT/build" "$BAD_SCHEMA_BUILD"
mutate_provenance "$BAD_SCHEMA_BUILD" schema_version 1
expect_package_failure bad-schema \
  "unsupported build provenance schema_version" "$BAD_SCHEMA_BUILD" esp32c6

# The canonical source license must be present and must not be a symlink.
LICENSE_BACKUP="$TMP/canonical-license"
cp "$PROJECT/LICENSE" "$LICENSE_BACKUP"
rm "$PROJECT/LICENSE"
expect_package_failure absent-license \
  "required regular file not found" "$PROJECT/build" esp32c6
ln -s "$LICENSE_BACKUP" "$PROJECT/LICENSE"
expect_package_failure nonregular-license \
  "required regular file not found" "$PROJECT/build" esp32c6
rm "$PROJECT/LICENSE"
cp "$LICENSE_BACKUP" "$PROJECT/LICENSE"

mutate_archive() {
  local source="$1"
  local destination="$2"
  local mode="$3"
  python3 - "$source" "$destination" "$mode" <<'PY'
import copy
import hashlib
import io
import json
from pathlib import PurePosixPath
import sys
import tarfile

source, destination, mode = sys.argv[1:]
with tarfile.open(source, "r:gz") as archive:
    entries = []
    for member in archive.getmembers():
        data = archive.extractfile(member).read() if member.isfile() else None
        entries.append([copy.copy(member), data])

root = PurePosixPath(entries[0][0].name).parts[0]
license_name = f"{root}/LICENSE"
manifest_name = f"{root}/manifest.json"
checksums_name = f"{root}/SHA256SUMS"

if mode == "omit-license":
    entries = [entry for entry in entries if entry[0].name != license_name]
elif mode == "substitute-license":
    for entry in entries:
        member, _ = entry
        if member.name == license_name:
            replacement = b"substituted license bytes\n"
            member.size = len(replacement)
            entry[1] = replacement
            break
    else:
        raise SystemExit("LICENSE not found")
elif mode == "nonregular-license":
    for entry in entries:
        member, _ = entry
        if member.name == license_name:
            member.type = tarfile.SYMTYPE
            member.linkname = "manifest.json"
            member.size = 0
            entry[1] = None
            break
elif mode == "nested-license":
    for member, _ in entries:
        if member.name == license_name:
            member.name = f"{root}/licenses/LICENSE"
            break
elif mode == "unsafe-license":
    for member, _ in entries:
        if member.name == license_name:
            member.name = f"{root}/../LICENSE"
            break
elif mode not in ("malformed-idf-version", "placeholder-idf-version"):
    raise SystemExit(f"unknown mutation mode: {mode}")

manifest_entry = next(entry for entry in entries if entry[0].name == manifest_name)
manifest = json.loads(manifest_entry[1])
if mode == "omit-license":
    manifest["files"].pop("LICENSE")
elif mode == "substitute-license":
    manifest["files"]["LICENSE"] = {
        "size": len(replacement),
        "sha256": hashlib.sha256(replacement).hexdigest(),
    }
elif mode == "malformed-idf-version":
    manifest["idf_version"] = "ESP-IDF release"
elif mode == "placeholder-idf-version":
    manifest["idf_version"] = "unknown"
if mode in (
    "omit-license",
    "substitute-license",
    "malformed-idf-version",
    "placeholder-idf-version",
):
    manifest_entry[1] = (json.dumps(manifest, indent=2) + "\n").encode()
    manifest_entry[0].size = len(manifest_entry[1])

# Keep checksum metadata internally consistent for content/membership mutations.
if mode in (
    "omit-license",
    "substitute-license",
    "malformed-idf-version",
    "placeholder-idf-version",
):
    lines = []
    for member, data in entries:
        parts = PurePosixPath(member.name).parts
        if (member.isfile() and len(parts) == 2 and
                member.name != checksums_name):
            lines.append(f"{hashlib.sha256(data).hexdigest()}  {parts[1]}\n")
    checksum_entry = next(entry for entry in entries if entry[0].name == checksums_name)
    checksum_entry[1] = "".join(sorted(lines)).encode()
    checksum_entry[0].size = len(checksum_entry[1])

with tarfile.open(destination, "w:gz") as archive:
    for member, data in entries:
        archive.addfile(member, io.BytesIO(data) if data is not None else None)
PY
}

expect_archive_failure() {
  local mode="$1"
  local expected_message="$2"
  local source="$3"
  local case_dir="$TMP/archive-$mode"
  local mutated="$case_dir/$(basename "$source")"
  local log="$case_dir/validation.log"
  mkdir -p "$case_dir"
  mutate_archive "$source" "$mutated" "$mode"
  if python3 "$ROOT/test_tools/test_package_integrity.py" "$mutated" \
      > "$log" 2>&1; then
    echo "FAIL: archive validator accepted $mode" >&2
    exit 1
  fi
  if ! grep -Fq "$expected_message" "$log"; then
    echo "FAIL: $mode did not trigger the expected rejection" >&2
    cat "$log" >&2
    exit 1
  fi
}

GOOD_ARCHIVE="$(archive_for "$PREBUILT_C6_OUT" esp32c6)"
expect_archive_failure omit-license \
  "archive member set does not match" "$GOOD_ARCHIVE"
expect_archive_failure substitute-license \
  "LICENSE does not match the repository canonical LICENSE" "$GOOD_ARCHIVE"
expect_archive_failure nonregular-license \
  "non-regular archive member" "$GOOD_ARCHIVE"
expect_archive_failure nested-license \
  "unexpected nested archive member" "$GOOD_ARCHIVE"
expect_archive_failure unsafe-license \
  "unsafe archive member path" "$GOOD_ARCHIVE"
expect_archive_failure malformed-idf-version \
  "invalid or missing idf_version" "$GOOD_ARCHIVE"
expect_archive_failure placeholder-idf-version \
  "invalid or missing idf_version" "$GOOD_ARCHIVE"

if [ -e "$TMP/idf-invoked" ]; then
  echo "FAIL: a negative packaging case invoked ambient idf.py" >&2
  exit 1
fi

echo "package fixture test passed"
