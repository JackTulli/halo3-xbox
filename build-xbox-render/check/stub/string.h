#ifndef STUB_STRING_H
#define STUB_STRING_H
typedef __typeof__(sizeof(0)) size_t;
#define NULL ((void *)0)
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
#endif
