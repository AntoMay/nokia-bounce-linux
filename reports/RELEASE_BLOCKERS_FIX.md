# Release blocker fixes — Nokia Bounce Linux

Date: 2026-11-29. Scope: close RC-15 (AppImage dependency closure) and RC-17
(concurrent persistence writers) from `reports/RELEASE_CANDIDATE_VALIDATION.md`
without changing the save format, gameplay, renderer, audio engine or test
setup. This is a fix-and-revalidation report. **No commit, push, reset, clean,
stash or rebase was performed.** Every manual run used a private
`/tmp/opencode/rc-fix/...` root; the player save was never targeted.

## 1. Executive summary

Both public release blockers are closed. RC-15's cause was an incomplete
library set in `build_appimage.sh`; RC-17's cause was a fixed temporary filename
plus no inter-process lock around a read-modify-write store update. The fixes
bundle the verified PulseAudio/dbus runtime closure and serialize every writer
with `flock(2)`, using unique `mkstemp()` staging files. A live game now holds a
single-instance lock on its save root; a second instance is refused instead of
silently overwriting progress.

All prior PASS validations were re-run and still pass: strict build, 142-check
suite, 13 standalone verifiers, ASan/UBSan, X11 gameplay/save/Continue, audio
fallback and PCM submission, and isolated AppImage launch. No new framework was
introduced. RC-21 human-confirmed audibility remains BLOCKED, so the decision
is **CONDITIONALLY READY** — see §15.

## 2. Scope, baseline and provenance

- HEAD `d79be45264c47c3a8b16e4bcaff97dd5f711abce` — unchanged.
- Pre-existing worktree state was preserved. The prior persistence fix
  (`persistence.c`, `persistence.h`, `vertical_slice.c`) was not redone or
  rewritten; the RC fixes were layered on top. No source was discarded.
- Changed files in this task: `native/app/persistence.c`,
  `native/app/persistence.h`, `native/app/vertical_slice.c`,
  `native/app/tools/build_appimage.sh`, plus rebuilt
  `dist/Bounce-x86_64.AppImage`. Report files are under `reports/`.
- Toolchain: `cc` (Debian 14.2.0-19), `-O0 -g -std=c11 -Wall -Wextra -Werror
  -pedantic`; X11 1.8.12, libpng 1.6.48, ALSA 1.2.14, libpulse-simple 17.0,
  PulseAudio 17.0. Strict C11 is preserved; no SDL2 or delta-time emulation.
- Final artifacts: `native/app/bounce_vertical_slice` SHA-256
  `c94a60eb…d32` (1,215,648+ B), AppImage SHA-256 `3265ad86…b4c`
  (7,177,408 B). Both postdate all source changes.

## 3. Root cause of RC-15 — AppImage dependency closure

The game's `DT_NEEDED` includes `libpulse-simple.so.0` and `libpulse.so.0`
(optional PulseAudio backend, linked at build time). `build_appimage.sh` bundled
only `libX11.so.6`, `libxcb.so.1`, `libXau.so.6`, `libXdmcp.so.6`,
`libpng16.so.16`, `libasound.so.2` and `libz.so.1`. The loader therefore
resolved the Pulse chain from the host. On a host without PulseAudio the
AppImage exited 127; hiding host Pulse libraries reproduced
`libpulse-simple.so.0: file too short`. The prior AppImage was not
self-contained even though it ran on the build host.

## 4. Root cause of RC-17 — lost updates under concurrent writers

`write_file_atomic()` staged into a fixed `<store>/bounce/records.bin.tmp` and
renamed it over the store. `rename()` is atomic for readers, but every public
writer performs a read-modify-write of the *whole* container to preserve the
other records. Two writers could read the same old container, stage their own
complete copy and both rename; the last rename won and the first writer's
update disappeared. Two-process stress produced 101/155 and 105/108 write
failures. The fixed temp name also allowed two processes to truncate each
other's staging file.

## 5. Fix A — AppImage runtime dependency closure

`native/app/tools/build_appimage.sh` now:

- discovers the installed `libpulsecommon-*.so` from `ldd` output rather than
  hard-coding a version that rots on distro upgrades;
