# Native build bug audit — 2026-11-28

Method: manual review of `native/`, ASan+UBSan build of the `--check` suite
(`-fsanitize=address,undefined -fsanitize-recover=address`), and `clang-tidy`
bugprone/analyzer checks on `audio_event.c`, `persistence.c`, `locale.c`.
The normal binary was rebuilt afterwards; `make -C native/app check` is green
(rc=0, empty stderr). No source was modified by this audit.

Severity: **CRITICAL** = easy to trigger gameplay failure or memory corruption;
**HIGH** = undefined behavior or data loss; **MED** = broken affordance /
reliability; **LOW** = edge case, harness-only, or cosmetic.

## CRITICAL

### C1 — Focus loss then New Game hard-exits the process (PROVEN)
`vertical_slice.c:28790-28836` keeps `level`/`runtime` alive and only arms
`live_session_resume`; only the Continue route consumes that flag
(`:9434-9444`). New Game reaches `bounce_game_load_level_entry()`, which
refuses to load while `game->runtime != NULL` (`game.c:542`); the frame loop
converts the `-1` into `failed = 1` and breaks (`:39618-39628`).
Trigger: alt-tab during play → menu → New Game → pick a level.
Fix: on any non-Continue exit from MENU while `live_session_resume` is set,
call `app_end_canonical_gameplay(app)` and clear the flag first.

### C2 — Out-of-bounds read decoding a malformed Record 3 snapshot (PROVEN)
`persistence.c:307-377` reads counts and then loops over tile deltas and thorn
records, but checks `size == expected` only **after** the loops (`:374-375`).
A crafted v2 record declaring the 79-byte prefix with large legal counts reads
past its payload; with a large earlier directory entry it can cross the
1 MiB static buffer boundary. ASan crash / garbage resume state.
Fix: after each count, compute `needed = 79 + 5*tile_count + 8*thorn_count`
and reject before entering the loops.

## HIGH

### H1 — C11 data race on `volume` (PROVEN by code; TSan-reported)
`audio_player.c:92,348-360,554-566` / `audio_player.h:171-177`: gameplay calls
`set_volume()` from the main thread while the audio worker reads
`player->volume` unlocked on every render. The "atomic on every supported
platform" comment is not a C11 guarantee; formally UB.
Fix: `_Atomic unsigned int volume` with relaxed ops, or take `player->mutex`.

### H2 — Volume record 6 is erased by ordinary writes (PROVEN, two variants)
- `persistence.c:1099-1102` — `save_t9_enabled()` passes `have_volume=false`;
  toggling numeric keypad drops record 6 (callers `vertical_slice.c:2652,29755`).
- `persistence.c:1387,1452,1514` — `have_volume = load_volume()==0 && volume!=0`
  treats a legal volume **0** as absent; later Exit/reset/score writes drop it.
Impact: next launch restores 100. Existing `VOLUME-ZERO` check only covers
save/load, not a subsequent unrelated write.
Fix: always load and pass `have_volume=true` (loader supplies the 100 default).

