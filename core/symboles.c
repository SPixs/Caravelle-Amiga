/* symboles.c : voir symboles.h (RF2, sonde S91). */
#include "symboles.h"

/* Les bras des traits de cadre U+2500 à U+257F (haut 1, bas 2, gauche 4, droite 8), tirés des noms Unicode ; 0 pour
   les diagonales. */
static const unsigned char bras[128] = {
    12, 12, 3, 3, 12, 12, 3, 3, 12, 12, 3, 3, 10, 10, 10, 10, 6, 6, 6, 6, 9, 9, 9, 9, 5, 5, 5, 5, 11, 11, 11, 11,
    11, 11, 11, 11, 7, 7, 7, 7, 7, 7, 7, 7, 14, 14, 14, 14, 14, 14, 14, 14, 13, 13, 13, 13, 13, 13, 13, 13, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 12, 12, 3, 3, 12, 3, 10, 10, 10, 6, 6, 6, 9, 9, 9, 5,
    5, 5, 11, 11, 11, 7, 7, 7, 14, 14, 14, 13, 13, 13, 15, 15, 15, 10, 6, 5, 9, 0, 0, 0, 4, 1, 8, 2, 4, 1, 8, 2,
    12, 3, 12, 3
};

int symbole_de(unsigned long p)
{
    if (p >= 0x2500 && p <= 0x257F) return bras[p - 0x2500] ? 0x80 | bras[p - 0x2500] : 0;
    switch (p) {
    case 0x2190: return SYMBOLE_FLECHES + 0;           /* ← */
    case 0x2191: return SYMBOLE_FLECHES + 1;           /* ↑ */
    case 0x2192: return SYMBOLE_FLECHES + 2;           /* → */
    case 0x2193: return SYMBOLE_FLECHES + 3;           /* ↓ */
    case 0x2196: return SYMBOLE_FLECHES + 4;           /* ↖ */
    case 0x2197: return SYMBOLE_FLECHES + 5;           /* ↗ */
    case 0x2198: return SYMBOLE_FLECHES + 6;           /* ↘ */
    case 0x2199: return SYMBOLE_FLECHES + 7;           /* ↙ */
    case 0x2588: return SYMBOLE_PAVES + 0;             /* █ */
    case 0x2580: return SYMBOLE_PAVES + 1;             /* ▀ */
    case 0x2584: return SYMBOLE_PAVES + 2;             /* ▄ */
    case 0x258C: return SYMBOLE_PAVES + 3;             /* ▌ */
    case 0x2590: return SYMBOLE_PAVES + 4;             /* ▐ */
    }
    return 0;
}

int symbole_ascii(char c, char s[3])
{
    unsigned char u = (unsigned char)c;
    s[0] = c;
    if (!EST_SYMBOLE(u)) return 1;
    if (u < SYMBOLE_FLECHES) {
        int h = u & (SYMBOLE_GAUCHE | SYMBOLE_DROITE), v = u & (SYMBOLE_HAUT | SYMBOLE_BAS);
        s[0] = h && v ? '+' : h ? '-' : '|';
    } else if (u < SYMBOLE_PAVES) {
        s[0] = "<^>v\\/\\/"[u - SYMBOLE_FLECHES];
    } else if (u == SYMBOLE_POINTS) {
        s[0] = s[1] = s[2] = '.';
        return 3;
    } else if (u >= SYMBOLE_MENU) {
        s[0] = '=';
    } else {
        s[0] = '#';
    }
    return 1;
}

static void rectangle(struct SymboleTrait *t, int x0, int y0, int x1, int y1)
{
    t->x0 = (short)(x0 < x1 ? x0 : x1);
    t->x1 = (short)(x0 < x1 ? x1 : x0);
    t->y0 = (short)(y0 < y1 ? y0 : y1);
    t->y1 = (short)(y0 < y1 ? y1 : y0);
    t->segment = 0;
}

static void segment(struct SymboleTrait *t, int x0, int y0, int x1, int y1)
{
    t->x0 = (short)x0;
    t->y0 = (short)y0;
    t->x1 = (short)x1;
    t->y1 = (short)y1;
    t->segment = 1;
}

