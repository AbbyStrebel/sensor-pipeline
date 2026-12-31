#!/usr/bin/env python3
"""Validate the contents and integrity metadata of a firmware bundle."""

import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import shlex
import sys
import tarfile


SHA256_RE = re.compile(r"[0-9a-fA-F]{64}")
SAFE_SEGMENT_RE = re.compile(r"[A-Za-z0-9._+-]+")
IDF_VERSION_RE = re.compile(
    r"v?[0-9]+\.[0-9]+(?:\.[0-9]+)?(?:[-+][0-9A-Za-z][0-9A-Za-z._+-]*)?"
)


class IntegrityError(Exception):
    """A package failed an integrity check."""


def require(condition, message):
    if not condition:
        raise IntegrityError(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def safe_member_name(name):
    if name.startswith("/") or "\\" in name:
        return False
    parts = name.split("/")
    return bool(parts) and all(part not in ("", ".", "..") for part in parts)


def read_regular_file(archive, members, name):
    member = members[name]
    require(member.isfile(), f"{name}: expected a regular file")
    handle = archive.extractfile(member)
    require(handle is not None, f"{name}: could not read regular file")
    return handle.read()


def parse_json(data, name):
    try:
        value = json.loads(data.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError) as error:
        raise IntegrityError(f"{name}: invalid JSON: {error}") from error
    require(isinstance(value, dict), f"{name}: top-level value must be an object")
    return value


def validate_checksums(checksum_data, file_data, expected_names):
    try:
        lines = checksum_data.decode("utf-8").splitlines()
    except UnicodeDecodeError as error:
        raise IntegrityError(f"SHA256SUMS: invalid UTF-8: {error}") from error

    checksums = {}
    for line_number, line in enumerate(lines, 1):
        fields = line.split(maxsplit=1)
        require(len(fields) == 2, f"SHA256SUMS:{line_number}: malformed entry")
        checksum, name = fields
        if name.startswith("*"):
            name = name[1:]
        require(SHA256_RE.fullmatch(checksum) is not None,
                f"SHA256SUMS:{line_number}: invalid SHA-256")
        require(name not in checksums,
                f"SHA256SUMS:{line_number}: duplicate entry for {name}")
        checksums[name] = checksum.lower()

    require(set(checksums) == expected_names,
            "SHA256SUMS membership does not match packaged files")
    for name, checksum in checksums.items():
        require(checksum == digest(file_data[name]),
                f"SHA256SUMS: digest mismatch for {name}")


def validate_manifest(manifest, file_data, expected_payload):
    idf_version = manifest.get("idf_version")
    require(
        isinstance(idf_version, str)
        and IDF_VERSION_RE.fullmatch(idf_version) is not None,
        "manifest.json: invalid or missing idf_version",
    )

    files = manifest.get("files")
    require(isinstance(files, dict), "manifest.json: files must be an object")
    require(set(files) == expected_payload,
            "manifest.json files membership does not match package payload")

    for name, metadata in files.items():
        require(isinstance(metadata, dict),
                f"manifest.json: metadata for {name} must be an object")
        size = metadata.get("size")
        checksum = metadata.get("sha256")
        require(isinstance(size, int) and not isinstance(size, bool),
                f"manifest.json: invalid size for {name}")
        require(size == len(file_data[name]),
                f"manifest.json: size mismatch for {name}")
        require(isinstance(checksum, str) and SHA256_RE.fullmatch(checksum) is not None,
                f"manifest.json: invalid SHA-256 for {name}")
        require(checksum.lower() == digest(file_data[name]),
                f"manifest.json: digest mismatch for {name}")


def validate_flash_references(file_data, regular_names):
    try:
        flash_script = file_data["flash.sh"].decode("utf-8")
        flash_args = file_data["flash_args"].decode("utf-8")
    except UnicodeDecodeError as error:
        raise IntegrityError(f"flash helper metadata is not UTF-8: {error}") from error

    response_references = set(re.findall(r"(?<!\S)@([^\s\\]+)", flash_script))
    require(response_references, "flash.sh: missing @response-file reference")
    for reference in response_references:
        require(safe_member_name(reference) and "/" not in reference,
                f"flash.sh: unsafe response-file reference {reference}")
        require(reference in regular_names,
                f"flash.sh: missing response file {reference}")

    binary_references = set()
    for line_number, line in enumerate(flash_args.splitlines(), 1):
        try:
            tokens = shlex.split(line, comments=True, posix=True)
        except ValueError as error:
            raise IntegrityError(f"flash_args:{line_number}: {error}") from error
        binary_references.update(token for token in tokens if token.endswith(".bin"))
    require(binary_references, "flash_args: no binary references found")
    for reference in binary_references:
        require(safe_member_name(reference) and "/" not in reference,
                f"flash_args: unsafe binary reference {reference}")
        require(reference in regular_names,
                f"flash_args: missing binary {reference}")


def validate_archive(archive_path):
    require(archive_path.name.endswith(".tar.gz"),
            "archive filename must end in .tar.gz")
    try:
        archive = tarfile.open(archive_path, mode="r:gz")
    except (OSError, tarfile.TarError) as error:
        raise IntegrityError(f"cannot open {archive_path}: {error}") from error

    with archive:
        members = {}
        for member in archive.getmembers():
            require(safe_member_name(member.name),
                    f"unsafe archive member path: {member.name}")
            require(member.name not in members,
                    f"duplicate archive member: {member.name}")
            members[member.name] = member

        roots = {PurePosixPath(name).parts[0] for name in members}
        require(len(roots) == 1, "archive must contain exactly one top-level directory")
        root = next(iter(roots))
        require(root in members and members[root].isdir(),
                "archive top level must be an explicit directory")

        child_names = {}
        for name, member in members.items():
            if name == root:
                continue
            parts = PurePosixPath(name).parts
            require(len(parts) == 2 and parts[0] == root,
                    f"unexpected nested archive member: {name}")
            require(member.isfile(), f"unexpected non-regular archive member: {name}")
            child_names[parts[1]] = name

        require("manifest.json" in child_names, "archive is missing manifest.json")
        manifest_data = read_regular_file(
            archive, members, child_names["manifest.json"]
        )
        manifest = parse_json(manifest_data, "manifest.json")
        project = manifest.get("project")
        target = manifest.get("target")
        git_ref = manifest.get("git_ref")
        for field_name, value in (
            ("project", project), ("target", target), ("git_ref", git_ref)
        ):
            require(isinstance(value, str) and SAFE_SEGMENT_RE.fullmatch(value) is not None,
                    f"manifest.json: unsafe or missing {field_name}")

        expected_root = f"{project}-{target}-{git_ref}"
        require(root == expected_root,
                "archive root is not qualified by manifest project, target, and git_ref")
        require(archive_path.name == f"{expected_root}.tar.gz",
                "archive filename does not match its top-level directory")

        expected_files = {
            "bootloader.bin",
            "partition-table.bin",
            f"{project}.bin",
            "flash_args",
            "flasher_args.json",
            f"{project}.elf",
            f"{project}.map",
            "LICENSE",
            "flash.sh",
            "manifest.json",
            "SHA256SUMS",
        }
        require(set(child_names) == expected_files,
                "archive member set does not match the expected bundle")

        file_data = {
            name: read_regular_file(archive, members, archive_name)
            for name, archive_name in child_names.items()
        }
        require(members[child_names["flash.sh"]].mode & 0o111 != 0,
                "flash.sh is not executable")
        try:
            canonical_license = (
                Path(__file__).resolve().parent.parent / "LICENSE"
            ).read_bytes()
        except OSError as error:
            raise IntegrityError(f"cannot read canonical LICENSE: {error}") from error
        require(file_data["LICENSE"] == canonical_license,
                "LICENSE does not match the repository canonical LICENSE")

        validate_checksums(
            file_data["SHA256SUMS"],
            file_data,
            expected_files - {"SHA256SUMS"},
        )
        validate_manifest(
            manifest,
            file_data,
            expected_files - {"manifest.json", "SHA256SUMS"},
        )
        validate_flash_references(file_data, set(child_names))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path, help="target-qualified .tar.gz bundle")
    args = parser.parse_args()
    try:
        validate_archive(args.archive)
    except IntegrityError as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    print(f"package integrity validated: {args.archive}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
