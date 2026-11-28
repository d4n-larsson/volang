/* The memory primitives GCC may call even in freestanding code (spec 008 research R3). The toolchain
 * links no C library, so the C side provides them (except in the instrumented build). */
#include "vo.h"

#ifndef VO_HOSTED /* the instrumented build uses the C library's (which ASan checks) */

void *memcpy(void *dst, const void *src, size_t n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    for (; n >= 8; n -= 8, d += 8, s += 8) ST8(d, LD8(s));
    while (n--) *d++ = *s++;
    return dst;
}

void *memmove(void *dst, const void *src, size_t n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    if (d < s) {
        for (; n >= 8; n -= 8, d += 8, s += 8) ST8(d, LD8(s)); /* each word is read before it is written */
        while (n--) *d++ = *s++;
    } else {
        for (; n >= 8; n -= 8) ST8(d + n - 8, LD8(s + n - 8));
        while (n--) d[n] = s[n];
    }
    return dst;
}

void *memset(void *dst, int c, size_t n)
{
    unsigned char *d = dst;
    unsigned long w = (unsigned char)c * 0x0101010101010101UL;
    for (; n >= 8; n -= 8, d += 8) ST8(d, w);
    while (n--) *d++ = (unsigned char)c;
    return dst;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = a, *y = b;
    for (; n >= 8 && LD8(x) == LD8(y); n -= 8, x += 8, y += 8) {
    }
    for (; n; n--, x++, y++)
        if (*x != *y) return *x < *y ? -1 : 1;
    return 0;
}
#endif
