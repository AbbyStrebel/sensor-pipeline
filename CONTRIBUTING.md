# Contributing

This is a learning project, but it follows a real engineering workflow on
purpose. This document is the source of truth for *how* we make changes.

## Branch / PR / CI workflow

We never commit directly to `main`. Every change goes through a feature branch
and a pull request:

1. **Branch off `main`:**
   ```sh
   git switch main && git pull
   git switch -c feat/<short-topic>      # or fix/<topic>, docs/<topic>
   ```
2. **Make the change**, with its tests/docs, in focused commits.
3. **Verify locally before pushing** (see "Local checks" below).
4. **Push and open a PR:**
   ```sh
   git push -u origin feat/<short-topic>
   ```
   Then open the PR against `main` on GitHub.
5. **CI runs automatically** on the PR (see `.github/workflows/ci.yml`):
   firmware builds, host unit tests, AddressSanitizer/UBSan, valgrind, coverage,
   lint, packaging, and package-integrity checks. All checks must pass.
6. **Merge when green.** Keep `main` always releasable.

Branch name prefixes: `feat/`, `fix/`, `docs/`, `chore/`.

## Developer tooling

Beyond ESP-IDF, the linting/testing gate uses these tools. Install them once so
your local checks match CI.

| Tool | Purpose | Install (Arch) |
|------|---------|----------------|
| clang-format | C code formatting | `sudo pacman -S clang` |
| clang-tidy | Static analysis | `sudo pacman -S clang` |
| cppcheck | Static analysis (second opinion) | `sudo pacman -S cppcheck` |
| pre-commit | Runs the fast checks before each commit | `sudo pacman -S pre-commit` |
| doxygen | API docs | `sudo pacman -S doxygen` |
| valgrind, gcovr | Host memory check / coverage | `sudo pacman -S valgrind gcovr` |

> On non-Arch systems, use your package manager's equivalents; `clang-format`
> and `clang-tidy` ship in the LLVM/clang package. CI installs all of these in
> the `espressif/idf` container, so the versions there are the source of truth.

**Enable the pre-commit hooks (once per clone):**

```sh
pre-commit install          # installs the git hook
pre-commit run --all-files  # run every hook against the whole tree
```

After `pre-commit install`, the hygiene + clang-format + cppcheck hooks run
automatically on every `git commit`. (clang-tidy is not a pre-commit hook — it
needs a full build + compile database — so it runs in CI only.)

## Local checks (run before pushing)

```sh
# Firmware builds (warnings are errors for our code):
. "$IDF_PATH/export.sh" && idf.py build

# Host unit tests, sanitizers, valgrind, coverage:
make -C test_host test
make -C test_host asan
make -C test_host valgrind
make -C test_host coverage
```

The coverage target instruments the first-party processor, reporter, sampler,
and app-core sources executed by the native suites. It writes
`test_host/coverage.xml` and fails if the report is missing or coverage drops
below 90% of lines, 100% of functions, or 80% of branches. External Unity
code, test/fake code, and hardware-only firmware entry points are outside this
host metric. Run `make -C test_host coverage` with `gcovr` installed to
reproduce the gate and summary.

```sh
# Lint gate (static analysis + formatting):
pre-commit run --all-files   # clang-format + cppcheck + hygiene
./tools/cppcheck.sh          # cppcheck alone
bash test_tools/test_clang_tidy.sh
idf.py build && ./tools/clang-tidy.sh   # clang-tidy (needs the compile DB)

# Package tooling and a real bundle:
bash test_tools/test_package.sh
./tools/package.sh
python3 test_tools/test_package_integrity.py dist/<app>-<target>-<gitref>.tar.gz

# API docs (optional locally; built in CI):
make docs
```

If all of these pass locally, CI will almost certainly pass too.

## Code standards

- **Warnings are errors** for first-party code (`-Wall -Wextra -Werror`, scoped
  to our components, not ESP-IDF's).
- **Keep logic out of hardware code.** Pure logic goes in `processor` (no IDF
  deps) so it stays host-testable. See
  [ADR-0001](docs/adr/0001-split-logic-from-hardware.md).
- **Format** with the repo `.clang-format`.

## Documentation standards

We use Doxygen (`/** ... */`) comments on the public API. The standard:

- **Every file** has an `@file` and a one-line `@brief`.
- **Every public function** (in a header) documents its `@param`s and
  `@return`, plus any important preconditions or ownership rules.
- **Do not over-document stubs.** A placeholder component that does not do
  anything yet gets only `@file`/`@brief` and a short note of what it *will*
  do. Full API docs are written when the real behavior lands — documenting
  empty stubs in detail just creates comments that go stale. (For example,
  `sampler`/`reporter`/`app_core` stay lightly documented until their
  FreeRTOS behavior is implemented.)
- Record significant decisions as an ADR under `docs/adr/` rather than burying
  the rationale in a commit message.

## Releasing (firmware artifacts)

Every push/PR builds a **firmware bundle** (`tools/package.sh`) and uploads it
as a CI artifact. The bundle contains everything needed to flash a bare board
plus traceability data:

```
<app>-<target>-<gitref>/
├── bootloader.bin  partition-table.bin  <app>.bin   # flashable set
├── flash_args  flasher_args.json                     # offsets + flash settings
├── <app>.elf  <app>.map                              # debug symbols / memory map
├── LICENSE                                            # canonical Apache-2.0 license
├── SHA256SUMS                                         # integrity
├── manifest.json                                      # git/build provenance, including exact-build IDF version
└── flash.sh                                           # ./flash.sh [PORT] to flash it all
```

The build generates `build_provenance.json` in the same build tree as the
firmware. Packaging validates that metadata against the firmware project and
target, then records its ESP-IDF version as `idf_version` in `manifest.json`.
Packaging fails if this same-build version evidence is missing, malformed, or
inconsistent.

Build it locally anytime:

```sh
. "$IDF_PATH/export.sh" && idf.py build
./tools/package.sh          # -> dist/<app>-<target>-<gitref>/ and matching .tar.gz
python3 test_tools/test_package_integrity.py dist/<app>-<target>-<gitref>.tar.gz
```

To package an already-built or downloaded IDF build tree without rebuilding,
pass its directory and bind it to the intended target:

```sh
./tools/package.sh --build-dir path/to/build --expect-target esp32c6
```

The target check rejects a build tree produced for a different chip.

Replace the angle-bracketed values with the bundle's actual app, target, and
Git ref when running the integrity checker.

**To publish a GitHub Release**, push a version tag. The tag workflow waits for
dependency policy, locked Python installation smoke tests on x86_64 and
aarch64, host tests, lint, and both target packaging jobs to succeed. Its
single `release` job (the only job with `contents: write`, and only on `v*`
tags) downloads and publishes the exact package artifacts from those jobs
without rebuilding them:

```sh
git tag -a v0.1.0 -m "v0.1.0"
git push origin v0.1.0
```

Use [semantic versioning](https://semver.org/) for tags (`vMAJOR.MINOR.PATCH`).
Firmware signing (Phase 5) will plug into this release step later.

## Why this much process for a learning project?

Practicing the workflow *is* one of the goals. Doing it on a small, low-stakes
project builds the habits (small PRs, green CI before merge, decisions written
down) that matter on larger ones.
