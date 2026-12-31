#!/usr/bin/env bash
# Fixture-based regression tests for tools/clang-tidy.sh.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

PROJECT="$TMP/project with spaces"
BIN="$TMP/bin"
CROSS="$PROJECT/fake toolchain/cross-gcc"
SYSTEM_INCLUDE="$PROJECT/fake toolchain/system include"
LOG="$TMP/invocations.log"
OUTPUT="$TMP/output.log"
EXPECTED="$TMP/expected.log"

mkdir -p \
  "$PROJECT/tools" \
  "$PROJECT/build" \
  "$PROJECT/components/alpha/include" \
  "$PROJECT/components/beta/nested" \
  "$PROJECT/main" \
  "$PROJECT/third_party" \
  "$BIN" \
  "$SYSTEM_INCLUDE/machine" \
  "$(dirname "$CROSS")"
cp "$ROOT/tools/clang-tidy.sh" "$PROJECT/tools/clang-tidy.sh"
chmod +x "$PROJECT/tools/clang-tidy.sh"

printf 'int alpha(void) { return 1; }\n' > "$PROJECT/components/alpha/alpha.c"
printf 'int beta(void) { return 2; }\n' > "$PROJECT/components/beta/nested/beta.c"
printf 'int main(void) { return 0; }\n' > "$PROJECT/main/main.c"
printf 'int alpha(void);\n' > "$PROJECT/components/alpha/include/alpha.h"
printf '/* dependency */\n' > "$PROJECT/third_party/dependency.h"
printf '/* fake newlib header */\n' > "$SYSTEM_INCLUDE/machine/endian.h"
printf '%s\n' \
  "$PROJECT/components/alpha/alpha.c" \
  "$PROJECT/components/beta/nested/beta.c" \
  "$PROJECT/main/main.c" | sort > "$EXPECTED"

cat > "$CROSS" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
if [[ " $* " == *" -dM "* ]]; then
  printf '%s\n' '#define __XTENSA__ 1'
else
  printf '%s\n' \
    '#include "..." search starts here:' \
    " ${FAKE_SYSTEM_INCLUDE:?}" \
    '#include <...> search starts here:' \
    " ${FAKE_SYSTEM_INCLUDE:?}" \
    'End of search list.' >&2
fi
EOF
chmod +x "$CROSS"

cat > "$BIN/clang-tidy" <<'PY'
#!/usr/bin/env python3
import json
import os
from pathlib import Path
import re
import sys

args = sys.argv[1:]
source_files = [argument for argument in args if argument.endswith(".c")]
if len(source_files) != 1:
    print("fixture error: expected exactly one translation unit", file=sys.stderr)
    sys.exit(97)
source = source_files[0]

try:
    database_dir = args[args.index("-p") + 1]
    line_filter_arg = next(
        argument for argument in args if argument.startswith("--line-filter=")
    )
except (StopIteration, ValueError, IndexError):
    print("fixture error: clang-tidy wrapper arguments are incomplete", file=sys.stderr)
    sys.exit(97)

with open(Path(database_dir) / "compile_commands.json", encoding="utf-8") as handle:
    database = json.load(handle)
for entry in database:
    if "command" in entry or entry["arguments"][0] != "clang":
        print("fixture error: compile command was not converted to arguments", file=sys.stderr)
        sys.exit(97)
    arguments = entry["arguments"]
    if any(argument.startswith("@") for argument in arguments):
        print("fixture error: response file survived sanitization", file=sys.stderr)
        sys.exit(97)
    if "-mlongcalls" in arguments or "-fno-malloc-dce" in arguments:
        print("fixture error: unsupported flag survived sanitization", file=sys.stderr)
        sys.exit(97)
    include_pairs = list(zip(arguments, arguments[1:]))
    if ("-isystem", os.environ["FAKE_SYSTEM_INCLUDE"]) not in include_pairs:
        print("fixture error: cross-compiler system include was not retained", file=sys.stderr)
        sys.exit(97)
    if "-D__XTENSA__=1" not in arguments:
        print("fixture error: cross-compiler target define was not retained", file=sys.stderr)
        sys.exit(97)
if not any("-DQUOTED=value with spaces" in entry["arguments"] for entry in database):
    print("fixture error: a quoted command argument was split", file=sys.stderr)
    sys.exit(97)

line_filter = json.loads(line_filter_arg.split("=", 1)[1])
patterns = [entry["name"] for entry in line_filter]
project = Path(os.environ["FAKE_PROJECT"])
for first_party in (
    project / "components/alpha/alpha.c",
    project / "components/alpha/include/alpha.h",
    project / "main/main.c",
):
    if not any(re.search(pattern, str(first_party)) for pattern in patterns):
        print(f"fixture error: line filter excludes {first_party}", file=sys.stderr)
        sys.exit(97)

