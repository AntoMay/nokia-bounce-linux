# Release candidate validation — Nokia Bounce Linux

Date: 2026-11-29. Scope: validate the completed persistence fix for release
candidate readiness. This is a validation report only: **no source, save format,
gameplay, renderer or audio architecture changes were made, and no commit, push,
reset, clean, stash or rebase was performed.** All manual runs used dedicated
`/tmp/opencode/...` roots; the player save was never targeted.

## 1. Executive summary

The gameplay, persistence and regression picture is strong: the strict build
and all 16 in-repo test targets pass, sanitizer runs are clean, and real X11
interaction verified gameplay, save-on-quit and Continue-after-restart. An
AppImage launches and runs in an isolated namespace host.

Two release-blocking defects were found: the AppImage is **not self-contained**
(it depends on host PulseAudio libraries), and **simultaneous writers can lose
updates** (fixed temp filename, no lock). Human-confirmed audibility remains
BLOCKED. Decision: **NOT READY** (see §10).

## 2. Baseline and provenance

- HEAD `d79be45264c47c3a8b16e4bcaff97dd5f711abce` — `Audio: guard enumerator helper without optional backends`.
- Pre-existing worktree state preserved: modified `native/app/persistence.c`,
  `native/app/persistence.h`, `native/app/vertical_slice.c`; untracked `reports/`.
  Generated `*_check` binaries created by the regression run were removed; final
  `git status --short` matches the baseline exactly.
- Diff: `persistence.c` +134/-29, `persistence.h` +13/-0, `vertical_slice.c` +395/-218.
- Binary `native/app/bounce_vertical_slice` SHA-256 `41ae405f…29945`, 1,215,648 B,
  12:20:08; AppImage `dist/Bounce-x86_64.AppImage` SHA-256 `a0b9837c…673b9`,
  2,229,440 B, 12:20:56. All three source files predate both artifacts.
- Toolchain/deps: `cc` (Debian 14.2.0-19) 14.2.0; X11 1.8.12, libpng 1.6.48,
  ALSA 1.2.14, libpulse-simple 17.0, XTest 1.2.5. Strict flags:
  `-O0 -g -std=c11 -Wall -Wextra -Werror -pedantic`, X11/libpng/pthread/libm,
  optional ALSA/Pulse auto-detected.
- Prior report: `reports/PERSISTENCE_AUDIT_AND_FIX.md` (16 PASS / 0 FAIL /
  4 NOT TESTED / 1 BLOCKED). Its path-isolation and atomic-write evidence is
  carried forward here; BASE-001 remains the parity source of truth.

## 3. X11 runtime (real keyboard input)

Xvfb `:99` at 1024×768×24 plus `xdotool` key events into a 128×128 viewable
window titled `Nokia Bounce - Level 001 vertical slice`.

- Launch: window mapped, `--live-status` ticked at ~1 Hz, stderr contained only
  the audio device recommendation `plughw:2,0`.
- Gameplay: menu navigation, `Return`, directional hold and `space` reached a
  running game (tick counters increasing, player position changing). `q` exited
  cleanly and wrote `bounce/records.bin` with `record3 present=yes b1=1 level=1
  lives=3`.
- Continue: relaunch against the same save, `Return` at the menu entered gameplay
  (ticks 14→64, player `(30,78)`→`(93,78)`), then `q` re-saved the snapshot.
- Early runs with ambiguous focus/menu state were re-run with direct window key
  events; the successful evidence above is from the corrected runs.
- Game runs with `--audio-device=plughw:2,0` and an invalid name both stayed alive
  for 4 s with empty stderr (timeout 124 is the expected harness stop).

## 4. AppImage / clean-host

- Isolated `bwrap` run (`--clearenv`, private HOME/tmp/save, user/PID/IPC/UTS/net
  namespaces): `--save-path` rc=0 and resolved to the private save directory;
  the interactive AppImage reached menu, settings and gameplay states with ticks
  18/31 and player movement. No host desktop session was assumed.
- Payload: 37 files, no `records.bin`, logs, cores, `__pycache__`, `.tmp` or test
  binaries. `AppRun` and the game binary are mode 775; no `/home/antomay` paths;
  only `/tmp/bounce-*` diagnostic strings.