### H3 — Global audio sink can be detached by another owner (PROVEN)
`audio_event.c:24-48`, `audio_player.c:507-527`: `detach_sink()` unconditionally
calls `set_sink(NULL,NULL)`, so destroying one player clears a second player's
(or any other consumer's) sink; audio dies silently. ASan also exposed the
related dangling-context case below (M1).
Fix: clear only if the installed `(sink, context)` pair belongs to this player,
or refuse a second attach.

## MED

### M1 — Stack-use-after-return in the self-test harness (PROVEN, ASan)
`vertical_slice.c:31710-31720` `god_audio_log_sink()` writes through a context
pointer into the frame of `verify_god_mode_cheat_activation()`. The sink is
installed at `:31877` but cleared only `if (sink_was_installed)` at `:32084-32085`,
so when no sink existed before, it survives the function's return and later
cheat verifiers write into dead stack memory. ASan: 8 errors, 2 sites; normal
build silently invokes UB and can corrupt neighbouring locals or a later
verifier's assertions.
Fix: always clear the sink; restore the previous sink/context if one existed.

### M2 — DRAIN neither drains nor honours timeout 0 (PROVEN)
`audio_player.c:681-697,705-707`; `audio_player.h:132`: with
`drain_timeout_ms == 0` the DRAIN branch is skipped entirely, but the worker
still processes the whole queue and `pthread_join()` waits unbounded. Also
`backend.drain()` is never called in production (only check binaries), so
buffered sound is discarded at `close()` despite "a sound in flight is allowed
to finish". Fix: treat DRAIN+0 as DISCARD; after join call `backend.drain()`
with a bounded wait if the backend needs one.

### M3 — `q` during gameplay loses the resume snapshot (PROVEN)
`vertical_slice.c:29759-29775` writes theme/T9/volume but no Record 3; the
cleanup path (`:39656-39682`) writes none. Window-close (`:30122-30128`) and
Escape (`:29875-29883`) do capture+write.
Fix: call `app_capture_resume_snapshot()` + `app_write_resume_snapshot()` in
the `q` branch before `running = 0`.

### M4 — Menu Exit after focus loss writes a stale snapshot (PROVEN)
`vertical_slice.c:29734-29735` writes `app->resume_record3` verbatim, while
`app_apply_focus_lost()` deliberately captures nothing (`:28808-28811`).
Impact: focus out → Exit discards the live session; no Continue next launch.
Fix: if a live level/runtime exists, capture from `GAMEPLAY` before writing.

### M5 — Numpad 5 SELECT is inert (PROVEN)
`input_state.c:250-255` sets `confirm_start` from `KP_CONFIRM` and documents it
as MENU SELECT, but `app_ui_input_from_source()` (`vertical_slice.c:16127-16138`)
omits that case, so both consumers (`:29339,29400`) map it to `OTHER`.
Fix: add `case BOUNCE_INPUT_SOURCE_KP_CONFIRM: return BOUNCE_UI_INPUT_SELECT;`.

## LOW

- **M6 — NumLock-on keypad digits never reached cheat input (RESOLVED)**:
  `XLookupKeysym(&event.xkey, 0)` ignores the event state and returns the
  keypad's navigation keysym (`KP_End KP_1` on this server), so the existing
  `XK_KP_7/8/9` and `XK_KP_1/3` cheat aliases were unreachable from a physical
  numpad while the top row worked. `x11_process_events()` now promotes the base
  keysym to index 1 only when the event carries the dynamically discovered
  `XK_Num_Lock` modifier; the level-skip consumer aliases `XK_KP_1/3` by keysym
  without touching `input.numeric[]`. Cheat keysyms are admitted at the consumer
  whether T9 is on or off -- T9 gates keypad CONTROL, not the raw-key cheats --
  while movement, confirm and level selection stay top-row/T9-only.
  `NUMLOCK-KEYMAP` and the G5 keypad-alias regressions (level 1/3 and GodMode
  7/8/9, both T9 states) fail when either half is mutated away.
- **L1 — WM close message can be spoofed (RESOLVED)**: only `data.l[0]` was
  checked, so any X client could send a one-field `ClientMessage` and force the
  `destroyApp`-equivalent save+quit. `x11_create()` now interns `WM_PROTOCOLS`
  into `wm_protocols_atom`, and `x11_dispatch_event()` requires both that
  `message_type` and `data.l[0] == WM_DELETE_WINDOW` before committing. The
  `X11-DISPATCH` verifier plants distinct non-zero fixture atoms and adds a
  `spoof_ignored` case: same atom in `data.l[0]`, wrong `message_type`, no store
  write and no exit. A mutation that restores the old one-field gate makes
  `--check` fail (`spoof_ignored=no`, `store=7 running=0`).
- **L2 — Leak on failed level verification (RESOLVED)**: a dimension mismatch
  `goto done` skipped `bounce_runtime_level_tiles_destroy()`. The tiles pointer
  is now initialised to NULL, cleared after the successful destroy, and
  released at the single `done:` label, so every exit path frees it.
- **L3 — Test fixture leak (RESOLVED)**: `verify_numeric_keypad()` now calls
  `bounce_game_shutdown()` after its final `dispatch_fixture_gameplay()`, so the
  level, its runtime tiles and the copied path are released. An ASan+UBSan
  `--check` build now exits 0 with empty stderr; the former 2,838-byte / 5-block
  leak is gone.
- **L4 — Lock-free assertion can compile out (RESOLVED)**: the `_Static_assert`
  is unconditional. C11 always defines `ATOMIC_INT_LOCK_FREE`; the old `#if`
  silently skipped the check when the macro was absent or zero, which is the
  case the assertion was meant to reject.
- **L5 — Ignored pthread/clock errors (RESOLVED)**: `clock_gettime()` was
  already checked by the M2 deadline helper (a failed read turns DRAIN into
  DISCARD instead of waiting on an uninitialised deadline). All pthread lock,
  unlock, signal, broadcast, wait, timedwait, init, destroy, create and join
  calls now go through `BOUNCE_PTHREAD`, which reports the operation and code
  to stderr on failure and returns it to any caller that can recover. Normal
  runs stay silent; a ThreadSanitizer `audio_player_check` exits 0 with empty
  stderr.
- **L6 — Auto-repeat filter can swallow a real double-tap (RESOLVED)**: the
  predicate used `serial == || time ==`, so a genuine second press within one
  X11 millisecond tick was discarded as a repeat. When both sides have a
  non-zero serial the serial alone decides; the timestamp remains a fallback
  only for events with no serial. `AUTOREPEAT FILTER case=E` drives a real
  same-millisecond double-tap and expects two presses; a mutation restoring
  the old OR predicate fails with `accepted_presses=1`.
- **L7 — `q`/EXIT inconsistent on Settings/About/forms (RESOLVED)**: XK_q was
  an `else if` after the generic UI block, whose state list includes Settings,
  About and the form screens. Those screens consumed the EXIT input first and
  only returned to MENU without setting `pending_action`, so the quitter never
  ran and q did nothing there. The quit branch now runs before every
  state-specific input branch, so `q` commits the settings and record 3 and
  exits from any screen, while a non-quit key on those screens is unchanged.
  `X11-DISPATCH` drives both native-extension screens through the real flow
  entry points (`l7_settings_quit`, `l7_about_quit`) plus a non-quit negative
  control (`l7_other_key`); a mutation that restores the old state-dependent
  behaviour makes `--check` fail with both quit flags `no`.
- **L8 — Signed overflow from crafted resume coordinates (RESOLVED)**: the
  Record 3 decoder accepts the full int32 range, but the settle walk adds a
  small offset to the restored world position, so a crafted INT32_MAX/MIN
  coordinate was C signed overflow (Java wraps). `app_resume_restore_payload()`
  now clamps both coordinates to ±65536, far outside any real level; ordinary
  saves are unchanged. `RESUME-CLAMP` drives the production restore seam with
  crafted extremes and a normal pair; a mutation removing the clamp fails with
  `crafted=no`, `x=2147483647 y=-2147483648`.
- **L9 — Audio test weaknesses (RESOLVED)**: the ALSA availability probe now
  negotiates the same S16_LE / 44100 Hz / mono format as `init()` before
  closing the handle, so "available" means "usable by the renderer"; the ALSA
  lifecycle check no longer emits POP through a real sink while claiming no
  sound (event delivery stays covered by the Null-backend cases); and the
  bounded-FIFO assertion now compares pending events to the production
  capacity constant (+1 for the worker's single in-flight slot) instead of
  restating `x == y + (x - y)`. Evidence quality, not gameplay.
- **L10 — clang-tidy noise triaged (CLOSED, no code change)**: 27 insecure-API
  warnings (`fprintf`, `memset`, `snprintf`), 9 bounded multiplication warnings
  (record count ≤ `BOUNCE_PERSISTENCE_RECORD3_MAX_TILE_DELTAS`) and the
  `locale.c` "garbage value" warning are false positives. In particular
  `strncmp(normalized, "en", 2u) == 0` can only return 0 when two characters
  matched, so `normalized[2]` is inside the NUL-terminated string. No new
  production bug came from static analysis.

## Recommended fix order

1. C1, C2 (gameplay crash, memory safety).
2. H1, H2, H3 (UB, persistent data loss, silent audio loss).
3. M1–M5 (self-test correctness, shutdown semantics, resume affordances).
4. LOW items as cleanup; L6/L8 now have reproducer regressions in `--check`.

Regression gate after each change: `make -C native/app check` (rc=0, empty
stderr) plus an ASan/UBSan run for anything touching memory or save data.

## Resolution status (after this audit)

- **C1, C2** — fixed in `5d44954` with the focus-loss/New Game and malformed
  Record 3 regressions.
- **H1** — `audio_player.c` now holds `volume` in a C11 `_Atomic unsigned int`;
  the worker uses a relaxed load and the setter a relaxed store.
  `check-audio-player` includes a concurrent-set stress case and passes under
  ThreadSanitizer with no data race.
- **H2** — a private presence-aware volume reader replaces the `volume != 0`
  proxy in all six container writers, including the one that never read record
  6 at all. The new VOLUME-ZERO check drives all six writers: each fails on the
  old code and passes on the fixed code.
- **H3 / M1** — `audio_event.c` exposes exact `(sink, context)` ownership probes;
  a player detaches only its own sink, and the GodMode harness restores the
  prior sink pair instead of leaving a dead stack context installed. ASan shows
  no `stack-use-after-return` after this change.
- **H4 (owner request, not in the original list)** — `--audio-backend=auto|alsa|null`
  is parsed strictly and wired to `BounceAudioPlayerConfig.backend`. No probing
  and no implicit Null fallback were added; usage and README document it.
- **M2** — `bounce_audio_player_destroy()` now treats DRAIN+0 as DISCARD, uses a
  checked `clock_gettime()` deadline, and calls `backend.drain()` exactly once
  after the join and before close, for DRAIN only. `destroy_with_stats()` exposes
  the final counters; `check-audio-player` asserts discard, drain call and drain
  error counts for all three shutdown configurations.
- **M3 / M4** — all three process-exit edges (XK_q, menu Exit, window close)
  capture before writing through `app_capture_snapshot_for_exit()`. That helper
  derives b1 from GAMEPLAY when `live_session_resume` marks a session retained
  by hideNotify, and otherwise leaves the sticky record untouched. The new
  `M3/M4/M5` check plants a stale record after the live values so both old
  paths would fail it.
- **M5** — `app_ui_input_from_source()` maps `BOUNCE_INPUT_SOURCE_KP_CONFIRM`
  (numpad 5) to SELECT, joining the producer in `input_state.c` to the menu's
  consumer. The same check asserts both ends.
- **M6** — NumLock keysym promotion and the keysym-only level-skip alias are
  covered by `NUMLOCK-KEYMAP` and `G5-LEVELKEYS keypad-alias=yes
  keypad-godmode=yes` (T9 off and on in both); the mutation controls make
  `make -C native/app check` fail. The broken pointer to a never-committed
  `reverse/KEYPAD-GODMODE-ALIAS-AUDIT.md` was replaced with the tracked M6
  rationale and commit IDs.
- **R7 (publication re-audit hardening)** — `app_apply_reset_to_default()`
  now writes `BOUNCE_AUDIO_VOLUME_DEFAULT` to record 6 beside theme/T9/language.
  The generic settings-key commit already writes it on the keyboard and pointer
  Confirm routes, so this makes the invariant local to the reset operation
  regardless of input route. `RESET-TO-DEFAULT` primes volume 25 and now asserts
  both the stored record and the value after a relaunch.
- All items from the original list are now resolved or closed as noise:
  C1/C2, H1–H3, M1–M5 and L1–L10. A fresh ASan+UBSan `--check` build is clean
  (rc=0, empty stderr), as is a ThreadSanitizer `audio_player_check` run.
  Audibility is still NOT PROVEN without an openable ALSA device.

## Owner follow-up: vendor-aware device recommendation

New native-only module `audio_device_recommend.c/.h`. It ranks playback streams
from `/proc/asound/cardN/pcmMp/info` and reads an optional PCI/USB vendor from
`/sys/class/sound/cardN/device/vendor`. Analogue/headphone/speaker/USB streams
rank above HDMI/DisplayPort/S/PDIF; loopback/virtual are rejected; known audio
silicon vendors add a small bonus. `app_resolve_audio_device()` applies it only
when no `--audio-device` was given and the backend is not Null. An explicit name
is copied verbatim, a failed scan leaves `NULL` (ALSA `default`), and a failed
open never triggers a second-device retry or a Null downgrade. Two regressions
cover the policy (`check-audio-device-recommend`, synthetic proc/sysfs) and the
production decision (`VENDOR-AUDIO-DEVICE`, inside `--check` with a fixture where
HDMI has the lower card number). No source in `src/main/java/` or `reverse/` is
implied: this is a Linux convenience, not a recovered Java rule.

### Owner follow-up: PipeWire routing

Diagnosis of "no sound" on this host: the game wrote PCM to ALSA `plughw:2,0`,
but Brave plays into PipeWire sink `#59` (`...hdmi-stereo`) and SoundPush records
`#59.monitor`. Direct ALSA output never reaches that monitor. The owner chose a
PipeWire backend over changing the mixer or adding a loopback. New optional
`audio_backend_pulse.{h,c}` uses `libpulse-simple` against the Pulse-compatible
PipeWire server, selected by `--audio-backend=pipewire`; no ALSA name is supplied
to it, no fallback or Null downgrade exists, and a build without the library
reports the backend unavailable. `check-audio-backend-pulse` covers construction
and error edges without writing a sample. This is an owner-authorized dependency
addition, not a Java-parity claim.

Owner follow-up: the 0–100 Audio slider now mirrors to the PipeWire sink-input
slider. The backend skips software gain only when that mirror succeeded, so a
failed server update cannot defeat volume 0. A short-lived Pulse context finds
only this process's `Nokia Bounce Linux` / `game audio` stream (PID-matched),
retries the LIST briefly because `pa_simple_new()` publishes the sink input
asynchronously, and never touches Brave's stream. BACK out of the Audio page
explicitly persists the displayed volume; `bounce_persistence_save_volume()`
preserves records 1/2/3/4/5/7, so Continue and New Game progress are unchanged
(verified with a record-compare probe: records12_equal=1, record3_equal=1).