with open(os.environ["FAKE_TIDY_LOG"], "a", encoding="utf-8") as handle:
    handle.write(source + "\n")

mode = os.environ.get("FAKE_TIDY_MODE", "clean")
if mode == "nonzero":
    print("clang-tidy fixture: parser invocation failed", file=sys.stderr)
    sys.exit(9)
if mode == "compiler-error":
    print(f"{source}:3:7: error: unknown target type [clang-diagnostic-error]")
elif mode == "first-party":
    print(f"{source}:1:1: warning: fixture finding [bugprone-fixture]")
elif mode == "third-party":
    dependency = project / "third_party/dependency.h"
    print(f"{dependency}:1:1: warning: dependency finding [bugprone-fixture]")
elif mode != "clean":
    print(f"fixture error: unknown mode {mode}", file=sys.stderr)
    sys.exit(97)
PY
chmod +x "$BIN/clang-tidy"

export PATH="$BIN:$PATH"
export FAKE_PROJECT="$PROJECT"
export FAKE_SYSTEM_INCLUDE="$SYSTEM_INCLUDE"
export FAKE_TIDY_LOG="$LOG"

write_database() {
  python3 - "$PROJECT" "$CROSS" <<'PY'
import json
from pathlib import Path
import shlex
import sys

project = Path(sys.argv[1])
driver = sys.argv[2]
entries = [
    {
        "directory": str(project),
        "file": "components/alpha/alpha.c",
        "command": shlex.join([
            driver,
            "-DQUOTED=value with spaces",
            "-mlongcalls",
            "@build/toolchain/cflags",
            "-c",
            "components/alpha/alpha.c",
        ]),
    },
    {
        "directory": str(project),
        "file": "components/beta/nested/beta.c",
        "arguments": [
            driver,
            "-fno-malloc-dce",
            "-c",
            "components/beta/nested/beta.c",
        ],
    },
    {
        "directory": str(project),
        "file": "main/main.c",
        "command": shlex.join([driver, "-c", "main/main.c"]),
    },
]
with open(project / "build/compile_commands.json", "w", encoding="utf-8") as handle:
    json.dump(entries, handle)
PY
}

assert_invocations() {
  sort "$LOG" > "$LOG.sorted"
  if ! diff -u "$EXPECTED" "$LOG.sorted"; then
    echo "FAIL: clang-tidy did not receive every translation unit exactly once" >&2
    exit 1
  fi
}

run_success() {
  local mode="$1"
  : > "$LOG"
  if ! FAKE_TIDY_MODE="$mode" "$PROJECT/tools/clang-tidy.sh" > "$OUTPUT" 2>&1; then
    cat "$OUTPUT" >&2
    echo "FAIL: mode '$mode' should succeed" >&2
    exit 1
  fi
  assert_invocations
}

run_failure() {
  local mode="$1"
  local expected="$2"
  : > "$LOG"
  if FAKE_TIDY_MODE="$mode" "$PROJECT/tools/clang-tidy.sh" > "$OUTPUT" 2>&1; then
    cat "$OUTPUT" >&2
    echo "FAIL: mode '$mode' should fail" >&2
    exit 1
  fi
  if ! grep -Fq "$expected" "$OUTPUT"; then
    cat "$OUTPUT" >&2
    echo "FAIL: mode '$mode' did not preserve its diagnostic" >&2
    exit 1
  fi
  assert_invocations
}

write_database
run_success clean
run_failure nonzero "parser invocation failed"
run_failure compiler-error "unknown target type"
run_failure first-party "fixture finding"
run_success third-party

# Discovery must also gate translation units that are absent from the database.
write_database
python3 - "$PROJECT/build/compile_commands.json" <<'PY'
import json
import sys

path = sys.argv[1]
with open(path, encoding="utf-8") as handle:
    database = json.load(handle)
with open(path, "w", encoding="utf-8") as handle:
    json.dump(database[:-1], handle)
PY
: > "$LOG"
if FAKE_TIDY_MODE=clean "$PROJECT/tools/clang-tidy.sh" > "$OUTPUT" 2>&1; then
  cat "$OUTPUT" >&2
  echo "FAIL: a missing compile-database entry should fail" >&2
  exit 1
fi
if ! grep -Fq "missing from compile database" "$OUTPUT"; then
  cat "$OUTPUT" >&2
  echo "FAIL: missing compile-database diagnostic was not reported" >&2
  exit 1
fi
if [ -s "$LOG" ]; then
  echo "FAIL: clang-tidy ran with an incomplete compile database" >&2
  exit 1
fi

echo "clang-tidy wrapper fixture tests passed"
