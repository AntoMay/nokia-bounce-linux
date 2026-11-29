# Audit kesiapan publikasi — 2026-11-29

## Ruang lingkup dan metode

Audit ini membaca sumber kebenaran yang ditentukan `AGENTS.md`: `README.md`
(build/run), `audit/java-source-parity/audit-report.md` (BASE-001),
`reverse/EXTERNAL-SOURCES-REGISTRY.md` (provenansi), dan
`audit/native-bug-audit.md` (status bug native). Laporan LKT Pro di bawah
`audit/lkt-pro-parity/` adalah snapshot bertanggal, bukan target parity aktif.
Kode produksi adalah `native/`; pohon Java hasil dekompilasi adalah referensi,
bukan sumber yang dikompilasi atau dikirim.

Pemeriksaan awal dilakukan terhadap HEAD `e10c063` (`Resolve M6: keypad cheats
independent of T9`), worktree bersih, dengan `make -C native/app` dan
`make -C native/app check` serta seluruh target `check-*` audio/RTPL. Tindak
lanjut perbaikan dan status terkini dicatat di bagian **Tindak lanjut** pada
HEAD `9ac7f45` (`Resolve G13: release runtime on Escape from PAUSE`).

## Keadaan yang terverifikasi pada HEAD

- Build: `rc=0`.
- `make -C native/app check`: `rc=0`, stderr 0 byte, 196 baris, nol `FAIL`.
- 12 target tambahan (`check-rtpl`, 10 target `check-audio-*`, dan
  `check-audio-device-*`) semuanya `rc=0`. `check-audio-runtime` `rc=0` dengan
  141 byte peringatan ALSA host yang sudah diketahui
  (`Cannot get card index for 99`, `unable to open slave`).
- Verifier kunci yang lolos: `CONTINUE-RETURN`, `CONTINUE-PUBLISH`,
  `R2-CONTINUE`, `RECORD3-TERMINAL-B1`, `RESET-TO-DEFAULT`, `DEFAULT-STATE`,
  `LANG-PERSIST`, `M3/M4/M5`, `GODMODE-ACT`, `KEYPAD-FULL`,
  `NUMLOCK-KEYMAP`, `G5-LEVELKEYS`.
- Uji runtime dengan HOME buangan: `--save-path` memilih
  `$HOME/.local/share/bounce/records.bin`, sedangkan `--save=/tmp/...`
  mengarah ke `$DIR/bounce/records.bin`; keduanya tidak menyentuh save pemain.
- ASan+UBSan `--check` dan TSan `audio_player_check`: `rc=0`, stderr 0 byte.

## Status parity (BASE-001)

G1–G8, G11 dinyatakan RESOLVED. G6 adalah penyimpangan yang diterima owner
(2 level unlock saat install baru). G9 tidak diimplementasikan secara sengaja
(keluaran ekuivalen), G10 dan G12 adalah penyimpangan kosmetik/dokumentasi,
G14 tidak diimplementasikan (dampak rendah). **G13 awalnya PARTIAL**, tetapi
sudah diperbaiki pada `9ac7f45` (lihat Tindak lanjut); `input.pause` sengaja
tetap inert sebagai trigger karena `P` adalah mapping native-only. Ticket
terpisah `G13-slope-rendering.md` (rotasi sprite) sudah RESOLVED di `93b4542`
dan tidak boleh disamakan dengan G13 pause.

`README.md` sendiri masih membuka dengan ⚠️ **Work in Progress** dan menyatakan
build ini "should not be considered a final or complete release".

## Logistik rilis

- `master` memiliki commit lokal yang belum di-push ke `origin/master`.
- Pada saat audit awal tidak ada workflow CI; jaminan kualitas bergantung pada
  gate lokal manual. CI kemudian ditambahkan — lihat Tindak lanjut.
- Gate menghasilkan 12 biner `*_check` untracked; semuanya dibersihkan sebelum
  laporan ini di-commit. Tidak ada `dist/` atau `__pycache__/` yang ikut.

## Temuan rinci

### A. Save Game / Continue / New Game — **OK, tidak ada bug terbuka**

