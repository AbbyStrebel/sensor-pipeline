#!/usr/bin/env python3
"""Validate canonical target matrices and CI artifact provenance boundaries."""

from pathlib import Path
import json
import re

ROOT = Path(__file__).resolve().parents[1]
WORKFLOW = (ROOT / ".github/workflows/ci.yml").read_text(encoding="utf-8")
TARGETS = json.loads(
    __import__("subprocess").check_output(
        [str(ROOT / "tools/targets.sh"), "--json"], text=True
    )
)


def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(f"CI artifact policy failed: {message}")


def job(name: str, next_name: str) -> str:
    try:
        return WORKFLOW.split(f"\n  {name}:\n", 1)[1].split(
            f"\n  {next_name}:\n", 1
        )[0]
    except IndexError as error:
        raise SystemExit(f"CI artifact policy failed: missing job {name}") from error


require(TARGETS == ["esp32", "esp32c6"], "supported target set changed unexpectedly")
require(
    "$(tools/targets.sh --json)" in job("targets", "dependency-policy"),
    "targets job does not publish tools/targets.sh --json",
)
for name, following in (
    ("firmware-build", "host-tests"),
    ("package", "release"),
    ("on-target", "deploy-docs"),
):
    section = job(name, following) if name != "on-target" else WORKFLOW.split("\n  on-target:\n", 1)[1]
    require(
        "target: ${{ fromJSON(needs.targets.outputs.targets) }}" in section,
        f"{name} does not consume the canonical target output",
    )

firmware = job("firmware-build", "host-tests")
package = job("package", "release")
release = job("release", "deploy-docs")
require("name: firmware-build-${{ matrix.target }}" in firmware,
        "firmware build artifacts are not target-qualified")
require("path: build" in firmware, "firmware job does not upload the full build output")
require("needs: [targets, firmware-build]" in package,
        "package job is not gated on successful firmware builds")
require(package.count("name: firmware-build-${{ matrix.target }}") == 1,
        "package job does not download one target-associated build artifact")
require('--expect-target "${{ matrix.target }}"' in package,
        "package job does not reject cross-target artifact substitution")
require("idf.py build" not in package and "idf.py set-target" not in package,
        "package job rebuilds firmware")
require("name: firmware-bundle-${{ matrix.target }}" in package,
        "package artifacts are not target-qualified")
require("pattern: firmware-bundle-*" in release,
        "release does not consume validated package artifacts")
require("idf.py" not in release and "package.sh" not in release,
        "release rebuilds or repackages validated archives")
require(not re.search(r"target:\s*\[(?:esp32|esp32c6)", WORKFLOW),
        "workflow contains a hard-coded target matrix")

print("CI artifact policy passed")
