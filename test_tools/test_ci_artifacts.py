#!/usr/bin/env python3
"""Validate canonical target matrices and CI artifact provenance boundaries."""

import json
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
WORKFLOW = (ROOT / ".github/workflows/ci.yml").read_text(encoding="utf-8")
TARGETS = json.loads(
    subprocess.check_output(
        [str(ROOT / "tools/targets.sh"), "--json"], text=True
    )
)
TARGET_MATRIX = "target: ${{ fromJSON(needs.targets.outputs.targets) }}"


def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(f"CI artifact policy failed: {message}")


def job(name: str) -> str:
    match = re.search(
        rf"(?ms)^  {re.escape(name)}:\n(.*?)(?=^  [A-Za-z0-9_-]+:\n|\Z)",
        WORKFLOW,
    )
    if match is None:
        raise SystemExit(f"CI artifact policy failed: missing job {name}")
    return match.group(1)


require(TARGETS == ["esp32", "esp32c6"], "supported target set changed unexpectedly")

targets = job("targets")
require(
    "targets: ${{ steps.targets.outputs.targets }}" in targets,
    "targets job does not expose its canonical JSON output",
)
require(
    "run: printf 'targets=%s\\n' \"$(tools/targets.sh --json)\" >> \"$GITHUB_OUTPUT\""
    in targets,
    "canonical target JSON is not written to GITHUB_OUTPUT with safe quoting",
)

matrix_consumers = {
    name
    for name in re.findall(r"(?m)^  ([A-Za-z0-9_-]+):$", WORKFLOW)
    if "matrix.target" in job(name)
}
require(
    matrix_consumers == {"firmware-build", "package", "on-target"},
    "unexpected or missing target matrix consumer",
)
for name in matrix_consumers:
    section = job(name)
    require(TARGET_MATRIX in section, f"{name} does not consume canonical target JSON")
    require(
        re.search(
            r"(?m)^\s+needs:\s*(?:targets|\[[^]]*\btargets\b[^]]*\])\s*$",
            section,
        )
        is not None,
        f"{name} does not depend on target resolution",
    )
    require("fail-fast: false" in section, f"{name} changed fail-fast behavior")
require(
    len(re.findall(r"(?m)^\s+target:\s*\$\{\{ fromJSON\(needs\.targets\.outputs\.targets\) \}\}$", WORKFLOW))
    == len(matrix_consumers),
    "a target matrix bypasses the canonical output",
)
require(
    not re.search(r"(?m)^\s+target:\s*\[(?:esp32|esp32c6)", WORKFLOW),
    "workflow contains a hard-coded target matrix",
)

firmware = job("firmware-build")
require(
    firmware.count("name: firmware-build-${{ matrix.target }}") == 1,
    "firmware build artifact identity is not unique and target-qualified",
)
require(
    re.search(r"(?m)^\s+path: build\s*$", firmware) is not None,
    "firmware job does not upload the complete build tree",
)
require(
    "if-no-files-found: error" in firmware,
    "firmware build upload permits missing output",
)

package = job("package")
require(
    "needs: [targets, firmware-build]" in package,
    "package job is not gated on every successful firmware build",
)
require(
    package.count("name: firmware-build-${{ matrix.target }}") == 1,
    "package job does not download one same-target build artifact",
)
require(
    package.count("path: prebuilt/${{ matrix.target }}") == 1,
    "package build artifact is not isolated in a target-qualified directory",
)
require(
    '--build-dir "prebuilt/${{ matrix.target }}"' in package
    and '--expect-target "${{ matrix.target }}"' in package,
    "package input path and expected target are not bound to the same matrix leg",
)
require(
    "idf.py build" not in package and "idf.py set-target" not in package,
    "package job rebuilds firmware",
)
require(
    "bash test_tools/test_package.sh" in package
    and "test_package_integrity.py dist/*.tar.gz" in package,
    "package fixtures or complete archive integrity validation are not enforced",
)
require(
    package.count("name: firmware-bundle-${{ matrix.target }}") == 1,
    "package artifact identity is not unique and target-qualified",
)
require(
    re.search(r"(?m)^\s+path: dist/\*\.tar\.gz\s*$", package) is not None,
    "package job does not upload the validated archive bytes",
)

release = job("release")
expected_release_needs = {
    "dependency-policy",
    "dependency-lock-smoke",
    "host-tests",
    "lint",
    "package",
}
release_needs_match = re.search(
    r"(?m)^\s+needs:\s*\[([^]\n]+)\]\s*$", release
)
require(release_needs_match is not None, "release needs is not an inline job list")
release_needs = [
    dependency.strip() for dependency in release_needs_match.group(1).split(",")
]
require(
    all(re.fullmatch(r"[A-Za-z0-9_-]+", dependency) for dependency in release_needs),
    "release needs contains an invalid job id",
)
require(
    len(release_needs) == len(set(release_needs)),
    "release needs contains a duplicate job id",
)
require(
    set(release_needs) == expected_release_needs,
    "release needs does not exactly match the release-critical job set",
)

lock_smoke = job("dependency-lock-smoke")
require(
    len(re.findall(r"(?m)^\s+fail-fast:\s*false\s*$", lock_smoke)) == 1,
    "dependency lock smoke changed fail-fast behavior",
)
lock_matrix_match = re.search(
    r"(?m)^      matrix:\n((?:^        [^\n]*\n)+)", lock_smoke
)
require(lock_matrix_match is not None, "dependency lock smoke matrix is missing")
lock_matrix = lock_matrix_match.group(1)
require(
    re.fullmatch(
        r"        include:\n"
        r"(?:          - runner: [A-Za-z0-9._-]+\n"
        r"            arch: [A-Za-z0-9._-]+\n)+",
        lock_matrix,
    )
    is not None,
    "dependency lock smoke matrix must contain only runner/architecture include legs",
)
lock_legs = re.findall(
    r"(?m)^          - runner: ([A-Za-z0-9._-]+)\n"
    r"            arch: ([A-Za-z0-9._-]+)$",
    lock_matrix,
)
require(
    len(lock_legs) == len(set(lock_legs)),
    "dependency lock smoke matrix contains a duplicate leg",
)
require(
    set(lock_legs)
    == {("ubuntu-latest", "x86_64"), ("ubuntu-24.04-arm", "aarch64")},
    "dependency lock smoke matrix does not exactly match supported architectures",
)

require(
    "pattern: firmware-bundle-*" in release
    and "merge-multiple: true" in release,
    "release does not download every target-qualified package artifact",
)
require(
    "dist/*.tar.gz" in release,
    "release does not publish the downloaded validated archives",
)
require(
    "idf.py" not in release
    and "package.sh" not in release
    and "upload-artifact" not in release,
    "release rebuilds, repackages, or replaces validated archives",
)

print("CI artifact policy passed")