int symbole_traits(unsigned char c, int w, int h, struct SymboleTrait t[SYMBOLE_TRAITS_MAX])
{
    int n = 0, cx = (w - 1) / 2, cy = (h - 1) / 2;
    if (w < 1 || h < 1 || !EST_SYMBOLE(c)) return 0;
    if (c < SYMBOLE_FLECHES) {                           /* un trait de cadre : ses bras, jusqu'aux bords */
        int b = c & 15;
        if ((b & SYMBOLE_GAUCHE) && (b & SYMBOLE_DROITE)) rectangle(&t[n++], 0, cy, w - 1, cy);
        else if (b & SYMBOLE_GAUCHE) rectangle(&t[n++], 0, cy, cx, cy);
        else if (b & SYMBOLE_DROITE) rectangle(&t[n++], cx, cy, w - 1, cy);
        if ((b & SYMBOLE_HAUT) && (b & SYMBOLE_BAS)) rectangle(&t[n++], cx, 0, cx, h - 1);
        else if (b & SYMBOLE_HAUT) rectangle(&t[n++], cx, 0, cx, cy);
        else if (b & SYMBOLE_BAS) rectangle(&t[n++], cx, cy, cx, h - 1);
        return n;
    }
    if (c < SYMBOLE_PAVES) {                             /* une flèche : la hampe, puis la pointe */
        int s = (w - 2) / 2, a;
        if (s < 2) s = 2;
        a = 2 * s / 3 + 1;
        if (a > s) a = s;
        switch (c - SYMBOLE_FLECHES) {
        case 0:                                          /* ← */
            rectangle(&t[0], cx - s, cy, cx + s, cy);
            segment(&t[1], cx - s, cy, cx - s + a, cy - a);
            segment(&t[2], cx - s, cy, cx - s + a, cy + a);
            break;
        case 1:                                          /* ↑ */
            rectangle(&t[0], cx, cy - s, cx, cy + s);
            segment(&t[1], cx, cy - s, cx - a, cy - s + a);
            segment(&t[2], cx, cy - s, cx + a, cy - s + a);
            break;
        case 2:                                          /* → */
            rectangle(&t[0], cx - s, cy, cx + s, cy);
            segment(&t[1], cx + s, cy, cx + s - a, cy - a);
            segment(&t[2], cx + s, cy, cx + s - a, cy + a);
            break;
        case 3:                                          /* ↓ */
            rectangle(&t[0], cx, cy - s, cx, cy + s);
            segment(&t[1], cx, cy + s, cx - a, cy + s - a);
            segment(&t[2], cx, cy + s, cx + a, cy + s - a);
            break;
        case 4:                                          /* ↖ */
            segment(&t[0], cx + s, cy + s, cx - s, cy - s);
            rectangle(&t[1], cx - s, cy - s, cx - s + a, cy - s);
            rectangle(&t[2], cx - s, cy - s, cx - s, cy - s + a);
            break;
        case 5:                                          /* ↗ */
            segment(&t[0], cx - s, cy + s, cx + s, cy - s);
            rectangle(&t[1], cx + s - a, cy - s, cx + s, cy - s);
            rectangle(&t[2], cx + s, cy - s, cx + s, cy - s + a);
            break;
        case 6:                                          /* ↘ */
            segment(&t[0], cx - s, cy - s, cx + s, cy + s);
            rectangle(&t[1], cx + s - a, cy + s, cx + s, cy + s);
            rectangle(&t[2], cx + s, cy + s - a, cx + s, cy + s);
            break;
        default:                                         /* ↙ */
            segment(&t[0], cx + s, cy - s, cx - s, cy + s);
            rectangle(&t[1], cx - s, cy + s, cx - s + a, cy + s);
            rectangle(&t[2], cx - s, cy + s - a, cx - s, cy + s);
            break;
        }
        return 3;
    }
    if (c >= SYMBOLE_MENU) {                             /* RF83 : trois barres, d'une case à l'autre */
        int e = h >= 16 ? 1 : 0, p = h / 4 > 0 ? h / 4 : 1, g = c == SYMBOLE_MENU ? 1 : 0, d = c == SYMBOLE_MENU ? w - 1 : w - 2, k;
        if (d < g) d = g;
        for (k = 0; k < 3; k++) rectangle(&t[k], g, cy + (k - 1) * p, d, cy + (k - 1) * p + e);
        return 3;
    }
    if (c == SYMBOLE_POINTS) {                           /* trois points sur la ligne de base (aux trois quarts) */
        int y = 3 * h / 4 - 1, e = w >= 12 ? 1 : 0, k;
        for (k = 0; k < 3; k++) {
            int x = (2 * k + 1) * w / 6;
            rectangle(&t[k], x, y - e, x + e, y);
        }
        return 3;
    }
    switch (c - SYMBOLE_PAVES) {                         /* un pavé */
    case 0: rectangle(&t[0], 0, 0, w - 1, h - 1); break;
    case 1: rectangle(&t[0], 0, 0, w - 1, h / 2 - 1); break;
    case 2: rectangle(&t[0], 0, h / 2, w - 1, h - 1); break;
    case 3: rectangle(&t[0], 0, 0, w / 2 - 1, h - 1); break;
    default: rectangle(&t[0], w / 2, 0, w - 1, h - 1); break;
    }
    return 1;
}
