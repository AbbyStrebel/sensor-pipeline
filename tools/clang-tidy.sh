#!/usr/bin/env bash
# Run clang-tidy on every first-party translation unit using system clang.
#
# ESP-IDF's compile database targets its GCC cross compiler. The system
# clang-tidy cannot consume every GCC/target flag, so this wrapper creates a
# sanitized database and carries the cross compiler's system include paths and
# target architecture defines across to clang. clang-tidy still only parses
# code; it does not build target binaries.
#
# Usage: tools/clang-tidy.sh [--fix]
#   Requires an existing build/ (run `idf.py build` first).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DB="$ROOT/build/compile_commands.json"
OUTDIR="$ROOT/build/clang-tidy"

if [ ! -f "$DB" ]; then
  echo "error: $DB not found. Run 'idf.py build' first." >&2
  exit 1
fi

mapfile -d '' FILES < <(
  find "$ROOT/components" "$ROOT/main" -type f -name '*.c' -print0 | sort -z
)
if [ "${#FILES[@]}" -eq 0 ]; then
  echo "error: no first-party C translation units found." >&2
  exit 1
fi

mkdir -p "$OUTDIR"

# Rewrite the compile DB so upstream clang-tidy can parse the target sources.
# Use argument arrays throughout so quoted definitions and paths remain intact.
python3 - "$DB" "$OUTDIR/compile_commands.json" "$ROOT" "${FILES[@]}" <<'PY'
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys

src, dst, root, *intended_files = sys.argv[1:]
root_path = Path(root).resolve()

# Whole-token flags (and =value forms) that host clang rejects.
bad_flag = re.compile(
    r"^(-mlongcalls"
    r"|-fno-malloc-dce"
    r"|-fno-shrink-wrap"
    r"|-fno-tree-switch-conversion"
    r"|-fstrict-volatile-bitfields"
    r"|-fzero-init-padding-bits=.*"
    r"|-fno-jump-tables"
    r"|-Wno-old-style-declaration"
    r"|-Wunused-but-set-variable=.*"
    r")$"
)


def entry_arguments(entry):
    if "arguments" in entry:
        arguments = entry["arguments"]
        if not isinstance(arguments, list) or not all(
            isinstance(argument, str) for argument in arguments
        ):
            raise ValueError("compile database 'arguments' must be a string array")
        return list(arguments)
    command = entry.get("command")
    if not isinstance(command, str):
        raise ValueError("compile database entry has neither command nor arguments")
    return shlex.split(command)


def entry_directory(entry):
    directory = Path(entry.get("directory", root))
    if not directory.is_absolute():
        directory = root_path / directory
    return directory.resolve()


def entry_file(entry):
    source = Path(entry["file"])
    if not source.is_absolute():
        source = entry_directory(entry) / source
    return source.resolve()


def resolve_driver(driver, directory):
    if os.sep in driver:
        path = Path(driver)
        if not path.is_absolute():
            path = directory / path
        path = path.resolve()
        if path.is_file() and os.access(path, os.X_OK):
            return str(path)
    else:
        path = shutil.which(driver)
        if path:
            return path
    raise RuntimeError(f"cross compiler driver not executable: {driver}")


def target_defines(driver, directory):
    result = subprocess.run(
        [driver, "-dM", "-E", "-x", "c", os.devnull],
        cwd=directory,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        check=False,
    )
    if result.returncode != 0:
        raise RuntimeError(
            f"failed to query target defines from {driver} (exit {result.returncode})"
        )

    defines = []
    for line in result.stdout.splitlines():
        match = re.fullmatch(r"#define ([A-Za-z_][A-Za-z0-9_]*)(?: (.*))?", line)
        if match and re.match(r"__(?:XTENSA|riscv)", match.group(1)):
            define = match.group(1)
            if match.group(2):
                define += "=" + match.group(2)
            defines.append("-D" + define)

    if not defines:
        raise RuntimeError(f"no supported target defines reported by {driver}")
    return defines


def system_includes(driver, directory):
    result = subprocess.run(
        [driver, "-E", "-Wp,-v", "-x", "c", os.devnull],
        cwd=directory,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        text=True,
        check=False,
    )
    if result.returncode != 0:
        raise RuntimeError(
            f"failed to query system includes from {driver} (exit {result.returncode})"
        )

    includes = []
    collecting = False
    for raw_line in result.stderr.splitlines():
        line = raw_line.strip()
        if line in ('#include "..." search starts here:', '#include <...> search starts here:'):
            collecting = True
            continue
        if collecting and line == "End of search list.":
            collecting = False
            continue
        if collecting and line:
            # GCC may annotate duplicate framework directories this way.
            path = line.removesuffix(" (framework directory)")
            include = Path(path)
            if not include.is_absolute():
                include = directory / include
            normalized = str(include.resolve())
            if normalized not in includes:
                includes.append(normalized)

    if not includes:
        raise RuntimeError(f"no system include paths reported by {driver}")
    return includes


