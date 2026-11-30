[English](API.md) | Bahasa Indonesia

# API

Simbol yang diekspos oleh `pawn/guard.inc` dan `include/guard/core.hpp`.

```pawn
#include <guard>
```

`guard.inc` menyertakan `<a_samp>` bila `_INC_open_mp` tidak didefinisikan.
Definisikan `GUARD_OPTIONAL` sebelum include untuk menggantikan setiap native
dengan stock tanpa efek.

## Permukaan Pawn

Seluruh delapan native terdaftar pada komponen.

| Simbol | Jenis | Perilaku |
| --- | --- | --- |
| `Guard_RecordDialog(playerid, dialogid)` | native | Mengingat `dialogid` sebagai dialog pending, menggantikan yang sebelumnya. |
| `Guard_ShowDialog(playerid, dialogid, style, title, body, button1, button2)` | stock | Memanggil `Guard_RecordDialog`, lalu `ShowPlayerDialog`. Mengembalikan hasil penampilan. |
| `Guard_Accept(playerid, dialogid, response, listitem, inputtext[])` | native | `true` bila dialog pending cocok, lebih muda dari max age, dan belum dikonsumsi. Memakai `playerid` dan `dialogid`; argumen lain sudah divalidasi inti sebelum titik ini. |
| `Guard_Allow(playerid, dialogid)` | native | Menambahkan id ke allow-list pemain dan menghapusnya dari slot pending bila ada. |
| `Guard_SetMaxAge(ms)` | native | Menetapkan max age untuk seluruh pemain, sekarang dan berikutnya. Milidetik. Nilai negatif atau NaN mengembalikan `false`. |
| `Guard_GetRejects(playerid)` | native | Jumlah penolakan sejak connect. |
| `Guard_ResetPlayer(playerid)` | native | Menghapus pending, allow-list, counter, dan max age pemain. |
| `Guard_GetPending(playerid)` | native | Dialog id pending, atau `-1`. |
| `Guard_GetVersion()` | native | `major*10000 + minor*100 + patch`; `100` untuk 0.1.0. |

`GUARD_VERSION` bernilai `10000` (tanpa patch); nilai dari native yang menjadi
acuan.

## Semantik

```
pending: { dialog_id, shown_at_s, consumed } atau tidak ada
allow:   himpunan dialog id untuk pemain ini
rejects: bilangan sejak connect
max_age: milidetik dari guard.ini, global
```

Urutan keputusan `Guard_Accept`:

1. Id ada di allow-set: terima; pengulangan tetap diterima.
2. Tidak ada dialog pending: tolak, kecuali `allow_unknown=1`.
3. Id pending berbeda: tolak; dialog pending tetap dapat dipakai.
4. Pending sudah dikonsumsi: tolak.
5. `now - shown_at >= max_age`: tolak; umur yang sama sudah basi.
6. Terima dan konsumsi.

Penolakan menambah counter dan menghasilkan satu baris log. Dengan
`on_reject=kick`, mencapai `reject_limit` menendang pemain.

Membuka dialog kedua sebelum yang pertama dijawab menggantikan catatan, sehingga
respons untuk id lama menjadi mismatch. Membuka id yang ada di allow-list
mengembalikannya menjadi pending.

## Core C++

`guard::PlayerGuard`:

| Method | Kontrak |
| --- | --- |
| `Open(id, now_s, body_hash)` | Menggantikan pending, menghapus consumed, mengeluarkan dari allow-set. |
| `Allow(id)` | Menambahkan ke allow-set; menghapus pending bila id tersebut sama. |
| `SetMaxAge(seconds)` | Membatasi nilai negatif menjadi 0. |
| `Evaluate(id, now_s, one_shot)` | Mengembalikan `Verdict`; menambah rejects pada setiap non-accept; mengonsumsi saat one-shot. |
| `rejects()`, `pending_id()` | Counter; id pending atau `-1`. |
| `Reset()` | Menghapus pending, allow-set, counter; memulihkan 300 detik. |

`guard::GuardManager`: `Add(id)` idempoten dengan pointer stabil, `Remove(id)`,
`Find(id)`, `rejects_total()`, `size()`, `SetMaxAge(seconds)` untuk pemain yang
ada dan berikutnya, `PendingId(id)`.

`guard::Verdict`: `Accept`, `NoPending`, `Mismatch`, `Expired`, `Replay`.

Core tidak memakai locking; seluruh pemanggilan diharapkan pada thread server.

## Konfigurasi

`guard.ini`, bagian `[guard]`, dibaca sekali saat load.

| Kunci | Default | Efek |
| --- | --- | --- |
| `max_age_ms` | `300000` | Respons yang lebih tua ditolak |
| `allow_unknown` | `1` | Respons tanpa catatan diterima (aman untuk rollout) |
| `on_reject` | `log` | `log` menulis satu baris per penolakan; `kick` juga menendang pada batas |
| `reject_limit` | `5` | Penolakan sebelum tendangan bila `on_reject=kick` |

Kunci tak dikenal dan nilai tidak valid dicatat pada log lalu diabaikan;
komponen mempertahankan default untuk kunci tersebut.

## Contoh

```pawn
Guard_ShowDialog(playerid, DIALOG_SHOP, DIALOG_STYLE_LIST,
    "Shop", body, "Buy", "Close");

public OnDialogResponse(playerid, dialogid, response, listitem, inputtext[])
{
    if (!Guard_Accept(playerid, dialogid, response, listitem, inputtext))
    {
        return 0;
    }

    if (dialogid == DIALOG_SHOP)
    {
        // logika pembelian
        return 1;
    }
    return 0;
}
```

```pawn
Guard_Allow(playerid, DIALOG_FOOTER);   // ditampilkan di luar wrapper
Guard_SetMaxAge(120000.0);              // 120 detik untuk semua pemain
```

Mode tanpa efek:

```pawn
#define GUARD_OPTIONAL
#include <guard>
```

`Guard_Accept` mengembalikan `true`, `Guard_GetRejects` mengembalikan `0`,
`Guard_GetPending` mengembalikan `0`, `Guard_GetVersion` mengembalikan `0`.

## Kesalahan

| Kondisi | Hasil |
| --- | --- |
| `playerid` tidak dikenal | Error Pawn dari pawn-natives |
| `Guard_SetMaxAge` negatif atau NaN | `false`, tidak ada perubahan |
| `Guard_Accept` tanpa pending, `allow_unknown=0` | `false`, counter +1 |
| `Guard_Accept` dengan id pending berbeda | `false`, counter +1, pending dipertahankan |
| `Guard_Accept` setelah konsumsi | `false`, counter +1 |
| `Guard_Accept` pada atau setelah max age | `false`, counter +1 |
