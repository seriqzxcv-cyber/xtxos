#include "types.h"
#include "string.h"

typedef __builtin_va_list va_list;
#define va_start(v, l) __builtin_va_start(v, l)
#define va_arg(v, l)   __builtin_va_arg(v, l)
#define va_end(v)      __builtin_va_end(v)

typedef struct out {
    char *buf;
    size_t size;
    size_t pos;
} out_t;

static void out_ch(out_t *o, char c)
{
    if (o->pos + 1 < o->size)
        o->buf[o->pos] = c;
    o->pos++;
}

static void out_str(out_t *o, const char *s)
{
    while (*s)
        out_ch(o, *s++);
}

static void out_pad(out_t *o, char c, int n)
{
    while (n-- > 0)
        out_ch(o, c);
}

static void out_num(out_t *o, uint32_t v, int base, int upper, int width,
                    int zero, int left)
{
    static const char lower[] = "0123456789abcdef";
    static const char upper_d[] = "0123456789ABCDEF";
    const char *digits = upper ? upper_d : lower;
    char tmp[34];
    int n = 0;

    if (v == 0) {
        tmp[n++] = '0';
    } else {
        while (v) {
            tmp[n++] = digits[v % (uint32_t)base];
            v /= (uint32_t)base;
        }
    }
    int pad = width > n ? width - n : 0;
    if (!left && !zero)
        out_pad(o, ' ', pad);
    if (zero && !left)
        out_pad(o, '0', pad);
    for (int i = n - 1; i >= 0; i--)
        out_ch(o, tmp[i]);
    if (left)
        out_pad(o, ' ', pad);
}

int kvsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
    out_t o = { buf, size, 0 };

    while (*fmt) {
        if (*fmt != '%') {
            out_ch(&o, *fmt++);
            continue;
        }
        fmt++;
        int left = 0, zero = 0, plus = 0, width = 0;
        while (*fmt == '-' || *fmt == '0' || *fmt == '+') {
            if (*fmt == '-')
                left = 1;
            else if (*fmt == '0')
                zero = 1;
            else
                plus = 1;
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9')
            width = width * 10 + (*fmt++ - '0');
        while (*fmt == 'l' || *fmt == 'h' || *fmt == 'z')
            fmt++;

        char c = *fmt++;
        if (c == '%') {
            out_ch(&o, '%');
        } else if (c == 'c') {
            out_ch(&o, (char)va_arg(ap, int));
        } else if (c == 's') {
            const char *s = va_arg(ap, const char *);
            if (!s)
                s = "(null)";
            int len = (int)strlen(s);
            int pad = width > len ? width - len : 0;
            if (!left)
                out_pad(&o, ' ', pad);
            out_str(&o, s);
            if (left)
                out_pad(&o, ' ', pad);
        } else if (c == 'd' || c == 'i') {
            int v = va_arg(ap, int);
            uint32_t u;
            if (v < 0) {
                out_ch(&o, '-');
                u = (uint32_t)(-v);
                if (width)
                    width--;
            } else {
                u = (uint32_t)v;
                if (plus) {
                    out_ch(&o, '+');
                    if (width)
                        width--;
                }
            }
            out_num(&o, u, 10, 0, width, zero, left);
        } else if (c == 'u') {
            out_num(&o, va_arg(ap, uint32_t), 10, 0, width, zero, left);
        } else if (c == 'x') {
            out_num(&o, va_arg(ap, uint32_t), 16, 0, width, zero, left);
        } else if (c == 'X') {
            out_num(&o, va_arg(ap, uint32_t), 16, 1, width, zero, left);
        } else if (c == 'p') {
            out_str(&o, "0x");
            out_num(&o, (uint32_t)(uintptr_t)va_arg(ap, void *), 16, 0, 8, 1, 0);
        } else {
            out_ch(&o, '%');
            if (c)
                out_ch(&o, c);
        }
    }
    if (o.size)
        o.buf[o.pos < o.size ? o.pos : o.size - 1] = 0;
    return (int)o.pos;
}

int ksnprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = kvsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return n;
}
