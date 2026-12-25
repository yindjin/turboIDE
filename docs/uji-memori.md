# Uji memori turboIDE

RAM turboIDE 1.2.0 dibandingkan dengan 1.1.1. Kedua versi diukur di Mac yang sama dengan langkah yang sama
(25 Desember 2026). Semua angka dalam MB.

## Hasil di macOS

| Keadaan | 1.1.1 | 1.2.0 |
|---|--:|--:|
| Tanpa file | 38 | **32** |
| 1 file | 45–60 | **37** |
| Proyek + 3 file | 46–61 | **38** |
| Proyek + 10 file | 46–62 | **38** |
| Proyek + 30 file | 47–63 | **38** |
| File Java 1 MB | 58–72 | **39** |
| File Java 5 MB | 107 | **48** |
| Log 15 MB | 226 | **68** |
| Log 15 MB, setelah ditutup | 228 | **39** |
| Log 50 MB | 667 | **140** |
| Log 50 MB, setelah ditutup | 669 | **39** |
| Run program dengan 20.000 baris output | 48 | **40** |
| Jendela Git History terbuka | 75 | **51** |
| AI box menjalankan `claude` (tanpa RAM `claude` sendiri) | – | **42** |
| Selama mengetik tanpa henti | 132–147 | **123** |
| 3 detik setelah berhenti mengetik | 47–62 | **38** |

- Versi 1.1.1 memberi dua hasil yang berselisih ±15 MB untuk keadaan yang sama, jadi ditulis sebagai rentang. Penyebabnya
  ada di [perbaikan nomor 1](#perbaikan-dari-pengujian-ini).
- File kecil hampir tidak menambah RAM: 30 file sumber hanya +1 MB. File besar menambah ±2× ukurannya, satu byte untuk
  teks dan satu byte untuk warnanya.
- Di 1.1.1 AI box belum berupa terminal, jadi tidak ada angka yang setara.

## Isi 37 MB itu

| Bagian (1 file terbuka) | MB |
|---|--:|
| Gambar jendela yang disimpan macOS: 2480×1536 piksel × 4 byte | 14,6 |
| Heap: teks, panel, wxWidgets, dan objek macOS | 10,7 |
| Data program dan library | 3,9 |
| Memori kerja GPU | 3,6 |
| Library grafis macOS | 3,1 |
| Stack dan lain-lain | 1,4 |

Sekitar 21 dari 37 MB dipakai macOS untuk menampilkan jendela. Bagian ini membesar bila jendelanya diperbesar.

## Dipakai lama

Tidak ditemukan kebocoran. Pemakaian pertama AI box, History, atau Run menambah 2–4 MB yang menetap; pengulangan berikutnya
tidak menambah lagi.

| Yang diulang | Awal | Setelah pertama | Setelah semua | Heap terpakai |
|---|--:|--:|--:|--:|
| Buka-tutup AI box, 20× | 37,9 | 41,6 | 41,6 | 12,3 → 12,3 |
| Buka-tutup Git History, 20× | 37,9 | 40,4 | 40,4 | 11,4 → 11,6 |
| Buka-tutup file, 200× | 38,2 | 38,9 | 38,8 | 10,2 → 10,2 |
| Run dengan 20.000 baris output, 20× | 37,7 | 39,9 | 40,7 | 10,2 → 10,2 |
| Diam 10 menit (dibaca tiap menit) | 38,0 | 38,0 | 38,0 | 10,5 → 10,5 |

Kolom terakhir membandingkan heap setelah putaran pertama dan terakhir. Selama uji 10 menit, program lain membuat dan
menghapus file di proyek tiap 2 detik dan menambah 20 baris per detik ke log yang sedang terbuka.

## Selama mengetik

Selama jendela digambar ulang, macOS memakai ±85 MB tambahan: memori kerja GPU dan buffer jendela kedua. Tambahan itu
dilepas kurang dari satu detik setelah berhenti. Ini perilaku macOS: aplikasi kosong dengan satu kotak teks pun sesekali
melonjak dari 21 ke 86 MB saat diketik.

Label RAM di status bar menampilkan angka terkecil sejak tampilan terakhirnya, yaitu pemakaian yang menetap.

## Linux dan Windows

- **Linux: ±65 MB** dengan 1 file (1.1.1 di mesin CI, Ubuntu 24.04, GTK 3). Di mesin virtual yang sama, 1.2.0 memakai
  0,4 MB lebih sedikit daripada 1.1.1. Log 15 MB menambah 31 MB dan log 50 MB menambah 102 MB; keduanya kembali setelah
  file ditutup.
- **Windows: di bawah 40 MB** dengan 1 file, yaitu batas yang dipasang di CI. Angka pastinya belum tercatat; mulai 1.2.0
  CI menampilkannya.

Setiap build di CI mengukur RAM ketiga sistem, menampilkannya sebagai annotation, dan gagal bila melewati batas: 80 MB di
Linux, 50 MB di macOS, dan 40 MB di Windows. Mac di CI memakai layar biasa, bukan Retina, jadi angkanya lebih kecil
(23,7 MB untuk 1.1.1).

## Perbaikan dari pengujian ini

1. **Salinan gambar jendela (−15 MB).** Bila jendela digambar ulang sebagian sebelum sempat tampil di layar, macOS menyalin
   seluruh gambarnya dan menyimpan salinan itu selama aplikasi berjalan. Di 1.1.1 ini terjadi pada 10 dari 20 pembukaan
   dengan file kecil. Sekarang jendela digambar utuh sampai pernah tampil, dan salinan itu tidak muncul lagi.
2. **Memori yang sudah dibebaskan (−6 MB, dan jauh lebih banyak setelah file besar ditutup).** `malloc` macOS menahan blok
   yang sudah dibebaskan aplikasi. `Info.plist` sekarang menyalakan mode hematnya (`MallocSpaceEfficient`). Biayanya
   kecil: waktu CPU bertambah 0–25 ms saat membuka file dan ±3% selama mengetik. Mode ini aktif bila turboIDE dibuka
   dari Finder, Dock, atau perintah `open`; binary yang dijalankan langsung memakai ±6 MB lebih banyak.
3. **Membuka file besar.** File dimuat tanpa catatan Undo dan tanpa salinan sementara. Untuk log 15 MB, ini saja menurunkan
   226 MB menjadi 90 MB; perbaikan nomor 2 menurunkannya lagi menjadi 68 MB.

## Cara mengukur

- Apple M3, RAM 16 GB, macOS 26.7.3, layar Retina, jendela bawaan 1240×800.
- Angkanya sama dengan kolom *Memory* di Activity Monitor dan label RAM di status bar (`phys_footprint`). Di Linux yang
  dipakai PSS, di Windows *private bytes*.
- Setiap pengukuran dimulai dari aplikasi yang baru dibuka dengan konfigurasi kosong. Menu dan ketikan dikirim oleh skrip.
- Yang ditulis adalah median dari 5 pengukuran (tanpa file sampai 30 file) atau 3 pengukuran (lainnya). Pada 1.2.0,
  68 dari 78 pengukuran berselisih kurang dari 1 MB dari mediannya; yang terjauh 5 MB lebih rendah.

Pengukuran dasarnya bisa diulang dengan binary-nya sendiri. Kode keluarnya 1 bila RAM melewati batas yang ditulis:

```sh
turboIDE --selftest-memory=80 file.java                                                      # Linux
MallocSpaceEfficient=1 turboIDE.app/Contents/MacOS/turboIDE --selftest-memory=50 file.java   # macOS, setara dengan Finder
```
