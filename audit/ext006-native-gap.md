# EXT-006 ↔ native gap audit (2026-11-28)

Scope: decompiled EXT-006 (`/tmp/opencode/ext006-decomp/`, CFR 0.152) versus the
native implementation in `native/`. BASE-001 audit (`audit/java-source-parity/audit-report.md`,
G1–G14) remains the authority. EXT-006 is a **different build** (MIDlet 1.21,
7 obfuscated classes) than the artifact named in the BASE-001 JD-Core footers,
so every difference below is labelled VERSION DIFFERENCE until corroborated.
Per registry Rules 2/3/6: no native code was changed and EXT-006 never
overrides BASE-001. No decompiled source was copied into the project tree.

## A. NEW EXT-006-only differences (candidates, not adopted)

| # | Area | EXT-006 evidence | Native / BASE-001 evidence | Classification & impact |
| --- | --- | --- | --- | --- |
| E1 | Camera-relative tile lookup | `e.java:104-139` (`c`), `:743-754` (`b`), `:961-994` (`g`) remap screen→world tiles using half-size `this.t`, `156`, `13` and camera fields `q.n/m/L/K/ag`; probe uses `>`, tick/dirty use `>=` | `collision_query.c:1053-1099`, `player.c:72-86` use raw world coordinates, matching BASE `f.java:154-166,667-669`; native `156/13` only in camera clamp (`vertical_slice.c:5855-5863,6259-6272`) | VERSION DIFFERENCE. On scrolled/edge levels EXT probes different tiles, so collision/pickup outcomes can differ. Verify against the playable v1.9 before touching native. |
| E2 | Ball/world wrap at 156 px | `e.java:932-943` wraps ball X and camera `ar` at `156 + half`, both directions | Native has camera clamp only (`vertical_slice.c:5855-5863,6259-6262`); no ball wrap (audit §1.1) | VERSION DIFFERENCE. Offscreen behavior differs; low impact on normal play, high on custom/edge levels. |
| E3 | Death pop timer | `e.java:195-206` sets `u = 5` and `p = 0` | `vertical_slice.c:2082` sets `q = 7` (countdown `:4670-4672`), matching BASE `f.java:217` | VERSION DIFFERENCE. EXT respawn/game-over fires two ticks earlier. Native follows BASE; do not change without corroboration. `p = 0` is low-impact (death branch returns before probes). |
| E4 | Big-ball settle walk | `e.java:142-181` starts offset at **2**; constructor `:51-80` has no free-space walk | `player.c:885` starts at **1**, matching BASE `f.java:175`; runtime-init walk at `game.c:836` implements G8 per BASE `f.java:126-131` | VERSION DIFFERENCE, not a G8 regression. Pumper growth/displacement can differ by one tile-step. |
| E5 | Deflater repositioning | `e.java:183-193` moves ball ±2 after switching to 12 px | `player.c:649-660` / BASE `f.java:209-213` only change size/half-mode, no positional nudge | VERSION DIFFERENCE. Shrink-overlap positions differ. |
| E6 | Ball dirty-bit pass | `e.java:961-994` ORs `0x80` over ball footprint with the EXT camera remap, rows clamped to 8 | Native deliberately omits incremental dirty/E-buffer repaint (`vertical_slice.c:7047-7088`) | Documented **G9** (deliberate, output-equivalent) with an EXT-only camera variant. No action. |
| E7 | Malformed level handling | `b.java:121-148` byte-wise `read()` swallows `IOException` and ignores trailing bytes | `level.c:79-111,138-145` validates strict size and rejects short/trailing files | VERSION DIFFERENCE. Native is stricter; affects only malformed/custom level packs. All 11 shipped levels are byte-identical. |
| E8 | Dynamic thorn visual clip | `b.java:485-501` draws the 24×24 `Q` composite clipped to the 12×12 tile cell, grey fill otherwise | `visual_assets.c:1600-1626` blits the full composite at world position with gameplay clip (`dyn_thorns.c:98-128,264-323`) | CANDIDATE visual difference (possible bleed into neighbouring tiles). Needs pixel comparison; physics/decoder match BASE. |
| E9 | Locales / strings | `c.java:13,33-39`; JAR has `de, fr, hu-HU, pl-PL, ro-RO, xx` and a 19-id `lang.xx` (instructions split into ids 1–6) | `locale.c:689-695,733-777` hard-codes 5 columns (`xx, zh-CN, zh-TW, th-TH` + native ID), local `lang.xx` has 14 ids | VERSION DIFFERENCE (G4 detection/persistence is already resolved). Native users cannot select the 5 European locales; adding them would also need accented-Latin font work (G10). Record, do not replace BASE-001 strings. |
| E10 | Cheat code metadata | Source page says `7878995`; `d.java:453-480` terminal is `787899` (6 digits, `an = true`) plus `787898` (GodMode) | `vertical_slice.c:28548-28640` matches both 6-digit terminals | METADATA CONFLICT in the external page, not a code gap. Native follows the decompiled bytecode. |
| E11 | GAME_A completion cheat | `d.java:512-515` routes `getGameAction == 8` (GAME_A) to `f = true` when `an` | `vertical_slice.c:26314-26340,28739+` binds W1 completion to native `XK_c`, explicitly marked NATIVE | NATIVE DEVIATION, functional only while `an` is armed. Not recovered from BASE-001; keep as a native extension. |
| E12 | MIDlet lifecycle / lights | `Bounce.java:26-40` calls `DeviceControl.setLights(0,100)`, saves record 3 and stops the timer on destroy | No MIDlet/DeviceControl layer; shutdown persistence in `persistence.c:1321+`, quit/close edges in `vertical_slice.c` | PLATFORM DIFFERENCE, cosmetic/hardware-only. No gameplay gap. |

Native-only superset (Settings/About/Exit rows, theme/volume/language records 6–7,
mouse and QWERTY/T9 input, pause overlay, debug tooling, `--save` isolation):
DIFFERENT, not gaps. Hidden Read/Write RMS rows remain **G14**.

## B. Re-confirmed parity / standing gaps

- Ball step `f.b()` ↔ `e.b()`: 26/26 shared integer constants, 0 BASE-only, only
  EXT-only `8/13/156` from E1 (see `audit/ext006-decomp-audit.md`).
- Collision masks (`collision_query.c:17-66`), slope/hoop masks, tile IDs 1–54,
  dyn-thorn geometry, power-up durations (300 etc.), scoring +200/+500/+1000/+5000,
  and audio events UP/PICKUP/POP match.
- Tick `schedule(..., 0L, 40L)` (~25 Hz) matches (`game_timer.c:12-24`); same-frame
  stop deferral is documented **G12**. Single-stage splash is **G2**; level keys
  are **G5**; G8 side effects and G11 HUD dirty state follow BASE-001.
- Save records 1–3 semantics preserved; records 6–7 are native extensions
  (**G4/G7** resolved). Pause is a native extension with **G13** still PARTIAL.
- **G9** (dirty/E-buffer/BRICK border), **G10** (5×7 fonts), **G14** (hidden RMS
  rows) remain standing deviations; EXT-006 adds no new evidence to reopen them.

## C. Decision rule for next work

Treat E1–E5, E7, E9 as **version differences to verify**, not bugs to port. A
native change requires corroboration from BASE-001 or an independent source
(e.g. playable v1.9 behavior, EXT-005), a regression test in the `--check`
suite, and `make -C native/app check` (rc=0, empty stderr). E8 needs a pixel
diff first. E10–E12 are documentation/deviation notes only.
