# Panduan integrasi

[English](INTEGRATION.md) | Bahasa Indonesia

Untuk developer yang menambahkan guard ke gamemode yang sudah memiliki banyak
titik pemanggilan dialog.

## 1. Persyaratan

- open.mp 1.6.x, 32-bit pada host deployment.
- Gamemode dikompilasi dengan `pawncc` 3.10.11 atau lebih baru.
- Client 0.3.7 stock untuk pengujian. Tidak ada yang dipasang di client.

Guard dimuat sebagai plugin legacy melalui `pawn.legacy_plugins`. Binary rilis
tidak menyediakan ABI komponen, sehingga jalur komponen tidak didukung pada
binary tersebut; lihat [ABI.md](ABI.md) untuk penjelasan batas ABI-nya.

## 2. Build dan pemasangan

```sh
./scripts/build-openmp.sh --32
cp build/DialogGuard.so /path/to/server/plugins/
cp pawn/guard.inc       /path/to/pawno/include/     # sesuai direktori -i
cp examples/guard.ini   /path/to/server/            # di samping omp-server
```

Daftarkan plugin pada `config.json`, di samping `omp-server`:

```json
{
  "pawn": {
    "legacy_plugins": ["DialogGuard.so"]
  }
}
```

Jalankan server dan pastikan baris log berikut muncul:

```
[DialogGuard] loaded, max_age=600000 ms, on_reject=log
```

Bila baris tersebut tidak ada, plugin tidak dimuat. Periksa bahwa nama pada
`legacy_plugins` sama persis dengan berkas di `plugins/`, arsitektur sesuai
(`file DialogGuard.so`), dan pesan error dari server di atasnya. Direktori
`components/` tidak dipakai pada binary rilis.

## 3. Migrasi titik pemanggilan

Guard hanya melindungi dialog yang dicatatnya. Lakukan bertahap.

**Tahap A, include saja.** Tambahkan include lalu kompilasi. Belum ada perubahan
perilaku:

```pawn
#include <guard>
```

**Tahap B, kendalikan callback.** Tambahkan satu baris di awal
`OnDialogResponse`, sebelum switch atau handler mana pun:

```pawn
public OnDialogResponse(playerid, dialogid, response, listitem, inputtext[])
{
    if (!Guard_Accept(playerid, dialogid, response, listitem, inputtext))
    {
        return 0;
    }
    // handler yang sudah ada, tidak diubah
}
```

Dengan `allow_unknown=1` (default), setiap dialog yang belum dicatat tetap
diterima, sehingga tahap ini tidak mungkin merusak alur. Tahap ini hanya mulai
menghitung.

**Dengan YSI hooks**, panggil dari callback yang berjalan lebih dulu dan
teruskan hasilnya, atau tambahkan hook dengan prioritas tertinggi:

```pawn
hook OnDialogResponse(playerid, dialogid, response, listitem, inputtext[])
{
    if (!Guard_Accept(playerid, dialogid, response, listitem, inputtext))
    {
        return Y_HOOKS_BLOCK;
    }
    return Y_HOOKS_CONTINUE_RETURN_0;
}
```

Sesuaikan nama konstanta dengan versi YSI yang dipakai; syaratnya hanya respons
yang ditolak menghentikan seluruh hook di bawahnya.

**Tahap C, catat penampilan dialog.** Sisipkan `Guard_RecordDialog` di dalam
`ShowPlayerDialogTracked`, bukan pada setiap titik pemanggilan. Setiap dialog di
gamemode sudah melewati wrapper tersebut, sehingga satu sisipan mencatat
semuanya:

```pawn
stock ShowPlayerDialogTracked(playerid, dialogid, DIALOG_STYLE:style, const title[], const body[], const button1[], const button2[])
{
    Guard_RecordDialog(playerid, dialogid);
    return ShowPlayerDialog(playerid, dialogid, style, title, body, button1, button2);
}
```

Catat sistem yang memanggil `ShowPlayerDialog` langsung tanpa melewati wrapper.
Sistem tersebut tetap berjalan melalui `allow_unknown` sampai dimigrasikan.

**Dialog dari library** yang tidak ingin diubah: cukup dinyatakan sekali

```pawn
Guard_Allow(playerid, DIALOG_LIBRARY_LICENSE);
```

Id yang di-allow diterima tanpa catatan, termasuk pengulangan.

**Tahap D, penegakan.** Setelah daftar migrasi selesai, rollout 24 jam pada
Bagian 4 berjalan, dan counter penolakan bertahan di nol:

