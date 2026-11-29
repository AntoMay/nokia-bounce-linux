# Audit kesiapan publikasi — 2026-11-29

## Ruang lingkup dan metode

Audit ini membaca sumber kebenaran yang ditentukan `AGENTS.md`: `README.md`
(build/run), `audit/java-source-parity/audit-report.md` (BASE-001),
`reverse/EXTERNAL-SOURCES-REGISTRY.md` (provenansi), dan
`audit/native-bug-audit.md` (status bug native). Laporan LKT Pro di bawah
`audit/lkt-pro-parity/` adalah snapshot bertanggal, bukan target parity aktif.
Kode produksi adalah `native/`; pohon Java hasil dekompilasi adalah referensi,
bukan sumber yang dikompilasi atau dikirim.

Pemeriksaan dilakukan terhadap HEAD `e10c063` (`Resolve M6: keypad cheats
independent of T9`), worktree bersih, dengan `make -C native/app` dan
`make -C native/app check` serta seluruh target `check-*` audio/RTPL.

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
G14 tidak diimplementasikan (dampak rendah). **G13 tetap PARTIAL**: kasus
Escape-from-PAUSE menyisakan runtime, dan `input.pause` tidak punya konsumen.
Ticket terpisah `G13-slope-rendering.md` (rotasi sprite) sudah RESOLVED di
`93b4542` dan tidak boleh disamakan dengan G13 pause.

`README.md` sendiri masih membuka dengan ⚠️ **Work in Progress** dan menyatakan
build ini "should not be considered a final or complete release".

## Logistik rilis

- `master` memiliki commit lokal yang belum di-push ke `origin/master`.
- Tidak ada workflow CI (`/.github/` tidak ada); jaminan kualitas saat ini
  bergantung pada gate lokal yang dijalankan manual.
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

## Kesimpulan

**Belum layak untuk publikasi publik. Layak untuk uji coba terbatas/private
beta dengan catatan.** Save/Continue/New Game dan cheat/GodMode secara
fungsional sudah benar dan terverifikasi; yang menghalangi rilis publik adalah
masalah yang lebih sempit:

1. **HIGH — Reset-to-Default belum mengembalikan volume tersimpan.**
   `app_apply_reset_to_default()` (`vertical_slice.c:2797-2820`) menulis theme,
   T9, bahasa dan rekam 1/2, serta menghapus rekam 3, tetapi tidak memanggil
   `bounce_persistence_save_volume()`. Karena `bounce_persistence_save()` adalah
   read-modify-write, rekam 6 lama tetap ada. Proses membersihkan volume
   in-memory ke 100 (`app_flow.c:852-853`), tetapi boot berikutnya memuat
   volume lama dari rekam 6 (`vertical_slice.c:2649-2653`). Verifier
   `RESET-TO-DEFAULT` saat ini tidak mengecek volume setelah relaunch.
   Perbaikan: simpan `BOUNCE_AUDIO_VOLUME_DEFAULT` pada jalur reset dan
   tambahkan regresi reset→restart (termasuk kasus volume tersimpan `0`).
2. **MEDIUM — referensi dokumen rusak.** `vertical_slice.c:28918` menunjuk
   `reverse/KEYPAD-GODMODE-ALIAS-AUDIT.md` yang tidak pernah ada di worktree
   maupun git.
3. **MEDIUM — G13 pause masih PARTIAL** (Escape-from-PAUSE menyisakan runtime;
   `input.pause` tanpa konsumen). Tidak merusak save, tetapi user-visible.
4. **MEDIUM — audibilitas audio belum terbukti** tanpa hardware ALSA; host
   errors 141 B pada `check-audio-runtime` sudah diketahui. Perlu matriks
   dukungan backend yang jujur di release notes.
5. **MEDIUM — hygiene rilis:** README masih menyatakan WIP; commit lokal belum
   di-push; tidak ada CI. Biner `*_check` hasil gate sudah dibersihkan.
6. **LOW — penyimpangan yang diterima/didokumentasikan:** G6, G9, G10, G12,
   G14, serta benturan ID BL-004/BL-006 dan snapshot LKT yang bertanggal.

Rekomendasi: perbaiki (1) dan (2), beri keputusan owner untuk (3), lalu
jalankan ulang gate sebelum rilis. Untuk private beta, cantumkan (3)–(6)
secara terbuka sebagai batasan yang diketahui.
