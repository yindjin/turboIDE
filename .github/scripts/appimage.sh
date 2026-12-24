#!/usr/bin/env bash
# AppImage dari isi .tar.gz Linux: appimage.sh <turboIDE-…-linux-x86_64.tar.gz> <versi> <hasil.AppImage>
# Satu file yang dipasang ke menu lewat Package Installer CachyOS (atau Shelly, Gear Lever, dll.).
# GTK3 dan library lain memakai milik sistem, yang selalu ada di desktop CachyOS, jadi tetap kecil.
set -euo pipefail
umask 022
src=$1
ver=$2
out=$3

# Runtime resmi AppImage: statis dan cukup fuse3 (CachyOS tidak membawa fuse2). Versi & isinya dikunci.
runtime=https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64
sha256=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
curl -fsSL --retry 5 -o "$tmp/runtime" "$runtime"
echo "$sha256  $tmp/runtime" | sha256sum -c -

app=$tmp/AppDir
mkdir -p "$app/usr"
tar -xzf "$src" -C "$app/usr" --strip-components 1

cat > "$app/AppRun" <<'RUN'
#!/bin/sh
# Variabel runtime AppImage jangan menurun ke compiler & shell yang dijalankan turboIDE: zsh memakai
# $ARGV0 sebagai nama program, sehingga cargo/rustc (rustup) tidak lagi mengenali dirinya.
dir=$(dirname "$(readlink -f "$0")")
unset ARGV0 APPDIR APPIMAGE OWD
exec "$dir/usr/bin/turboIDE" "$@"
RUN
chmod 755 "$app/AppRun"

# Nama, versi, dan ikon yang dibaca aplikasi pemasang ada di akar AppImage.
{ cat "$app/usr/share/applications/turboide.desktop"; echo "X-AppImage-Version=$ver"; } > "$app/turboide.desktop"
cp "$app/usr/share/icons/hicolor/256x256/apps/turboide.png" "$app/turboide.png"
ln -s turboide.png "$app/.DirIcon"

# Blok 8K: runtime menyimpan puluhan blok di RAM selama turboIDE jalan (terukur ±7 MB; blok bawaan 128K ±15 MB).
date=$(date -r "$app/usr/bin/turboIDE" +%s)
mksquashfs "$app" "$tmp/fs" -root-owned -noappend -quiet -no-progress -b 8K -comp zstd -Xcompression-level 22 \
  -mkfs-time "$date" -all-time "$date"
cat "$tmp/runtime" "$tmp/fs" > "$out"
chmod 755 "$out"
