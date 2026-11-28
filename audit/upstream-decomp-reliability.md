# Upstream decompilation reliability — pre-port check (2026-11-28)

Scope: verify the claim that `rndtrash/nokia-bounce-decomp` (BASE-001) may be an
imperfect decompilation, that part of its code is author-written, and that a
native port can therefore inherit bugs. Research was done via indexed pages
and the GitHub API in `ctx_execute`; no raw HTML entered the session.

## What was checked

| Item | Result |
| --- | --- |
| Repo metadata | `rndtrash/nokia-bounce-decomp`, default branch `master`, 19 stars, WTFPL. Last push **2023-04-02**; 7 commits total, all in Feb–Apr 2023. |
| `README.md` | Only build instructions and `extract_locales.py`; **no accuracy disclaimer**. Build note: "no point" because MIDlet/Nokia API wrappers are absent. |
| Commit history | Renames/cleanups only (`Rings -> Hoops`, `spikes -> thorns`, `More collision related functions renamed`, `Tile IDs; more Vec2S conversion`). No later commit after the unobfuscated JAR was offered. |
| Issue #1 (open, 2023-07-29) | `pachuco` supplied **unobfuscated v1.9 and v1.8 JARs** (intact field/function/class names; only local variables remain obfuscated) plus two downloadable level packs; `veso266` supplied a playable/modifiable v1.9. rndtrash replied "I will copy the names later when I have time" — and never did (last push predates the issue). Attachments are all still live (HEAD 200). |
| Java source footers | 8/11 classes carry JD-Core 1.1.3 footers naming `nokiabounc_jdifc8jb.jar`. **3/11 have no footer and are author-written**: `Main.java` (inert stub with commented-out `MIDletManager.main()`), `TileIDs.java` (tile-number → name constants), `Vec2S.java` (trivial `short x/y` pair). Tooling (`extract_locales.py`, Gradle files) is also author-written. |
| Explicit uncertainty in source | `b.java:407` `// TODO: investigate this bit mask`, `b.java:455` `// TODO: what's this tile???`, `e.java:228` `// TODO: this is what I got from JD-GUI. I wonder why...` (the dead splash branch that this project resolved as G2). Many `TODO_*` identifiers remain in `b.java`/`f.java`. |
| Local reference tree | Same class set and same JD-Core footers; `Main.java`, `TileIDs.java`, `Vec2S.java` are byte-identical to upstream. Other files differ slightly from the raw upstream bytes (line endings / local annotation) — logic equivalence was not re-diffed here. |

## Assessment

1. The **caveat is real and already encoded** in `reverse/EXTERNAL-SOURCES-REGISTRY.md` (Rule 7, BASE-001 "primary with decompiler caveat"). Nothing here promotes BASE-001 or demotes it; external material still cannot override it without a recorded conflict.
2. The specific public claim "physics may be wrong / some code is mine" was **not found as an explicit rndtrash statement** in the repo, README, commits or issue #1. What *is* public is author-supplied naming/constants and author-flagged decompiler uncertainty. If the claim came from a private conversation, its URL/quote is needed before it can be recorded as provenance evidence.
3. Porting risk is concentrated in (a) guessed identifiers and tile semantics (`TileIDs`, `TODO_*` fields), (b) JD-GUI control-flow artifacts like the G2 splash branch, and (c) tile bit-mask interpretations. The native port's physics tests currently derive from this same BASE-001 text, so they cannot detect a BASE-001 error by themselves.
4. Cross-checks that do **not** share the same decompiler: EXT-005 (`bounce-rl` C translation cited for the L8 unseal) and EXT-002 behavioral/visual evidence. EXT-001 (Bounce Zero) is a rewrite *from the same Java* and is therefore not independent.
5. New opportunity: the unobfuscated v1.9/v1.8 JARs (56 KB each) allow a second decompilation to confirm class/method names and compare physics constants; the playable v1.9 allows behavioral observation. These are **different versions** from BASE-001's obfuscated artifact, so they belong in the registry as a new cross-source entry (EXT-006), never as a replacement for BASE-001.

## Recommended next steps (not yet executed)

1. Ask for the exact source/quote of the author's warning if it should be entered into the registry.
2. If approved: download the unobfuscated v1.9/v1.8 JARs into `/tmp/opencode`, decompile and diff class/method names and `f.java` physics constants against BASE-001; record findings as a new append-only EXT entry with the evidence class "secondary / cross-source".
3. Keep `make -C native/app check` as the regression gate; do not edit Java or native physics based on an unverified external artifact.

## Sources

- https://github.com/rndtrash/nokia-bounce-decomp (README, commits, tree — checked 2026-11-28)
- https://github.com/rndtrash/nokia-bounce-decomp/issues/1 (10 comments; unobfuscated JARs and level packs)
- Local: `reverse/EXTERNAL-SOURCES-REGISTRY.md` §BASE-001, Rules 1/2/6/7/8
