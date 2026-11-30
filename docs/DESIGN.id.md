[English](DESIGN.md) | Bahasa Indonesia

# Desain

Guard adalah mesin state kecil di depan handler dialog gamemode. Dokumen ini
mencakup hal yang sudah ditegakkan open.mp, alasan guard berada di sisi Pawn,
state yang disimpan, dan hal yang masih belum tersedia. Status dan bukti berada
pada `README.md`; daftar simbol berada pada `docs/API.md`.

## Yang sudah ditegakkan open.mp

`Server/Components/Dialogs/dialog.cpp` memvalidasi setiap respons pada
`DialogsComponent::DialogResponseHandler::onReceive` sebelum mengirim
`PlayerDialogEventHandler::onDialogResponse`.

| Input client | Pemeriksaan pada dialog.cpp | Hasil |
| --- | --- | --- |
| Dialog id berbeda dari id aktif | perbandingan `getActiveID()` | dibuang, tanpa callback |
| Respons kedua untuk dialog yang sama | id aktif dihapus sebelum pengiriman | dibuang, tanpa callback |
| Nilai respons di luar 0..1 | pemeriksaan rentang | dibuang, tanpa callback |
| List item di luar rentang body | jumlah baris untuk style list | dibuang, tanpa callback |
| List item diatur pada style non-list | pemeriksaan style | dibuang, tanpa callback |

Tidak satu pun dari pemeriksaan tersebut mencapai Pawn. Menduplikasinya di
dalam guard akan menambah kode tanpa menambah keputusan, sehingga guard dimulai
dari state yang tidak disimpan oleh inti: apakah sebuah dialog pernah
ditampilkan, kapan, dan apakah sudah dijawab.

## Alasan guard berada di sisi Pawn

`PlayerDialogEventHandler::onDialogResponse` mengembalikan `void`. Dispatcher
komponen memanggil setiap handler yang terdaftar dan mengabaikan hasil apa pun,
sehingga komponen tidak dapat membatalkan callback Pawn atau menghentikan
handler yang sudah berjalan. Kick dari handler komponen tidak membatalkan
handler yang sudah melihat respons, dan urutan pengiriman tidak dijamin.

Satu-satunya titik pemeriksaan yang dapat menghalangi handler berada di atas
handler tersebut, yaitu di dalam gamemode:

```pawn
public OnDialogResponse(playerid, dialogid, response, listitem, inputtext[])
{
    if (!Guard_Accept(playerid, dialogid, response, listitem, inputtext)) return 0;
    // handlers below never see a rejected response
}
```

`Guard_Accept` adalah native yang mengembalikan bool. Pembatalan event tidak
diperlukan. Biayanya adalah satu baris manual di gamemode; manfaatnya adalah
early return tersebut dapat ditegakkan dan terlihat di dalam script.

Inti juga menghapus id dialog aktif sebelum mengirim callback. Saat
`OnDialogResponse` berjalan, `IPlayerDialogData` melaporkan tidak ada dialog
aktif. Karena itu guard tidak dapat menanyakan kepada server apa yang
ditampilkan pada saat respons; guard harus mencatatnya lebih dahulu. Itulah
alasan catatan pending beserta timestamp-nya ada.

## Model state

`include/guard/core.hpp`, tanpa tipe SDK:

```cpp
struct Pending {
    int dialog_id = 0;
    double shown_at_s = 0.0;
    unsigned body_hash = 0;
    bool consumed = false;
};

class PlayerGuard {
    Pending pending_{};
    bool has_pending_ = false;
    double max_age_s_ = 300.0;   // kDefaultMaxAgeS
    std::set<int> allow_;
    int rejects_ = 0;
};

class GuardManager {
    std::map<int, std::unique_ptr<PlayerGuard>> players_;
};
```

Satu dialog pending per pemain, bukan satu per dialog id. `Open` kedua
menggantikan yang pertama; id lama tidak dapat diterima lagi dan menghasilkan
mismatch. `GuardManager::Add` bersifat idempoten dan mengembalikan pointer yang
sama sampai `Remove`, dan hal ini aman karena `std::map` menjaga alamat elemen
tetap stabil.

`now_s` adalah parameter pada setiap pemanggilan yang memerlukan waktu. Adapter
memberikan detik `steady_clock` sejak komponen mulai; pengujian memberikan nilai
sintetis. Core tidak memiliki clock, thread, maupun timer.

Memori adalah satu `PlayerGuard` per pemain yang terhubung ditambah satu entri
`Policy` pada adapter. Kedaluwarsa dievaluasi secara lazy saat accept; tidak ada
pemindaian catatan.

## Urutan keputusan pada Evaluate

`PlayerGuard::Evaluate(dialog_id, now_s, one_shot)` mengembalikan `Verdict`.
Urutannya tetap dan dicakup oleh `tests/main.cpp`.

1. Dialog id berada pada allow-set pemain: `Accept`. Pemanggilan berulang tetap
   diterima; tidak ada yang dikonsumsi.
2. Tidak ada dialog pending: `NoPending`.
3. Id pending berbeda: `Mismatch`. Dialog pending tetap dapat dipakai.
4. Pending sudah dikonsumsi: `Replay`.
5. `now_s - shown_at_s >= max_age_s_`: `Expired`. Batas bersifat inklusif; umur
   yang sama dengan max age sudah basi. Umur negatif akibat clock bergerak
   mundur diperlakukan sebagai baru.
