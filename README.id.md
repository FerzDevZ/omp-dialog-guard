# omp-dialog-guard

[English](README.md) | Bahasa Indonesia

Pencatat dialog per pemain dan gate respons untuk open.mp 1.6.x. Dikirim sebagai
plugin SA-MP legacy, yaitu bentuk yang dapat dimuat pada binary rilis resmi.

## Tujuan

Guard mencatat dialog yang ditampilkan kepada setiap pemain. `Guard_Accept`
menolak respons yang tidak memiliki catatan, menyebut dialog id yang berbeda,
tiba setelah max age yang dikonfigurasi, atau mengulang dialog one-shot yang
sudah dijawab.

Satu baris di awal `OnDialogResponse` mengendalikan setiap handler di bawahnya,
sehingga ratusan dialog id dalam sebuah gamemode tidak perlu memeriksa sendiri.

Yang sudah dilakukan open.mp tanpa plugin ini: respons yang id-nya bukan dialog
aktif dibuang, respons kedua untuk dialog tersebut dibuang, dan list item di luar
rentang body atau dengan gaya yang salah dibuang
(`Server/Components/Dialogs/dialog.cpp`). Guard menambahkan state yang tidak
disimpan oleh inti: catatan per pemain beserta waktu pembukaan, kedaluwarsa max
age, konsumsi one-shot, allow-list, dan counter penolakan yang dapat menulis log
atau menendang pemain.

## Status

Terverifikasi pada 2026-11-30 di repositori ini.

| Bagian | Keadaan | Bukti |
| --- | --- | --- |
| Core portabel | dibangun dan diuji | `./scripts/test.sh` -> `90 checks, 0 failures` |
| Parser `guard.ini` | dibangun dan diuji | `./scripts/test.sh` -> `36 checks, 0 failures` |
| Include dan contoh Pawn | dibangun dan diuji | `pawncc 3.10.11` -> exit 0, 0 error |
| Plugin legacy (didukung) | dibangun; build i386 dan uji muat server dijalankan di CI | `scripts/build-plugin.sh`, `scripts/smoke-server.sh` |
| Komponen C++ | dapat dibangun, mengalami crash pada binary i386 resmi 1.6.7.3218 | `docs/ABI.md` |
| Perilaku dengan pemain sungguhan | belum dimulai | memerlukan server dan client 0.3.7 stock |

Delapan native didaftarkan oleh kedua backend: `Guard_RecordDialog`,
`Guard_Accept`, `Guard_Allow`, `Guard_SetMaxAge`, `Guard_GetRejects`,
`Guard_ResetPlayer`, `Guard_GetPending`, `Guard_GetVersion`. `Guard_ShowDialog`
adalah stock Pawn yang mencatat lalu memanggil `ShowPlayerDialog`, bukan native.

Mengapa plugin dan bukan komponen: komponen yang dibangun dengan toolchain yang
lebih baru mengalami segfault di dalam binary rilis, tepatnya di
`Core::loadComponent`, sebelum satu pun native dijalankan. Hal yang sama terjadi
pada komponen minimal sepuluh baris, sehingga penyebabnya adalah ketidakcocokan
ABI, bukan logika aplikasi. `docs/ABI.md` mencatat bukti, hal yang tidak dicakup
oleh uji muat in-process, dan syarat agar komponen dapat digunakan kembali.

## Pemasangan

```sh
./scripts/build-plugin.sh                 # plugin legacy i386, memerlukan g++-multilib
cp build/DialogGuard.so /path/to/server/plugins/
cp pawn/guard.inc       /path/to/pawncc/includes/
cp examples/guard.ini   /path/to/server/
```

Daftarkan berkas tersebut ke open.mp agar dimuat sebagai plugin legacy, di
`config.json`:

```json
{ "pawn": { "legacy_plugins": ["DialogGuard.so"] } }
```

Log server memuat:

```
[DialogGuard] plugin loaded, max_age=300000 ms, on_reject=log
```

