#include "string.h"

void *memset(void *dst, int c, size_t n)
{
    void *ret = dst;
    uint32_t v = (uint8_t)c;
    v |= v << 8;
    v |= v << 16;
    uint32_t dwords = n >> 2;
    uint32_t tail = n & 3;
    __asm__ volatile("cld; rep stosl"
                     : "+D"(dst), "+c"(dwords)
                     : "a"(v)
                     : "memory");
    uint8_t *d = dst;
    while (tail--)
        *d++ = (uint8_t)c;
    return ret;
}

void *memcpy(void *dst, const void *src, size_t n)
{
    void *ret = dst;
    uint32_t dwords = n >> 2;
    uint32_t tail = n & 3;
    __asm__ volatile("cld; rep movsl"
                     : "+D"(dst), "+S"(src), "+c"(dwords)
                     :
                     : "memory");
    uint8_t *d = dst;
    const uint8_t *s = src;
    while (tail--)
        *d++ = *s++;
    return ret;
}

void *memmove(void *dst, const void *src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;
    if (d < s) {
        while (n--)
            *d++ = *s++;
    } else {
        d += n;
        s += n;
        while (n--)
            *--d = *--s;
    }
    return dst;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *x = a, *y = b;
    while (n--) {
        if (*x != *y)
            return (int)*x - (int)*y;
        x++;
        y++;
    }
    return 0;
}

size_t strlen(const char *s)
{
    size_t n = 0;
    while (s[n])
        n++;
    return n;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
    while (n && *a && *a == *b) {
        a++;
        b++;
        n--;
    }
    if (!n)
        return 0;
    return (unsigned char)*a - (unsigned char)*b;
}

char *strcpy(char *dst, const char *src)
{
    char *d = dst;
    while ((*d++ = *src++))
        ;
    return dst;
}

char *strncpy(char *dst, const char *src, size_t n)
{
    size_t i = 0;
    for (; i < n && src[i]; i++)
        dst[i] = src[i];
    for (; i < n; i++)
        dst[i] = 0;
    return dst;
}

char *strstr(const char *haystack, const char *needle)
{
    if (!*needle)
        return (char *)haystack;
    for (; *haystack; haystack++) {
        const char *h = haystack, *n = needle;
        while (*h && *n && *h == *n) {
            h++;
            n++;
        }
        if (!*n)
            return (char *)haystack;
    }
    return NULL;
}

char *strchr(const char *s, int c)
{
    for (;; s++) {
        if (*s == (char)c)
            return (char *)s;
        if (!*s)
            return NULL;
    }
}

int atoi(const char *s)
{
    int sign = 1, v = 0;
    while (*s == ' ')
        s++;
    if (*s == '-') {
        sign = -1;
        s++;
    } else if (*s == '+') {
        s++;
    }
    while (*s >= '0' && *s <= '9')
        v = v * 10 + (*s++ - '0');
    return v * sign;
}

char *itoa(int value, char *buf, int base)
{
    static const char digits[] = "0123456789abcdef";
    char tmp[34];
    int i = 0, neg = 0;
    unsigned int v;

    if (base < 2 || base > 16) {
        buf[0] = 0;
        return buf;
    }
    if (value < 0 && base == 10) {
        neg = 1;
        v = (unsigned int)(-value);
    } else {
        v = (unsigned int)value;
    }
    do {
        tmp[i++] = digits[v % (unsigned int)base];
        v /= (unsigned int)base;
    } while (v);
    if (neg)
        tmp[i++] = '-';
    int j = 0;
    while (i)
        buf[j++] = tmp[--i];
    buf[j] = 0;
    return buf;
}
