[English](PLAN.md) | Bahasa Indonesia

# Rencana

Status per 2026-11-30. Core dan komponen dapat dibangun di sini; permukaan Pawn
dan kunci kebijakan belum. Berkas ini mencantumkan gap, bukan mengabaikannya.

## Deliverable

| ID | Deliverable | Path | State |
| --- | --- | --- | --- |
| D1 | Core portabel, C++17, tanpa tipe SDK | `src/core/guard.cpp`, `include/guard/core.hpp` | built and tested |
| D2 | Unit test core, tanpa framework pihak ketiga | `tests/main.cpp` | built and tested, 90 checks |
| D3 | Adapter komponen open.mp | `platforms/openmp/guard.cpp` | built and load tested, 8 native terdaftar |
| D4 | Include Pawn | `pawn/guard.inc` | built and tested dengan pawncc 3.10.11 |
| D5 | Script build dan load | `scripts/test.sh`, `scripts/build-openmp.sh` | built and tested |
| D6 | Kebijakan `guard.ini` (log, kick, reject limit, allow unknown) | `examples/guard.ini` saja | not started |
| D7 | Dokumentasi | `README.md`, `docs/` | built and tested |

## Pekerjaan terbuka

1. Belum ada uji perilaku di server berjalan. Memerlukan instance open.mp dan
   client 0.3.7 stock; kriteria: respons palsu ditolak sementara alur normal
   tidak terganggu.
2. Body hash disimpan bersama catatan pending dan tidak pernah dibandingkan.
   Nilainya dicadangkan untuk diagnostik dan akan dihapus bila tidak terpakai
   pada 1.0.
3. `Guard_Accept` menerima `response`, `listitem`, dan `inputtext` lalu
   mengabaikannya, karena inti sudah memvalidasi rentang tersebut. Otorisasi di
   dalam dialog yang sah tetap berada di gamemode.
4. `GUARD_OPTIONAL` menghapus perlindungan secara sengaja. Script yang
   dikompilasi begitu tidak dijaga, dan aturan server perlu menyebutkannya.
5. Build i386 diuji di CI, bukan di host deployment.

## Milestone

### M0: core dan dokumentasi

Selesai. `./scripts/test.sh` melaporkan `90 checks, 0 failures`. Pemindaian
ASCII pada dokumentasi bersih.

### M1: melengkapi permukaan Pawn

Kriteria penerimaan:

- Setiap native yang dideklarasikan pada include terdaftar oleh adapter, atau
  dihapus dari include.
- Script memanggil setiap native tanpa error native.
- `Guard_ShowDialog` pada include memanggil native yang terdaftar, atau native
  tersebut dihapus dan stock memakai `Guard_RecordDialog`.
- `"$PAWNCC" -i pawn examples/example.pwn` berhasil dikompilasi tanpa error.
- Build `GUARD_OPTIONAL` tetap dapat dikompilasi dan berjalan tanpa komponen.
- `Guard_SetMaxAge` memiliki satu satuan pada include, adapter, dan dokumen.

### M2: kebijakan penolakan

Kriteria penerimaan:

- Komponen membaca `guard.ini` saat pemuatan dan mencatat nilai efektif ke log.
- `on_reject=log` menulis satu baris per penolakan dengan player id, dialog id,
  verdict, dan jumlah penolakan.
- `reject_limit` melakukan kick satu kali ketika jumlah mencapai batas, bukan
  pada setiap penolakan berikutnya.
- `allow_unknown=1` menerima dialog yang tidak tercatat; `0` menolaknya.
- Berkas yang hilang atau tidak valid kembali ke default yang didokumentasikan
  dan mencatat satu peringatan.

### M3: rilis

Kriteria penerimaan:

- Tabel status README tidak memiliki baris `not started`.
- Empat gap terbuka yang tersisa tercantum pada Limits, bukan hanya di sini.
- Dokumentasi sesuai dengan himpunan native yang terdaftar secara tepat.

## Rencana uji

Kasus core yang ada (`tests/main.cpp`), seluruhnya lulus:

| Kasus | Harapan |
| --- | --- |
| accept_on_match | terima, pending masih dapat dibaca |
| mismatch_keeps_pending | mismatch, pending dapat dipakai setelahnya |
| open_replaces_pending | id baru pending, id lama mismatch |
| expired | 29.5 s diterima, 30 s dan sesudahnya kedaluwarsa; batas default 300 s |
| replay | accept kedua adalah replay, counter bertambah |
| non_one_shot | accept berulang, lalu one-shot mengonsumsi |
| allowlist | id yang diizinkan diterima berulang, tanpa counter; open mengaktifkan ulang |
| players_isolated | pending dan allow-list per pemain |
| disconnect_reset | remove menghapus state; Reset memulihkan umur default |
| counters | jumlah per pemain dan total |
| max_age_zero | saat yang sama kedaluwarsa; nilai negatif dibatasi |

Pengujian yang belum ada:

| Area | Kasus | Harapan |
| --- | --- | --- |
| Pawn | include terkompilasi, normal dan `GUARD_OPTIONAL` | tanpa error, tanpa peringatan |
| Pawn | setiap native yang dideklarasikan include dipanggil satu kali | tanpa error native |
| Component | dialog tercatat, id benar | `true` satu kali |
| Component | id palsu, tanpa pending, replay, kedaluwarsa | `false`, counter bertambah |
| Component | disconnect lalu reconnect | tanpa pending, counter 0 |
| Units | nilai `Guard_SetMaxAge` ditafsirkan satu kali | umur dalam detik atau ms, bukan keduanya |
| Policy | `on_reject=log` dan `reject_limit` | satu baris log, satu kick pada batas |
| Hash | FNV-1a atas caption + 0x1f + body | nilai harapan yang stabil |

## Risiko

| Risiko | Dampak | Mitigasi |
| --- | --- | --- |
| Native dideklarasikan tetapi tidak terdaftar | Script gagal saat load | CI mengompilasi include dan load test memeriksa library |
| Satuan max age bergeser lagi | Kesalahan 1000x ke salah satu arah | Satu satuan di semua tempat: milidetik di Pawn dan ini, detik di core |
| `allow_unknown` tertinggal 1 di produksi | Dialog tanpa catatan tetap tidak dijaga | Didokumentasikan sebagai setelan rollout; setel 0 setelah migrasi selesai |
| Satu slot pending | Membuka dialog kedua membatalkan yang pertama | Dokumentasikan; gamemode menampilkan satu dialog pada satu waktu |
| Tanpa parser kebijakan | Operator mengharapkan kick saat penolakan | README menyatakan kebijakan belum ada; M2 |
| Pawn belum diuji | Script gagal hanya pada server aktif | Tambahkan pawncc ke lingkungan uji |
| Dokumen menyimpang dari kode | Tabel native tidak benar | Jalankan ulang perintah status sebelum setiap rilis |

## Definition of done

- Setiap native yang dideklarasikan pada include terdaftar, atau dihapus dari
  include; dokumen sesuai.
- `./scripts/test.sh` dan `./scripts/build-openmp.sh` lulus dari working tree
  yang bersih.
- Uji kompilasi Pawn berjalan di repositori dan lulus.
- `guard.ini` diurai, atau berkas dihapus dan default didokumentasikan sebagai
  satu-satunya konfigurasi.
- Baris status README memuat perintah yang dijalankan, dengan keluarannya
  ditempelkan ke berkas ini.
- Tidak ada angka pada dokumen yang disajikan sebagai hasil pengukuran kecuali
  dihasilkan oleh suatu perintah.