- Rekam 1–7 memakai penulisan read-modify-write yang mempertahankan rekam
  lain (`native/app/persistence.c:1503-1574`). Volume memakai
  `volume_payload()` yang presence-aware, sehingga volume `0` sah dan tidak
  tertukar dengan "rekam tidak ada" (`persistence.c:1090`, `:1151`).
- Focus loss sengaja **tidak menulis store**: `app_apply_focus_lost()`
  membersihkan tombol, menandai `live_session_resume`, dan pindah ke MENU.
  Rekam 3 yang sudah primer tetap utuh; Continue diturunkan ulang setiap kali
  menu dimasuki (`vertical_slice.c:9385`, `:9509`).
- Tiga edge keluar proses (`q`, baris Exit menu, `WM_DELETE_WINDOW`) memanggil
  `app_capture_snapshot_for_exit()` lalu `app_write_resume_snapshot()`
  (`vertical_slice.c:9318`, `:9221`; pemanggil `:29669`, `:30132`, `:30469`).
  ClientMessage palsu ditolak karena `message_type` juga diperiksa.
- Continue mengikuti `K` dari Java: b1=1 memulihkan skor, tile, thorns, player,
  spawn dan power-up; b1=2 mengulang level tanpa memulihkan posisi tengah;
  `K==1` melanjutkan sesi memori tanpa reload
  (`vertical_slice.c:9838`, `:9521`). Kamera sengaja dihitung ulang.
- New Game / reset membersihkan flag reset sekali pakai dan—perbaikan C1—
  melepaskan level yang masih ditahan setelah focus loss
  (`vertical_slice.c:8597`, `:8732`). Reset-to-Default menghapus rekam di file
  **dan** salinan in-memory.
- Isolasi save terverifikasi: `--save=DIR` > `BOUNCE_SAVE_DIR` >
  `XDG_DATA_HOME` > `$HOME/.local/share/bounce/`; uji runtime dengan HOME
  buangan tidak menyentuh save pemain.
- Verifier yang lolos: `CONTINUE-RETURN`, `CONTINUE-PUBLISH`, `R2-CONTINUE`,
  `RECORD3-TERMINAL-B1`, `M3/M4/M5`, `SAVE-RESTART`, `SAVE-DIR`,
  `RESET-TO-DEFAULT`, `C1 focus-loss-new-game`, `VOLUME-ZERO`.

### B. Cheat / GodMode — **OK secara fungsional, satu celah traceability**

- Urutan GodMode `7-8-7-8-9-8` dan `af` `7-8-7-8-9-9` adalah dua terminal
  dari satu automaton `g` yang sama, sesuai BASE-001. Keduanya hanya bisa
  masuk saat `BOUNCE_APP_STATE_GAMEPLAY`; PAUSE/SETTINGS adalah state lain.
- GodMode ON mencegah kematian tanpa memberi noclip penuh; `GODMODE-ACT`
  tetap menegaskan `blocked=1`. `af` tidak menyetel GodMode, dan sebaliknya.
- `#` (af-gated) menulis `powerUpGravity = 300` ke rekam 3
  (`vertical_slice.c:9197`) dan dipulihkan saat Continue (`:9886`). Flag
  `god_mode`, `af`, dan `g` **tidak** disimpan; setelah restart keduanya mati
  sementara power-up gravity kembali. Ini sesuai BASE-001, bukan kerusakan
  data. Tidak ada field cheat di `persistence.h`.
- Reload `1`/`3` selalu meminta reload; hanya aritmetika level yang di-gate
  `af`, dengan wrap 1↔11. Tidak ada cheat yang menulis level di luar rentang
  `1..11`.
- Numpad NumLock-ON kini menghasilkan `XK_KP_0..XK_KP_9`; alias `7/8/9` dan
  `1/3` diterima berdasarkan keysym. T9 membatasi kontrol `KP_*`, tetapi cheat
  diterima ulang di konsumen; gerak/confirm/seleksi level tetap T9-gated.
  NumLock-OFF tidak pernah masuk cheat. Verifier: `KEYPAD-GODMODE`,
  `NUMLOCK-KEYMAP`, `G5-LEVELKEYS`, `GODMODE-ACT t9_off`,
  `verify_god_mode_sequence_detector`.
