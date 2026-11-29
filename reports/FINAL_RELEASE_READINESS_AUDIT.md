# Final release readiness audit — Nokia Bounce Linux

Date: 2026-11-29. Auditor: OpenCode session. Scope: repository state at HEAD
`d79be45264c47c3a8b16e4bcaff97dd5f711abce`, including all pre-existing modified,
staged, untracked and ignored artifacts. This is an audit only: no source code,
save file, Git history or final AppImage was changed. `AGENTS.md` was read and
followed before any action.

## 1. Executive Summary

All previously open **technical blockers** have closed: save isolation and
precedence, AppImage dependency closure, concurrent persistence writers, and
audio audibility (owner-confirmed on hardware). The current strict build and
regression gate pass with 143 PASS lines and empty stderr; ASan/UBSan and TSan
were re-run on the current source in an isolated verification copy and pass.

Two gates remain genuinely unfinished: a **physically PulseAudio-free host**
was never available (only namespace simulation), and the **remote GitHub CI job**
was updated locally but has not been pushed or executed. Known cosmetic/structural
deviations are accepted or explicitly low-impact. Therefore the honest decision
is **CONDITIONALLY READY**, not READY.

## 2. Final Release Decision

**CONDITIONALLY READY.**

Rationale:

- No current FAIL and no unresolved critical defect with failing evidence.
- RC-15, RC-17 and the earlier save-isolation defect are closed with measured
  evidence.
- RC-21/FIX-22 is closed operationally by the owner's hardware confirmation,
  while the historical BLOCKED text in old reports is preserved.
- READY is not justified because FIX-16 remains `NOT TESTED` and remote CI
  remains `NOT TESTED` (no push/trigger performed).
- NOT READY is not justified because there is no critical regression or failed
  release gate.

## 3. Scope and Preservation Confirmation

Baseline observation:

- `git rev-parse HEAD`: `d79be45264c47c3a8b16e4bcaff97dd5f711abce`.
- `git diff --cached --name-only`: 0 staged files.
- `git diff --name-only`: 8 modified files (pre-existing from prior tasks).
- `git ls-files --others --exclude-standard`: 18 untracked files (13 `*_check`
  binaries plus the report files).
- Ignored: `dist/` and `native/app/bounce_vertical_slice` are intentionally
  ignored and were left untouched.

Preserved without modification: player save, `records.bin`, all `*_check`
binaries, prior modified/untracked files, historical reports, and
`dist/Bounce-x86_64.AppImage`. No `reset`, `clean`, `stash`, `rebase`, `amend`
or `push` was executed. No Git history was changed.

## 4. Bug Register Consistency

`reports/BUG_STATUS_REGISTER.md` was read in full and checked against the
source reports:

- Covers RC-xx, PERSIST items, G1–G14, BL historical items, and AUDIO-UI-01/02
  plus BUILD-UI-01. **PASS**
- States explicitly that Critical→Low labels are a new triage layer, not
  historical priority. **PASS**
- Preserves source statuses instead of rewriting old reports. **PASS**
- Separates closed, unworked, and accepted-deviation items. **PASS**
- All six referenced source files exist. **PASS**
- Owner audio confirmation is recorded while RC-21/FIX-22 remains historically
  BLOCKED in old documents. **PASS**
- FIX-16 and remote CI are not marked complete. **PASS**

Two benign documentation deltas were identified:

1. Historical reports say `142 PASS`; the current gate says `143 PASS` because
   `verify_audio_settings_scroll()` was added afterwards. This is an evidence
   progression, not a contradiction.
2. Historical AppImage hashes differ because the image was rebuilt after the
   UI change. The current final hash is recorded in
   `reports/AUDIO_SETTINGS_SCROLL_FIX.md` and verified in §6.

## 5. Critical Blocker Verification

### 5.1 Persistence isolation — PASS

Evidence in `PERSISTENCE_AUDIT_AND_FIX.md` items 7–13 and 15–16:

