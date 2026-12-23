/* source.c : voir source.h (sonde S160). */
#include "source.h"

static int debute(const char *t, const char *m) { while (*m && *t == *m) t++, m++; return !*m; }
static int hexa(int c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }

unsigned long source_taille(const char *src)
{
    unsigned long n = 0;
    if (!debute(src, "data:") && !debute(src, "svg:")) return 0;
    while (src[n]) n++;
    return n + 1;
}

static int base64(int c)
{
    return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' || c == '-' ? 62 : c == '/' || c == '_' ? 63 : -1;
}

unsigned long source_ecrire(const char *src, unsigned char *o)
{
    unsigned long n = 0;
    if (debute(src, "svg:")) {
        const char *encre = src + 4, *t = src + 12;      /* #rrvvbb; */
        while (*t) {
            if (*t == 'c' && debute(t, "currentColor")) {
                int k;
                for (k = 0; k < 7; k++) o[n++] = (unsigned char)encre[k];
                t += 12;
            } else {
                o[n++] = (unsigned char)*t++;
            }
        }
        return n;
    }
    {
        const char *t = src;
        int b64 = 0;
        for (; *t && *t != ','; t++) if (*t == ';' && debute(t, ";base64")) b64 = 1;
        if (!*t) return 0;
        t++;
        if (b64) {
            unsigned long v = 0;
            int bits = 0;
            for (; *t; t++) {
                int c = *t == '%' && hexa(t[1]) >= 0 && hexa(t[2]) >= 0 ? hexa(t[1]) * 16 + hexa(t[2]) : *t, k = base64(c);
                if (*t == '%' && c != '%') t += 2;
                if (k < 0) continue;
                v = v << 6 | (unsigned long)k;
                if ((bits += 6) >= 8) o[n++] = (unsigned char)(v >> (bits -= 8) & 255);
            }
        } else {
            while (*t) {
                if (*t == '%' && hexa(t[1]) >= 0 && hexa(t[2]) >= 0) {
                    o[n++] = (unsigned char)(hexa(t[1]) * 16 + hexa(t[2]));
                    t += 3;
                } else {
                    o[n++] = (unsigned char)*t++;
                }
            }
        }
    }
    return n;
}
