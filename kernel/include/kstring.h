/* Sky Kernel — freestanding string/memory library.
 * Sky OS is built with -ffreestanding -fno-builtin, so the kernel
 * provides every libc primitive it uses itself (this lives in
 * kernel/lib/kstring.c and mirrors libs/sky-libc/string/ natively). */
#ifndef SKY_KSTRING_H
#define SKY_KSTRING_H

#include <stddef.h>

size_t kstrlen(const char *s);
int kstrcmp(const char *a, const char *b);
int kstrncmp(const char *a, const char *b, size_t n);
void kstrcpy(char *dst, const char *src);
char *kstrcat(char *dst, const char *src);
void *kmemset(void *dst, int value, size_t n);
void *kmemcpy(void *dst, const void *src, size_t n);
int kmemcmp(const void *a, const void *b, size_t n);

/* Parse a (optionally negative) decimal integer. Returns 1 on success
 * and stores the value through `out`. Used by the Sky Shell. */
int k_atoi(const char *s, int *out);

/* Lower-case an ASCII string in place (command names are case-insensitive). */
void kstrlower(char *s);

#endif /* SKY_KSTRING_H */