- **Self-containment FAIL**: bundled libs are X11, xcb, Xau, Xdmcp, libpng16,
  libasound and zlib only. `ldd` resolves `libpulse-simple.so.0`, `libpulse.so.0`,
  `libpulsecommon` and libdbus from the host. Hiding the host PulseAudio files in
  the namespace made launch fail with rc=127:
  `error while loading shared libraries: /lib/.../libpulse-simple.so.0: file too short`.
  A truly Pulse-free host was simulated, not physically available.

## 5. Concurrency

- Two writers × 300 saves against one root: `writer-a failures=101`,
  `writer-b failures=155`; repeat run 105/108. Reader: 600 reads, `absent=0`,
  `mixed=0`, no torn or invented record. Final store contains one writer's
  complete values. The atomic rename prevents corruption but **not lost updates**;
  `<root>/bounce/records.bin.tmp` is a fixed path and there is no lock.
- Interrupted write (400 ms `rename()` delay via `LD_PRELOAD`, SIGKILL while
  `.tmp` existed): previous store hash unchanged, one leftover `.tmp`, next write
  succeeded and removed it. Old save survives a crash; stale temp recovery works.

## 6. Audio hardware

- `aplay -D plughw:2,0` accepted an 8,820-byte 1 kHz PCM tone (rc=0): real ALSA
  PCM submission is possible on the vendor-recommended device. `default`,
  `plughw:0,3` and `plughw:1,0` were not openable in this session (known ALSA
  environment warnings, 141 bytes stderr in `check-audio-runtime`).
- `check-audio-runtime` (default, silent) correctly reports Level A/B NOT PROVEN
  for its hardcoded `default`/`plughw:0,3` and Level C NOT PROVEN unconditionally.
- Human-confirmed audibility: **BLOCKED** — no listening occurred and cannot be
  simulated. Owner verification on real hardware is required.

## 7. Build, tests and regressions

`make -C native/app` rc=0, stderr=0. `make -C native/app check` and direct
`./native/app/bounce_vertical_slice --check`: both rc=0, stderr=0, 142 PASS;
`check ok: assets=23 levels=11 flow=verified ...`. All 13 extra targets passed
(rc=0): `check-rtpl`, `check-audio-event`, `check-audio-synth`,
`check-audio-backend`, `check-audio-backend-alsa`, `check-audio-backend-pulse`,
`check-audio-player`, `check-audio-player-alsa`, `check-audio-lifecycle`,
`check-audio-runtime`, `check-audio-device-config`,
`check-audio-device-recommend`, `check-audio-device-enum`. Keyword `FAIL`
matches were negative-control descriptions (“no failures”), not failures.
ASan+UBSan persistence harness build and writer/reader/dump runs: all rc=0,
stderr=0. README gallery: 14 refs / 14 images (README-SHOTS gate passed).

## 8. Dependency and packaging audit

The AppImage bundles X11/libpng/ALSA/zlib but not PulseAudio/dbus; this is the
RC-15 blocker. No new frameworks were introduced. Save mode is `664` under
umask `0002` — inherited, not hardened to `0600`; noted as a residual risk, not
a format change. Persistence remains 40-byte records plus the optional record 3
snapshot; no format edits in this validation.

## 9. Source changes

None in this validation. The only worktree changes are the pre-existing
persistence fix files listed in §2, unchanged from the baseline diff stat.

## 10. Risks and decision

- **RC-15 FAIL**: AppImage not self-contained on Pulse-free hosts.
- **RC-17 FAIL**: concurrent writers lose updates; no lock/single-instance guard.
- **RC-21 BLOCKED**: audibility needs owner hardware confirmation.
- Residual: `664` save mode; crash leaves a stale `.tmp` until next write;
  clean-host test was namespace-simulated, not a physically separate machine.
- **Decision: NOT READY.** Required before re-validation: bundle the PulseAudio
  (and dependent dbus) libraries in `build_appimage.sh` or ship a Pulse-free
  AppImage build; add an instance lock or define and document a single-instance
  constraint; owner verifies audible sound on real hardware. After those fixes,
  re-run §3–§7 and flip the decision to READY FOR RELEASE CANDIDATE.

## 11. 21-item validation matrix

