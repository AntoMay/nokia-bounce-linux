⚠️ **Work in Progress**

> This project is an ongoing native Linux reconstruction of Nokia Bounce. It is **not yet complete** and still requires further implementation, verification, bug fixing, and refinement. The current build represents the present state of the reconstruction and should not be considered a final or complete release.
>
> Status rilis dan batasan yang diketahui (termasuk hasil audit save/Continue, cheat/GodMode, settings, dan audio): [`audit/publication-readiness-audit.md`](audit/publication-readiness-audit.md).

### Dokumentasi tambahan

- [Publication readiness audit](audit/publication-readiness-audit.md) — status kesiapan publikasi dan batasan rekonstruksi.
- [Final release readiness audit](reports/FINAL_RELEASE_READINESS_AUDIT.md) — keputusan rilis akhir beserta bukti dan checklist status.
- [Bug status register](reports/BUG_STATUS_REGISTER.md) — **register bug terpadu** dari Critical hingga Low, termasuk item yang belum dikerjakan.
- [Release blocker fixes](reports/RELEASE_BLOCKERS_FIX.md) — penutupan RC-15/RC-17 dan validasi ulang terkait.
- [Release candidate validation](reports/RELEASE_CANDIDATE_VALIDATION.md) — matriks RC-01–RC-21 dan addendum validasi.
- [Persistence audit and fix](reports/PERSISTENCE_AUDIT_AND_FIX.md) — isolasi save, precedence, atomic write, dan perbaikan terkait.
- [Audio settings and scroll fix](reports/AUDIO_SETTINGS_SCROLL_FIX.md) — perbaikan halaman Settings → Audio dan regresi scrollbar.

## Screenshots

Every image is a render of the current native build (native output is
128x128, shown here scaled to 2x), produced by
`./native/app/bounce_vertical_slice --screenshots=DIR`. The self-test
`README-SHOTS` fails `make check` if the gallery and the `screenshots`
directory ever drift apart: a link that resolves to nothing, or a render the
gallery never shows, both fail.

### Game

<table>
  <tr>
    <td align="center"><img src="screenshots/title-screen.png" width="256" alt="Title Screen"><br>Title Screen</td>
    <td align="center"><img src="screenshots/main-menu.png" width="256" alt="Main Menu"><br>Main Menu</td>
    <td align="center"><img src="screenshots/level-select.png" width="256" alt="Level Select"><br>Level Select</td>
  </tr>
  <tr>
    <td align="center"><img src="screenshots/level-select-progress.png" width="256" alt="Level Select with progress"><br>Level Select with progress</td>
    <td align="center"><img src="screenshots/instructions.png" width="256" alt="Instructions"><br>Instructions</td>
    <td align="center"><img src="screenshots/gameplay-level-1.png" width="256" alt="Gameplay on Level 1"><br>Gameplay on Level 1</td>
  </tr>
  <tr>
    <td align="center"><img src="screenshots/high-score.png" width="256" alt="High Score"><br>High Score</td>
  </tr>
</table>

### Settings

<table>
  <tr>
    <td align="center"><img src="screenshots/settings-menu.png" width="256" alt="Settings Menu"><br>Settings Menu</td>
    <td align="center"><img src="screenshots/settings-language.png" width="256" alt="Settings: Language"><br>Settings: Language</td>
    <td align="center"><img src="screenshots/settings-theme.png" width="256" alt="Settings: Theme"><br>Settings: Theme</td>
  </tr>
  <tr>
    <td align="center"><img src="screenshots/settings-audio.png" width="256" alt="Settings: Audio"><br>Settings: Audio</td>
    <td align="center"><img src="screenshots/settings-input-keypad.png" width="256" alt="Settings: Input and Keypad"><br>Settings: Input and Keypad</td>
    <td align="center"><img src="screenshots/settings-reset-confirm.png" width="256" alt="Reset to Default, awaiting confirmation"><br>Reset to Default, awaiting confirmation</td>
  </tr>
</table>

### About

<table>
  <tr>
    <td align="center"><img src="screenshots/about.png" width="256" alt="About"><br>About</td>
  </tr>
</table>

There is no separate standalone language screen in this build: language is
chosen from Settings -> Language, which is the second Settings image above.

# Nokia Bounce Decomp

## Provenance

`src/main/java/com/nokia/mid/appl/boun/` contains **recovered, decompiled Java
reference code**. It is *not* original Nokia source. It was produced by
decompiling a recovered game artifact with JD-Core 1.1.3, so class and member
names are partly obfuscated and the recovered text is a reconstruction rather
than authored source.

The reconstructed native Linux implementation is the code under `native/`. The
Java tree is retained as the reference basis for that reconstruction; it is not
compiled, run, or shipped as part of the native program.

