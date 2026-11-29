# Bug status register — Nokia Bounce Linux

Date: 2026-11-29. This consolidates findings from the release validation,
persistence audit, Java-parity audit and the recent audio-settings UI repair.
**Severity labels are assigned here for triage only**; the source reports use
PASS / FAIL / BLOCKED / NOT TESTED / RESOLVED / DEVIATES. Status text below does
not overwrite any source report. No commit or push was performed.

Sources:

- `reports/RELEASE_CANDIDATE_VALIDATION.md` — RC-01…RC-21 matrix + §12 addendum
- `reports/RELEASE_BLOCKERS_FIX.md` — FIX-01…FIX-22 matrix
- `reports/PERSISTENCE_AUDIT_AND_FIX.md` — items 1…21
- `audit/java-source-parity/audit-report.md` — G1…G14 gaps and BL backlog notes
- `audit/java-source-parity/G13-slope-rendering.md` — separate slope/rotation ticket
- `reports/AUDIO_SETTINGS_SCROLL_FIX.md` — AUDIO-UI-01/02 and BUILD-UI-01

## 1. Critical

| ID | Finding | Status | Evidence / note |
|---|---|---|---|
| PERSIST-12 | Original save isolation defect: `--save=DIR` was not honoured, so tests could target the player store | **FIXED** | `PERSISTENCE_AUDIT_AND_FIX.md` item 12: negative-control copy fails, fixed tree passes `R2-CONTINUE` / `STORE-GUARD` |
| RC-15 / FIX-15 | AppImage was not self-contained: PulseAudio/dbus resolved from the host; hidden Pulse libs gave rc=127 | **FIXED** | `build_appimage.sh` bundles the discovered closure; hidden Pulse and hidden dbus hosts now rc=0 (`FIX-15 PASS`) |
| RC-17 / FIX-18 | Concurrent writers lost updates: 300×2 writes produced 101/155 and 105/108 failures | **FIXED** | `flock(2)` + `mkstemp()` + stale-temp sweep; 0/0 failures, 600 reads with 0 absent / 0 mixed (`FIX-18`, `FIX-19` PASS) |
| RC-21 / FIX-22 | Human-confirmed audibility was BLOCKED because the harness cannot listen | **Owner-confirmed resolved; formal doc status stale** | Owner reported sound on both tested cases on 2026-11-29, volume independent of the Brave audio path, and output-device routing present. The harness still reports Level C NOT PROVEN because no listening occurred there; the original reports still print BLOCKED. Code was not changed. |

Residual Critical verification gap: **FIX-16 / persistence item 18** — a
physically Pulse-free machine was never available. Only a namespace host with
zero-length Pulse/dbus stubs was tested. This is a test-coverage gap, not a
known runtime failure.

## 2. High

| ID | Finding | Status | Evidence / note |
|---|---|---|---|
| G1 | `K==1` live-session Continue absent | **RESOLVED** | `0901030`; `K==1 Continue` verifier |
| G4 | No locale autodetect / language never persisted | **RESOLVED** | detect + persist, record 7, `LANG-DETECT/PERSIST/BOOT` |
| G7 | Mouse-slider volume edits and quit/close paths did not commit record 6 | **RESOLVED** | `f895aaf`; all commit edges fixed, output-device selection untouched now |
| G13 (BASE-001) | Escape-from-PAUSE stale runtime / `input.pause` case | **RESOLVED** | PAUSE joins session-end release block; `input.pause` inert by design (native-only `P` edge) |
| G8 | Big-ball settle-walk side effects not reproduced | **RESOLVED** | STEP 38-S runtime walks, including constructor sub-item |
| G3 | Post-ball front-tile hoop rim missing | **RESOLVED** | `1ccd833`; `draw_hoop_rims_over_ball` |
| AUDIO-UI-01 | Settings → Audio OUTPUT DEVICE highlight overlapped the bottom hint (y=106..119 vs hint y=115) | **FIXED in this task** | derived 3-row window + shared scrollbar; `AUDIO-SCROLL` verifier PASS |
| PERSIST-17 | Interactive X11 continue/quit had no display in the original persistence pass | **No longer open** | RC-09…RC-12 later PASS under Xvfb: startup, gameplay, save-on-quit, Continue after restart |