```ini
[guard]
allow_unknown = 0
on_reject = kick
reject_limit = 5
```

Jangan beralih ke `kick` selama masih ada penolakan di log; lihat peringatan
pada Bagian 4.

## 4. Rollout

Jalankan konfigurasi berikut selama 24 jam pertama setelah migrasi:

```ini
[guard]
allow_unknown = 1
max_age_ms = 600000
on_reject = log
reject_limit = 5
```

`allow_unknown=1` membuat dialog yang belum tercatat tetap diterima,
`max_age_ms=600000` memberi sepuluh menit untuk alur yang lambat, dan
`on_reject=log` hanya mencatat tanpa menendang. Pantau counter penolakan melalui
`/guardstat` dan log server selama periode tersebut.

Penegakan hanya diaktifkan bila counter penolakan tetap nol selama 24 jam itu.

**Peringatan:** respons sah yang ditolak pernah membuat client SAMP Unity 0.3.7
hang. Jangan aktifkan penegakan selama masih ada satu pun penolakan di log,
sekalipun terlihat seperti respons palsu.

## 5. Memastikan berfungsi

| Uji | Cara | Harapan |
| --- | --- | --- |
| Alur normal | Buka setiap dialog yang sudah dimigrasikan dan jawab | Tidak ada penolakan di log |
| Dialog tanpa catatan | Dengan `allow_unknown=0`, jawab dialog yang tidak lewat `ShowPlayerDialogTracked` | Ditolak, `no_pending` pada log |
| Id palsu | Kirim respons untuk dialog yang tidak pernah ditampilkan | Ditolak inti sebelum plugin; tidak ada yang sampai ke script |
| Jawaban ganda | Jawab dialog one-shot dua kali | Yang kedua ditolak, inti membuangnya sebelum dispatch |
| Kedaluwarsa | Set `max_age_ms=2000`, buka dialog, tunggu 5 detik, jawab | Ditolak, `expired` pada log |
| Counter | `/guardstat` setelah penolakan yang dipaksa | Counter bertambah satu |
| Tanpa plugin | Kompilasi dengan `GUARD_OPTIONAL`, hapus plugin dari `legacy_plugins` | Script dimuat, semua respons diterima |

Respons palsu sulit dibuat manual. Uji praktisnya memakai client yang dimodifikasi
atau alat paket; tanpa itu, uji kedaluwarsa dan `allow_unknown=0` melewati jalur
kode yang sama.

## 6. Penanganan masalah

| Gejala | Penyebab | Perbaikan |
| --- | --- | --- |
| Semua respons ditolak | `allow_unknown=0` padahal penampilan belum dimigrasikan | Setel 1, selesaikan migrasi, lalu 0 |
| `mismatch` pada dialog yang baru dibuka | Dua dialog dibuka sebelum yang pertama dijawab | Tampilkan satu dialog pada satu waktu, atau `Guard_Allow` id kedua |
| `expired` pada menu lambat | `max_age_ms` terlalu kecil untuk alur tersebut | Naikkan; 600000 berarti sepuluh menit |
| Script gagal dimuat dengan error native | Plugin tidak terdaftar atau arsitektur salah | Daftarkan `DialogGuard.so` pada `legacy_plugins` dan pasang berkas yang sesuai |
| Tidak ada baris log sama sekali | `on_reject` terbaca sebagai nilai lain | Gunakan tepat `log` atau `kick`; nilai lain dicatat loader |
| Penolakan muncul untuk dialog library | Library memanggil `ShowPlayerDialog` langsung | `Guard_Allow` id tersebut |

## 7. Rollback

Hapus baris `Guard_Accept`, atau kompilasi dengan `GUARD_OPTIONAL`. Keduanya
mengembalikan alur dialog seperti sebelum guard dipasang. Menghapus plugin tanpa
salah satu langkah itu membuat script gagal pada resolusi native, dan itu memang
disengaja: guard yang hilang tidak boleh diam-diam meloloskan semuanya.

## 8. Yang tidak dilakukan

- Tidak memvalidasi isi respons. Pemain yang sah membuka dialog tetap dapat
  memilih list item mana pun di dalamnya, atau mengetik teks apa pun. Otorisasi
  tetap di handler.
- Tidak menghentikan respons palsu sebelum mencapai inti. Inti sudah membuang id
  yang tidak aktif; guard menambah state yang tidak disimpan inti.
- Tidak menyimpan apa pun. State per sesi dan hilang saat disconnect.
- Tidak melindungi script yang dikompilasi dengan `GUARD_OPTIONAL`.
