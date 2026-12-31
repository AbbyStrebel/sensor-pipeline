# Threat model: sensor-pipeline

| | |
|---|---|
| Status | Draft v0.1, first pass. Not yet reviewed by a second person or a second model. |
| Method | Four-question framework (OWASP Threat Modeling), STRIDE per element and per boundary-crossing flow. |
| Diagram | [`sensor-pipeline.threat-dragon.json`](sensor-pipeline.threat-dragon.json) (open in https://threatdragon.com or the desktop app). The Mermaid diagram below is the same model in text form. |
| Scope date | Repo state at commit `4461fa0` (main). |

## How to read the evidence column

Every claim about the current system carries one of these tags, so a reader can tell what was checked.

- **[verified]**: read directly in the file named.
- **[not verifiable]**: depends on a GitHub setting or hardware state that the authoring session could not read (the token got HTTP 403 on branch protection, rulesets and Actions permissions). Someone with admin access must check it.
- **[assumption]**: reasoning from general knowledge, not from this repo. Check against the linked ESP-IDF or GitHub docs before relying on it.

## 1. What are we working on?

A learning project: two FreeRTOS tasks on an ESP32 or ESP32-C6. `sampler` produces a synthetic sine wave and puts samples on a queue. `reporter` filters them with a moving average (`processor`) and logs to UART. There is no network stack, no real sensor, and no secrets on the device today [verified: `components/sampler/sampler.c`, `components/reporter/reporter.c`].

Most of the exposure is in the delivery pipeline. It is a **public** repo [verified: GitHub API], with CI on GitHub-hosted runners, a tag-triggered release job with `contents: write`, and an `on-target` job designed to run on a **self-hosted runner** that flashes a physical board [verified: `.github/workflows/ci.yml`]. On-target execution remains disabled because dedicated, network-isolated hardware has not been acquired; no runner is registered and the opt-in variable must remain unset [verified: `docs/self-hosted-runner.md` "Status"]. Several threats below therefore concern the design, not a running system.

### Assets

| ID | Asset | Why it matters |
|----|-------|----------------|
| A1 | Integrity of released firmware bundles | Someone may flash them onto a board. |
| A2 | Self-hosted runner host and the LAN behind it | Persistent machine, USB access to hardware, on the home network. |
| A3 | Repository and `main` branch integrity | Everything downstream trusts it. |
| A4 | Future firmware signing key (Phase 5) | Losing or leaking it voids the chain of trust. Irreversible once its digest is burned into eFuses. |
| A5 | Availability and correctness of sensor output | Matters little now (synthetic data), more once a real sensor is attached. |

### Data flow diagram

```mermaid
flowchart LR
  subgraph TB_Internet["Trust boundary: Internet"]
    Contrib["Contributor / fork PR author"]
    Consumer["Release consumer (flashes bundle)"]
  end

  subgraph TB_GitHub["Trust boundary: GitHub"]
    Repo[("Repo + main branch")]
    HostedCI["GitHub-hosted runners: build, test, package, release"]
    Artifacts[("Actions artifacts / Releases / Pages")]
    ActionsDeps["Third-party actions + espressif/idf image + apt/pip"]
  end

  subgraph TB_LAN["Trust boundary: Home LAN / runner host"]
    Runner["Self-hosted runner (on-target job)"]
  end

  subgraph TB_Device["Trust boundary: Device (physical access)"]
    Board["ESP32 / ESP32-C6: sampler -> queue -> reporter"]
    Flash[("Flash: bootloader, app, NVS")]
  end

  Contrib -- "F1 PR / push" --> Repo
  Repo -- "F2 workflow trigger" --> HostedCI
  ActionsDeps -- "F3 pulled at build time" --> HostedCI
  HostedCI -- "F4 upload bundle" --> Artifacts
  Artifacts -- "F5 download bundle" --> Runner
  Repo -- "F6 job dispatch (push to main only)" --> Runner
  Runner -- "F7 USB: flash + serial" --> Board
  Board --- Flash
  Artifacts -- "F8 release download" --> Consumer
  Consumer -- "F9 flash to own board" --> Board
```

## 2. What can go wrong?

STRIDE letters: **S**poofing, **T**ampering, **R**epudiation, **I**nformation disclosure, **D**enial of service, **E**levation of privilege.

Likelihood and impact are rough (L/M/H) and reflect this project's current state, not a general rating. Re-rate them when the project changes.

### Pipeline threats

| ID | STRIDE | Threat | Flow | Evidence | L / I |
|----|--------|--------|------|----------|-------|
| T-01 | E | Untrusted code (fork PR, or any non-`main` ref) executes on the self-hosted runner and reaches the LAN. | F2, F6 | Gate exists: `push` + `refs/heads/main` + `github.repository == 'AbbyStrebel/sensor-pipeline'` [verified: `ci.yml` `on-target.if`]. Whether `main` requires PR review, and who has write access, is [not verifiable]. | L / H |
| T-02 | T | A compromised action could run attacker code in CI. Every action reference is pinned to a full commit SHA with a readable version comment [verified: `ci.yml`]. | F3 | A static policy check rejects mutable action references [verified: `test_tools/test_ci_dependencies.py`]. | L / H |
| T-03 | T | A changed or compromised ESP-IDF image could change shipped binaries without a repository diff. Every `espressif/idf` container reference is pinned to the registry digest associated with `release-v5.5`; the readable tag remains in a comment [verified: `ci.yml`]. | F3 | A static policy check rejects image references without a SHA-256 digest and readable version association [verified: `test_tools/test_ci_dependencies.py`]. | L / H |
| T-04 | T | Python test dependencies execute on a persistent, network-connected runner. The complete runtime and source-build dependency sets are locked to exact versions and selected x86_64/aarch64 artifact hashes. The job installs them with hash enforcement into a unique temporary virtual environment and removes it after the job [verified: `requirements/on-target*.txt`, `ci.yml`]. | F3 | The policy test rejects unpinned or unhashed lock entries and runner-user installs. Fresh x86_64 and aarch64 lock-install smoke tests passed on GitHub-hosted runners; hardware execution remains disabled [verified: `test_tools/test_ci_dependencies.py`, `docs/self-hosted-runner.md`]. | L / H |
| T-05 | T | The released binary is not the tested binary. `release` rebuilds from source instead of promoting the `package` artifact that `on-target` flashed and tested [verified: `ci.yml`, `release` steps "Build", "Package bundle"]. A build difference (container drift, T-03) means untested firmware ships. | F4, F8 | [verified] Reproducibility of the build is [assumption]. | M / M |
| T-06 | T | The bundle's `SHA256SUMS` lives inside the bundle, so it detects corruption but not tampering. Anyone who can alter the tarball can alter the sums. No signature or build attestation is published [verified: `tools/package.sh` header, `CONTRIBUTING.md` "Firmware signing (Phase 5) will plug in later"]. | F8, F9 | [verified] | L / M |
| T-07 | E | Anyone with write access can push a `v*` tag and trigger the only `contents: write` job. Tag protection or a ruleset would limit this. | F2 | [not verifiable] | L / M |
| T-08 | I | Planned: the Secure Boot signing key stored as a plain Actions secret and decoded to a file in the `release` job (Phase 5 plan). The job also runs mutable actions and a mutable container (T-02, T-03), so a compromise there could exfiltrate the key. | F2 | [verified: `docs/phase-5-plan.md` "CI signing"]. Not implemented yet. | L / H |
| T-09 | E | The runner is persistent. A single malicious job can plant persistence on the host and pivot into the LAN. The docs recommend a dedicated non-privileged user and a VLAN [verified: `docs/self-hosted-runner.md`], but no runner exists to check. The serial group (`dialout`/`uucp`) is also a privilege. | F6, F7 | [not verifiable] | L / H |
| T-10 | R | No build provenance or attestation. After the fact, it is hard to prove which workflow run and commit produced a given release asset beyond `manifest.json`, which is unsigned and inside the bundle. | F4 | [verified] | L / L |
| T-11 | I | The bundle ships `.elf` and `.map` files with symbols and paths. The repo is public, so this adds little. | F8 | [verified: `tools/package.sh`]. Accepted. | H / L |

### Device threats

| ID | STRIDE | Threat | Flow | Evidence | L / I |
|----|--------|--------|------|----------|-------|
| T-20 | T | Anyone with physical access reflashes arbitrary firmware over USB/UART. Secure Boot v2 is not enabled. | F7, F9 | [verified: `docs/phase-5-plan.md` is "PLAN ONLY"] | M / L now |
| T-21 | I | A flash dump exposes firmware and any stored data. Flash encryption is not enabled. No secrets are on the device today. | F7 | [verified: `sdkconfig.defaults` has no security options; steering says secrets go in encrypted NVS later]. | M / L now |
| T-22 | D | If `reporter` falls behind, `sampler` drops samples (`xQueueSend` with timeout 0) and logs a warning per drop. The drop is deliberate and visible, but there is no test for it, and the per-drop warning can flood the UART at 10 Hz. | internal | [verified: `sampler.c`]. Flood behavior is [assumption]. | L / L |
| T-23 | T / D | **Non-finite input could poison the moving-average state.** A `NaN` or infinite sample would make `running_sum` non-finite if accepted. `processor_filter_push` now rejects `NaN`, `+Inf`, and `-Inf` before mutating the ring buffer or output, so later finite samples continue from the last valid state. Reporter logs the rejected push and does not log an invalid smoothed value. | internal | [verified: `processor.c` checks `isfinite(in)` before state mutation; `test_processor.c` checks state/output preservation and finite recovery for empty, partially filled, full, and wrapped filters; `test_runtime_safety.c` checks reporter logging and output suppression]. | M / M (after real sensor) |
| T-24 | T / D | **Invalid reporter configuration or an unchecked processor failure could leave the filter unusable or consume uninitialized output.** Reporter startup now validates the window, prepares the initial filter before task creation, and propagates failure to the application transaction. Invalid or lock-failed updates retain the last valid configuration; failed filter re-initialization retains the active filter; and failed pushes produce no output. | internal | [verified by reading `reporter.c`, `processor.c`, `app_core.c`, and native Unity tests that inject initial-init, re-init, and push failures]. | L now / M later |

### Not modeled yet (out of scope for this pass)

- Wi-Fi, BLE, OTA updates, any network listener: none exist yet. Add them to the model before adding the feature.
- GitHub account security (2FA, token scopes) and the maintainer's workstation.
- Supply chain of ESP-IDF itself and of the ESP ROM bootloader.
- Side channels and fault injection (relevant to Secure Boot, not to this project's current goals).

## 3. What are we going to do about it?

Statuses: **Mitigated** (control exists, verified), **Open** (proposed), **Accepted** (conscious decision), **Unknown** (needs a setting checked).

| Threat | Decision | Mitigation | Status | Check that proves it (existing or proposed) |
|--------|----------|------------|--------|---------------------------------------------|
| T-01 | Mitigate | Keep the `on-target.if` gate. Require PRs and review on `main`. | Mitigated (gate), Unknown (branch protection) | **Proposed:** a CI policy test that parses `ci.yml` and fails if `on-target` has no `push`+`main`+repository condition or if any `pull_request` trigger reaches a `self-hosted` job. |
| T-02 | Mitigate | Pin every action to a full commit SHA with a version comment and keep Dependabot enabled for `github-actions`. | Mitigated | `test_tools/test_ci_dependencies.py` fails on any `uses:` reference that is not a full 40-character SHA. |
| T-03 | Mitigate | Pin every ESP-IDF container by registry digest and retain its release tag in a comment. | Mitigated | The policy test fails on an `image:` without `@sha256:` or a readable tag/version comment. |
| T-04 | Mitigate | Lock pytest-embedded 2.9.3 and all runtime/build dependencies with selected x86_64 and aarch64 artifact hashes. Install the locks with hash enforcement in a disposable per-job virtual environment. | Mitigated (execution deferred) | The policy test validates exact pins, SHA-256 hashes, venv-only installation, and cleanup. GitHub-hosted x86_64/aarch64 smoke tests validate installation; no hardware result is claimed. |
| T-05 | Mitigate | Make `release` download the `package` artifact (or the `on-target`-tested one) instead of rebuilding. | Open | **Proposed:** policy test that `release` has no `idf.py build` step. |
| T-06 | Mitigate | Phase 5 signing plus GitHub build-provenance attestation (`actions/attest-build-provenance`) so consumers can verify. | Open (Phase 5) | Consumer-side `gh attestation verify` step documented in the README. |
| T-07 | Mitigate | Add a tag ruleset restricting `v*` creation to the owner. | Unknown | Screenshot or `gh api` output of the ruleset stored in the PR that sets it. |
| T-08 | Mitigate | Before Phase 5: protect the key with a GitHub Environment (required reviewer, branch/tag restriction) or sign outside CI. Resolve T-02 and T-03 first. | Open | Phase 5 ADR must state which option was chosen. |
| T-09 | Mitigate | Keep on-target execution disabled until dedicated, isolated hardware is acquired. Before enabling it, register the runner as ephemeral or reset it after each job, use a dedicated user and VLAN, allow no inbound access, and keep secrets off the host. | Deferred (no isolated hardware) | Runner setup checklist in `docs/self-hosted-runner.md` gains a "verified on <date>" line only after hardware is acquired and hardened. |
| T-10 | Mitigate | Covered by T-06 attestation. | Open | Same as T-06. |
| T-11 | Accept | Source is public. | Accepted | None needed. |
| T-20, T-21 | Accept for now | Phase 5 handles both. Revisit before any real data or a deployed device. | Accepted | Re-rate when a real sensor or credentials are added. |
| T-22 | Accept | Visible drop is by design. Consider rate-limiting the log if it becomes noisy. | Accepted | Optional on-target test. |
| T-23 | Mitigate | Reject `NaN`, `+Inf`, and `-Inf` in `processor_filter_push` before any state or output mutation; reporter checks the status, logs failure, and skips output. | Mitigated | Native Unity tests cover rejection and finite recovery with empty, partially filled, full, and wrapped ring-buffer states. Runtime tests cover reporter observability and output suppression. Existing ASan/UBSan, valgrind, and coverage jobs run these tests. |
| T-24 | Mitigate | Reporter startup validates configuration and prepares the filter before task creation; rejected runtime updates preserve the last valid state; every processor init/push status is checked before state or output is used. | Mitigated | Native Unity tests cover processor range boundaries and bad re-init preservation, reporter config validation/locking, injected initial-init/re-init/push failures, transactional app cleanup, and task-create failure. |

## 4. Did we do a good job?

This is a first pass by one author with AI help. Treat it as a draft to challenge.

- [ ] A second reviewer (preferably a different model, and ideally the maintainer) challenges the model with the prompt in [`REVIEW_PROMPT.md`](REVIEW_PROMPT.md).
- [ ] Someone with admin rights fills in the **Unknown** and **[not verifiable]** items (branch protection, rulesets, Actions permissions, fork-PR approval policy).
- [x] T-23 has host regression tests for all non-finite float classes across empty, partially filled, full, and wrapped filter states, plus reporter handling.
- [ ] Revisit this document when any of these change: a network feature, a real sensor, the first registered runner, Phase 5, a new workflow.

### Suggested order of work

1. Settings check (T-01, T-07): cheap, and it decides how severe T-01 really is.
2. Maintain the existing action-SHA and container-digest pins (T-02, T-03).
3. Keep the T-23 and T-24 host regression tests in the required test gates.
4. Policy test for the workflow (T-01 to T-05).
5. Make `release` promote the tested artifact (T-05).
6. Runner hardening (T-09) before registering a runner.
7. Phase 5 with an ADR covering T-06, T-08.

## References

- OWASP Threat Modeling: https://community.owasp.org/Threat_Modeling
- OWASP Threat Dragon: https://threatdragon.com
- GitHub, Security hardening for GitHub Actions (pinning, self-hosted runners, `GITHUB_TOKEN` permissions).
- ESP-IDF Secure Boot v2 and Flash Encryption documentation for the installed IDF version.
