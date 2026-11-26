# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Giordano Fiacchini
# Cross-compiles the Windows x64 plugin on macOS with clang-cl and lld-link, against the MSVC
# runtime and Windows SDK unpacked by xwin. scripts/bootstrap-windows-cross.sh prepares .deps/win.
#   cmake -S . -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/windows-clang-cl.cmake
# cmake/windows-arm64-clang-cl.cmake sets _easy_matrix_win_arch to arm64 and includes this file.
if(NOT DEFINED _easy_matrix_win_arch)
  set(_easy_matrix_win_arch x64)
endif()
if(_easy_matrix_win_arch STREQUAL "arm64")
  set(CMAKE_SYSTEM_PROCESSOR ARM64)
  set(_target aarch64-pc-windows-msvc)
  set(_lib_arch aarch64)
  set(_deps_name win-arm64)
else()
  set(CMAKE_SYSTEM_PROCESSOR AMD64)
  set(_target x86_64-pc-windows-msvc)
  set(_lib_arch x86_64)
  set(_deps_name win)
endif()
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_VERSION 10.0)

get_filename_component(_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(EASY_MATRIX_WIN_DEPS "${_root}/.deps/${_deps_name}" CACHE PATH "Windows SDK, MSVC runtime, Qt and OBS import libraries")
set(EASY_MATRIX_LLVM "/opt/homebrew/opt/llvm/bin" CACHE PATH "LLVM tools with clang-cl")
set(EASY_MATRIX_LLD "/opt/homebrew/opt/lld/bin" CACHE PATH "LLVM linker with lld-link")
set(_xwin "${EASY_MATRIX_WIN_DEPS}/xwin")

set(CMAKE_C_COMPILER "${EASY_MATRIX_LLVM}/clang-cl")
set(CMAKE_CXX_COMPILER "${EASY_MATRIX_LLVM}/clang-cl")
set(CMAKE_LINKER "${EASY_MATRIX_LLD}/lld-link")
set(CMAKE_AR "${EASY_MATRIX_LLVM}/llvm-lib")
set(CMAKE_RC_COMPILER "${EASY_MATRIX_LLVM}/llvm-rc")
set(CMAKE_MT "${EASY_MATRIX_LLVM}/llvm-mt")
set(CMAKE_C_COMPILER_TARGET ${_target})
set(CMAKE_CXX_COMPILER_TARGET ${_target})
# Same runtime as OBS and Qt: the release DLL CRT.
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)

set(_includes "")
foreach(_dir crt/include sdk/include/ucrt sdk/include/um sdk/include/shared sdk/include/winrt)
  string(APPEND _includes " /imsvc \"${_xwin}/${_dir}\"")
endforeach()
set(_compat "/FI\"${CMAKE_CURRENT_LIST_DIR}/clang-cl-compat.h\"")
# Paths relative to the source tree: anonymous namespaces are mangled with a hash of the source
# file path, so the DLL would otherwise depend on where the sources were unpacked.
string(APPEND _compat " /clang:-ffile-prefix-map=${_root}/=")
set(CMAKE_C_FLAGS_INIT "${_includes} ${_compat}")
set(CMAKE_CXX_FLAGS_INIT "${_includes} ${_compat} /EHsc")
# /Brepro: the PE timestamp is a hash of the output, so a rebuild gives the same DLL.
set(_libs "/Brepro /libpath:\"${_xwin}/crt/lib/${_lib_arch}\" /libpath:\"${_xwin}/sdk/lib/um/${_lib_arch}\" /libpath:\"${_xwin}/sdk/lib/ucrt/${_lib_arch}\"")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${_libs}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${_libs}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${_libs}")
set(CMAKE_RC_FLAGS_INIT "/I \"${_xwin}/sdk/include/um\" /I \"${_xwin}/sdk/include/shared\"")

# Qt for Windows from obs-deps; its build tools (moc) come from the macOS Qt of the same version.
set(QT_HOST_PATH "${_root}/.deps/qt6" CACHE PATH "Host Qt with moc for the cross build")
set(CMAKE_FIND_ROOT_PATH "${EASY_MATRIX_WIN_DEPS}/qt6")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(OBS_IMPORT_LIBS "${EASY_MATRIX_WIN_DEPS}/obs-libs" CACHE PATH "obs.lib and obs-frontend-api.lib")
