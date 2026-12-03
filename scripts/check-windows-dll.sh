#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 YearNorth
# Checks a cross-compiled easy-matrix.dll without Windows: the architecture (x64 or arm64), the
# OBS module entry points, the version in its properties, and every function it imports from OBS
# and Qt present in the DLLs of OBS 33.0.1 for that architecture (.deps/win or .deps/win-arm64).
#   check-windows-dll.sh path/to/easy-matrix.dll [x64|arm64]
set -eu
dll=${1:?usage: check-windows-dll.sh path/to/easy-matrix.dll [x64|arm64]}
arch=${2:-x64}
root=$(cd "$(dirname "$0")/.." && pwd)
case "$arch" in
  x64) bin="$root/.deps/win/obs-bin"; machine=IMAGE_FILE_MACHINE_AMD64 ;;
  arm64) bin="$root/.deps/win-arm64/obs-bin"; machine=IMAGE_FILE_MACHINE_ARM64 ;;
  *) echo "Unknown architecture: $arch" >&2; exit 2 ;;
esac
version=$(sed -n 's/^project(easy-matrix VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")
readobj="$(brew --prefix llvm)/bin/llvm-readobj"
failed=0
# Every check reports PASS or FAIL; set -e must not stop the script at the first failure.
check() { if [ "$1" = 0 ]; then echo "PASS $2"; else echo "FAIL $2"; failed=1; fi; }
# grep -x: ARM64EC and ARM64X have other machine names and must not pass as ARM64.
"$readobj" --file-headers "$dll" | awk '/^ *Machine: /{print $2}' | grep -qx "$machine" && r=0 || r=1; check $r "$arch DLL ($machine)"
exports=$("$readobj" --coff-exports "$dll" | awk '/Name: /{print $2}')
for entry in obs_module_load obs_module_post_load obs_module_unload obs_module_set_pointer obs_module_ver obs_module_name; do
  echo "$exports" | grep -qx "$entry" && r=0 || r=1; check $r "exports $entry"
done
# The version resource stores its strings in UTF-16LE.
python3 -I -c '
import sys
data = open(sys.argv[1], "rb").read()
for key in ("FileVersion", "ProductVersion"):
    if (key + "\0\0" + sys.argv[2] + "\0").encode("utf-16-le") not in data and \
       (key + "\0" + sys.argv[2] + "\0").encode("utf-16-le") not in data:
        sys.exit(1)
' "$dll" "$version" && r=0 || r=1; check $r "FileVersion and ProductVersion $version in the DLL properties"
imports=$("$readobj" --coff-imports "$dll" | awk '/Name: .*dll/{d=$2} /Symbol: /{print d, $2}')
for name in obs obs-frontend-api Qt6Core Qt6Gui Qt6Widgets; do
  available=$("$readobj" --coff-exports "$bin/$name.dll" | awk '/Name: /{print $2}')
  used=$(echo "$imports" | awk -v d="$name.dll" '$1 == d {print $2}')
  missing=$(echo "$used" | grep -vxF "$available" | grep -c . || true)
  check "$missing" "$(echo "$used" | grep -c .) functions from $name.dll, all present in OBS 33.0.1 $arch"
done
other=$(echo "$imports" | awk '{print $1}' | sort -u | grep -viE '^(obs|obs-frontend-api|Qt6Core|Qt6Gui|Qt6Widgets|KERNEL32|USER32|pdh|MSVCP140|VCRUNTIME140|VCRUNTIME140_1|api-ms-win-crt-[a-z0-9-]+)\.dll$' || true)
[ -z "$other" ] && r=0 || r=1; check $r "no DLLs besides OBS, Qt, the system and the MSVC runtime${other:+: $other}"
exit $failed