- `--save=DIR` writes only under the private root; `BOUNCE_SAVE_DIR` outranks
  `XDG_DATA_HOME`, and `--save=DIR` outranks the environment variable.
- The verifier scope captures both variables by value, publishes a private
  root, restores both on exit, invalidates the cached path on every push/pop,
  and bounds depth at 8.
- `R2-CONTINUE`, `PERSIST-ISOLATION` and `STORE-GUARD` pass with a planted
  private store; SHA-256 unchanged; zero `.tmp` leftovers.
- Atomic-write failure path: blocked `.tmp` gives rc=1, previous store hash
  unchanged, no temp left; next write succeeds.

No test in this audit pointed at the player's save.

### 5.2 AppImage dependency closure — PASS (with host caveat)

Closure is bundled and `ldd` inside the extracted AppDir reports `not found=0`.
`libc.so.6` and `/lib64/ld-linux-x86-64.so.2` resolve from the host by design.
Hidden Pulse and hidden dbus namespace simulations previously returned rc=0.
A physically Pulse-free host and an older-glibc target remain outside evidence
(§9).

### 5.3 Concurrent persistence — PASS

From `RELEASE_BLOCKERS_FIX.md` §10–§12:

- Two writers × 300 saves: 300/0 and 300/0 failures (previously 101/155 and
  105/108).
- Concurrent reader: 600 reads, 0 absent, 0 mixed.
- Concurrent record-3 writers: 300/0 and 300/0; final container keeps one
  complete snapshot with records 1/2 intact.
- Second same-root instance refused with rc `-2` in the harness and rc=1 in the
  real game; a different `--save` root is allowed.
- SIGKILL releases the advisory lock; the next launch reaches live ticks.
- Delayed-`rename()` SIGKILL preserves the previous store hash; the next write
  succeeds and leaves zero stale temps.

Scope limitation: `flock(2)` is advisory and cooperating-process-only;
single-instance is per save root. Save format remains 40-byte records plus
optional record 3. `mkstemp()` changed the store mode from 0664 to 0600; this
is documented permission hardening, not a format change.

### 5.4 Audio audibility — PASS (owner confirmation)

The register records the owner's 2026-11-29 confirmation: sound was audible in
both tested cases, volume no longer merged with the Brave browser audio path,
and output-device selection was present. The old reports still print
`BLOCKED`/`NOT PROVEN` because their harness cannot listen; those reports were
not rewritten. No repeat listening test was requested.

## 6. AppImage Artifact Integrity

Read-only inspection results:

| Property | Result |
|---|---|
| Path | `dist/Bounce-x86_64.AppImage` |
| Size | 7,177,408 bytes |
| Mode | `-rwxr-xr-x` |
| Type | ELF 64-bit x86-64, dynamically linked |
| SHA-256 | `5c1e62d518f582095e761830356630ecacff6d651303415fb2107a504bd97436` |
| Prefix check | `5c1e62d5` matches the final recorded value |
| Source/binary age | AppImage mtime is newer than all source files and the game binary |
| Extracted payload | 53 files; 23 bundled libraries; no save, log, core, temp, `*_check` or `/tmp/opencode` reference |
| `ldd` closure | `not found=0`; Pulse/dbus/X11/libpng/ALSA resolve from AppDir; glibc and loader from host |
| AppRun | `exec "$HERE/usr/bin/bounce_vertical_slice" "$@"` — full argument forwarding, so `--save=DIR` is preserved |
| Packaged `--check` | rc=0, stderr 0 byte, 143 PASS |

The AppImage was **not rebuilt** during this audit.

## 7. Persistence and Concurrency Evidence

The evidence is internally consistent across three reports:

- The old `PERSISTENCE_AUDIT_AND_FIX.md` item 19 (`NOT TESTED`, no lock) was for
  an earlier state and is superseded by RC-17/FIX-18 (`PASS`).
- The old 0664 mode note in `RELEASE_CANDIDATE_VALIDATION.md` is explicitly a
  historical residual risk; the current 0600 mode is explained in
  `RELEASE_BLOCKERS_FIX.md`.