try:
    with open(src, encoding="utf-8") as source_file:
        database = json.load(source_file)
    if not isinstance(database, list):
        raise ValueError("compile database root must be an array")

    include_cache = {}
    define_cache = {}
    sanitized = []
    database_files = set()
    for entry in database:
        arguments = entry_arguments(entry)
        if not arguments:
            raise ValueError("compile database entry has an empty command")

        directory = entry_directory(entry)
        driver = resolve_driver(arguments[0], directory)
        cache_key = driver
        if cache_key not in include_cache:
            include_cache[cache_key] = system_includes(driver, directory)
            define_cache[cache_key] = target_defines(driver, directory)

        filtered = []
        for argument in arguments[1:]:
            if argument.startswith("@"):
                continue
            if bad_flag.fullmatch(argument):
                continue
            filtered.append(argument)

        rewritten = dict(entry)
        rewritten.pop("command", None)
        rewritten["arguments"] = ["clang"]
        rewritten["arguments"].extend(define_cache[cache_key])
        for include in include_cache[cache_key]:
            rewritten["arguments"].extend(["-isystem", include])
        rewritten["arguments"].extend(filtered)
        sanitized.append(rewritten)
        database_files.add(entry_file(entry))

    missing = [
        str(Path(path).resolve())
        for path in intended_files
        if Path(path).resolve() not in database_files
    ]
    if missing:
        raise RuntimeError(
            "first-party translation units missing from compile database:\n  "
            + "\n  ".join(missing)
        )

    with open(dst, "w", encoding="utf-8") as destination_file:
        json.dump(sanitized, destination_file, indent=2)
        destination_file.write("\n")
except (KeyError, OSError, ValueError, RuntimeError, json.JSONDecodeError) as error:
    print(f"error: could not sanitize compile database: {error}", file=sys.stderr)
    sys.exit(1)
PY

# Restrict check diagnostics to first-party sources and headers. Parser and
# compiler errors are handled separately below and always fail the run.
LINE_FILTER="$(python3 - "$ROOT" <<'PY'
import json
import re
import sys

root = sys.argv[1]
print(json.dumps([
    {"name": re.escape(root + "/components/") + ".*"},
    {"name": re.escape(root + "/main/") + ".*"},
]))
PY
)"

failed=0
for file in "${FILES[@]}"; do
  output=""
  if output="$(clang-tidy --line-filter="$LINE_FILTER" -p "$OUTDIR" "$@" "$file" 2>&1)"; then
    status=0
  else
    status=$?
  fi

  if [ -n "$output" ]; then
    printf '%s\n' "$output"
  fi
  if [ "$status" -ne 0 ]; then
    echo "clang-tidy: invocation failed for $file (exit $status)." >&2
    failed=1
  fi

  diagnostics="$OUTDIR/clang-tidy-output.txt"
  printf '%s\n' "$output" > "$diagnostics"
  if ! python3 - "$ROOT" "$diagnostics" <<'PY'
import re
from pathlib import Path
import sys

root = Path(sys.argv[1]).resolve()
diagnostics = Path(sys.argv[2])
diagnostic = re.compile(
    r"^(?P<path>.+):\d+:\d+: (?P<level>warning|error): .*?(?: \[(?P<check>[^]]+)\])?$"
)
failed = False


def is_first_party(name):
    path = Path(name)
    if not path.is_absolute():
        path = root / path
    try:
        relative = path.resolve().relative_to(root)
    except ValueError:
        return False
    return bool(relative.parts) and relative.parts[0] in {"components", "main"}


with diagnostics.open(encoding="utf-8") as output_file:
    for line in output_file:
        text = line.rstrip("\n")
        match = diagnostic.match(text)
        if match:
            check = match.group("check")
            level = match.group("level")
            if level == "error" and (
                not check or check.startswith("clang-diagnostic-")
            ):
                failed = True
            elif check and not check.startswith(
                "clang-diagnostic-"
            ) and is_first_party(match.group("path")):
                failed = True
        elif text.startswith("error:"):
            failed = True

sys.exit(1 if failed else 0)
PY
  then
    echo "clang-tidy: compiler error or first-party finding for $file." >&2
    failed=1
  fi
done

if [ "$failed" -ne 0 ]; then
  exit 1
fi

echo "clang-tidy: no compiler errors or first-party findings."
