#include "string.h"

#include <stdint.h>

/* Kept at global scope with C linkage: GCC is allowed to emit implicit
 * memset/memcpy calls even under -ffreestanding (block moves, zero-init). */

void *memset(void *s, int c, size_t n)
{
    unsigned char *p = (unsigned char *)s;

    /* align to word boundary */
    while (n && ((uintptr_t)p & 7)) {
        *p++ = (unsigned char)c;
        n--;
    }

    /* build a word filled with the target byte */
    uint64_t word = 0;
    for (int i = 0; i < 8; i++)
        word = (word << 8) | (uint8_t)c;

    /* store whole words */
    {
        uint64_t *wp = (uint64_t *)p;
        size_t words = n / 8;
        while (words--)
            *wp++ = word;
        p = (unsigned char *)wp;
    }

    /* store trailing bytes */
    n %= 8;
    while (n--)
        *p++ = (unsigned char)c;

    return s;
}

void *memcpy(void *dst, const void *src, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;

    /* align destination to word boundary */
    while (n && ((uintptr_t)d & 7)) {
        *d++ = *s++;
        n--;
    }

    /* copy whole words */
    {
        uint64_t *dw = (uint64_t *)d;
        const uint64_t *sw = (const uint64_t *)s;
        size_t words = n / 8;
        while (words--)
            *dw++ = *sw++;
        d = (unsigned char *)dw;
        s = (const unsigned char *)sw;
    }

    /* copy trailing bytes */
    n %= 8;
    while (n--)
        *d++ = *s++;

    return dst;
}