Build komponen (`scripts/build-openmp.sh`) tetap tersedia untuk lingkungan dengan
toolchain yang cocok. Pada binary rilis resmi, build tersebut tidak didukung;
lihat `docs/ABI.md`.

## Penggunaan

Untuk gamemode yang sudah berjalan dengan banyak titik pemanggilan dialog, ikuti
`docs/INTEGRATION.id.md`: di sana dijelaskan migrasi bertahap, saklar rollout,
dan uji yang dijalankan sebelum penegakan.

```pawn
#include <guard>

Guard_ShowDialog(playerid, DIALOG_SHOP, DIALOG_STYLE_LIST,
                 "Shop", body, "Buy", "Close");

public OnDialogResponse(playerid, dialogid, response, listitem, inputtext[])
{
    if (!Guard_Accept(playerid, dialogid, response, listitem, inputtext))
    {
        return 0;   // palsu, kedaluwarsa, atau berulang: tidak ada handler
    }

    switch (dialogid)
    {
        case DIALOG_SHOP: { /* ... */ }
    }
    return 1;
}
```

Dialog yang ditampilkan di luar wrapper dapat dinyatakan aman untuk sesi tersebut:

```pawn
Guard_Allow(playerid, DIALOG_FOOTER);
```

Script yang juga harus berjalan tanpa plugin:

```pawn
#define GUARD_OPTIONAL
#include <guard>
```

Setiap native menjadi stock tanpa efek; `Guard_Accept` mengembalikan true dan
perilaku script kembali seperti semula.

## Konfigurasi

`guard.ini`, bagian `[guard]`:

| Kunci | Default | Arti |
| --- | --- | --- |
| `max_age_ms` | 300000 | Respons yang lebih tua ditolak |
| `allow_unknown` | 1 | Menerima respons tanpa catatan (aman untuk rollout) |
| `on_reject` | log | `log` menulis satu baris per penolakan, `kick` juga menendang pada batas |
| `reject_limit` | 5 | Jumlah penolakan sebelum tendangan, bila `on_reject=kick` |

Setel `allow_unknown=0` setelah seluruh dialog memakai `Guard_ShowDialog`. Dengan
nilai 1, jalur yang masih memanggil `ShowPlayerDialog` langsung tetap berjalan,
hanya tidak dijaga.

## Build dan pengujian

```sh
./scripts/test.sh              # core 90 pemeriksaan + parser 36 pemeriksaan
./scripts/build-plugin.sh      # plugin legacy i386, memerlukan g++-multilib
./scripts/smoke-server.sh --plugin   # memuatnya di omp-server sungguhan
./scripts/build-openmp.sh      # komponen, hanya untuk toolchain yang cocok
```

## Dokumen

| Dokumen | Isi |
| --- | --- |
| `docs/ABI.md` | crash komponen, bukti, dan jalur yang didukung |
| `docs/INTEGRATION.id.md` | migrasi bertahap, rollout, verifikasi, penanganan masalah |
| `docs/DESIGN.id.md` | yang divalidasi inti, model state, urutan keputusan |
| `docs/API.id.md` | native, semantik, konfigurasi |
| `docs/PLAN.id.md` | sisa pekerjaan dan risiko |
| `docs/SDK-NOTES.md` | fakta dispatch dengan kutipan file:line |
| `README.md` | versi Inggris dari dokumen ini |

## Batas

- Guard tidak dapat mencegah client memilih list item lain di dalam dialog yang
  memang terbuka. Itu merupakan otorisasi di gamemode.
- Perlindungan hanya ada di tempat `Guard_Accept` dipanggil. Script yang melewati
  baris tersebut tidak dijaga.
- Guard tidak mencegat RPC itu sendiri; open.mp menolak id yang tidak dikenal
  sebelum plugin mana pun melihatnya, karena itu gate berada di Pawn.
- Menolak respons yang sah sebelumnya menyebabkan client SAMP Unity 0.3.7 hang.
  Jalankan dengan `on_reject=log` dan `allow_unknown=1` sampai counter tetap nol.

## Lisensi

MIT. Lihat `LICENSE`.