Provenance for every source consulted — the base repository this project derives
from, the external references, and the evidence hierarchy that ranks them — is
recorded in [`reverse/EXTERNAL-SOURCES-REGISTRY.md`](reverse/EXTERNAL-SOURCES-REGISTRY.md).

Full feature-parity audit of the native port against the recovered Java source
(what is implemented, what deviates, what is missing) is recorded in
[`audit/java-source-parity/audit-report.md`](audit/java-source-parity/audit-report.md).

Attribution: the base repository and recovered Java/resources originate from
[rndtrash/nokia-bounce-decomp](https://github.com/rndtrash/nokia-bounce-decomp).

Cross-reference: [IlyaasK/bounce-rl](https://github.com/IlyaasK/bounce-rl) — a PufferLib Ocean RL environment with line-by-line C translation of the same decompiled Java physics. Used for cross-verification of physics constants, collision logic, and the L8 unseal fix. See [`reverse/EXTERNAL-SOURCES-REGISTRY.md`](reverse/EXTERNAL-SOURCES-REGISTRY.md#ext-005--bounce-rl-pufferlib-ocean-environment) for details.

## Building

It builds with `gradlew build` but there is no point in that at the moment since I didn't implement any wrappers for MIDlet and Nokia APIs.

The native Linux slice builds with the project Makefile, from the repository root:

```
make -C native/app                       # produces native/app/bounce_vertical_slice
make -C native/app check                 # self-tests; rc=0 and an empty stderr
make -C native/app run                   # runs the game
./native/app/tools/build_appimage.sh     # produces dist/Bounce-x86_64.AppImage
```

CI runs the same gate — strict build, `make check` with an empty-stderr
contract, explicit `INSTRUCTIONS-SCROLL` and `AUDIO-SCROLL` regression
assertions, all `check-*` targets, ASan/UBSan + TSan passes, and a
minimal-dependency build/test pass — from `.github/workflows/ci.yml`. A separate
job builds the AppImage, runs `--check` from inside the packaged binary, and
uploads `Bounce-x86_64.AppImage` as an artifact.

Validation history and the consolidated Critical → Low bug status register are
under `reports/`; start with [`BUG_STATUS_REGISTER.md`](reports/BUG_STATUS_REGISTER.md).

The binary must be run from the repository root, because it resolves level and
asset paths relative to it:

```
./native/app/bounce_vertical_slice
```

### Audio backend and settings

The Audio page has exactly two player-facing settings: **Game Volume** (0–100 %,
default 100, live, hard mute at 0) and **Output Device** (System Default plus
devices enumerated from the running PulseAudio-compatible server and ALSA name
hints). There is intentionally no backend, sample-rate, channel, buffer,
music/SFX split or equaliser control. No SDL is used.

```
./native/app/bounce_vertical_slice --audio-backend=auto      # default: desktop server, then ALSA
./native/app/bounce_vertical_slice --audio-backend=alsa      # force ALSA
./native/app/bounce_vertical_slice --audio-backend=null      # silent backend, no device
./native/app/bounce_vertical_slice --audio-backend=pipewire  # force desktop default sink
./native/app/bounce_vertical_slice --audio-device=plughw:1,0 # diagnostic override
```

`auto` prefers a reachable desktop audio server (PipeWire through its
PulseAudio-compatible socket) and falls back to ALSA only when that server is
unavailable or refuses the stream. If both fail, audio init fails cleanly and
the game keeps running without sound; Null is never an automatic fallback. The
CLI flags are diagnostic overrides for one process and do not rewrite the saved
device. Without `--audio-device`, ALSA still uses the kernel-facing
vendor/device recommendation when it is the fallback path; the ranking is
covered by `make -C native/app check-audio-device-recommend` and opens nothing.

**Output Device.** Enumeration asks the desktop server for its sink list and
ALSA for PCM name hints; it opens no playback stream and writes no host
configuration. Choices get stable, namespaced IDs (`pulse:` or `alsa:`), so ALSA
PCM names containing colons cannot be confused with Pulse sink names. System
Default is the empty ID, stored as record 8. For an explicit `pulse:` sink the
backend confirms the named sink exists and that the new stream really landed on
it; some servers otherwise accept an unknown device and silently use their
default. An unavailable device falls back to System Default for the session but
keeps its saved ID for a later restart.
Coverage: `make -C native/app check-audio-device-enum` (names and parsing only);
actual playback routing is verified live with `pactl`, not asserted by `--check`.

**Game Volume.** The slider (0–100, step 5, mouse or LEFT/RIGHT) mirrors to the
desktop sink-input slider when that path is active; then the mixer is the only
gain stage. If the mirror fails, the software gain — including hard mute at 0 —
stays in force, so there is never double gain. Moving the slider commits record
6 and leaving the Audio page commits whatever it shows. Both writers carry
records 1/2/3 (progress), 4 (theme), 5 (keypad) and 7 (language) across
unchanged; record 8 is carried by every writer too.

The build is optional for both libraries: without ALSA or `libpulse-simple` the
game still builds and the corresponding backend reports unavailable. Cover:
`make -C native/app check-audio-backend-pulse` (state machine only), plus the
`check-audio-*` targets listed in `native/app/Makefile`.

## Where the save lives

The store is one file, `records.bin`, resolved in this order:

| order | path | when |
| --- | --- | --- |
| 1 | `$BOUNCE_SAVE_DIR/bounce/records.bin` | the override is set |
| 2 | `$XDG_DATA_HOME/bounce/records.bin` | the standard |
| 3 | `$HOME/.local/share/bounce/records.bin` | the standard's default |

`--save=DIR` sets the same variable, before anything reads the store:

```
./native/app/bounce_vertical_slice --save=/tmp/bounce-scratch
./native/app/bounce_vertical_slice --save=~/my-bounce-checkout
```

`BOUNCE_SAVE_DIR` takes the place of `XDG_DATA_HOME`, not the place of the
file name, so the layout below it is the same either way. It exists for a
checkout that should carry its own progress and for a throwaway instance that
must not read the real save. It is not the default: a save outside
`XDG_DATA_HOME` is one a package uninstall removes without asking.

`--save=DIR` beats `BOUNCE_SAVE_DIR` when both are given, because a flag typed
at a terminal is the more specific of the two. `DIR` does not have to exist:
`DIR/bounce/` is created, including any missing parent directories.

`--save-path` prints where the store resolved to and exits. If no store is
there yet it writes one throwaway record first, so `--check` can confirm which
file a run would really write; if a store **is** already there it writes
nothing and only prints. Running it therefore cannot cost you your save.

`--save-plant` force-writes a known store. It exists for `--check`, which uses
it to plant a store containing a live session so it can prove the point above,
and it will overwrite whatever is at the resolved path.

The window-close save is only accepted as a real `WM_DELETE_WINDOW` request:
the X11 dispatcher requires both `message_type == WM_PROTOCOLS` and
`data.l[0] == WM_DELETE_WINDOW`, so an unrelated X client cannot forge the
save-and-quit edge with a one-field `ClientMessage`.

```
./native/app/bounce_vertical_slice --save-path
./native/app/bounce_vertical_slice --save=/tmp/b --save-path
```

```
make -C native/app run                     # the normal location
XDG_DATA_HOME=/tmp/bounce-fresh   make -C native/app run                   # a clean install
```

## Debug tracker (native, optional)

`NBB_DEBUG` turns on the terminal debug tracker. It writes to **stderr** and
changes no gameplay state; the variable is read once at start-up and is ignored
by `--check`.

| `NBB_DEBUG` | level | output |
| --- | --- | --- |
| unset or `0` | disabled | nothing |
| `1` | events | new game, level start/complete, game over, game end, death, respawn, checkpoint, flow transitions, tile events |
| `2` | + state | score, lives, ball size, and the per-tick death `z`/`q` ladder |
| `3` | + verbose | one `[NBB-PLAYER]` state line per simulation tick (~25 lines/s) |

Any other value is treated as disabled. There is no log file and no extra
dependency; only the C runtime `FILE *` is used.

```
NBB_DEBUG=1 ./native/app/bounce_vertical_slice
NBB_DEBUG=2 ./native/app/bounce_vertical_slice
NBB_DEBUG=3 ./native/app/bounce_vertical_slice
```

Each line is prefixed so terminal output stays greppable, e.g.

```
[NBB-EVENT] DEATH tick=1057 lives=2
[NBB-DEATH] tick=1057 z=2 q=7
[NBB-EVENT] RESPAWN tick=1064 level=1 lives=2
```

`tick=N` is the existing `BounceGameTimer.tick_entry_count`, i.e. the real
simulation tick, not a separate counter. Every line is flushed as it is written,
so a crash still leaves the most recent events on the terminal. Level 3 is a
per-tick text stream and is materially more expensive than 0-2; keep it opt-in.

Implementation notes: `native/app/debug_tracker.h`.

## Tools

### extract_locales

`extract_locales.py` -- extracts locales from `lang.***` files.

#### Requirements

 * Python 3 with PIP

#### Usage

```
pip install -r requirements.txt
python extract_locales.py
```

Replace `pip` and `python` with `pip3` and `python3` if your system has Python 2 installed.