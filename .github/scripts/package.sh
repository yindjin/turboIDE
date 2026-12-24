#!/usr/bin/env bash
# Paket rilis ke dist/ (versi dari build/VERSION yang ditulis CMake):
#   Windows → turboIDE-<v>-windows-x64-setup.exe (Inno Setup)
#   macOS   → turboIDE-<v>-macos-<arch>.dmg
#   Linux   → turboIDE-<v>-linux-amd64.deb + turboIDE-<v>-linux-x86_64.tar.gz
#             + turboIDE-<v>-cachyos-arch-x86_64.pkg.tar.zst (pacman) + turboIDE-<v>-x86_64.AppImage
set -euo pipefail
ver=$(cat build/VERSION)
mkdir -p dist
os=${RUNNER_OS:-$(uname -s)}
case "$os" in
  Windows|MINGW*|MSYS*)
    cmake --build build --target installer
    cp "build/dist/turboIDE-$ver-windows-x64-setup.exe" dist/
    ;;
  macOS|Darwin)
    app=build/turboIDE.app
    archs=$(lipo -archs "$app/Contents/MacOS/turboIDE")
    case "$archs" in *arm64*x86_64*|*x86_64*arm64*) arch=universal ;; *) arch=${archs// /-} ;; esac
    codesign --force --deep --sign - "$app"  # ad-hoc: wajib agar jalan di Apple Silicon
    stage=$(mktemp -d)
    cp -R "$app" "$stage/"
    ln -s /Applications "$stage/Applications"
    # Pemindai macOS (XProtect) kadang masih membuka aplikasinya ("Resource busy"), jadi coba lagi.
    for try in 1 2 3 4 5; do
      hdiutil create -quiet -volname "turboIDE $ver" -srcfolder "$stage" -ov -format UDZO \
        "dist/turboIDE-$ver-macos-$arch.dmg" && break
      [ "$try" -lt 5 ] || exit 1
      sleep 10
    done
    rm -rf "$stage"
    ;;
  Linux)
    (cd build && cpack)
    tgz=build/turboIDE-$ver-linux-x86_64.tar.gz
    if tar -tzf "$tgz" | grep -vE '^[^/]+/(bin/(turboIDE)?|share/((applications|doc|icons)/.*)?)?$'; then
      echo "File di atas tidak boleh ada di paket Linux" >&2; exit 1
    fi
    cp "build/turboIDE-$ver-linux-amd64.deb" "$tgz" dist/
    bash .github/scripts/pacman-package.sh "$tgz" "$ver" "dist/turboIDE-$ver-cachyos-arch-x86_64.pkg.tar.zst"
    bash .github/scripts/appimage.sh "$tgz" "$ver" "dist/turboIDE-$ver-x86_64.AppImage"
    ;;
  *) echo "OS tidak dikenal: $os" >&2; exit 1 ;;
esac
ls -la dist