6. Selain itu `Accept`; `consumed = true` hanya diatur bila `one_shot` bernilai
   true.

`NoPending`, `Mismatch`, `Replay`, dan `Expired` masing-masing menambah counter
penolakan pemain. `Accept` tidak. Tidak ada jendela waktu dan tidak ada decay.

## Pencatatan

Native `Guard_ShowDialog` yang terdaftar pada adapter menerima `(player,
dialog_id, caption, body, one_shot)`. Native ini menghitung hash FNV-1a 32-bit
atas `caption + 0x1f + body`, memanggil `PlayerGuard::Open`, dan menyimpan flag
one-shot pada `Policy` per pemain. Native ini tidak menampilkan dialog; namanya
merupakan warisan historis.

`Guard_ShowDialog` pada include adalah stock Pawn dengan `(playerid, dialogid,
style, title, body, button1, button2)`. Stock tersebut memanggil
`Guard_RecordDialog(playerid, dialogid)` lalu `ShowPlayerDialog`.
`Guard_RecordDialog` didaftarkan oleh adapter, sehingga stock tersebut mencatat
lalu menampilkan. `examples/example.pwn` memakai stock itu.

Pembagian yang dituju adalah: stock menampilkan, komponen mencatat. Adapter
tidak dapat melihat style atau button karena signature native-nya tidak memiliki
parameter tersebut, sehingga catatan hanya menyimpan id, waktu, dan body hash.

Hash disimpan tetapi tidak pernah dibandingkan. `Evaluate` tidak membaca
`body_hash`, dan respons tidak membawa body untuk dibandingkan. Nilai ini
disiapkan untuk diagnostik; nilai ini tidak membuat dialog id yang dipakai ulang
menjadi aman.

## One-shot

`one_shot = true` adalah kebijakan default dan satu-satunya mode yang dapat
dicapai dari stock include. Respons pertama yang diterima mengonsumsi catatan;
respons berikutnya untuk id yang sama mengembalikan `Replay`. `one_shot = false`
menerima berulang sampai max age atau `Open` baru. Flag tersebut diberikan kepada
native adapter, bukan kepada stock include.

## Allow-list

`Guard_Allow(playerid, dialogid)` menambahkan id ke allow-set pemain tersebut.
Id yang tercantum pada allow-list melewati pemeriksaan pending, kedaluwarsa, dan
one-shot, serta tidak pernah menambah counter. Mengizinkan id yang sedang
pending akan menghapus slot pending. `Open` pada id yang diizinkan menghapusnya
dari allow-set, sehingga pembukaan eksplisit mengaktifkan kembali id tersebut.

Daftar bersifat per pemain. Daftar tidak dipersistenkan dan dihapus oleh
`Guard_ResetPlayer` atau disconnect.

## Counter dan kebijakan

Setiap pemain memiliki satu counter penolakan sejak connect. `Guard_GetRejects`
mengembalikan nilai tersebut; disconnect dan `Guard_ResetPlayer` menghapusnya.
`GuardManager::rejects_total` menjumlahkan seluruh pemain untuk pengujian.

Setiap penolakan ditulis ke log, dan `guard.ini` menentukan apakah mencapai
`reject_limit` juga menendang. `allow_unknown` mengatur apakah respons tanpa
catatan diterima, sehingga gamemode yang belum sepenuhnya dimigrasikan tetap
berjalan selama rollout.

## Alternatif yang ditolak

- Menegakkan di dalam `onDialogResponse` dan melakukan kick di sana. Tidak dapat
  membatalkan event Pawn; handler berjalan lebih dahulu. Cara ini juga membuat
  guard bergantung pada urutan pengiriman.
- Menyisipkan nonce ke dalam dialog dan mewajibkannya pada respons. Protokol
  respons tidak memiliki field untuk itu dan akan memerlukan perubahan client.
- Mencatat secara otomatis dengan hook pada RPC show yang keluar. Cara ini
  mengikat komponen pada tata letak field RakNet dan pada urutan registrasi,
  serta melewatkan dialog yang ditampilkan melalui jalur lain.
- Menyimpan catatan per dialog id. Pemain hanya memiliki satu dialog aktif pada
  satu waktu, sehingga satu slot cukup dan membuat perilaku penggantian menjadi
  eksplisit.

## Batas sumber daya

Satu catatan pending, satu allow-set, dan satu counter per pemain yang
terhubung; satu entri policy per pemain pada adapter. Tidak ada alokasi per
respons selain salinan argumen Pawn. Tidak ada thread timer. State dihapus saat
disconnect dan saat komponen di-unload.

## Batasan

Daftar otoritatif berada pada `README.md`. Batasan yang relevan bagi desain:

- Bypass dapat terjadi dengan memanggil handler sebelum `Guard_Accept`.
- Dialog kedua yang dibuka sebelum ada respons membatalkan id pertama.
- Body hash tidak diperiksa, sehingga dua penampilan dengan satu id tidak dapat
  dibedakan.
- Kedaluwarsa bergantung pada steady clock; langkah mundur dianggap sebagai
  baru.
- Kunci kebijakan hanya ada pada berkas contoh, tidak pada komponen yang
  berjalan.
