#include <kernel.h>

typedef struct {
    char *buf;
    u32 size;
    u32 pos;
} out_ctx_t;

static void emit(out_ctx_t *o, char c)
{
    if (o->buf) {
        if (o->pos + 1 < o->size) o->buf[o->pos++] = c;
    } else {
        vga_putc(c);
    }
}

static void emit_pad(out_ctx_t *o, char c, u32 n)
{
    while (n--) emit(o, c);
}

static void emit_num(out_ctx_t *o, u32 val, u32 base, bool upper,
                     bool negative, u32 width, bool left, bool zeropad)
{
    char tmp[32];
    u32 n = 0;
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    if (val == 0) tmp[n++] = '0';
    while (val) {
        tmp[n++] = digits[val % base];
        val /= base;
    }
    if (negative && n < sizeof(tmp)) tmp[n++] = '-';
    u32 total = n;
    if (!left && width > total) {
        emit_pad(o, zeropad && !negative ? '0' : ' ', width - total);
    }
    while (n) emit(o, tmp[--n]);
    if (left && width > total) emit_pad(o, ' ', width - total);
}

int kvprintf(char *buf, u32 bufsz, const char *fmt, va_list ap)
{
    out_ctx_t out = { buf, bufsz, 0 };
    const char *p = fmt;

    while (*p) {
        if (*p != '%') { emit(&out, *p++); continue; }
        p++;
        if (*p == '%') { emit(&out, '%'); p++; continue; }

        bool left = false, zeropad = false;
        while (*p == '-' || *p == '0') {
            if (*p == '-') left = true;
            else if (!left) zeropad = true;
            p++;
        }
        u32 width = 0;
        while (isdigit_char(*p)) { width = width * 10 + (*p - '0'); p++; }
        if (*p == 'l' || *p == 'z' || *p == 'h') {
            if (*p == 'h' && p[1] == 'h') p++;
            p++;
        }

        char spec = *p++;
        switch (spec) {
        case 's': {
            const char *s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            u32 len = strlen(s);
            if (!left && width > len) emit_pad(&out, ' ', width - len);
            while (*s) emit(&out, *s++);
            if (left && width > len) emit_pad(&out, ' ', width - len);
            break;
        }
        case 'c':
            emit(&out, (char)va_arg(ap, int));
            break;
        case 'd':
        case 'i': {
            int v = va_arg(ap, int);
            bool neg = v < 0;
            u32 mag = neg ? (u32)(-(v + 1)) + 1 : (u32)v;
            emit_num(&out, mag, 10, false, neg, width, left, zeropad);
            break;
        }
        case 'u':
            emit_num(&out, va_arg(ap, unsigned int), 10, false, false,
                     width, left, zeropad);
            break;
        case 'x':
        case 'X':
            emit_num(&out, va_arg(ap, unsigned int), 16, spec == 'X', false,
                     width, left, zeropad);
            break;
        case 'p': {
            u32 v = va_arg(ap, u32);
            emit(&out, '0'); emit(&out, 'x');
            emit_num(&out, v, 16, false, false, width ? width : 8, false, true);
            break;
        }
        default:
            emit(&out, '%');
            emit(&out, spec ? spec : '?');
            break;
        }
    }
    if (out.buf) out.buf[out.pos] = 0;
    return (int)out.pos;
}

int kprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = kvprintf(NULL, 0, fmt, ap);
    va_end(ap);
    return n;
}

int ksprintf(char *buf, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = kvprintf(buf, 4096, fmt, ap);
    va_end(ap);
    return n;
}
