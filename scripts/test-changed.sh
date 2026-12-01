#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Runs only the tests that the changes call for: the files changed since a git ref (default:
# HEAD, so the working tree's changes, new files included) decide which lab sections run, on
# which backends, and whether Windows is built. The unit tests (ctest) always run: they take a
# second. See docs/TESTS.md for the map from files to sections.
#
#   scripts/test-changed.sh            changes not committed yet
#   scripts/test-changed.sh main~3     changes since that commit
#   scripts/test-changed.sh --all      everything: both backends, every section, Windows
#   scripts/test-changed.sh --dry-run  says what it would run, runs nothing
set -euo pipefail
cd "$(dirname "$0")/.."

base=HEAD
all=0
dry=0
for arg in "$@"; do
  case "$arg" in
    --all) all=1 ;;
    --dry-run) dry=1 ;;
    -h|--help) sed -n '2,12p' "$0"; exit 0 ;;
    *) base="$arg" ;;
  esac
done

if [ "$all" = 1 ]; then
  files="tests/harness.cpp"
else
  files=$( { git diff --name-only "$base"; git ls-files --others --exclude-standard; } | sort -u)
fi

full=0      # Every lab section.
metal=0     # The Metal backend too: drawing changed.
windows=0   # The Windows build and its DLL check.
lab=0       # Any lab at all.
sections=()
add() { for s in "$@"; do sections+=("$s"); done; lab=1; }

while IFS= read -r f; do
  [ -z "$f" ] && continue
  case "$f" in
    # Text only: nothing to run.
    *.md|docs/*|LICENSE|THIRD_PARTY_NOTICES.md|release/*) ;;
    # Unit tests and their subjects: ctest, which always runs.
    tests/config-tests.cpp|tests/routing-tests.cpp|tests/locale-tests.cpp|tests/load-tests.cpp|tests/config-stress-tests.cpp) ;;
    src/monitor/load-model.*) ;;
    # Words on the panel: its layout, which depends on their length.
    data/locale/*|src/text.*) add panel ;;
    # One feature each.
    src/canvas-editor.*) add canvas mapping; windows=1 ;;
    src/wide-scene-editor.*) add wide; windows=1 ;;
    src/multiview-editor.*) add multiview; windows=1 ;;
    src/suite-link.hpp|src/obs-suite-link.*) add suite; windows=1 ;;
    src/monitor/*) add multiview; metal=1; windows=1 ;;
    src/about.hpp) add panel; windows=1 ;;
    # Windows only.
    scripts/check-windows-dll.sh|cmake/windows*|cmake/version.rc.in|scripts/bootstrap-windows-cross.sh) windows=1 ;;
    # The rest of the plugin, its drawing and the lab itself touch everything.
    src/obs-surface.cpp|src/obs-render.hpp|src/obs-video-engine.*|src/render-surface.hpp|src/projector.cpp)
      full=1; lab=1; metal=1; windows=1 ;;
    src/*|CMakeLists.txt|cmake/*|tests/harness.cpp) full=1; lab=1; windows=1 ;;
    src/app/*) ;; # The experimental app is not part of the plugin.
    *) ;;
  esac
done <<< "$files"
if [ "$all" = 1 ]; then full=1; lab=1; metal=1; windows=1; fi
# The lab's own drawing is checked on both backends whenever every section runs.
[ "$full" = 1 ] && metal=1

only=""
if [ "$full" = 0 ] && [ "${#sections[@]}" -gt 0 ]; then
  only=$(printf '%s\n' "${sections[@]}" | sort -u | paste -sd, -)
fi

echo "Changed since $base:"
printf '  %s\n' $files
echo "Plan: ctest$( [ "$lab" = 1 ] && { [ "$full" = 1 ] && echo ", lab: every section" || echo ", lab: $only"; } )$( [ "$metal" = 1 ] && echo ", OpenGL and Metal" )$( [ "$windows" = 1 ] && echo ", Windows build" )"
[ "$dry" = 1 ] && exit 0

start=$(date +%s)
failed=0
cmake --build build-release-mac --parallel 8 > /dev/null
(cd build-release-mac && ctest --output-on-failure) | tail -3 || failed=1

if [ "$lab" = 1 ]; then
  harness=build-release-mac/matrix-harness.app/Contents/MacOS/matrix-harness
  backends=("")
  [ "$metal" = 1 ] && backends+=("--metal")
  for backend in "${backends[@]}"; do
    args=(--self-test)
    [ -n "$backend" ] && args+=("$backend")
    [ -n "$only" ] && args+=(--only "$only")
    log=$(mktemp)
    if QT_PLUGIN_PATH="$PWD/.deps/qt6/plugins" "$harness" "${args[@]}" > "$log" 2>&1; then status=0; else status=$?; fi
    echo "Lab ${backend:-OpenGL}: $(grep -c '^PASS' "$log") passed, $(grep -c '^FAIL' "$log") failed (exit $status)"
    grep '^FAIL' "$log" || true
    [ "$status" = 0 ] || failed=1
    rm -f "$log"
  done
fi

if [ "$windows" = 1 ] && [ -d build-release-win ]; then
  if cmake --build build-release-win --parallel 8 > /dev/null 2>&1 && scripts/check-windows-dll.sh build-release-win/easy-matrix.dll > /dev/null 2>&1; then
    echo "Windows: built, DLL checks passed"
  else
    echo "Windows: FAILED (cmake --build build-release-win; scripts/check-windows-dll.sh build-release-win/easy-matrix.dll)"
    failed=1
  fi
fi
echo "Done in $(( $(date +%s) - start )) s"
exit $failed
