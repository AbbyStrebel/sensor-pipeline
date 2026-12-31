#!/usr/bin/env python3
"""Validate reproducible dependency controls in the CI workflow."""

from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
WORKFLOW_PATH = ROOT / ".github" / "workflows" / "ci.yml"
RUNTIME_LOCK = ROOT / "requirements" / "on-target.txt"
BUILD_LOCK = ROOT / "requirements" / "on-target-build.txt"
SHA256 = r"[0-9a-f]{64}"


def fail(message: str) -> None:
    """Report one policy failure and exit."""
    raise SystemExit(f"CI dependency policy failed: {message}")


def validate_lock(path: Path) -> set[str]:
    """Require exact versions and SHA-256 hashes on every lock entry."""
    if not path.is_file():
        fail(f"missing lock file: {path.relative_to(ROOT)}")

    entries: list[str] = []
    current = ""
    for raw_line in path.read_text(encoding="utf-8").splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#"):
            continue
        continued = line.endswith("\\")
        if continued:
            line = line[:-1].rstrip()
        current = f"{current} {line}".strip()
        if not continued:
            entries.append(current)
            current = ""
    if current:
        fail(f"unterminated continuation in {path.relative_to(ROOT)}")
    if not entries:
        fail(f"empty lock file: {path.relative_to(ROOT)}")

    packages = set()
    for entry in entries:
        match = re.fullmatch(
            rf"([A-Za-z0-9_.-]+)==([^\s]+)(?:\s+--hash=sha256:{SHA256})+",
            entry,
        )
        if not match:
            fail(
                f"unpinned, unhashed, or malformed requirement in "
                f"{path.relative_to(ROOT)}: {entry}"
            )
        normalized = re.sub(r"[-_.]+", "-", match.group(1)).lower()
        if normalized in packages:
            fail(f"duplicate requirement in {path.relative_to(ROOT)}: {normalized}")
        packages.add(normalized)
    return packages


def main() -> None:
    """Validate container, action, lock, and venv installation policy."""
    workflow = WORKFLOW_PATH.read_text(encoding="utf-8")

    images = re.findall(r"(?m)^\s*image:\s*(\S+)(?:\s+#\s*(\S+))?\s*$", workflow)
    if not images:
        fail("workflow contains no container images")
    for image, readable_tag in images:
        if not re.fullmatch(rf"[^@\s]+@sha256:{SHA256}", image):
            fail(f"container image is not digest-pinned: {image}")
        if not readable_tag:
            fail(f"container image lacks a readable tag/version comment: {image}")

    for action in re.findall(r"(?m)^\s*-?\s*uses:\s*([^\s#]+)", workflow):
        if not re.fullmatch(r"[^@\s]+@[0-9a-f]{40}", action):
            fail(f"action is not pinned to a full commit SHA: {action}")

    runtime_packages = validate_lock(RUNTIME_LOCK)
    build_packages = validate_lock(BUILD_LOCK)
    required_runtime = {
        "pytest-embedded",
        "pytest-embedded-idf",
        "pytest-embedded-serial",
        "pytest-embedded-serial-esp",
    }
    if not required_runtime <= runtime_packages:
        fail("runtime lock omits required pytest-embedded packages")
    if build_packages != {"setuptools"}:
        fail("build lock must contain only the esptool build backend")

    try:
        on_target = workflow.split("\n  on-target:\n", 1)[1]
    except IndexError:
        fail("on-target job is missing")
    forbidden = ("pip install --user", "python3 -m pip install")
    if any(value in on_target for value in forbidden):
        fail("on-target dependencies may not install into the runner user environment")
    install_commands = re.findall(
        r'(?m)^\s*"\$(?:on_target_venv|ON_TARGET_VENV)/bin/python" -m pip install',
        on_target,
    )
    if len(install_commands) != 2:
        fail("on-target job must install both locks through its virtual environment")
    if on_target.count("--require-hashes") != 2:
        fail("every on-target dependency install must enforce hashes")
    if on_target.count("--no-cache-dir") != 2:
        fail("on-target dependency installs must not persist a user pip cache")
    if "--no-build-isolation -r requirements/on-target.txt" not in on_target:
        fail("runtime install must use the separately locked build backend")
    if 'on_target_venv="$RUNNER_TEMP/' not in on_target:
        fail("on-target virtual environment must live under runner.temp")
    if '>> "$GITHUB_ENV"' not in on_target:
        fail("on-target virtual environment path must reach later steps")
    if '"$ON_TARGET_VENV/bin/python" -m pytest' not in on_target:
        fail("on-target tests must run from the disposable virtual environment")
    if 'rm -rf -- "$ON_TARGET_VENV"' not in on_target or "if: always()" not in on_target:
        fail("on-target virtual environment must be removed even after failures")

    guards = (
        "github.event_name == 'push'",
        "github.ref == 'refs/heads/main'",
        "github.repository == 'AbbyStrebel/sensor-pipeline'",
        "vars.ON_TARGET_ENABLED == 'true'",
    )
    if any(guard not in on_target for guard in guards):
        fail("on-target trusted-event or opt-in guard changed")

    print("CI dependency policy passed")


if __name__ == "__main__":
    try:
        main()
    except (OSError, UnicodeError) as error:
        print(f"CI dependency policy failed: {error}", file=sys.stderr)
        raise SystemExit(1) from error