- **MEDIUM — traceability:** komentar produksi di
  `native/app/vertical_slice.c:28918` merujuk
  `reverse/KEYPAD-GODMODE-ALIAS-AUDIT.md`, tetapi berkas itu tidak ada di
  worktree maupun riwayat git. Alasan desain hanya bisa direkonstruksi dari
  commit `000a413`/`e10c063`, `audit/native-bug-audit.md:102-113`, dan
  komentar kode. Ini bukan bug perilaku, tetapi referensi dokumen rusak.

### C. Settings dan kesiapan rilis

- `--audio-backend=auto|alsa|null|pipewire` diparsing ketat; empat nilai
  invalid ditolak (`AUDIO-BACKEND-FLAG strict_invalid=4`). Tidak ada fallback
  Null otomatis; `null` hanya jika diminta. PipeWire opt-in dan build opsional.
- Volume 0–100 presence-aware; `VOLUME-ZERO` lolos untuk semua penulis kontainer
  dan launch restore. BACK pada halaman Audio meng-commit rekam 6 tanpa
  mengganggu rekam 1/2/3/4/5/7.
- Bahasa rekam 7 presence-aware (`LANG-PERSIST stored-zero=present`,
  `negative=refused`, `mutual-erasure=theme,t9,volume,language`).
- Default saat ini: `levels=2 theme=0 audio=on t9=on language=0 continue=off`
  (`DEFAULT-STATE`). Reset-to-Default butuh konfirmasi dan menghapus rekam 3
  plus salinan memory (`RESET-TO-DEFAULT`, `RESET-PAGE-UI`).
- BL-005 (FPS) benar-benar dibatalkan: tidak ada UI/state/pacing; 25 Hz
  tidak berubah. Benturan ID BL-004 (invincibility vs volume) masih ada di
  dokumentasi LKT dan harus dijelaskan jika dokumen itu dikutip.
- EXT-005 hanya bukti silang REF/AUDIT; EXT-007 adalah mirror sekunder untuk
  arah rotasi `DirectGraphics`, bukan sumber Nokia host. Keduanya tidak
  mengoverride BASE-001.

### D. Matriks kondisi cheat terhadap save/continue/newgame

| Kondisi | Hasil audit |
| --- | --- |
| GodMode OFF, af OFF | Jalur normal. Save/Continue/New Game terverifikasi hijau. |
| GodMode ON | Tidak mati (`blocked` tetap diuji), bukan noclip penuh. Flag tidak masuk rekam; restart/Continue mengembalikan OFF. Efek `#` (power-up gravity) memang ikut rekam 3 dan dipulihkan. |
| af ON | Aritmetika `1`/`3` aktif dengan wrap 1↔11; `#` aktif. `af` juga tidak dipersisten. Tidak ada penulisan level di luar rentang. |
| GodMode/af aktif saat New Game dalam satu proses | Latch tidak dihapus oleh New Game/reload—ini perilaku Java (field hidup di canvas `e`), bukan bug; hanya dihapus oleh inisialisasi game/start proses. |
| Numpad T9 ON/OFF | Cheat `1/3` dan `7/8/9` bebas T9; gerak/confirm/seleksi level tetap T9-gated. NumLock OFF tidak masuk cheat. |

## Tindak lanjut (HEAD `9ac7f45`)

Tiga blocker yang bisa diperbaiki di kode sudah ditangani:

1. **R7 — Reset-to-Default.** `app_apply_reset_to_default()` kini ikut menulis
   `BOUNCE_AUDIO_VOLUME_DEFAULT` ke rekam 6, di samping theme/T9/bahasa dan
   penghapusan rekam 3. Perlu dicatat dengan jujur: jalur keyboard/pointer
   Confirm sudah memanggil `app_commit_volume_change()` generik yang juga
   menulis 100, jadi bug HIGH itu tidak serta-merta reproduktif lewat UI
   standar. Perubahan ini membuat invariannya melekat pada operasi reset itu
   sendiri, bukan pada kebetulan rute input. `RESET-TO-DEFAULT` sekarang
   menanam volume 25 dan mengecek rekam tersimpan **dan** nilai setelah
   relaunch (`relaunch=greyed/volumedefault`).
