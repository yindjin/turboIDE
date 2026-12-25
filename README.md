<p align="center"><img src="logo/turboIDE-transparant.png" alt="Logo turboIDE" width="480"></p>

# turboIDE

> **Buka, tulis, compile, jalan. Itu saja.**

IDE native yang ringan untuk macOS, Windows, dan Linux — C++17 + wxWidgets + Scintilla.
Tanpa Electron, tanpa JVM, tanpa LSP, tanpa proses latar.

## Unduh & pasang (v1.2.0)

File siap pakai ada di folder [`release/`](release/) dan di halaman [Releases](https://github.com/yindjin/turboIDE/releases):

| OS | File | Cara pasang |
|---|---|---|
| Windows 10/11 x64 | `turboIDE-1.2.0-windows-x64-setup.exe` | jalankan installer (bisa tanpa admin) |
| macOS 11+ (Intel & Apple Silicon) | `turboIDE-1.2.0-macos-universal.dmg` | buka DMG, seret turboIDE ke Applications |
| Linux x64 (Debian/Ubuntu) | `turboIDE-1.2.0-linux-amd64.deb` | `sudo apt install ./turboIDE-1.2.0-linux-amd64.deb` |
| CachyOS, tanpa terminal | `turboIDE-1.2.0-x86_64.AppImage` | lewat [Package Installer](#cachyos-lewat-package-installer) |
| CachyOS / Arch Linux x64 | `turboIDE-1.2.0-cachyos-arch-x86_64.pkg.tar.zst` | `sudo pacman -U ./turboIDE-1.2.0-cachyos-arch-x86_64.pkg.tar.zst` |
| Linux x64 (lainnya) | `turboIDE-1.2.0-linux-x86_64.tar.gz` | ekstrak, jalankan `bin/turboIDE` (butuh GTK3) |

Di Linux, `apt` dan `pacman` memasang library yang dibutuhkan sekalian. Update: unduh versi baru lalu jalankan
perintah yang sama. Copot: `sudo apt remove turboide` atau `sudo pacman -R turboide`.

Binary belum ditandatangani sertifikat developer, jadi saat pertama kali dibuka:
Windows SmartScreen → *More info → Run anyway*; macOS → klik kanan turboIDE → *Open*
(atau `xattr -dr com.apple.quarantine /Applications/turboIDE.app`).
`SHA256SUMS.txt` berisi checksum semua file.

### CachyOS lewat Package Installer

1. Buka **CachyOS Package Installer** → **Settings** (*Pengaturan*) → nyalakan **AppImage**. Cukup sekali.
2. Di halaman **AppImage**, klik **From GitHub…** (*Dari GitHub…*), isi `https://github.com/yindjin/turboIDE`,
   klik **Look up** (*Cari*), lalu **Download and add** (*Unduh dan tambahkan*). Kalau file `.AppImage`-nya sudah
   diunduh, klik **Add AppImage…** (*Tambah AppImage…*) dan pilih file itu.
3. turboIDE muncul di menu aplikasi. Versi baru nanti ditawarkan di halaman yang sama, dan di situ juga mencopotnya.

AppImage memakai GTK3 dari sistem (sudah ada di semua edisi desktop CachyOS) dan tidak butuh paket `fuse2`,
jadi tawaran *Install fuse2* di halaman itu boleh diabaikan. Proses pembukanya memakai ±7 MB RAM selama turboIDE
berjalan; paket pacman tidak punya tambahan ini.

**Panduan penggunaan** (PDF, Bahasa Indonesia, dengan screenshot): [`docs/panduan-turboIDE.pdf`](docs/panduan-turboIDE.pdf)
— ikut juga di `release/` sebagai `turboIDE-1.2.0-panduan.pdf`. Perubahan tiap versi: [`docs/catatan-rilis.md`](docs/catatan-rilis.md).

## Build & jalankan

Butuh CMake ≥ 3.20, Ninja, dan compiler C++17 (Xcode CLT / MSVC 2022 / GCC 11+).
Linux juga butuh `libgtk-3-dev libsecret-1-dev libcurl4-openssl-dev`.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Build pertama mengunduh & membangun wxWidgets 3.4 secara statis (±10 menit, sekali saja)
dengan modul tak terpakai dimatikan dan patch cat-native untuk Scintilla
(`cmake/PatchWx.cmake`). Hasilnya satu binary tanpa dependency (±8 MB di macOS).
`-DTURBO_FETCH_WX=OFF` memakai wxWidgets sistem: build lebih cepat, tapi RAM lebih besar.

| OS | Jalankan |
|---|---|
| macOS | `open build/turboIDE.app` |
| Windows | `build\turboIDE.exe` |
| Linux | `./build/turboIDE` |

### Installer Windows

Butuh [Inno Setup 6.3+](https://jrsoftware.org/isinfo.php) (`choco install innosetup`), lalu:

```bat
cmake --build build --target installer
```

Hasilnya `build\dist\turboIDE-<versi>-windows-x64-setup.exe`: bisa dipasang per-user tanpa admin
(atau untuk semua user), membuat shortcut Start Menu (ikon desktop opsional), opsi menambahkan turboIDE
ke menu *Open with* untuk file kode (tanpa mengambil alih aplikasi default), dan uninstaller.
### Rilis

Versi ada di `project(turboIDE VERSION …)` di `CMakeLists.txt`. Setiap push ke `master`, CI membangun
ketiga OS, lalu memasang dan menjalankan paket Linux-nya di container CachyOS dan Ubuntu. Bila semuanya lulus dan
`release/` belum berisi versi tersebut, CI meng-commit paket-paketnya ke folder `release/`, lalu membuat tag
`v<versi>` dan GitHub Release berisi file yang sama (sekali per versi).

Uji unit: `cmake -S . -B build -DTURBO_TESTS=ON && cmake --build build && ctest --test-dir build`.

### Ikon

Ikon untuk Windows, macOS, dan Linux di `resources/` dibuat dari `logo/turboIDE-icon.png`. Kalau logonya berubah:
`pip install pillow numpy`, lalu `python3 logo/buat-ikon.py`.

## Fitur

- **Editor**: satu kontrol Scintilla untuk semua tab (tab = dokumen), auto-indent & re-indent per bahasa,
  deteksi gaya indent file, indent guide, pencocokan kurung, folding, komentar (Ctrl+/), cari & ganti,
  go to line, UTF-8/UTF-16/Latin-1 + LF/CRLF, buka ulang sesi terakhir (tab dibaca dari disk saat diklik).
- **Aman untuk file**: file yang sudah diubah program lain ditanyakan dulu sebelum ditimpa; simpan lewat
  symlink menulis ke file aslinya; file UTF-16 yang rusak/terpotong tidak dibuka (isinya tidak hilang).
- **Panel Project selalu terkini**: file atau folder yang ditambah, dihapus, atau diganti namanya lewat Finder,
  Dolphin, Explorer, atau terminal muncul sendiri dalam ±1 detik. Tab yang filenya diubah program lain dimuat ulang;
  bila ada perubahan yang belum disimpan, ditanyakan dulu.
- **Buka**: di macOS, ⌘O bisa memilih file maupun folder proyek; di Windows/Linux folder dibuka lewat
  *File › Open Folder…* (Ctrl+Shift+O).
- **Tema**: Dark (Catppuccin Mocha) dan White (aksen Latte di atas putih), ganti instan (Ctrl+Alt+T).
- **Compile & run** memakai toolchain yang sudah terpasang; output streaming + input stdin; klik baris error
  untuk lompat ke file:baris.
- **AI Agent Box** (Ctrl+Shift+A): `claude`, `gemini`, atau `codex` berjalan di dalam turboIDE, sama persis dengan
  di terminal.
- **Git** sederhana: create repository, clone, commit, pull, push, switch branch (GitHub/GitLab).

### Bahasa

| Bahasa | Indent | F9 Compile/Cek | F10 Run |
|---|---|---|---|
| Java | 4 | lihat di bawah | lihat di bawah |
| Python | 4 | `python -m py_compile` | `python -u` |
| PHP | 4 | `php -l` | `php file` · Shift+F10: `php -S localhost:8000` + browser |
| JavaScript | 2 | `node --check` | `node file` |
| HTML | 2 | — | buka di browser default |
| Rust | 4 | `cargo build` / `rustc --edition 2024` | `cargo run` / binary |
| Dart / Flutter | 2 | `flutter analyze` / `dart analyze` | `flutter run -d <device>` / `dart run` |
| MySQL | 4 | — | `mysql --table` (stdin), Ctrl+Enter = seleksi |
| PostgreSQL | 4 | — | `psql -v ON_ERROR_STOP=1 -f -`, Ctrl+Enter = seleksi |
| YAML | 2 | cek indentasi (tab dilarang) | sama |
| JSON | 2 | validasi (yyjson), posisi error diklik | sama |
| Shell | 2 | `bash -n` | `bash file` (shell dan opsinya dari baris `#!`) |
| Markdown | 2 | — | — |
| Log | — | — | — |

**Java — 4 jenis build** (menu *Run › Java Build Tool*, disimpan per proyek):

| Mode | Deteksi | F9 | F10 / F11 |
|---|---|---|---|
| Auto | penanda terdekat di atas file: Gradle → Maven → Ant → javac | | |
| Gradle | `build.gradle(.kts)` / `settings.gradle(.kts)`, pakai `gradlew` bila ada | `gradle classes` | `gradle -q run` (butuh plugin `application`) |
| Maven | `pom.xml`, pakai `mvnw` bila ada | `mvn -B compile` | `mvn -q compile exec:java -Dexec.mainClass=<class file aktif>` |
| Ant | `build.xml` | target `compile`/`build`/default | target `run` |
| javac | file tunggal | `javac -d <cache> -sourcepath <root package>` | javac dulu, lalu `java -cp <cache> <pkg.Class>` |

Run dengan javac (dan rustc) selalu mengompilasi ulang dulu, jadi perubahan di file lain yang dipakai
(mis. `Helper.java` atau `mod util;`) selalu ikut terbawa.

**Flutter** dikenali dari `pubspec.yaml` yang memakai `sdk: flutter` (selain itu file `.dart` dijalankan dengan
`dart run`). Device default = desktop OS ini (`macos` / `windows` / `linux`); ganti per proyek lewat
*Run › Flutter Device…* (mis. `chrome` atau id dari `flutter devices`). File aktif yang punya `main()` sendiri
dijalankan sebagai target (`-t`).

**Shell** — `.sh`, `.bash`, `.zsh`, `.ksh`, `.bashrc` dan sejenisnya, serta skrip tanpa ekstensi yang berawalan `#!`.
Shell dan opsinya diambil dari baris `#!` (`bash`, `sh`, `zsh`, `dash`, `ksh`); tanpa baris itu dipakai `bash`. Di Windows
skrip dijalankan dengan Git Bash dari Git for Windows (`bash.exe` milik WSL dilewati). Outputnya bukan terminal, jadi
program layar penuh seperti `vim` atau `top` tidak bisa dipakai di dalam skrip. Skrip baru selalu disimpan dengan akhir
baris LF, juga di Windows, karena shell di Linux dan macOS menolak CRLF. Re-indent tidak menyentuh isi string dan
heredoc; skrip lama yang mencampur tab dan spasi dikenali dan ditampilkan dengan tab 8 kolom.

**Log** — `.log`, termasuk hasil rotasi seperti `app.log.1`. Waktu, tingkat (`ERROR`, `WARN`, `INFO`, `DEBUG`), exception,
dan stack trace diwarnai untuk format yang umum (Log4j, syslog, nginx, Laravel, JSON, logcat, …). Log yang masih ditulis
program lain bertambah sendiri tiap detik; di atas 20 MB, setelah penulisannya berhenti sejenak.

**Markdown** — `.md` diwarnai langsung di editor: judul, tebal/miring, daftar, tugas `[x]`, tautan, tabel, kutipan, dan
blok kode. Tidak ada preview, karena itu butuh mesin browser.

`.sql` ditebak dialeknya dari isi (backtick/`AUTO_INCREMENT` → MySQL; `$$`/`SERIAL`/`::` → PostgreSQL),
bisa diganti lewat status bar. Koneksi database diatur di *Run › Koneksi Database* (password di keychain OS):

- **SSL / TLS** — mode *Wajib*, *Verifikasi CA*, atau *Verifikasi CA + nama host*, plus file CA dan (opsional)
  cert & key klien untuk login pakai sertifikat. Hanya path file yang disimpan; isinya tidak disalin.
  turboIDE mengenali klien `mysql` milik MySQL (`--ssl-mode=…`) atau MariaDB (`--ssl`,
  `--ssl-verify-server-cert`, yang selalu ikut mencocokkan nama host); PostgreSQL lewat `PGSSLMODE`,
  `PGSSLROOTCERT`, `PGSSLCERT`, `PGSSLKEY`.
- **SSH tunnel** — server, port, user, dan key SSH (opsional; tanpa key: ssh-agent / password). Saat Run SQL,
  turboIDE menjalankan `ssh -N -L` (OpenSSH bawaan macOS/Linux/Windows 10+) ke port lokal, lalu klien
  tersambung lewat port itu; Host & Port database diisi sebagaimana dilihat dari server SSH (sering
  `127.0.0.1`). Tunnel dipakai ulang dan ditutup sendiri setelah 15 menit tidak dipakai atau saat turboIDE
  keluar. Passphrase key, password SSH, dan konfirmasi host baru ditanyakan lewat dialog kecil turboIDE
  (tidak disimpan). Lewat tunnel host-nya menjadi `127.0.0.1`, jadi pencocokan nama host sertifikat
  diturunkan (MySQL: verifikasi CA; klien MariaDB: tanpa verifikasi) dan dicatat di Output; PostgreSQL tetap
  memverifikasi nama host asli (`PGHOSTADDR`).

### AI Agent Box

Isi panelnya adalah terminal sungguhan yang menjalankan CLI resmi vendor di folder proyek: `claude` (Claude Code),
`gemini` (Gemini CLI), atau `codex` (OpenAI Codex CLI). Tampilan, perintah `/`, izin mengedit file, dan pintasannya
sama persis dengan mengetik `claude` di terminal, karena memang program yang sama di shell Anda sendiri; alias dan
`PATH` dari `.zshrc` / `.bashrc` ikut berlaku.

- **Login** — ikuti panduan CLI-nya, atau klik **Login…** › *Login dengan claude.ai / ChatGPT / Google*. Token akun
  disimpan CLI itu sendiri; turboIDE tidak membaca, menyalin, atau menyimpannya.
- **Merujuk file** — `+ File` menulis rujukan ke file yang sedang dibuka di prompt (`@src/Main.java`), `+ Seleksi`
  ke baris yang diseleksi (`@src/Main.java#L10-20`). File juga bisa diseret ke panel ini.
- **Hasil kerja agent** langsung tampil: file baru muncul di panel Project, tab yang berubah dimuat ulang.
- **Salin & tempel** — macOS: ⌘C / ⌘V. Windows & Linux: Ctrl+Shift+C / Ctrl+Shift+V; Ctrl+C menyalin bila ada
  teks yang diseleksi, selain itu menghentikan program seperti biasa. Ctrl+klik (⌘+klik) membuka tautan.
- **Tutup & sembunyikan** — selama agent berjalan, Ctrl+Shift+A hanya menyembunyikan panel; tombol × menghentikannya
  setelah bertanya. Keluar dari CLI kembali ke prompt shell, jadi perintah lain pun bisa dijalankan di sana
  (Windows: program di folder proyek ditulis `.\nama`, seperti di PowerShell).

Terminalnya memakai PTY (Windows: ConPTY, jadi butuh Windows 10 versi 1809 atau lebih baru).

**Tanpa CLI — API key (bayar per pemakaian):** di **Login…**, *Buat API key…* membuka halaman key vendor; key yang
Anda salin terisi dari clipboard dan divalidasi saat kembali ke dialog. Panelnya menjadi chat sederhana dengan jawaban
streaming langsung dari turboIDE; file aktif / seleksi bisa dilampirkan, dan klik kanan blok kode untuk menyisipkannya
ke editor. Key disimpan di keychain OS (atau dibaca dari `ANTHROPIC_API_KEY` / `OPENAI_API_KEY` / `GEMINI_API_KEY`).

### Git

Menu **Git** memakai git yang sudah terpasang (macOS: `xcode-select --install`; Windows: Git for Windows;
Linux: paket `git`). Tidak ada panel yang berjalan di latar: dialog dibuat saat dipakai, perintah berjalan
sebagai proses terpisah dan keluarannya tampil di panel Output (bisa di-Stop).

| Menu | Yang dijalankan |
|---|---|
| Create Repository… | `git init` (+ `git remote add origin <url>` bila diisi) |
| Clone… | `git clone <url> <folder>`, lalu folder langsung dibuka sebagai proyek |
| Commit… | centang file, tulis pesan → `git add` + `git commit`; tombol **Commit & Push** |
| Pull | `git pull --no-edit` (merge bila `pull.rebase` belum diatur); file conflict tampil merah di Output — klik untuk membuka |
| Push | `git push`; push pertama otomatis `-u origin <branch>`, URL remote ditanyakan bila belum ada |
| Switch Branch… | pindah branch, buat branch baru, atau ambil branch remote (`git switch`) |
| History… | jendela baca-saja: grafik branch (`git log --graph`, 300 commit terakhir; semua branch / branch aktif) atau pergerakan HEAD (`git reflog`); klik commit → detail & file yang berubah, klik dua kali nama file → buka |

Menu yang sama ada di tombol **Git** pada toolbar. Branch aktif tampil di status bar (klik untuk pindah);
nilainya dibaca langsung dari `.git/HEAD`, tanpa menjalankan git berkala. GitHub, GitLab (termasuk self-hosted), dan Bitbucket sama saja: cukup URL HTTPS atau SSH.
Sebelum Pull, Commit, dan pindah branch, file yang belum disimpan ditawarkan untuk disimpan dulu.

**Login** — turboIDE tidak menyimpan token:

- Windows: Git for Windows sudah membawa Git Credential Manager; push pertama membuka login GitHub/GitLab di browser.
- macOS/Linux: pasang [Git Credential Manager](https://github.com/git-ecosystem/git-credential-manager) untuk login
  lewat browser, atau pakai SSH key. Tanpa itu, git menanyakan username dan **Personal Access Token** lewat
  dialog kecil turboIDE (askpass); jawabannya langsung diteruskan ke git, dan credential helper git
  (mis. Keychain di macOS) yang menyimpannya.
- Nama & email untuk commit ditanyakan di dialog Commit bila git belum mengenalnya (`git config --global`).

## Shortcut

| Aksi | Windows / Linux | macOS |
|---|---|---|
| Compile · Run · Compile & Run | F9 · F10 · F11 | ⌘B · ⌘R · ⇧⌘R (F9/F10/F11 juga) |
| Stop | Ctrl+F2 | ⌘. |
| Jalankan seleksi SQL | Ctrl+Enter | ⌘Enter |
| Toggle komentar · Re-indent | Ctrl+/ · Ctrl+Shift+I | ⌘/ · ⇧⌘I |
| Cari · Ganti · Go to line | Ctrl+F · Ctrl+H · Ctrl+L | ⌘F · ⌥⌘F · ⌘L |
| Panel Project · Output · AI | Ctrl+Shift+E · Ctrl+J · Ctrl+Shift+A | ⇧⌘E · ⌘J · ⇧⌘A |
| Tema Dark/White | Ctrl+Alt+T | ⌥⌘T |
| Git: Commit · Pull · Push | Ctrl+K · Ctrl+T · Ctrl+Shift+K | ⌘K · ⌘T · ⇧⌘K |

## Memori

RAM turboIDE tampil di status bar. Terukur di macOS 26 (Apple Silicon, Retina, jendela 1240×800):

| Keadaan | 1.1.1 | 1.2.0 |
|---|--:|--:|
| 1 file | 45–60 MB | **37 MB** |
| Proyek + 10 file | 46–62 MB | **38 MB** |
| File Java 5 MB | 107 MB | **48 MB** |
| Log 15 MB | 226 MB | **68 MB** |
| Log 15 MB, setelah ditutup | 228 MB | **39 MB** |

Sekitar 21 MB di antaranya dipakai macOS untuk menampilkan jendela, jadi angkanya mengikuti ukuran jendela. Selama
mengetik macOS memakai ±85 MB lagi dan melepasnya kurang dari satu detik kemudian; label RAM menampilkan pemakaian yang
menetap. Hasil lengkap, uji kebocoran, angka Linux dan Windows, serta cara mengukurnya ada di
[docs/uji-memori.md](docs/uji-memori.md).

Yang membuatnya ringan:

- patch wxSTC: cat native, bukan bitmap buffer seukuran jendela (−50 MB di macOS);
- kursor solid tanpa timer kedip di macOS (default; `editor/caret_blink=1` di `turboide.ini` untuk kedip);
- semua view digambar ke satu layer dengan backing store sRGB 8-bit, bukan RGBA16F (−17 MB);
- jendela digambar utuh sampai pernah tampil, supaya macOS tidak menyimpan salinan gambarnya (−15 MB);
- memori yang sudah dibebaskan langsung dikembalikan ke macOS: `Info.plist` menyalakan mode hemat `malloc` (−6 MB);
- tombol & bar digambar sendiri (tanpa layer native tambahan), Scintilla tanpa pixmap per-baris;
- panel Project mengikuti perubahan di disk tanpa menyimpan apa pun: sekali sedetik hanya tanggal folder yang terbuka
  yang ditanyakan ke OS (beberapa mikrodetik), dan hanya folder yang berubah yang dibaca ulang;
- file dimuat tanpa catatan Undo dan tanpa salinan sementara, dan saat dimuat ulang hanya bagian yang berubah yang
  diganti;
- AI box dihancurkan saat ditutup; output dan riwayat terminal dibatasi 5.000 baris; file > 20 MB tanpa highlight;
- Git dan SSH tunnel lewat git/ssh bawaan sebagai proses terpisah, hanya saat dipakai. Jendela History menambah ±13 MB
  selama terbuka.

AI box yang terbuka menambah ±4 MB. CLI-nya sendiri adalah program terpisah dengan RAM-nya sendiri, sama seperti
bila dijalankan di terminal (`claude`: ±40 MB saat baru dibuka).

## Flag uji (untuk CI)

| Flag | Fungsi |
|---|---|
| `--selftest-memory=MB` | ukur RAM (median 3 sampel) lalu keluar |
| `--selftest-build=compile\|run\|compilerun [--stdin=teks]` | jalankan build file aktif, cetak Output, keluar |
| `--selftest-ai=prompt` | ketik prompt di AI box, cetak isi panelnya, keluar |
| `--selftest-editor` | uji Replace All, muat ulang tab, panel Project, dan terminal di komponen asli, keluar (exit 1 bila gagal) |
| `--screenshot=file.png` | render jendela ke PNG |
| `--show-ai` | buka AI box saat start |

`TURBOIDE_CONFIG_DIR=<dir>` memakai folder konfigurasi terpisah.

## Sengaja tidak ada

LSP/autocomplete, indexing proyek, debugger, Git lanjutan (diff isi file, resolve conflict, stash/rebase,
panel status live), terminal serbaguna (hanya ada untuk AI box), plugin, minimap, preview WebView, find-in-files, refactoring,
telemetry, auto-update. Ini menjaga anggaran memori, bukan sekadar memangkas fitur.

## Lisensi pihak ketiga

wxWidgets (wxWindows Library Licence), Scintilla/Lexilla (lisensi Scintilla), yyjson (MIT).
