# Audio settings scroll bug — diagnosis and fix

Date: 2026-11-29. Scope: GUI-only repair of the Settings → Audio page so the
OUTPUT DEVICE picker no longer collides with the bottom hint, plus CI/test and
documentation updates. **No commit, push, reset, clean, stash or rebase was
performed.** No manual test targeted the player save; the game's own `--check`
continued to use its private `/tmp/bounce-checkrun-*` store.

## 1. Executive summary

The Audio page drew four fixed rows at a 14 px pitch from y=66. The fourth row,
OUTPUT DEVICE, landed at y=108; its highlight band (y=106..119) painted over the
ESC BACK hint at y=115. There was no windowing on this page, so selecting the
device could not bring it back into the safe area.

The fix reuses the Theme page's existing windowing policy: a three-row window
whose first row is **derived from the selected index**, plus the shared
scrollbar. Nothing is added to `BounceSettings`, so there is no new persisted,
restored or invalidated state. Selection keys, volume mapping, output-device
selection and the audio engine are unchanged.

A second, smaller defect was found while verifying the first: reusing the
Theme scrollbar x=118 masked the last two pixels of the volume track on the
Audio page. The Audio scrollbar was placed at x=121 instead.

## 2. Bug AUDIO-UI-01 — device picker hits the page bottom

- **Symptom:** In Settings → Audio, moving the highlight to OUTPUT DEVICE made
  its band overlap the bottom hint. The device picker looked clipped by the
  page edge even though the value itself was present.
- **Reproduction:** Start the game, open Settings → Audio, press DOWN until
  OUTPUT DEVICE is selected (or click that row).
- **Observed geometry:** row y = `66 + row * 14`; OUTPUT DEVICE is row 3, so
  y=108. The highlight is drawn from y-2 to y+11, i.e. y=106..119. The bottom
  hint occupies y=115.
- **Root cause:** The renderer, the pointer hit-test and the volume slider all
  used fixed y values. Unlike Theme and Instructions, Audio had no scroll
  offset and no visible indication that a row was outside the window.
- **Impact:** Cosmetic/interaction clarity only. The flow still held the
  correct selected index and device value; no save or audio behavior was lost.

## 3. Fix A — derived three-row window

Changed in `native/app/ui_shell.c`:

- `BOUNCE_UI_AUDIO_VISIBLE_ROWS 3`, row y0=66, pitch=14.
- `audio_first_row()` derives the window from `count` and
  `bounce_app_flow_settings_selected_index()`. For four rows it returns 0 for
  ON/OFF/VOLUME and 1 for OUTPUT DEVICE.
- `audio_row_y()` and `audio_slider_y()` are used by both the renderer and the
  pointer hit-test, so a click always addresses what is painted.
- The renderer iterates only the visible window; the slider is painted after
  the row bands so a highlight cannot mask it at either offset.
- `ui_draw_scrollbar()` is reused with the Audio window geometry. It is always
  present because four rows and a three-row window leave one row out of view.
- The offset is not stored in `BounceSettings`; it is recomputed on every draw
  and click. There is nothing to persist or restore on a fresh launch.

## 4. Bug AUDIO-UI-02 — scrollbar masked the volume track

- **Symptom found during verification:** The Theme page's scrollbar lane at
  x=118..119 overlapped the Audio volume track, which overhangs to x=119. At
  y=104..106 the two-pixel track replaced the last two pixels of the slider.
- **Fix:** The Audio call uses x=121..122, still inside the card (border x=123)
  and clear of the slider. The pixel verifier scans the new lane.
- **No behavior change:** `bounce_ui_shell_volume_from_track_x()` and the
  0..100 volume steps are untouched.

## 5. Bug BUILD-UI-01 — AppImage destination busy

The first AppImage rebuild failed with `Text file busy` because
`dist/Bounce-x86_64.AppImage` was still running. The running process was not
stopped. The image was built to a temporary output path and installed into
`dist/` only after that process had exited. `build_appimage.sh` itself was not
modified for this repair.

## 6. Test and verifier updates

- `native/app/vertical_slice.c`: added `verify_audio_settings_scroll()`,
  registered next to `verify_instructions_scroll()`. It is pixel-based, not a
  flow-state assertion, because the defect was in what got painted. It checks:
  - the device row appears in the scrolled band (y=92..98);
  - no highlight is painted in the old bottom band (y=110..118);
  - the scrollbar thumb moves between the two window positions;
  - a click at the old device y (111) is inert after the window moves.
- `.github/workflows/ci.yml`:
  - explicit `INSTRUCTIONS-SCROLL` and `AUDIO-SCROLL` PASS assertions on the
    `make check` log;
  - added the previously omitted `check-audio-device-enum` target;
  - new `appimage` job: strict build, `build_appimage.sh`,
    `--appimage-extract-and-run --check`, and
    `actions/upload-artifact@v4` for the packaged binary.
- `README.md`: documents the AppImage build command and the expanded CI gate.
- `screenshots/settings-audio.png`: regenerated from the render path.

## 7. Validation evidence

| Check | Result |
|---|---|
| `make -C native/app` | rc=0, stderr 0 byte |
| `make -C native/app check` | rc=0, stderr 0 byte, **143 PASS** |
| `AUDIO-SCROLL` verifier | `device_window=yes bottom_clear=yes thumb_moves=yes negative_control=yes PASS` |
| `INSTRUCTIONS-SCROLL` verifier | PASS; Theme/Instructions pixels unchanged |
| `README-SHOTS` | refs=14 images=14 broken=0 unlisted=0 PASS |
| Direct `./native/app/bounce_vertical_slice --check` | rc=0, stderr 0 byte, 143 PASS |
| 13 auxiliary `check-*` targets | all rc=0; `check-audio-runtime` stderr is known ALSA host warning only |
| AppImage build | rc=0; closure check inside script passed |
| Packaged `--check` | rc=0, stderr 0 byte, 143 PASS |
| Screenshot regeneration | 14 images; only `settings-audio.png` changed |
| `git diff --check` | clean |
| CI YAML parse | valid; jobs: build-and-test, sanitizers, minimal-deps, appimage |

Final AppImage: `dist/Bounce-x86_64.AppImage`, 7,177,408 bytes, SHA-256
`5c1e62d518f582095e761830356630ecacff6d651303415fb2107a504bd97436`.

## 8. Out of scope / deliberately preserved

The following confirmed-correct behavior was not touched: save isolation and
`records.bin` locking, save format, volume commit edges and record 6, output
device selection and record 8, audio engine/backends, AppImage dependency
closure logic, gameplay, renderer geometry on other pages, and the generated
font pipeline. The CI workflow file was updated locally; this task did not
commit, push or trigger the remote GitHub run.

## 9. Prior bugs and open items

The full Critical → Low register, including the earlier RC-xx/PERSIST/G/BL
findings and the explicit not-yet-worked list, is in
[`reports/BUG_STATUS_REGISTER.md`](BUG_STATUS_REGISTER.md).
