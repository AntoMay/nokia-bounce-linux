# AGENTS.md — Nokia Bounce Linux context-mode routing rules (MANDATORY)

You have context-mode MCP tools available. These rules are NOT optional — they protect the context window from flooding. This repo has 142 tracked files, but `native/app/vertical_slice.c` alone is ~39,700 lines / 1.7 MB, there are 10 standalone `*_check.c` binaries, and `audit/` holds dense status reports; one unrouted `cat`, `grep` or build log can dump tens of KB into context and waste the session.

## BLOCKED commands — do NOT attempt these

### curl / wget — BLOCKED
Any shell command containing `curl` or `wget` is intercepted. Do NOT retry.
Use instead:
- `ctx_index({url, source})` — fetch + index a web page
- `ctx_execute({language: "javascript", code: "const r = await fetch(...)"})` — HTTP in sandbox

### Inline HTTP — BLOCKED
Shell commands containing `fetch('http`, `requests.get(`, `requests.post(`, `http.get(`, `http.request(` are intercepted. Do NOT retry with shell.
Use instead: `ctx_execute({language, code})` — only stdout enters context.

### Direct web fetching — BLOCKED
Do NOT use direct URL fetching tools (`webfetch`/`websearch`) for research here.
Use instead: `ctx_index({url, source})` then `ctx_search({queries})`. Raw HTML never enters context. Record external sources in `reverse/EXTERNAL-SOURCES-REGISTRY.md` according to its evidence hierarchy; external material never overrides BASE-001 (see guardrails).

### Raw bulk dumps — BLOCKED in plain shell
Do not `cat`/`head`/`tail` whole files under `audit/`, `native/app/`, `native/app/tools/` or `README.md` to "analyze" — especially `vertical_slice.c`, `persistence.c`, `ui_shell.c`, `game.c` or `gen_script_font.py`. Use `ctx_execute` with the `file` parameter and print only the summary.

## REDIRECTED tools — use sandbox equivalents

### Shell (>20 lines output)
Shell is ONLY for short-output commands: `git`, `ls`, `mkdir`, `rm`, `mv`, `cp`, `chmod`, `find <small>`, and quick status checks.
For everything else use:
- `ctx_batch({commands, queries})` — run several commands and search their combined output in ONE call
- `ctx_execute({language: "shell", code: "..."})` — sandbox, only stdout enters context

Never run `make -C native/app check`, `make -C native/app check-*`, the Python tools in `native/app/tools/` or `build_appimage.sh` in raw shell. Wrap them in `ctx_batch`/`ctx_execute` and print only pass/fail counts and errors. `make check` emits ~190 lines on success; its contract is rc=0 **and empty stderr**.

### File reading (for analysis)
If you are reading a file to **edit** it → read directly (edit needs content in context).
If you are reading to **analyze, explore or summarize** → `ctx_execute({file: path, language, code})`. Only your printed summary enters context.

### grep / search (large results)
Use `ctx_execute({language: "shell", code: "grep ..."})` and print a summary; do not return raw match lists to chat.

## Nokia Bounce Linux-specific guardrails