## 3. Medium

| ID | Finding | Status | Evidence / note |
|---|---|---|---|
| G5 | Cheat keys `1`/`3` were af-gated, unlike Java's unconditional reload request | **RESOLVED** | `G5-LEVELKEYS` verifies request-only without af and warp with af |
| G11 | HUD dirty flag `y` either absent or caused a blank/flickering band | **RESOLVED** | state-only model; render is pixel-identical with flag true/false |
| G13-slope | Rotated slope/hoop sprites looked inverted | **RESOLVED 2026-11-29** | `ROTATE_90`/`ROTATE_270` direction corrected; `visual_verify_rotation_corners()` guards 14/11/7/13 masks. Separate ticket from BASE-001 G13 — do not conflate |
| AUDIO-UI-02 | Reusing Theme scrollbar x=118 masked the last two pixels of the volume track | **FIXED in this task** | Audio scrollbar moved to x=121; pixel verifier scans x=121..122 |
| BUILD-UI-01 | AppImage rebuild failed with `Text file busy` while the previous image was running | **FIXED in this task** | built to a temporary output, installed after the process exited; no process killed, script unchanged |
| FIX-16 | Physically Pulse-free host not tested | **OPEN — verification only** | simulated negative host passed; real-machine check remains outstanding |

## 4. Low / accepted / deliberately not worked

| ID | Finding | Status | Why it is not worked |
|---|---|---|---|
| G6 | Fresh-install unlock count 2 vs Java 0 | **DEVIATES — accepted** | owner decision 2026-10-23: keep 2 unlocked levels |
| G9 | Dirty-tile incremental repaint, E-buffer staging, out-of-level BRICK border | **NOT IMPLEMENTED — deliberate** | output-equivalent to full redraw; do not “fix” per standing decision |
| G10 | Placeholder 5×7 fonts instead of device font glyphs | **OPEN — cosmetic** | layout/anchors match; glyph shapes differ; large effort, no gameplay effect |
| G12 | Timer stop deferred to tick end | **DEVIATES — documented** | same-frame equivalent; accepted deviation |
| G14 | Hidden “Read RMS” / “Write RMS” debug rows | **NOT IMPLEMENTED — low impact** | debug-only Java rows; no native feature loss |
| BL-001…BL-011 | Historical backlog items | **Resolved or cancelled** | score wiring, max-lives, pickup sound, volume 0–100, pause, GodMode all resolved; BL-005 FPS cancelled (correct — Java never had it); BL-004 invincibility was LKT Pro mod-only, native GodMode matches BASE-001 |
| RC-16 / FIX-17 | AppImage payload hygiene | **PASS, not a bug** | no saves/logs/cores/temp/tests or hardcoded user paths |
| PERSIST-21 | Real player save never targeted | **Intentional, not a defect** | all manual runs use throwaway `--save=DIR`; `--check` uses a private store |
| CI remote run | Updated workflow not yet pushed/triggered | **PENDING ACTION, not a bug** | `.github/workflows/ci.yml` is valid locally; no commit/push was requested or performed |

## 5. Explicit list — what remains unworked

1. **FIX-16 / persistence item 18** — real Pulse-free host test. Simulated only.
2. **G10** — device-font glyph fidelity (cosmetic, large effort).
3. **G9** — dirty-tile/E-buffer/BRICK border; deliberately not implemented because output-equivalent.
4. **G12** — synchronous timer stop; documented same-frame deviation.
5. **G14** — hidden RMS debug rows; low impact, not implemented.
6. **G6** — fresh-install unlock count; accepted deviation, kept at 2 by owner decision.
7. **Documentation status of RC-21/FIX-22** — owner confirmed audibility, but the original reports still print BLOCKED; this register records the confirmation without rewriting those reports.
8. **Remote CI execution** — workflow updated locally; pushing and triggering GitHub Actions is still pending.

Everything marked FIXED / RESOLVED above is already covered by the strict build,
`make check`, standalone verifiers, sanitizer jobs or the AppImage packaged
check. `reports/AUDIO_SETTINGS_SCROLL_FIX.md` records the latest full validation
run and final AppImage hash.
