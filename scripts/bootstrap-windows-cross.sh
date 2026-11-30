#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Giordano Fiacchini
# Prepares the dependencies to cross-compile the Windows plugin on macOS:
#   scripts/bootstrap-windows-cross.sh         x64   -> .deps/win        (cmake/windows-clang-cl.cmake)
#   scripts/bootstrap-windows-cross.sh arm64   ARM64 -> .deps/win-arm64  (cmake/windows-arm64-clang-cl.cmake)
# Needs Homebrew, and the macOS SDK from scripts/bootstrap-macos.py for headers and the host Qt.
# xwin downloads the MSVC runtime and the Windows SDK: running this accepts Microsoft's license
# for them (https://go.microsoft.com/fwlink/?LinkId=2086102).
set -eu
arch=${1:-x64}
root=$(cd "$(dirname "$0")/.." && pwd)
case "$arch" in
  x64)
    win="$root/.deps/win"; xwin_arch=x86_64; dlltool_machine=i386:x86-64
    toolchain=cmake/windows-clang-cl.cmake; build=build-win
    qt_zip=windows-deps-qt6-2026-07-15-x64.zip
    qt_sha=7c7f985711d80467bdc1795b6592275a27d5b0e5a2c7a61db1f2c1d08d6a5579
    obs_zip=OBS-Studio-33.0.1-Windows-x64.zip
    obs_sha=0d9436451c2d772b33428e3fdae9776f071895c335de17283176306fb72651d3 ;;
  arm64)
    win="$root/.deps/win-arm64"; xwin_arch=aarch64; dlltool_machine=arm64
    toolchain=cmake/windows-arm64-clang-cl.cmake; build=build-win-arm64
    qt_zip=windows-deps-qt6-2026-07-15-arm64.zip
    qt_sha=6d5047a04cad3ecc2615bf8b3df6eb22ec953a458b6cd89253bf131ee4981b90
    obs_zip=OBS-Studio-33.0.1-Windows-arm64.zip
    obs_sha=5bee731f6a9ce843ac670b4ccf048a54cdccb8b06acb3fd1c7928b9705f11100 ;;
  *) echo "usage: bootstrap-windows-cross.sh [x64|arm64]" >&2; exit 2 ;;
esac
[ -f "$root/.deps/obs-src/libobs/obs.h" ] && [ -d "$root/.deps/qt6/libexec" ] ||
  { echo "Run scripts/bootstrap-macos.py first: it provides the OBS headers and the host Qt." >&2; exit 1; }
brew list llvm >/dev/null 2>&1 || brew install llvm
brew list lld >/dev/null 2>&1 || brew install lld
brew list xwin >/dev/null 2>&1 || brew install xwin
llvm=$(brew --prefix llvm)/bin
mkdir -p "$win"
temporary=$(mktemp -d)
trap 'rm -rf "$temporary"' EXIT

fetch() { # name url sha256
  echo "Downloading $2"
  curl -fsSL -o "$temporary/$1" "$2"
  echo "$3  $temporary/$1" | shasum -a 256 -c - >/dev/null || { echo "Checksum mismatch for $1" >&2; exit 1; }
}
fetch qt.zip "https://github.com/obsproject/obs-deps/releases/download/2026-07-15/$qt_zip" "$qt_sha"
fetch obs.zip "https://github.com/obsproject/obs-studio/releases/download/33.0.1/$obs_zip" "$obs_sha"

rm -rf "$win/qt6" "$win/obs-libs" "$win/obs-bin"
mkdir -p "$win/qt6" "$win/obs-libs" "$win/obs-bin"
unzip -q "$temporary/qt.zip" -d "$win/qt6"
# Import libraries from the exports of the real OBS DLLs; the Qt DLLs stay for the import check.
# Both OBS packages keep their binaries in bin/64bit.
unzip -qjo "$temporary/obs.zip" bin/64bit/obs.dll bin/64bit/obs-frontend-api.dll \
  bin/64bit/Qt6Core.dll bin/64bit/Qt6Gui.dll bin/64bit/Qt6Widgets.dll -d "$win/obs-bin"
for name in obs obs-frontend-api; do
  { echo "LIBRARY $name.dll"; echo EXPORTS
    "$llvm/llvm-readobj" --coff-exports "$win/obs-bin/$name.dll" | awk '/Name: /{print $2}'; } > "$win/obs-libs/$name.def"
  "$llvm/llvm-dlltool" -m "$dlltool_machine" -d "$win/obs-libs/$name.def" -l "$win/obs-libs/$name.lib"
done

xwin --accept-license --arch "$xwin_arch" --cache-dir "$temporary/xwin-cache" splat --output "$win/xwin"
echo "Ready. cmake -S . -B $build -DCMAKE_TOOLCHAIN_FILE=$toolchain -DCMAKE_BUILD_TYPE=Release"
