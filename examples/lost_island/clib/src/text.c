#include "clib/text.h"

#include <stdarg.h>

u32 ec_length(const char *text) {
    u32 length = 0;
    while (text[length] != 0)
        ++length;
    return length;
}

s32 ec_compare(const char *a, const char *b) {
    while (*a != 0 && *a == *b)
        ++a, ++b;
    return (s32)(u8)*a - (s32)(u8)*b;
}

u32 ec_copy(char *to, const char *from, u32 size) {
    u32 length = 0;
    if (size == 0)
        return 0;
    for (; length + 1 < size && from[length] != 0; ++length)
        to[length] = from[length];
    to[length] = 0;
    return length;
}

u32 ec_format(char *to, u32 size, const char *format, ...) {
    u32     length = 0;
    va_list values;
    if (size == 0)
        return 0;
    va_start(values, format);
    for (; *format != 0; ++format) {
        char        digits[12];
        const char *text  = digits;
        u32         count = 1, width = 0;
        char        fill  = ' ', sign = 0;
        if (*format != '%') {
            digits[0] = *format;
        } else {
            ++format;
            if (*format == '0')
                fill = '0';
            while (*format >= '0' && *format <= '9')
                width = width * 10 + (u32)(*format++ - '0');
            switch (*format) {
                case 'c': digits[0] = (char)va_arg(values, int); break;
                case 's':
                    text  = va_arg(values, const char *);
                    count = ec_length(text);
                    break;
                case 'd':
                case 'u':
                case 'x': {
                    u32       value = va_arg(values, u32);
                    const u32 base  = *format == 'x' ? 16 : 10;
                    char     *at    = digits + sizeof digits;
                    if (*format == 'd' && (s32)value < 0) {
                        sign  = '-';
                        value = 0u - value;
                    }
                    do {
                        *--at = "0123456789abcdef"[value % base];
                        value /= base;
                    } while (value != 0);
                    text  = at;
                    count = (u32)(digits + sizeof digits - at);
                    break;
                }
                case 0: --format; /* a lone % at the end */ /* fall through */
                default: digits[0] = '%'; break;
            }
        }
        const u32 whole = count + (sign != 0);
        if (sign != 0 && fill == '0' && length + 1 < size)
            to[length++] = sign;
        for (u32 i = whole; i < width && length + 1 < size; ++i)
            to[length++] = fill;
        if (sign != 0 && fill == ' ' && length + 1 < size)
            to[length++] = sign;
        for (u32 i = 0; i < count && length + 1 < size; ++i)
            to[length++] = text[i];
    }
    va_end(values);
    to[length] = 0;
    return length;
}