- Advisory lock and per-save-root single-instance limits are documented rather
  than hidden (§5.3).

## 8. Audio Confirmation

Owner confirmation is recorded in the register and treated as the strongest
current evidence for Level C. The harness-level Level C remains `NOT PROVEN`
because no human listening happened inside the harness; this does not contradict
the owner confirmation. The audio engine, output routing and volume behavior
were not modified by this audit.

## 9. Outstanding Items

| ID | Item | Status | Reason |
|---|---|---|---|
| FIX-16 | Physical PulseAudio-free host | **NOT TESTED** | Only zero-length Pulse/dbus stubs in a namespace were tested; not equivalent to a real host without PulseAudio |
| FIX-16b | Older-glibc host | **NOT TESTED** | glibc/loader intentionally stay host-provided |
| CI-REMOTE | Remote GitHub Actions run | **NOT TESTED** | Workflow is locally valid with four jobs, but no commit/push/trigger was performed |
| PERSIST-21 | Real player save usage | **NOT TESTED** | Deliberately never targeted; all tests used isolated fixtures |
| G10 | Device-font glyph fidelity | **ACCEPTED DEVIATION** | Cosmetic, large effort, no gameplay effect; remains an improvement item |
| AUDIO-HARNESS-C | Harness human listening | **NOT TESTED** | Owner hardware confirmation exists outside the harness |

## 10. Accepted Deviations

| ID | Item | Audit disposition | Basis |
|---|---|---|---|
| G6 | Fresh-install unlock count 2 vs Java 0 | **ACCEPTED DEVIATION** | Owner decision 2026-10-23 |
| G9 | Dirty-tile/E-buffer/BRICK border | **ACCEPTED DEVIATION** | Output-equivalent full redraw; deliberately not implemented |
| G10 | Placeholder 5×7 fonts | **ACCEPTED DEVIATION** | Cosmetic and large effort; still openly listed for future work |
| G12 | Timer stop deferred to tick end | **ACCEPTED DEVIATION** | Documented same-frame-equivalent behavior |
| G14 | Hidden RMS debug rows | **ACCEPTED DEVIATION** | Debug-only, low impact, no native feature loss |

These are not counted as PASS and are not treated as unresolved critical bugs.

## 11. CI Status

`.github/workflows/ci.yml` parses locally with four jobs:
`build-and-test`, `sanitizers`, `minimal-deps`, `appimage`. The workflow adds
`INSTRUCTIONS-SCROLL`/`AUDIO-SCROLL` assertions, `check-audio-device-enum`, and
an AppImage build + packaged check + artifact upload.

Remote execution is **NOT TESTED**: no push or workflow dispatch was performed.
It must not be reported as PASS.

## 12. Documentation Consistency

- `README.md` points to the bug register and the publication-readiness audit.
- `reports/AUDIO_SETTINGS_SCROLL_FIX.md` links to `BUG_STATUS_REGISTER.md`.
- Register source references all resolve.
- Historical status text was not rewritten.
- Finding DOC-01 (presentation only): before Phase 2, the README WIP status
  reference was a plain code span, not a clickable relative link. Phase 2
  replaces it with the exact requested linked form; no historical report is
  altered. Post-integration `./native/app/bounce_vertical_slice --check`:
  rc=0, stderr 0 byte, 143 PASS, `README-SHOTS refs=14 images=14` PASS.
- No conflicting final AppImage hash was found in current documents.
- The 142→143 PASS progression is explained by the added audio-scroll verifier.

## 13. Build/Test Evidence

Latest measured evidence, with no relevant source change after it:

| Check | Result |
|---|---|
| `make -C native/app` | rc=0, stderr 0 byte |
| `make -C native/app check` | rc=0, stderr 0 byte, **143 PASS** |
| `AUDIO-SCROLL` | `device_window=yes bottom_clear=yes thumb_moves=yes negative_control=yes PASS` |
| `README-SHOTS` | refs=14 images=14, PASS |
| Direct `--check` | rc=0, stderr 0 byte, 143 PASS |
| 13 standalone `check-*` targets | all rc=0; `check-audio-runtime` has 141 B known ALSA host warnings |
| ASan+UBSan (current source, isolated copy) | rc=0, stderr 0 byte, 143 PASS |
| TSan `check-audio-player` (isolated copy) | rc=0, stderr 0 byte, PASS |
| Persistence CLI/env precedence and atomic failure | PASS in `PERSISTENCE_AUDIT_AND_FIX.md` |
| Concurrency stress, record-3, instance lock, SIGKILL | PASS in `RELEASE_BLOCKERS_FIX.md` |
| X11 gameplay/save/Continue and audio fallback | PASS in `RELEASE_CANDIDATE_VALIDATION.md` §12 addendum |
| Hidden Pulse/dbus namespace simulation | PASS; not a physical-host test |
| Packaged AppImage `--check` | rc=0, stderr 0 byte, 143 PASS |

## 14. Residual Risks

1. Physical Pulse-free / older-glibc host behavior is unmeasured.
2. Remote CI has not executed, so local YAML validity is not proof of a green
   GitHub run.
3. `flock(2)` protects cooperating Bounce processes only.
4. Audibility is owner-confirmed but not reproducible inside the automated
   harness.
5. Cosmetic/structural deviations (G6/G9/G10/G12/G14) remain by decision; they
   are not hidden or counted as PASS.

## 15. Release Checklist

