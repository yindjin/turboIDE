#!/usr/bin/env bash
# Paket pacman (CachyOS, Arch Linux, dan turunannya) dari isi .tar.gz Linux:
#   pacman-package.sh <turboIDE-…-linux-x86_64.tar.gz> <versi> <hasil.pkg.tar.zst>
# Susunannya sama dengan buatan makepkg (.PKGINFO, .MTREE, usr/), tapi cukup memakai
# bsdtar & zstd sehingga bisa dibuat di runner Ubuntu, tanpa sistem Arch.
set -euo pipefail
umask 022
src=$1
ver=$2
out=$(cd "$(dirname "$3")" && pwd)/$(basename "$3")

root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
mkdir "$root/usr"
bsdtar -xf "$src" -C "$root/usr" --strip-components 1
cd "$root"

# Semua file memakai waktu build binary-nya: input yang sama → paket yang sama.
date=$(date -r usr/bin/turboIDE +%s)
size=$(find usr -type f -exec cat {} + | wc -c | tr -d ' ')

# libsm & curl dipakai langsung, libsecret dibuka saat jalan (keychain); library lain ikut gtk3.
cat > .PKGINFO <<INFO
pkgname = turboide
pkgbase = turboide
xdata = pkgtype=pkg
pkgver = $ver-1
pkgdesc = IDE native yang ringan: tulis, compile, jalan
url = https://github.com/yindjin/turboIDE
builddate = $date
packager = turboIDE
size = $size
arch = x86_64
depend = gtk3
depend = curl
depend = libsm
depend = libsecret
optdepend = git: menu Git
optdepend = openssh: SSH tunnel database
optdepend = jdk-openjdk: Java
optdepend = maven: proyek Maven
optdepend = gradle: proyek Gradle
optdepend = ant: proyek Ant
optdepend = python: Python
optdepend = php: PHP
optdepend = nodejs: JavaScript
optdepend = rust: Rust
optdepend = dart: Dart
optdepend = mariadb-clients: MySQL/MariaDB
optdepend = postgresql-libs: PostgreSQL (psql)
INFO
find . -exec touch -h -r usr/bin/turboIDE {} +

files() { printf '%s\0' "$@"; find usr -print0 | LC_ALL=C sort -z; }
owner=(--uid 0 --gid 0 --uname root --gname root)
files .PKGINFO | LC_ALL=C bsdtar -cnf - --format=mtree "${owner[@]}" \
  --options='!all,use-set,type,uid,gid,mode,time,size,sha256,link' --null --files-from - | gzip -cfn > .MTREE
touch -r usr/bin/turboIDE .MTREE
files .MTREE .PKGINFO | LC_ALL=C bsdtar --no-fflags "${owner[@]}" -cnf - --null --files-from - | zstd -q -19 -T0 -c > "$out"