| ID | Area | Status | Evidence |
|----|------|--------|----------|
| RC-01 | Baseline / change isolation | PASS | HEAD `d79be45`; baseline diff preserved; no commit/push; workspace restored after verifier cleanup |
| RC-02 | Strict C11 build | PASS | `make -C native/app` rc=0, stderr=0, `-Werror -pedantic` |
| RC-03 | `make check` | PASS | rc=0, stderr=0, 142 PASS, `check ok: assets=23 levels=11` |
| RC-04 | Direct `--check` | PASS | rc=0, stderr=0, 142 PASS from repo root |
| RC-05 | 13 standalone verifiers | PASS | all rc=0; only known 141 B ALSA warnings in `check-audio-runtime` |
| RC-06 | ASan/UBSan regression | PASS | harness build + writer/reader/dump rc=0, stderr=0 |
| RC-07 | Persistence fix intact | PASS | 3-file diff unchanged; atomic write and test-root stack present |
| RC-08 | Save precedence/isolation | PASS | prior report CLI > env > XDG > HOME matrix; `--check` private store |
| RC-09 | X11 startup/window | PASS | Xvfb `:99`, 128×128 viewable window, correct title, ~1 Hz live ticks |
| RC-10 | X11 gameplay/keyboard | PASS | menu→gameplay, tick counters and player position advance, `q` exits |
| RC-11 | X11 save-on-quit | PASS | `records.bin` + `record3 present=yes b1=1 level=1 lives=3` |
| RC-12 | X11 Continue after restart | PASS | relaunch + `Return` resumed gameplay; ticks 14→64, player moved |
| RC-13 | X11 audio fallback | PASS | good and invalid `--audio-device` runs: 4 s, no stderr, no crash |
| RC-14 | AppImage isolated-host launch | PASS | bwrap `--clearenv`, private HOME/tmp/save; probe rc=0; interactive ticks observed |
| RC-15 | AppImage self-contained deps | **FAIL** | PulseAudio/libdbus resolved from host; hidden pulse libs → rc=127 |
| RC-16 | AppImage payload hygiene | PASS | 37 files, no saves/logs/cores/temp/tests, no hardcoded user paths |
| RC-17 | Concurrent writers | **FAIL** | 300×2 writes: 101/155 and 105/108 failures; lost updates |
| RC-18 | Interrupted write atomicity | PASS | SIGKILL during rename delay: previous hash unchanged; recovery removes tmp |
| RC-19 | Reader torn-record safety | PASS | 600 reads during two writers: 0 absent, 0 mixed |
| RC-20 | Hardware PCM submission | PASS | `aplay -D plughw:2,0` tone rc=0; recommended device openable |
| RC-21 | Human-confirmed audibility | **BLOCKED** | no listening; Level C NOT PROVEN; owner hardware check required |

## 12. Post-fix revalidation (2026-11-29) — ADDENDUM, history above unchanged
Sections 1–11 and the RC-01–RC-21 matrix above are the original validation
record and are retained verbatim. RC-15 and RC-17 were subsequently fixed and
revalidated in `reports/RELEASE_BLOCKERS_FIX.md` (FIX-01–FIX-22, 20 PASS /
0 FAIL / 1 NOT TESTED / 1 BLOCKED):
- **RC-15 is now PASS**: `build_appimage.sh` bundles the verified PulseAudio,
  dbus, sndfile/codec, systemd, asyncns, cap and X11-xcb closure; hidden host
  Pulse and hidden host dbus runs both rc=0 (previously rc=127).
- **RC-17 is now PASS**: `flock(2)` serializes every writer's whole
  read-modify-write, `mkstemp()` gives unique staging files, stale temps are
  swept under the lock, and a live game holds a single-instance lock rejected
  with rc=1 on a second same-root launch. Two writers × 300 saves: 0/0
  failures; readers: 600 reads, 0 mixed.
- All prior PASS checks were re-run and still pass, including 142 `make check`
  assertions, 13 standalone verifiers, ASan/UBSan, X11 gameplay/save/Continue,
  audio fallback, ALSA PCM submission and isolated AppImage launch.
- **RC-21 remains BLOCKED**: no human listening occurred; owner verification on
  real hardware is still required. One non-functional gap remains NOT TESTED:
  a physically Pulse-free target machine (the negative host was namespace-
  simulated).
- Decision superseded by the addendum: **CONDITIONALLY READY** for release
  candidate, pending only the owner's audibility check. This does not claim
  PUBLIC RELEASE READY.
