/* vo's freestanding declarations for vendored code (constitution 1.4.0): only what it uses. */
#ifndef VO_SHIM_STRING_H
#define VO_SHIM_STRING_H
#include <stddef.h>
void *memcpy(void *dst, const void *src, size_t n);
void *memmove(void *dst, const void *src, size_t n);
void *memset(void *dst, int c, size_t n);
int memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, size_t n);
char *strchr(const char *s, int c);
char *strstr(const char *h, const char *n);
char *strncpy(char *dst, const char *src, size_t n); /* spec 128: the certificate writer */
char *strrchr(const char *s, int c); /* spec 026: SQLite */
void *memchr(const void *s, int c, size_t n);
size_t strspn(const char *s, const char *accept);
size_t strcspn(const char *s, const char *reject);
#endif
