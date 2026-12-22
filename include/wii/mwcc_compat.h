/* MWCC intrinsics the game and JSystem call, for building with devkitPPC
   (force-included: -include wii/mwcc_compat.h). Same instructions as MWCC. */
#pragma once
#ifndef __MWERKS__
#define __declspec(x) __attribute__((x))
#ifdef __cplusplus
extern "C" {
#endif
static inline float __fres(float x) { float r; __asm__("fres %0,%1" : "=f"(r) : "f"(x)); return r; }
static inline double __fsel(double c, double a, double b) { double r; __asm__("fsel %0,%1,%2,%3" : "=f"(r) : "f"(c), "f"(a), "f"(b)); return r; }
static inline int __abs(int x) { return x < 0 ? -x : x; }
static inline void *__memcpy(void *d, const void *s, unsigned n) { return __builtin_memcpy(d, s, n); }
static inline int __cntlzw(unsigned x) { return x ? __builtin_clz(x) : 32; }
static inline void __dcbz(void *p, int off) { __asm__ volatile("dcbz %0,%1" :: "b"(off), "r"(p) : "memory"); }
static inline void __sync(void) { __asm__ volatile("sync" ::: "memory"); }
/* insert (b rotl sh) into a under mask bits mb..me (big-endian bit numbers) */
static inline int __rlwimi(int a, int b, int sh, int mb, int me) {
    unsigned r = ((unsigned)b << sh) | (sh ? (unsigned)b >> (32 - sh) : 0);
    unsigned m = (mb <= me) ? ((~0u >> mb) & (~0u << (31 - me))) : ((~0u >> mb) | (~0u << (31 - me)));
    return (int)(((unsigned)a & ~m) | (r & m));
}
static inline float sqrtf(float x) { return __builtin_sqrtf(x); }
#ifdef __cplusplus
}
#endif
#endif
