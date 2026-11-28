# EXT-006 decompilation — first pass (2026-11-28)

Input: `/home/antomay/Documents/Bounce_128x128-569041-mobiles24.jar` (registry EXT-006).
Output: `/tmp/opencode/ext006-decomp/` (temporary; nothing copied into the project tree).
No production or reference source was edited.

## Toolchain

- CFR **0.152** from Maven Central (`org/benf/cfr/0.152/cfr-0.152.jar`), saved to
  `/tmp/opencode/cfr-0.152.jar`; SHA-256 verified against the published `.sha256`:
  `f686e8f3ded377d7bc87d216a90e9e9512df4156e75b06c655a16648ae8765b2`.
- Command (sandbox, no `curl`/`wget`):
  `java -jar /tmp/opencode/cfr-0.152.jar <jar> --outputdir /tmp/opencode/ext006-decomp`
- CFR's whole-JAR pass emitted 6 files; `f.class` was skipped in that pass, so it was
  extracted with `unzip` and decompiled separately. All **7 classes** are now present.
- CFR output style is **not** JD-Core 1.1.3 style (different comments, identifiers,
  control-flow rendering). It is a semantic cross-check, not a like-for-like diff.

## Class mapping (inferred from members and constants)

| EXT-006 class | BASE-001 class | Role | Note |
| --- | --- | --- | --- |
| `Bounce` | `Bounce` | MIDlet entry | same role |
| `a` | `BounceGame` | menus / commands | 453 lines |
| `b` | `b` | canvas base / level load | name preserved |
| `c` | `Translation` | locale strings | `microedition.locale` |
| `d` | `e` | gameplay canvas, paint/keys/sound | 661 lines |
| `e` | `f` | ball physics / collision | 997 lines |
| `f` | `BounceTimer` | `Timer.schedule(..., 0, 40L)` | BASE footer names `g.class`, EXT-006 names `f.class` |

The last row confirms the two artifacts are **different builds**: the same timer
logic lives under a different class name, and BASE-001 has 11 classes while
EXT-006 has 7 (no `Main`, `TileIDs`, `Vec2S`, `BounceGame`, `BounceTimer`, `Translation`
names — those are rndtrash's renames).

## Physics cross-check (strongest result so far)

Compared the ball step method `f.b()` in BASE-001 (lines 652–857) with `e.b()` in
EXT-006 (lines 723–945), using the multiset of integer literals:

- BASE-001: **26 distinct literals**; EXT-006: **29 distinct literals**.
- **Shared: 26/26. BASE-only: 0. EXT-only: `8`, `13`, `156`.**
- Identified shared values include `-30`, `-2`, `42`, `6`, `38`, `3`, `80`, `4`,
  `-80`, `±150`, `12` (tile size), `0x40` (water bit), and the 3-tick cadence.
- The three EXT-only values come from inline camera/level-offset arithmetic
  (`r >= 156`, `+13`, `/8`) that BASE-001 performs elsewhere or lacks in this build.

This corroborates the core physics constants of BASE-001 with an independently
obtained compiled artifact. It does **not** prove full behavioral equivalence:
some collision helper signatures differ (BASE-001 `c`/`b` take 5 parameters,
EXT-006 counterparts take 3), which is consistent with the version difference
(MIDlet 1.21 vs the artifact named in the BASE-001 footer).

## Other corroborations

- Tick cadence: both use `schedule(..., 0L, 40L)` (~25 Hz).
- All 11 level binaries, 4 icons and 3 `.ott` sounds in EXT-006 are byte-identical
  to the local `src/main/resources/` tree (already recorded in EXT-006).
- Resource `lang.xx` and the locale file set differ; this is a version difference,
  not a physics conflict.

## Limits / rules observed

- EXT-006 remains **secondary cross-source evidence**. Per registry Rules 2/3/6,
  it never overrides BASE-001; any conflict must be recorded, not silently adopted.
- Decompiled text lives only in `/tmp/opencode`. It has not been added to the Java
  reference tree, and no native code was informed by it (Rule 4).
- This pass did not map every method or diff every constant. Tile IDs, collision
  masks, score values and the L8 unseal still need a method-by-method comparison.

## Suggested next step

Map the remaining collision helpers and compare tile-ID dispatch, collision masks
and score constants between `EXT-006 e.java`/`d.java` and BASE-001 `f.java`/`e.java`;
record any conflict in a new audit note (registry entries stay append-only).
