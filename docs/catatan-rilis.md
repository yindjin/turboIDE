# Catatan rilis turboIDE

Bagian `## <versi>` dipakai CI sebagai isi halaman GitHub Release versi tersebut.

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