- bundles the exact verified closure (23 libraries): Pulse simple/core/common,
  dbus-1, sndfile and FLAC/vorbis/vorbisenc/opus/ogg/mpg123/mp3lame,
  systemd, asyncns, cap, X11-xcb, plus the pre-existing X11/png/ALSA/zlib set;
- fails the build if `LD_LIBRARY_PATH=AppDir/usr/lib ldd <binary>` still reports
  `not found`, so an incomplete closure cannot ship.

`libc.so.6`, `libm.so.6` and the ELF loader remain host-provided by design. The
AppRun still sets `LD_LIBRARY_PATH` to the bundled `usr/lib` and forwards `"$@"`.

## 6. Fix B — serialized persistence writes

`native/app/persistence.c` / `.h`:

- added `transaction_lock()` / `transaction_unlock()` built on `flock(2)` on
  `<root>/bounce/records.bin.lock`. Every public writer
  (`save_t9_enabled`, `save_volume`, `save_language`, `save_output_device`,
  `save_theme_index`, `save_record3`, `delete_record3`,
  `save_records_12_preserving_record3`, and `save` via delegation) holds the
  lock across its *entire* read-modify-write, not just the rename. The depth
  counter makes nested public calls re-entrant; `EINTR` is retried.
- changed staging to `mkstemp()` (`records.bin.tmp.XXXXXX`, mode 0600) so two
  processes can never collide on a temp name.
- added `remove_stale_temporaries()` to sweep `<basename>.tmp.XXXXXX` files
  under the lock before staging, restoring the prior "next write cleans up a
  crash leftover" behaviour.
- added `bounce_persistence_instance_lock()` / `..._unlock()` with a documented
  contract in `persistence.h`: one live game per save root, `-2` on contention,
  `-1` on path/permission error, kernel release on process death. No PID file
  and no stale-lock reaper are needed.

The on-disk format is unchanged (40-byte records plus optional record 3). The
`.lock` sidecar is advisory metadata, not a record. A side effect of `mkstemp()`
is that `records.bin` mode is now 0600 rather than the previous 0664 — a
permission hardening, not a format change.

## 7. Fix C — single-instance game guard

`native/app/vertical_slice.c` acquires the instance lock after the self-test
private-store scope has been restored and immediately before the live game
opens the player's store. On contention the game writes
`another Bounce instance is already using this save directory` to stderr and
exits 1. `cleanup:` calls `bounce_persistence_instance_unlock()` on every normal
exit path. Two processes using *different* `--save` roots remain independent by
design.

## 8. Dependency and packaging audit

Bundled library set verified with `readelf -d` and `ldd`: `libpulse-simple.so.0`,
`libpulse.so.0`, `libpulsecommon-17.0.so`, `libdbus-1.so.3`, `libsndfile.so.1`,
`libFLAC.so.14`, `libvorbis.so.0`, `libvorbisenc.so.2`, `libopus.so.0`,
`libogg.so.0`, `libmpg123.so.0`, `libmp3lame.so.0`, `libsystemd.so.0`,
`libasyncns.so.0`, `libcap.so.2`, `libX11-xcb.so.1`, `libX11.so.6`,
`libxcb.so.1`, `libXau.so.6`, `libXdmcp.so.6`, `libpng16.so.16`,
`libasound.so.2`, `libz.so.1`. No SDL2, no new framework, no wholesale copy of
`/usr/lib`. Payload: 53 files, 23 libraries; no saves, logs, cores, temp files
or test binaries. No user path appears in AppRun, desktop or metainfo files;
the only `/home/antomay` string is compile-time DWARF source path in the ELF
(non-runtime).

## 9. AppImage isolation validation

`bwrap` with `--clearenv`, private HOME/tmp/save and user/PID/IPC/UTS/net
namespaces, `APPIMAGE_EXTRACT_AND_RUN=1`:

- normal host: `--save-path` rc=0, resolved to the private root, stderr empty;
- host PulseAudio files replaced by zero-length stubs: rc=0 (prior rc=127);
- host `libdbus-1.so.3` replaced by a zero-length stub: rc=0;
- interactive run reached the live loop with 53 `LIVE` lines; stderr held only
  the known ALSA recommendation and the `plughw:2,0` confmisc warning.

