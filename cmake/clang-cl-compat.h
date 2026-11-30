// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Giordano Fiacchini
// Forced into every file of the clang-cl cross build (cmake/windows-clang-cl.cmake).
// MSVC 2019 and later have the _udiv128 intrinsic, which libobs' util_uint64.h uses; clang-cl
// does not. Same semantics: divides the 128-bit value high:low by divisor, with one divq.
#pragma once
#if defined(__clang__) && defined(_M_X64)
static inline unsigned __int64 _udiv128(unsigned __int64 high, unsigned __int64 low, unsigned __int64 divisor,
                                       unsigned __int64 *remainder)
{
  unsigned __int64 quotient;
  unsigned __int64 rest;
  __asm__("divq %4" : "=a"(quotient), "=d"(rest) : "a"(low), "d"(high), "r"(divisor));
  *remainder = rest;
  return quotient;
}
#endif