| ID | Item | Current Status | Evidence | Remaining Action |
|---|---|---|---|---|
| AUD-01 | Git state preserved, no history change | PASS | HEAD unchanged; 0 staged; 8 pre-existing modified; 18 untracked | None |
| AUD-02 | No source/save/artifact deleted by audit | PASS | Read-only checks; only README + this report added/changed | None |
| BLD-01 | Strict C11 build | PASS | rc=0, stderr 0, `-Werror -pedantic` | None |
| BLD-02 | `make check` current gate | PASS | rc=0, stderr 0, 143 PASS | None |
| BLD-03 | Direct `--check` | PASS | rc=0, stderr 0, 143 PASS | None |
| BLD-04 | 13 standalone verifiers | PASS | all rc=0; known ALSA warnings allowed | None |
| BLD-05 | ASan+UBSan current source | PASS | isolated copy, rc=0, stderr 0, 143 PASS | None |
| BLD-06 | TSan audio player | PASS | isolated copy, rc=0, stderr 0 | None |
| REG-01 | Bug register completeness | PASS | full read; source refs resolve | None |
| REG-02 | Historical reports preserved | PASS | no historical file rewritten | None |
| REG-03 | RC-21/FIX-22 owner confirmation recorded | PASS | register Critical row; old BLOCKED text intact | None |
| PERS-01 | Save isolation / precedence | PASS | `PERSISTENCE_AUDIT_AND_FIX.md` 7–11 | None |
| PERS-02 | Test/caller environment no leak | PASS | scoped restore, cache invalidation, depth bound | None |
| PERS-03 | Atomic write failure path | PASS | item 13; old hash preserved, no temp left | None |
| PERS-04 | Two writers × 300 | PASS | 300/0 and 300/0 | None |
| PERS-05 | Concurrent reads 600 | PASS | 0 absent, 0 mixed | None |
| PERS-06 | Record-3 concurrent writers | PASS | 300/0 and 300/0 | None |
| PERS-07 | Second instance refused | PASS | harness rc `-2`, real game rc=1 | None |
| PERS-08 | SIGKILL lock release | PASS | lock reacquired; live ticks resumed | None |
| PERS-09 | Interrupted write atomicity | PASS | old hash preserved; next write cleans temp | None |
| PERS-10 | Save format unchanged | PASS | 40-byte records + optional record 3 | None |
| PERS-11 | 0600 permission documented | PASS | `RELEASE_BLOCKERS_FIX.md` §6/§14 | None |
| PERS-12 | Advisory lock scope | PASS | limitation documented, cooperating-process-only | None |
| PERS-13 | Real player save usage | NOT TESTED | intentionally never targeted | Keep using throwaway fixtures |
| APP-01 | Final AppImage present | PASS | size 7,177,408, mode 0755 | None |
| APP-02 | SHA-256 prefix `5c1e62d5` | PASS | exact hash verified | None |
| APP-03 | AppImage newer than sources | PASS | mtime comparison | None |
| APP-04 | Dependency closure in AppDir | PASS | `not found=0` | None |
| APP-05 | Payload hygiene | PASS | 53 files, no save/log/core/temp/test | None |
| APP-06 | AppRun forwarding / `--save=DIR` | PASS | `"$@"` forwarding | None |
| APP-07 | glibc/loader host-provided | ACCEPTED DEVIATION | intentional design | Document on older-glibc hosts |
| APP-08 | Packaged `--check` | PASS | rc=0, stderr 0, 143 PASS | None |
| FIX-16 | Physical Pulse-free host | NOT TESTED | namespace simulation only | Test on real host without PulseAudio |
| FIX-16b | Older-glibc host | NOT TESTED | host-provided glibc/loader | Test on older distro if required |
| AUD-01A | Owner audio confirmation | PASS | register records 2026-11-29 owner report | None |
| AUD-01B | Harness Level C listening | NOT TESTED | harness cannot listen | No owner repeat requested |
| AUD-02A | Audio UI device-picker collision | PASS | `AUDIO-SCROLL` verifier + regenerated screenshot | None |
| AUD-02B | Scrollbar/volume track overlap | PASS | x=121 lane; pixel verifier | None |
| AUD-02C | `Text file busy` rebuild | PASS | temp output then install after process exit | None |
| G01 | G1/G3/G4/G5/G7/G8/G11/G13-base/G13-slope | PASS | audit report + slope ticket RESOLVED | None |
| G06 | G6 unlock count | ACCEPTED DEVIATION | owner decision | None if accepted |
| G09 | G9 dirty tile/E-buffer/border | ACCEPTED DEVIATION | output-equivalent | None if accepted |
| G10 | G10 device fonts | ACCEPTED DEVIATION | cosmetic, large effort | Optional future work |
| G12 | G12 timer stop | ACCEPTED DEVIATION | documented same-frame deviation | None if accepted |
| G14 | G14 RMS debug rows | ACCEPTED DEVIATION | low impact | None if accepted |
| BL-01 | BL historical items | PASS | resolved/cancelled in BASE-001 notes | None |
| CI-01 | Local YAML validity / four jobs | PASS | parsed locally | None |
| CI-02 | Remote GitHub Actions execution | NOT TESTED | no push/dispatch | Push and inspect a real run when authorized |
| DOC-01 | README/register link consistency | PASS | validated after Phase 2 | None |
| DOC-02 | README relative link validation | PASS | 23 relative targets resolve; 0 missing | None |

Status counts: **PASS 39, FAIL 0, NOT TESTED 5, BLOCKED 0, ACCEPTED DEVIATION 6**.
Accepted deviations are reported separately and are not included in PASS.

## 16. Final Recommendation

Release as **CONDITIONALLY READY** under these conditions:

1. Deploy the verified `5c1e62d5…` AppImage and keep glibc/loader as host
   dependencies; older-glibc hosts are unsupported until tested.
2. Treat FIX-16 as an open verification task, not a closed blocker by
   simulation.
3. Push and run the four-job CI workflow when authorized; until then remote CI
   is `NOT TESTED`.
4. Keep the advisory-lock and per-save-root single-instance limits in user-facing
   notes.
5. Preserve the WIP warning: technical readiness does not mean the reconstruction
   is complete.

No source code, save format, AppImage, Git history or user artifact was changed
by this audit. The only files added/changed are this report and the Phase 2
README documentation integration.
