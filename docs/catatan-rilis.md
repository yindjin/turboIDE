# Catatan rilis turboIDE

Bagian `## <versi>` dipakai CI sebagai isi halaman GitHub Release versi tersebut.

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