2. **Referensi dokumen rusak.** Komentar di `vertical_slice.c` tidak lagi
   menunjuk `reverse/KEYPAD-GODMODE-ALIAS-AUDIT.md` (tidak pernah ada);
   sekarang menunjuk `audit/native-bug-audit.md` bagian M6 dan commit
   `000a413` / `e10c063`. Tidak ada dokumen provenansi baru yang dibuat.
3. **G13 pause.** `was_paused` di-sample sebelum `BOUNCE_APP_EVENT_MENU` dan
   ikut ke blok capture → write Record 3 → `bounce_input_reset()` →
   `app_end_canonical_gameplay()`. Escape dari PAUSE kini tidak meninggalkan
   level, runtime, player, timer, atau `input.pause`. Fase C baru
   `CONTINUE-PUBLISH` menguji semuanya; dua mutation control gagal sesuai
   harapan (menghilangkan sample PAUSE → semua flag `no`; menghilangkan reset
   input → hanya `paused_input_cleared=no`). `audit-report.md` dan
   `native-bug-audit.md` sudah diperbarui.

Gate ulang pada `9ac7f45`: build `rc=0`; `make -C native/app check` `rc=0`,
stderr 0 byte, 196 baris, nol `FAIL`; 12 target `check-*` `rc=0` (hanya
`check-audio-runtime` yang masih membawa 141 B peringatan ALSA host yang sudah
diketahui); ASan+UBSan `--check` dan TSan `audio_player_check` `rc=0`, stderr
0 byte. Biner `*_check` hasil gate dibersihkan lagi sebelum commit.

## Kesimpulan (setelah tindak lanjut)

**Blocker fungsional sudah cleared. Layak untuk private beta; publikasi publik
final masih menunggu keputusan/verifikasi owner, bukan perbaikan kode lagi.**

Yang sudah hijau: save/Continue/New Game; seluruh kombinasi cheat/GodMode/`af`
dan numpad/T9; settings (volume, bahasa, tema, T9, backend); Reset-to-Default;
dan G13 pause. Gate lengkap di `9ac7f45` lolos termasuk sanitizer.

Yang masih perlu keputusan atau bukti dari owner:

1. **Audibilitas audio (MEDIUM, environment).** Tidak bisa dibuktikan di host
   tanpa device ALSA yang bisa dibuka; 141 B peringatan pada
   `check-audio-runtime` sudah diketahui. Matriks backend sudah didokumentasikan
   di `README.md` (`auto`/`alsa` tanpa fallback, `null` hanya jika diminta,
   `pipewire` opt-in). Release notes harus menyatakan batas ini apa adanya.
2. **Status dokumen rilis (MEDIUM).** `README.md` masih menyatakan ⚠️ Work in
   Progress dan "should not be considered a final or complete release". Itu
   jujur selama (1) belum terverifikasi pada mesin owner; mengubahnya menjadi
   klaim final tanpa verifikasi akan menjadi overclaim.
3. **Logistik (MEDIUM, sebagian selesai).** CI GitHub Actions sudah ditambahkan
   di `.github/workflows/ci.yml`; jalur build + `make check` + 12 target
   `check-*` + ASan/UBSan + TSan otomatis dijalankan. Commit lokal belum
   di-push; putuskan apakah `origin/master` ingin diperbarui.
4. **Penyimpangan yang diterima/didokumentasikan (LOW).** G6, G9, G10, G12,
   G14, benturan ID BL-004/BL-006, dan snapshot LKT yang bertanggal tetap
   perlu dicantumkan di release notes; semuanya bukan regresi baru.

Rekomendasi: rilis terbatas/private beta dapat dilakukan sekarang dengan
batasan (1)–(4) dijelaskan terbuka. Untuk rilis publik final, owner perlu
memverifikasi audio pada hardware/CI yang representatif, memutuskan status
README, dan melakukan push/CI/packaging. Tidak ada perbaikan kode yang
tertunda dari audit ini.
