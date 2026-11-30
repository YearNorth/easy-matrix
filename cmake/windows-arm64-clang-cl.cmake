# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Giordano Fiacchini
# Cross-compiles the native Windows ARM64 plugin (aarch64-pc-windows-msvc) on macOS, for OBS
# Studio's Windows-arm64 build. scripts/bootstrap-windows-cross.sh arm64 prepares .deps/win-arm64.
#   cmake -S . -B build-win-arm64 -DCMAKE_TOOLCHAIN_FILE=cmake/windows-arm64-clang-cl.cmake
set(_easy_matrix_win_arch arm64)
include("${CMAKE_CURRENT_LIST_DIR}/windows-clang-cl.cmake")
