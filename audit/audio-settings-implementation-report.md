# Audio settings implementation report — native Linux build

Status: implemented locally, **not pushed**. Scope: player-facing Game Volume and
Output Device only. No SDL was added; the shipping code remains strict C11/X11.

## 1. Architecture

- `native/app/app_flow.c/.h`: Settings > Audio now has four rows — ON, OFF,
  Game Volume and Output Device (row 3). The device highlight is separate from
  the page row, so LEFT/RIGHT cycles devices without moving the Audio row.
  SELECT records an applied index and raises a one-shot change flag.
- `native/app/ui_shell.c`: renders `DEVICE <short label>` two pixels below the
  volume-slider band; long ALSA descriptions are folded and shortened for the
  128×128 surface. The full ID is never truncated in storage.
- `native/app/vertical_slice.c`: restores the saved device once after startup
  enumeration, applies it before the first audio tick, and commits/persists the
  applied row on the same edge as keyboard or pointer SELECT. A failed device
  open falls back to System Default for that session; the saved ID is preserved.
- Device swap in `audio_player.c`: stop accepting → discard queued events →
  join worker → close backend → reopen → reapply volume → restart worker. Events
  arriving during the swap are rejected; no backend call races the worker.

## 2. Enumeration and stable IDs

`audio_device_enum.c` asks a running PulseAudio-compatible server (PipeWire on
this host) for its sink list and ALSA for PCM name hints. It opens no playback
stream, writes no PCM, and changes no host configuration. IDs are namespaced:
empty = System Default, `pulse:<sink name>`, `alsa:<PCM name>`. Parsing rejects
un-namespaced IDs before any backend call. The list is captured at startup;
hot-plug refresh is not implemented.

## 3. Gain

Game Volume keeps the existing record 6 contract: 0–100, default 100, step 5,
atomic software gain in the worker, and hard mute at 0. When the Pulse sink-input
mirror succeeds the mixer is the only gain stage; when it fails the software gain
remains in force. There is no double gain and no separate music/SFX control.

## 4. Persistence

Record 8 stores the output-device ID in the v2 container. Absent, corrupt,
over-long or invalid IDs resolve to System Default; a stored empty string is a
real System Default choice. Every writer preserves record 8, and record-8 writes
preserve records 1/2/3/4/5/6/7. Reset-to-Default writes record 8 as empty. Old
saves remain loadable.

## 5. Backend posture and verification

`auto` prefers a reachable desktop audio server, then falls back to ALSA's
vendor/device recommendation. Explicit `pipewire`, `alsa` and `null` flags are
unchanged diagnostic overrides and do not rewrite the saved device. No SDL,
backend UI, sample-rate, channel, buffer or equaliser controls exist.

Explicit Pulse sinks are now verified: after `pa_simple_new()` the backend asks
the server whether the named sink exists and whether this process's stream
actually landed on it. Some servers otherwise accept an unknown device and
silently use their default. A failed verification closes the stream and lets the
settings layer fall back to System Default.

### Automated gate (final run)

- `make -C native/app`: rc=0.
- `make -C native/app check`: rc=0, stderr 0 bytes; `OUTPUT-DEVICE ... PASS`;
  `README-SHOTS refs=14 images=14 broken=0 unlisted=0 PASS`.
- All 13 `check-*` targets: rc=0, no hard failures. `check-audio-runtime` emits
  141 bytes of expected ALSA warnings for its deliberately invalid device
  fixture; it still exits 0.
- ASan+UBSan and TSan `--check`: rc=0, stderr 0 bytes, zero sanitizer hits; the
  normal binary was rebuilt afterwards.

### Live verification (real desktop server)

- `auto` opened a PipeWire/Pulse sink-input labelled `Nokia Bounce Linux` /
  `game audio`; `pactl list short sink-inputs` went 0 → 1 → 0 as the stream
  opened and closed.
- Switching to the enumerated sink
  `pulse:alsa_output.pci-0000_30_00.1.hdmi-stereo` succeeded and kept one
  sink-input; switching to ALSA `plughw:2,0` produced no sink-input (expected).
- An unknown `pulse:` sink now returns failure; the caller's AUTO retry restores
  the sink-input. Probe result: all expected return codes matched (rc=0).
- AppImage rebuilt from this tree with the cached tool (no network fetch). With
  only a throwaway `XDG_DATA_HOME` and no audio flags, `pactl` observed the same
  labelled sink-input. `--save-path` printed the throwaway path, proving AppRun
  forwards user arguments. AppRun still passes `"$@"` verbatim.

## 6. Limitations

- Audibility is **not proven**: software can reach a backend but cannot listen.
  Only one desktop sink exists on this host; multi-sink selection was not
  observed end-to-end.
- The device list is not refreshed while the game runs.
- Desktop stream-restore can still change the mixer volume after startup; the
  backend retries the mirror for a bounded window, but the host owns that policy.
- A normal (non-`--check`) launch with `--save=DIR` fails a pre-existing startup
  verifier: its temporary `XDG_DATA_HOME` isolation is ineffective because the
  persistence path is cached after `--save` is applied. Use a throwaway
  `XDG_DATA_HOME` for manual runs; `--check` uses its own private store and is
  unaffected.
- No host/global audio configuration was changed during verification.
