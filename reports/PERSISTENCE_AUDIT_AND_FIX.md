# Persistence audit and fix — save isolation for public release

Date: 2026-11-29. Scope: `native/app/persistence.c`, `native/app/persistence.h`,
`native/app/vertical_slice.c`. No commit, no push. No audio, gameplay, UI,
renderer or format changes. No user save was written, read for modification, or
deleted by this work; all manual runs used throwaway `/tmp/opencode/...` roots.

## 1. Root cause (confirmed, not asserted)

`bounce_persistence_path()` resolves the store once and caches it. The suite's
run-wide isolation set only `XDG_DATA_HOME`, but `resolve_path()` gives
`BOUNCE_SAVE_DIR` precedence — and `--save=DIR` sets that variable before the
suite starts. So with `--save=DIR`, every verifier kept using the caller's
directory while believing it had a private one. Record 3 left by one verifier
leaked into the next: normal run with `--save=DIR` produced
`R2-CONTINUE absent=no ... FAIL` and `continue entry wiring verification failed`.
This was reproduced at the pre-change baseline and reproduced again in a
temporary negative-control copy (see §4, item 12). `--check` passed only because
its own private root happened to be the first resolver input.

Contributing findings: ~81 `setenv`/`unsetenv` call sites across 16 functions;
`verify_save_directory_precedence()` unset `BOUNCE_SAVE_DIR` without restoring
it; `bounce_persistence_verify()` also isolated via `XDG_DATA_HOME` alone;
`write_container()` truncated `records.bin` in place, so a failed write could
destroy the previous save.

## 2. Fix

1. **Explicit test-only root stack** (`persistence.c/.h`): nested push/pop of a
   private root that outranks `BOUNCE_SAVE_DIR`, `XDG_DATA_HOME` and `HOME`;
   every push/pop invalidates the cached path. Bounded depth 8; overflow fails
   loudly. Not exposed as a CLI or gameplay setting.
2. **Scoped verifier isolation** (`vertical_slice.c`): one scope captures
   `BOUNCE_SAVE_DIR` and `XDG_DATA_HOME` **by value**, publishes the private
   root through both variables plus the explicit stack, and restores both on
   leave. All 13 store-touching verifiers and the screenshot path now use it;
   ad-hoc `XDG_DATA_HOME` save/restore blocks were removed.
3. **Game handoff is externally checked**: `main()` captures the caller's save
   directory after `--save` is applied, leaves the suite scope before the game,
   and asserts from outside the scope that both variables, the explicit root
   and the scope depth are clean. `cleanup:` drains any leaked scope.
4. **Self-test and precedence verifier** now restore `BOUNCE_SAVE_DIR` as well
   as `XDG_DATA_HOME`; the persistence self-test also pushes an explicit root.
5. **Atomic writes**: `write_container()` writes `<root>/bounce/records.bin.tmp`,
   flushes, `fsync`s, closes and `rename`s over the store. Failure removes the
   temp file and leaves the previous store byte-identical. On-disk format is
   unchanged (still `BNCPRST1` version 2).
6. **New regression** `verify_persistence_isolation()`: populated caller root →
   two sequential empty private roots, asserting record absence, the cached path
   following each scope, exact env restoration and zero leaked scopes. The
   existing STORE-GUARD was strengthened to assert both variables and the
   explicit root during the suite.

## 3. Validation matrix

| # | Item | Status | Evidence |
|---|------|--------|----------|
| 1 | Normal build | PASS | `make -C native/app` rc=0, 0 warnings/errors |
| 2 | Full suite | PASS | `make -C native/app check` rc=0, stderr=0 bytes, 142 `PASS` lines |
| 3 | Direct `--check` | PASS | rc=0, stderr=0, 142 PASS |
| 4 | 13 standalone verifiers | PASS | `check-rtpl`, all 11 `check-audio-*`, `check-audio-device-enum` rc=0 |
| 5 | `check-audio-runtime` stderr | PASS | rc=0; 141 bytes are pre-existing ALSA "cannot get card index for 99" environment warnings, unrelated to persistence |
| 6 | ASan + UBSan | PASS | instrumented build rc=0; `--check` rc=0, stderr=0, 142 PASS, leak detection on |
| 7 | `--save=DIR` fresh path | PASS | probe written at `DIR/bounce/records.bin`; second `--save-path` preserved bytes |
| 8 | `BOUNCE_SAVE_DIR` over XDG | PASS | resolved to env root |
| 9 | `--save=DIR` over env | PASS | resolved to flag root |
| 10 | XDG fallback / HOME fallback | PASS | resolved to XDG root; with both unset, to `$HOME/.local/share/bounce/records.bin` |
| 11 | `--check --save=DIR` with planted store | PASS | rc=0, stderr=0, `R2-CONTINUE`/`PERSIST-ISOLATION`/`STORE-GUARD` PASS; store SHA-256 unchanged; zero `.tmp` leftovers |
| 12 | Original defect reproduction | PASS | negative-control copy with old XDG-only isolation: normal `--save=DIR` run gives `R2-CONTINUE absent=no ... FAIL`; `--check` also fails STORE-GUARD. Fixed tree passes both |
| 13 | Atomic write failure path | PASS | blocked `.tmp` → rc=1, previous store hash unchanged, no temp left; after unblock rc=0 and inode changed |
| 14 | Save/load across restart | PASS | in-process `verify_save_and_continue_across_restart()` inside the 142 PASS suite; `--save-plant` + `--save-path` preserve known store |
| 15 | AppImage build | PASS | rebuilt from current ALSA+Pulse-enabled binary, 2,229,440 bytes, gitignored `dist/` |
| 16 | AppImage distribution smoke | PASS | `--save-path` honours flag; `--check --save=DIR` rc=0, stderr=0, 142 PASS, store byte-identical |
| 17 | Interactive X11 key-driven continue/quit on a real display | NOT TESTED | no display/session available here; covered in-process by the restart verifier |
| 18 | AppImage on a clean host without dev libraries | NOT TESTED | built and run on this host only |
| 19 | Concurrent multi-process writers | NOT TESTED | rename is atomic but no lock exists; out of scope |
| 20 | ALSA hardware audibility / audio settings | BLOCKED | separate audio task; needs owner hardware verification; untouched here |
| 21 | Real player save on this machine | NOT TESTED | deliberately never targeted; all isolation assertions use temporary roots |

## 4. Residual risk

The test-root stack is in-process only; it cannot protect a verifier that
forks a child without passing the flag — the helpers set both variables, so a
child inherits the private root. Scope depth is bounded at 8 and the game handoff
asserts an empty stack before any player write. No persistence format migration
was needed, so no compatibility risk was introduced.

Recommendation: merge the source changes under `Resolve persistence isolation`
after owner review; regenerate screenshots only if UI changes (none here).
