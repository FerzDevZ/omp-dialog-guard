# omp-dialog-guard

[English](README.md) | Bahasa Indonesia

Pencatat dialog per pemain dan gate respons untuk open.mp 1.6.x.

## Tujuan

Komponen mencatat dialog yang ditampilkan kepada setiap pemain. `Guard_Accept`
menolak respons yang tidak memiliki catatan, menyebut dialog id berbeda, tiba
setelah max age, atau mengulang dialog one-shot yang sudah dijawab.

Satu baris di awal `OnDialogResponse` mengendalikan seluruh handler di bawahnya,
sehingga ratusan dialog id dalam gamemode tidak perlu memeriksa sendiri.

Yang sudah dilakukan open.mp tanpa komponen ini: respons dengan id yang bukan
dialog aktif dibuang, respons kedua untuk dialog yang sama dibuang, dan list item
di luar rentang body atau dengan gaya yang salah dibuang
(`Server/Components/Dialogs/dialog.cpp`). Guard menambahkan state yang tidak
disimpan inti: catatan per pemain beserta waktu pembukaan, kedaluwarsa max age,
konsumsi one-shot, allow-list, dan counter penolakan yang dapat menulis log atau
menendang.

## Status

Terverifikasi pada 2026-11-30 di repositori ini.

| Bagian | Keadaan | Bukti |
| --- | --- | --- |
| Core portabel | built and tested | `./scripts/test.sh` -> `90 checks, 0 failures` |
| Komponen open.mp | built and load tested | `./scripts/build-openmp.sh` -> `name=DialogGuard version=0.1.0 uid=4919985021302865921` |
| Include Pawn dan contoh | built and tested | `pawncc 3.10.11` -> exit 0, 0 error |
| Kebijakan `guard.ini` | built and tested | dibaca saat load; nilai tidak valid dicatat dan diabaikan |
| Perilaku di server berjalan | not started | memerlukan server dan client 0.3.7 stock |

Delapan native terdaftar: `Guard_RecordDialog`, `Guard_Accept`, `Guard_Allow`,
`Guard_SetMaxAge`, `Guard_GetRejects`, `Guard_ResetPlayer`, `Guard_GetPending`,
`Guard_GetVersion`. `Guard_ShowDialog` adalah stock Pawn yang mencatat lalu
memanggil `ShowPlayerDialog`, bukan native.

## Pemasangan

```sh
./scripts/build-openmp.sh          # 64-bit; tambahkan --32 untuk build server
cp build/DialogGuard.so /path/to/server/components/
cp pawn/guard.inc       /path/to/pawncc/includes/
cp examples/guard.ini   /path/to/server/
```

Log server memuat `[DialogGuard] loaded, max_age=300000 ms, on_reject=log`.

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

Script yang juga harus berjalan tanpa komponen:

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
./scripts/test.sh              # core dan 90 pemeriksaan
./scripts/build-openmp.sh      # komponen x86_64 + uji muat dlopen
./scripts/build-openmp.sh --32 # komponen i386, butuh g++-multilib
```

## Dokumen

| Dokumen | Isi |
| --- | --- |
| `docs/INTEGRATION.id.md` | migrasi bertahap, rollout, verifikasi, penanganan masalah |
| `docs/DESIGN.id.md` | yang divalidasi inti, model state, urutan keputusan |
| `docs/API.id.md` | native, semantik, konfigurasi |
| `docs/PLAN.id.md` | sisa pekerjaan dan risiko |
| `docs/SDK-NOTES.md` | fakta dispatch dengan kutipan file:line |
| `README.md` | versi Inggris dari dokumen ini |

## Batas

- Guard tidak dapat mencegah client memilih list item lain di dalam dialog yang
  memang terbuka. Itu otorisasi di gamemode.
- Perlindungan hanya berlaku di tempat `Guard_Accept` dipanggil. Script yang
  melewati baris tersebut tidak dijaga.
- Komponen tidak mencegat RPC; open.mp sudah membuang id tak dikenal sebelum
  komponen mana pun melihatnya, karena itu gate berada di Pawn.

## Lisensi

MIT. Lihat `LICENSE`.
