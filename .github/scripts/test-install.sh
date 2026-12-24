#!/usr/bin/env bash
# Pasang paket Linux dari /dist di sistem bersih, jalankan turboIDE, lalu copot lagi.
# Dijalankan CI di dalam container CachyOS & Ubuntu (langkah "Install test" di build.yml).
set -euxo pipefail
cd /dist
retry() { "$@" || { sleep 20; "$@"; }; }  # mirror kadang gagal sesaat

if command -v pacman > /dev/null; then
  retry pacman -Syu --noconfirm --disable-sandbox xorg-server-xvfb
  retry pacman -U --noconfirm --disable-sandbox ./turboIDE-*.pkg.tar.zst
  pacman -Qkk turboide
  remove=(pacman -R --noconfirm turboide)
else
  export DEBIAN_FRONTEND=noninteractive
  retry apt-get update
  retry apt-get install -y --no-install-recommends xvfb xauth ./turboIDE-*.deb
  remove=(apt-get remove -y turboide)
fi

[ -f /usr/share/icons/hicolor/256x256/apps/turboide.png ]

# Semua library & versi simbolnya harus tersedia.
if ldd -r /usr/bin/turboIDE 2>&1 | grep -E 'not found|(undefined|not defined).*turboIDE'; then exit 1; fi

# Mode "API key" membuat panel AI membaca keychain saat dibuka, jadi libsecret ikut teruji
# (LD_DEBUG mencatat library yang dibuka). glycin, pemuat gambar GTK di Arch, memakai
# bwrap yang tidak bisa jalan di dalam container.
export TURBOIDE_CONFIG_DIR=/tmp/turboide-test GLYCIN_DISABLE_SANDBOX=i-know-the-risks
mkdir -p "$TURBOIDE_CONFIG_DIR"
printf '[ai/claude]\nmode=1\n' > "$TURBOIDE_CONFIG_DIR/turboide.ini"
timeout 120 xvfb-run -a -s "-screen 0 1280x1024x24" \
  env LD_DEBUG=files LD_DEBUG_OUTPUT=/tmp/ld turboIDE --show-ai --selftest-editor
grep -h 'calling init: .*/libsecret-1\.so\.0' /tmp/ld.*

"${remove[@]}"
[ ! -e /usr/bin/turboIDE ]

# AppImage: Package Installer membaca nama & ikonnya dengan cara ini. Lalu dijalankan tanpa FUSE
# (tidak ada di container; jalur FUSE diuji langkah "AppImage self-test" di build.yml).
app=$(ls "$PWD"/turboIDE-*.AppImage)
cd "$(mktemp -d)"
for f in '*.desktop' '*.png' .DirIcon; do "$app" --appimage-extract "$f"; done
grep -x 'Icon=turboide' squashfs-root/turboide.desktop
cmp squashfs-root/turboide.png squashfs-root/.DirIcon
timeout 120 xvfb-run -a -s "-screen 0 1280x1024x24" "$app" --appimage-extract-and-run --selftest-editor