A physically separate Pulse-free machine was not available; the negative host
was simulated by namespace binding (see FIX-16).

## 10. Concurrency stress methodology

A private C11 harness (`/tmp/opencode/rc-fix/harness.c`, compiled against the
modified `persistence.c` with `-Wall -Wextra -Werror -pedantic`) ran independent
processes against one private save root:

1. two writers × 300 `bounce_persistence_save()` calls with distinct complete
   records (A=111/1111, B=222/2222), plus one reader doing 600 loads;
2. seeded reader started before a writer, 600 reads;
3. two concurrent `bounce_persistence_save_record3()` writers (read-modify-write
   of record 3 while records 1/2 are preserved), 300 writes each;
4. three repeated two-writer rounds;
5. ASan+UBSan build of the same harness (writer, reader, dump);
6. instance-lock holder/contender/SIGKILL/reacquire across same and different
   roots;
7. real game processes under Xvfb for same-root refusal and crash recovery;
8. `LD_PRELOAD` 600 ms `rename()` delay, SIGKILL while a temp existed, then a
   normal write to check recovery and temp cleanup.

## 11. Concurrency stress results

- Two writers: `writer-a writes=300 failures=0`, `writer-b writes=300
  failures=0` (previously 101/155 and 105/108). Reader: `reads=600 absent=0
  mixed=0`, zero mixed-record stderr lines. Final store holds one writer's
  complete values. Leftover temps: 0.
- Seeded reader: `reads=600 absent=0 mixed=0`; writer 300/0 failures.
- Concurrent record-3 writers: 300/0 and 300/0 failures; final container has
  one complete snapshot (`score=2222`) with records 1/2 intact.
- Repeated rounds: rc 0/0, 0/0, 0/0; each final record was one complete A or B.
- ASan+UBSan: build rc=0, writer/reader/dump rc=0 with empty stderr.
- Lock: second contender received rc `-2` (cleaned up as harness rc=1) with no
  live lines; different root rc=0; after SIGKILL of the holder a new lock was
  acquired rc=0 and the game resumed live ticks.
- Real games: second same-root launch exited 1 with the documented message;
  after SIGKILL of the holder the next launch reached 5 `LIVE` lines.

## 12. Interrupted write atomicity

With the delayed-`rename()` shim, the temp file became visible and the process
was SIGKILLed. The store hash before and after was identical
(`aacf976a…4911`), so the previous save survived. One stale temp remained,
exactly as before; the next normal write succeeded (300/0), changed the store
hash and left **zero** stale temps. This preserves the prior RC-18 guarantee
while keeping unique temp names.

## 13. Regression gate

- `make -C native/app`: rc=0, stderr=0.
- `make -C native/app check`: rc=0, stderr=0, **142 PASS**;
  `check ok: assets=23 levels=11 flow=verified ui_shell=verified …`.
- Direct `./native/app/bounce_vertical_slice --check`: rc=0, stderr=0, 142 PASS.
- All 13 standalone verifiers rc=0 (`check-rtpl`, 12 audio targets). Only the
  known 141-byte ALSA warning in `check-audio-runtime` remains; it is not an
  error.
- Xvfb `:99`, 128×128 window titled `Nokia Bounce - Level 001 vertical slice`:
  title→menu (`Return`, state=12)→gameplay (`space`, state=2), ticks 46→96 and
  player `(30,77)`→`(151,78)` after a `Right` hold; `q` exited rc=0 and wrote
  `records.bin` with `record3 present=yes b1=1 level=1 score=500 lives=3`.
  Relaunch: one `Return` resumed gameplay at the saved `(151,78)`, ticks 21→71.
- `--audio-device=plughw:2,0` and an invalid device both stayed alive 14 s with
  8 `LIVE` lines and empty stderr. `aplay -D plughw:2,0` accepted the 1 kHz
  PCM tone (rc=0).

## 14. Residual risks

- **RC-21 (BLOCKED)**: no human listening occurred; audibility on real hardware
  is still unproven and must be confirmed by the owner.
