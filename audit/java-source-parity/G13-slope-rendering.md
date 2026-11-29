# G13 — Rotated sprite orientation (slope / hoop tiles)

## Status: RESOLVED (2026-11-29)

## Deskripsi
Tile slope (ID 30–37) dan potongan hoop/ring yang diputar (sprite 29–44)
terlihat "terbalik". Observasi awal menyalahkan pemetaan atlas; setelah
pemeriksaan piksel, diagnosis itu salah.

## Root Cause (koreksi)
Mapping atlas sudah benar dan identik dengan BASE-001:

- `objects_nm.png` tile `(0,0)` dan `(0,2)` adalah **wedge diagonal 12×12**,
  bukan bola/kotak penuh. Piksel non-transparan memenuhi `x + y >= 11`.
- `visual_build_sprites()` sprite 55/59/63 memakai atlas tersebut dengan
  warna latar sky/water/transparent; rotasi 56–58/60–62/64–66 mengikuti
  sprite dasar yang sama.
- Tabel `tile_front_sprites` / `tile_back_sprites` sama persis dengan
  `d.a` / `d.b` di BASE-001; hoop 13–28 juga memakai tabel itu.

Masalah ada di `visual_source_coordinate()` (`visual_assets.c`): cabang
`ROTATE_90` dan `ROTATE_270` tertukar arah. Implementasi lama memetakan
`ROTATE_90` ke rotasi **clockwise**, sementara BASE-001 `b.java:28-36`
dan EXT-007 (Nokia UI API 1.1 `DirectGraphics`, registry
`reverse/EXTERNAL-SOURCES-REGISTRY.md`) menyatakan rotasi
**counter-clockwise**. Akibatnya semua konsumen transform terinvert:
potongan hoop 29–44, slope 56–66, thorns/pumper/gravity/jump arah.

## Perbaikan
`ROTATE_90` sekarang mengambil sampel `source(h-1-y, x)`; `ROTATE_270` adalah
inversnya. EXT-007 hanya dipakai untuk kontrak arah API dan tidak
menggantikan BASE-001; konfliknya dicatat di registry (append-only).

Regresi: `visual_verify_rotation_corners()` di `bounce_visual_assets_verify()`
memeriksa mask 4 sudut untuk sprite 55–58, 59–62 dan 63–66:
`14 / 11 / 7 / 13` untuk base / CCW90 / 180 / CCW270. Kontrol mutasi
dengan cabang lama menghasilkan `13` untuk sprite 56 dan `11` untuk 58,
dan `make -C native/app check` gagal dengan
`original visual asset verification failed`; setelah perbaikan rc=0,
stderr kosong.

## Dampak
- **Visual only** — collision/physics slope sudah benar
  (`collision_query.c` menangani tile 30–37 lewat respon u/v) dan tidak diubah.
- Galeri screenshot diregenerasi setelah perubahan render path.

## Catatan
Ticket ini berbeda dari G13 di BASE-001 (`audit-report.md`), yaitu isu
PARTIAL Escape-from-pause / `input.pause` yang tidak dikonsumsi. Jangan
menggabungkan keduanya.

---
Created: 2026-10-23
Resolved: 2026-11-29
Related: BASE-001 audit (visual rendering not in scope), EXT-007
