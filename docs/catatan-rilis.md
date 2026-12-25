# Catatan rilis turboIDE

Bagian `## <versi>` dipakai CI sebagai isi halaman GitHub Release versi tersebut.

## 1.2.0

- **AI Agent Box kini sama persis dengan terminal.** `claude`, `gemini`, atau `codex` berjalan langsung di dalam
  panel, di folder proyek: tampilannya, perintah `/`, izin mengedit file, dan pintasannya sama dengan mengetik
  `claude` di terminal. Tombol `+ File` dan `+ Seleksi` menulis rujukan ke file atau baris yang sedang dibuka, dan
  file bisa diseret ke panelnya. Mode API key (tanpa CLI) tetap ada sebagai chat sederhana.
- **Panel Project memperbarui diri.** File dan folder yang ditambah, dihapus, atau diganti namanya lewat Finder,
  Dolphin, Explorer, terminal, atau agent AI muncul dalam ±1 detik; folder yang sedang terbuka dan posisi gulirnya
  tidak berubah.
- **Tab dan branch ikut berubah.** Tab yang filenya diubah program lain dimuat ulang di posisi yang sama (ditanyakan
  dulu bila ada perubahan yang belum disimpan), dan nama branch di status bar mengikuti `git switch` di terminal.
- **Bahasa baru: shell, Markdown, dan log.** Skrip `.sh` (juga `.zsh`, `.bashrc`, dan skrip berawalan `#!`) diwarnai,
  indentasinya diatur, dicek dengan F9, dan dijalankan dengan F10; baris error bisa diklik. Di Windows skrip dijalankan
  dengan Git Bash dari Git for Windows. File `.md` diwarnai lengkap dengan tabel dan blok kodenya. Di file `.log`,
  waktu, tingkat log, exception, dan stack trace diwarnai, dan isinya bertambah sendiri selama programnya masih menulis.
- **RAM jauh lebih kecil di macOS.** Dengan satu file terbuka kini ±37 MB, sebelumnya 45–60 MB. Log 15 MB memakai
  ±68 MB (sebelumnya ±226 MB), dan setelah ditutup RAM kembali ke ±39 MB; dulu tetap ±228 MB. Label RAM di status bar
  menampilkan pemakaian yang menetap, bukan lonjakan sesaat selama mengetik. Hasil pengujian lengkapnya ada di
  `docs/uji-memori.md` di repo.
- Selama agent berjalan, *Ctrl+Shift+A* hanya menyembunyikan panel; tombol × bertanya dulu sebelum menghentikannya.
- Di Windows, AI Agent Box dengan CLI membutuhkan Windows 10 versi 1809 atau yang lebih baru. Program di folder
  proyek dijalankan dengan `.\nama`, seperti di PowerShell, supaya `claude.cmd` titipan di repo hasil clone tidak ikut
  jalan.

Unduh: installer Windows x64, DMG macOS (Intel & Apple Silicon), dan untuk Linux x64 `.AppImage`, `.pkg.tar.zst`,
`.deb`, serta `.tar.gz`.
Binary belum ditandatangani sertifikat developer — cara membukanya ada di README dan bab 2 panduan.
`SHA256SUMS.txt` berisi checksum semua file.

## 1.1.1

- **AppImage untuk CachyOS, dipasang tanpa terminal.** Di CachyOS Package Installer, nyalakan *AppImage* di
  *Settings* (sekali saja), lalu pilih *From GitHub…* dan isi `https://github.com/yindjin/turboIDE`, atau *Add AppImage…*
  untuk file `turboIDE-1.1.1-x86_64.AppImage` yang sudah diunduh. Versi berikutnya ditawarkan di halaman yang sama.
- **Logo dan ikon turboIDE** untuk aplikasi di Windows, macOS, dan Linux, juga untuk installer Windows.
- **Paket pacman untuk CachyOS dan Arch Linux.** Tidak perlu lagi mengubah `.deb`; cukup satu perintah:
  `sudo pacman -U ./turboIDE-1.1.1-cachyos-arch-x86_64.pkg.tar.zst`. Library yang dibutuhkan ikut terpasang dan
  turboIDE muncul di menu aplikasi. Copot dengan `sudo pacman -R turboide`.
- **Paket Linux jauh lebih kecil**: dari ±20 MB jadi ±6 MB. File pengembangan wxWidgets yang ikut terbawa di versi
  sebelumnya sudah dibuang.
- **Perbaikan Ubuntu/Debian**: password database dan API key bisa disimpan di keychain (Secret Service). Sebelumnya
  hanya bisa bila paket `libsecret-1-dev` kebetulan terpasang.
- **Perbaikan tampilan di Linux**: bayangan abu-abu yang selalu tampak di tepi kanan editor sudah hilang.

Unduh: installer Windows x64, DMG macOS (Intel & Apple Silicon), dan untuk Linux x64 `.AppImage`, `.pkg.tar.zst`,
`.deb`, serta `.tar.gz`.
Binary belum ditandatangani sertifikat developer — cara membukanya ada di README dan bab 2 panduan.
`SHA256SUMS.txt` berisi checksum semua file.

## 1.1.0

- **Git sederhana**: Create Repository, Clone, Commit (pilih file), Pull, Push, dan Switch Branch — lewat menu
  *Git*, tombol **Git** di toolbar, atau klik nama branch di status bar. Login GitHub/GitLab lewat Git Credential
  Manager, SSH key, atau token yang ditanyakan lewat dialog turboIDE.
- **Git History**: grafik semua branch, branch aktif, atau pergerakan HEAD (reflog), lengkap dengan detail commit
  dan file yang berubah.
- **Database lewat SSL/TLS** (CA, cert & key klien) dan **SSH tunnel** untuk MySQL/MariaDB dan PostgreSQL.
- **Panduan penggunaan PDF** (Bahasa Indonesia, dengan screenshot): `turboIDE-1.1.0-panduan.pdf`.

Unduh: installer Windows x64, DMG macOS (Intel & Apple Silicon), `.deb` dan `.tar.gz` Linux x64.
Binary belum ditandatangani sertifikat developer — cara membukanya ada di README dan bab 2 panduan.
`SHA256SUMS.txt` berisi checksum semua file.

## 1.0.0

Rilis pertama: editor native yang ringan untuk Windows, macOS, dan Linux dengan tema Dark dan White; compile & run
untuk Java (javac, Ant, Gradle, Maven), Python, PHP, JavaScript, HTML, Rust, dan Dart/Flutter; menjalankan SQL ke
MySQL/PostgreSQL; cek YAML/JSON; dan AI Agent Box (Claude, Gemini, OpenAI).