- **NOT TESTED**: no physically Pulse-free target machine; dependency closure
  was verified against zero-length host stubs in a namespace. glibc and the
  loader are intentionally host-provided, so an older-glibc target remains
  outside this test.
- `flock(2)` is advisory: it serializes cooperating Bounce processes, not
  arbitrary external tools.
- Single-instance is per save root; two instances with different `--save`
  roots are deliberately allowed.
- Save mode is now 0600 (hardened); the lock sidecar is 0664 under umask 0002.
- Compile-time DWARF paths in the game ELF are cosmetic and non-runtime.

## 15. Release decision and validation matrix

Decision: **CONDITIONALLY READY**. RC-15 and RC-17 are fixed and all
regressions pass. Public release should wait only on the owner's real-hardware
audibility check (RC-21/FIX-22); no code change is required for that check.

| ID | Area | Status | Evidence |
|----|------|--------|----------|
| FIX-01 | Baseline / change isolation | PASS | HEAD `d79be45`; pre-existing diff preserved; no commit/push/reset/clean/stash; private save roots only |
| FIX-02 | Strict C11 build | PASS | `make -C native/app` rc=0, stderr=0, `-Werror -pedantic` |
| FIX-03 | `make check` | PASS | rc=0, stderr=0, 142 PASS, `check ok: assets=23 levels=11 …` |
| FIX-04 | Direct `--check` | PASS | rc=0, stderr=0, 142 PASS from repo root |
| FIX-05 | 13 standalone verifiers | PASS | all rc=0; known 141 B ALSA warning only |
| FIX-06 | ASan/UBSan regression | PASS | harness build + writer/reader/dump rc=0, stderr=0 |
| FIX-07 | Prior persistence fix intact | PASS | test-root stack, atomic write and format unchanged; no rewrite of prior work |
| FIX-08 | Save precedence/isolation | PASS | in-suite `verify_save_directory_precedence` and `verify_persistence_isolation` PASS; manual runs use `--save=DIR` |
| FIX-09 | X11 startup/window | PASS | Xvfb `:99`, 128×128 viewable window, correct title, live ticks |
| FIX-10 | X11 gameplay/keyboard | PASS | `Return`→`space`→state=2, ticks 46→96, player moved |
| FIX-11 | X11 save-on-quit | PASS | `q` rc=0, `record3 present=yes b1=1 level=1 score=500 lives=3` |
| FIX-12 | X11 Continue after restart | PASS | relaunch + one `Return` resumed at `(151,78)`, ticks 21→71 |
| FIX-13 | X11 audio fallback | PASS | good and invalid `--audio-device` runs: 14 s alive, 8 LIVE lines, empty stderr |
| FIX-14 | AppImage isolated-host launch | PASS | bwrap `--clearenv`, private HOME/tmp/save; probe rc=0; interactive 53 LIVE lines |
| FIX-15 | AppImage self-contained deps | PASS | hidden Pulse and hidden dbus hosts both rc=0 (prior hidden-Pulse rc=127) |
| FIX-16 | Physically Pulse-free host | NOT TESTED | no separate machine; negative host simulated by namespace stubs |
| FIX-17 | AppImage payload hygiene | PASS | 53 files, 23 libs; no saves/logs/cores/temp/tests; no user path in AppRun/config |
| FIX-18 | Concurrent writers (300×2) | PASS | 0/0 failures (prior 101/155); readers 600 reads, 0 absent, 0 mixed |
| FIX-19 | Reader torn-record safety | PASS | seeded and concurrent readers: `mixed=0`, no invented records |
| FIX-20 | Single-instance / crash release | PASS | contender rc `-2` with message; different root allowed; SIGKILL release verified in harness and real game |
| FIX-21 | Interrupted-write atomicity | PASS | store hash unchanged after SIGKILL; next write removed stale temp |
| FIX-22 | Human-confirmed audibility | BLOCKED | no listening; owner hardware verification required; PCM submission rc=0 is Level A/B only |

Counts: **20 PASS, 0 FAIL, 1 NOT TESTED, 1 BLOCKED** (22 items).
