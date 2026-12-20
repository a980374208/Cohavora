// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>

#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
#include <intrin.h>
#elif (defined(__GNUC__) || defined(__clang__)) && (defined(__x86_64__) || defined(__i386__))
#include <cpuid.h>
#endif

namespace cohavora::platform {

inline bool DetectAvx2AndFma() noexcept {
#if defined(_M_X64) || defined(__x86_64__) || defined(_M_IX86) || defined(__i386__)
    int regs[4]{0, 0, 0, 0};
#if defined(_MSC_VER)
    __cpuid(regs, 0);
    const int max_leaf = regs[0];
    if (max_leaf < 7) return false;
    __cpuid(regs, 1);
    const bool osxsave = (regs[2] & (1 << 27)) != 0;
    const bool avx = (regs[2] & (1 << 28)) != 0;
    const bool fma = (regs[2] & (1 << 12)) != 0;
    if (!osxsave || !avx || !fma) return false;
    const unsigned long long xcr0 = _xgetbv(0);
    if ((xcr0 & 0x6ULL) != 0x6ULL) return false;
    __cpuidex(regs, 7, 0);
    return (regs[1] & (1 << 5)) != 0;
#else
    unsigned int eax = 0, ebx = 0, ecx = 0, edx = 0;
    if (!__get_cpuid(0, &eax, &ebx, &ecx, &edx) || eax < 7) return false;
    if (!__get_cpuid(1, &eax, &ebx, &ecx, &edx)) return false;
    const bool osxsave = (ecx & (1u << 27)) != 0;
    const bool avx = (ecx & (1u << 28)) != 0;
    const bool fma = (ecx & (1u << 12)) != 0;
    if (!osxsave || !avx || !fma) return false;
    unsigned int xcr_lo = 0, xcr_hi = 0;
    __asm__ __volatile__("xgetbv" : "=a"(xcr_lo), "=d"(xcr_hi) : "c"(0));
    if ((xcr_lo & 0x6u) != 0x6u) return false;
    __cpuid_count(7, 0, eax, ebx, ecx, edx);
    return (ebx & (1u << 5)) != 0;
#endif
#else
    return false;
#endif
}

inline bool HasAvx2() noexcept {
    static const bool supported = DetectAvx2AndFma();
    return supported;
}

inline constexpr bool HasNeon() noexcept {
#if defined(__aarch64__) || defined(_M_ARM64) || defined(__ARM_NEON)
    return true;
#else
    return false;
#endif
}

} // namespace cohavora::platform