1. **Source of truth**: `README.md` for building/running; `audit/java-source-parity/audit-report.md` (BASE-001) for Java↔native parity/status; `reverse/EXTERNAL-SOURCES-REGISTRY.md` for provenance and evidence ranking; `audit/lkt-pro-parity/BL-005-cancellation-report.md` for BL-005's current state (`BL-005-fps-report.md` is superseded/historical). Everything else under `audit/lkt-pro-parity/` is a dated snapshot; LKT Pro is NOT an active parity target. Do not treat old reports as current state.
2. **Production vs reference**: `native/` is the shipping implementation. `src/main/java/com/nokia/mid/appl/boun/` is recovered, JD-Core decompiled Java ME — partly obfuscated, not compiled, run or shipped. `gradlew build` is pointless (no MIDlet/Nokia API wrappers). Never "fix" decompiler names or treat the Java tree as authored source or original Nokia source. `reverse/`, `audit/`, `*_check.c` and `tools/` are reference/tests, not game code.
3. **Build and test gate**: from repo root, `make -C native/app` builds `native/app/bounce_vertical_slice`, `make -C native/app check` runs the in-process `--check` suite, `make -C native/app run` runs the game. The binary resolves level/asset paths relative to the repo root — always run it from there. After any production change, run `make -C native/app check` (rc=0, empty stderr). `make check` does **NOT** run the `check-rtpl`, `check-audio-*`, `check-audio-lifecycle`, `check-audio-runtime` or `check-audio-device-config` targets, nor the Python tools — run those explicitly when touching those areas.
4. **No new frameworks**: strict C11 with `-Wall -Wextra -Werror -pedantic`; deps are `pkg-config` x11 + libpng, pthread, libm, optional ALSA auto-detected. There is no SDL2 and no delta-time emulation: 128×128 logical surface (plus a separate 156×96 E-buffer) and a fixed ~40 ms / 25 Hz tick.
5. **Screenshots are generated**: `screenshots/*.png` come from `./native/app/bounce_vertical_slice --screenshots=DIR` at 128×128. Edit the render path, not the PNG. `README-SHOTS` inside `make check` fails if the README gallery and `screenshots/` drift apart (14 refs / 14 images in the current tree); regenerate the gallery when UI changes.
6. **Generated/derived artifacts**: `native/app/script_font.c` is generated by `native/app/tools/gen_script_font.py` (Pillow + Noto Sans CJK/Thai fonts) — edit the generator, not the glyph table. `bounce_vertical_slice` is gitignored, but the `*_check` binaries are not: do not commit stray binaries, `dist/`, or `__pycache__/`. `native/app/tools/` is the real tools dir; README's `extract_locales.py`/`requirements.txt` do not exist.
7. **Gap bookkeeping**: resolved/closed G1 (live Continue), G2 (single-stage splash), G3 (post-ball hoop), G4 (locale detect + persisted choice), G5 (`1`/`3` reload), G6 (owner accepted 2 unlocks), G7 (volume commits), G8 (settle-walk side effects), G11 (HUD dirty flag modelled as state). Standing deviations: G9 dirty-tile/E-buffer/BRICK border is deliberately NOT implemented (output-equivalent) — do not "fix" it; G10 5×7 placeholder fonts and G12 tick-end timer stop are cosmetic/documented; G13 in `audit-report.md` is the PARTIAL Escape-from-pause / unconsumed `input.pause` issue; G14 hidden RMS rows not implemented. `audit/java-source-parity/G13-slope-rendering.md` is a SEPARATE OPEN cosmetic slope-tile ticket (IDs 30–37; collision/physics are correct) — never conflate the two G13s. Commit messages follow `Resolve G#`/`Audit: ...`.
8. **Evidence hierarchy is law**: BASE-001 (with decompiler caveat) > EXT-001 secondary/cross-source > EXT-002 behavioral/visual > EXT-003 implementation-only > EXT-004 knowledge-only. EXT-005 is REF/AUDIT cross-evidence only, never primary provenance. External sources never override BASE-001; record conflicts instead of auto-resolving them. Knowledge-only sources cannot support behavior/value claims. Code informed by external sources must say so in comments. Registry entries are append-only. Native-only extensions are DIFFERENT, not gaps.
9. **BL ID collision**: `implementation-backlog.md` uses BL-004 = invincibility and BL-006 = volume, while `BL-004-volume-report.md` reuses "BL-004" for volume. LKT invincibility is mod-only; native GodMode matches Java. Current volume is 0–100 software gain in record 6 with all commit edges fixed by G7 — audibility is NOT proven without ALSA hardware. BL-005 FPS was cancelled in full (`e24f2ae`): no UI, input, state, pacing or verifiers; 25 Hz is unchanged. Do not reintroduce FPS settings; record 7 is the UI language setting (G4), not FPS.
10. **EXT-005 L8 unseal is DONE**: four row-7 cells at columns 91/97/102/108 are cleared in memory at both game-load seams before the runtime copy; on-disk level data and direct parse probes stay pristine; non-156×36 levels reject; persistence is untouched. Do not "fix" the level file to match.
11. **Save isolation**: `records.bin` resolution is `--save=DIR` > `BOUNCE_SAVE_DIR` > `XDG_DATA_HOME` > `$HOME/.local/share/bounce/`. Use a throwaway `--save=/tmp/...` for any manual run. `--save-path` only writes a probe when no store exists; `--save-plant` force-overwrites. `--check` already uses a private `/tmp/bounce-checkrun-*` store — never point tests at the player's real save.
12. **Diagnostics**: `NBB_DEBUG=0|1|2|3` writes to stderr, changes no gameplay state, is read once at startup and ignored by `--check`; level 3 emits ~25 lines/s, keep it opt-in. Other flags: `--assets`, `--audio-device=NAME` (no probing/fallback), diagnostics (`--camera-diagnostic`, `--vertical-diagnostic`, `--natural-camera-diagnostic`, `--render-trace`, `--live-status`), optional `[level-path]`.
13. **Stale line numbers**: BASE-001 references were written at `ec8717d`; LKT snapshots are from 2026-10-11; current HEAD is `4195cbb`. Verify against live source before citing a line number. The registry's "Last updated 2026-10-03" and its hierarchy diagram predate EXT-005. Past "score/boost bar missing" native comments were already corrected — do not re-report them.

## Tool selection hierarchy

1. **GATHER**: `ctx_batch({commands, queries})` — primary tool; one call replaces 30+ individual calls.
2. **FOLLOW-UP**: `ctx_search({queries: ["q1", "q2", ...]})` — query indexed content in ONE call; use `scope`/`source` to narrow.
3. **PROCESSING**: `ctx_execute({language, code})` or `ctx_execute({file, language, code})` — only stdout enters context.
4. **WEB**: `ctx_index({url, source})` then `ctx_search({queries})`.
5. **INDEX**: `ctx_index({content|path, source})` — store docs, reports and source notes in the FTS5 knowledge base for later search.
6. **RESUME**: `ctx_resume()` after a compacted session; `ctx_purge()` only when the user asks to forget data.

Use descriptive source labels (e.g. `source: "nbb-parity"`, `source: "nbb-check"`) so later agents can `ctx_search({source: "..."})`.

## Output constraints

- Keep responses under 500 words.
- Write artifacts (audit reports, code, configs) to FILES — never inline in chat. Return only the file path + a one-line description.
- Put audit snapshots in `audit/` only when they are meant to be tracked; temporary scratch output belongs in `/tmp/opencode`.

## ctx commands

| Command | Action |
|---------|--------|
| `ctx stats` | Call `ctx_stats()` and display the full output verbatim |
| `ctx doctor` | Call `ctx_doctor()`, run any returned shell command, display as a checklist |
| `ctx upgrade` | Call `ctx_upgrade({mode: "upgrade"})`, display the change table; restart if asked |
