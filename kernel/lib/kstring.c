/* Sky Kernel — freestanding string/memory primitives.
 * Deliberately dependency-free: the kernel must not assume a libc
 * exists below it. These are the exact routines the native
 * libs/sky-libc/string/ wraps for userland later. */

#include "kstring.h"

size_t kstrlen(const char *s) {
    size_t n = 0;
    while (s[n] != '\0') n++;
    return n;
}

int kstrcmp(const char *a, const char *b) {
    while (*a != '\0' && *a == *b) { a++; b++; }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

int kstrncmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i]) return (int)(unsigned char)a[i] - (int)(unsigned char)b[i];
        if (a[i] == '\0') return 0;
    }
    return 0;
}

void kstrcpy(char *dst, const char *src) {
    while ((*dst++ = *src++) != '\0') { }
}

char *kstrcat(char *dst, const char *src) {
    char *p = dst;
    while (*p) p++;
    while ((*p++ = *src++) != '\0') { }
    return dst;
}

void *kmemset(void *dst, int value, size_t n) {
    unsigned char *d = (unsigned char *)dst;
    for (size_t i = 0; i < n; i++) d[i] = (unsigned char)value;
    return dst;
}

void *kmemcpy(void *dst, const void *src, size_t n) {
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    for (size_t i = 0; i < n; i++) d[i] = s[i];
    return dst;
}

int kmemcmp(const void *a, const void *b, size_t n) {
    const unsigned char *x = (const unsigned char *)a;
    const unsigned char *y = (const unsigned char *)b;
    for (size_t i = 0; i < n; i++) {
        if (x[i] != y[i]) return (int)x[i] - (int)y[i];
    }
    return 0;
}

int k_atoi(const char *s, int *out) {
    if (!s || !*s) return 0;
    int sign = 1, value = 0, digits = 0;
    if (*s == '-') { sign = -1; s++; }
    else if (*s == '+') { s++; }
    while (*s >= '0' && *s <= '9') {
        value = value * 10 + (*s - '0');
        s++;
        digits++;
    }
    if (!digits) return 0;
    *out = sign * value;
    return 1;
}

void kstrlower(char *s) {
    for (; *s; s++) {
        if (*s >= 'A' && *s <= 'Z') *s = (char)(*s - 'A' + 'a');
    }
}

/* Standard names: gcc may emit memset/memcpy libcalls for aggregate
 * copies even with -fno-builtin; route them to the kmem routines. */
void *memset(void *dst, int value, size_t n) { return kmemset(dst, value, n); }
void *memcpy(void *dst, const void *src, size_t n) { return kmemcpy(dst, src, n); }
int memcmp(const void *a, const void *b, size_t n) { return kmemcmp(a, b, n); }
