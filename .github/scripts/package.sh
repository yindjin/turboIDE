#!/usr/bin/env bash
# Paket rilis ke dist/ (versi dari build/VERSION yang ditulis CMake):
#   Windows → turboIDE-<v>-windows-x64-setup.exe (Inno Setup)
#   macOS   → turboIDE-<v>-macos-<arch>.dmg
#   Linux   → turboIDE-<v>-linux-amd64.deb + turboIDE-<v>-linux-x86_64.tar.gz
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
    hdiutil create -quiet -volname "turboIDE $ver" -srcfolder "$stage" -ov -format UDZO \
      "dist/turboIDE-$ver-macos-$arch.dmg"
    rm -rf "$stage"
    ;;
  Linux)
    (cd build && cpack)
    cp "build/turboIDE-$ver-linux-amd64.deb" "build/turboIDE-$ver-linux-x86_64.tar.gz" dist/
    ;;
  *) echo "OS tidak dikenal: $os" >&2; exit 1 ;;
esac
ls -la dist
