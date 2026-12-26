/* css_valeurs.inc : nombres, longueurs, couleurs et déclarations du CSS (inclus par cascade.c, sonde S160). */

#define PX 64

static int minus(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int blanc(int c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f'; }
static int chiffre(int c) { return c >= '0' && c <= '9'; }
static int ident(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || chiffre(c) || c == '-' || c == '_' || (unsigned char)c >= 0x80 || c == '\\'; }
static int hexa(int c) { c = minus(c); return chiffre(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
static int est(const char *t, int n, const char *mot)
{
    int i;
    for (i = 0; i < n && mot[i] && minus((unsigned char)t[i]) == mot[i]; i++) {}
    return i == n && !mot[i];
}
static int debute(const char *t, int n, const char *mot)
{
    int i;
    for (i = 0; mot[i]; i++) if (i >= n || minus((unsigned char)t[i]) != mot[i]) return 0;
    return 1;
}
static void rogner(const char **t, int *n)
{
    while (*n > 0 && blanc((unsigned char)**t)) (*t)++, (*n)--;
    while (*n > 0 && blanc((unsigned char)(*t)[*n - 1])) (*n)--;
}
static void copier(void *d, const void *s, unsigned long n)
{
    unsigned char *a = (unsigned char *)d;
    const unsigned char *b = (const unsigned char *)s;
    while (n--) *a++ = *b++;
}
static unsigned empreinte(const char *t, int n) { return (unsigned)css_empreinte(t, n); }
static unsigned empreinte_min(const char *t, int n)
{
    char b[64];
    int i;
    if (n > (int)sizeof(b)) n = (int)sizeof(b);
    for (i = 0; i < n; i++) b[i] = (char)minus((unsigned char)t[i]);
    return empreinte(b, n);
}

/* i : juste après une « ( » ; la place de sa « ) ». */
static int parenthese(const char *t, int n, int i)
{
    int p = 1;
    for (; i < n; i++) {
        if (t[i] == '"' || t[i] == '\'') {
            char g = t[i];
            for (i++; i < n && t[i] != g; i++) if (t[i] == '\\') i++;
            continue;
        }
        if (t[i] == '(') p++;
        else if (t[i] == ')' && !--p) return i;
    }
    return n;
}

/* --- les nombres et les longueurs --- */

/* Un nombre en millionièmes ; rend la place après lui, 0 si ce n'en est pas un. */
static int nombre(const char *t, int n, long long *v)
{
    int i = 0, signe = 1, vu = 0;
    long long e = 0, part = 1000000;
    if (i < n && (t[i] == '-' || t[i] == '+')) signe = t[i++] == '-' ? -1 : 1;
    for (; i < n && chiffre(t[i]); i++, vu = 1) if (e < 100000000000LL) e = e * 10 + (t[i] - '0');
    e *= 1000000;
    if (i + 1 < n && t[i] == '.' && chiffre(t[i + 1]))
        for (i++; i < n && chiffre(t[i]); i++, vu = 1) e += (t[i] - '0') * (part /= 10);
    if (!vu) return 0;
    if (i + 1 < n && (t[i] == 'e' || t[i] == 'E') && (chiffre(t[i + 1]) || ((t[i + 1] == '-' || t[i + 1] == '+') && i + 2 < n && chiffre(t[i + 2])))) {
        int m = t[i + 1] == '-', x = 0;
        for (i += chiffre(t[i + 1]) ? 1 : 2; i < n && chiffre(t[i]); i++) if (x < 20) x = x * 10 + (t[i] - '0');
        while (x--) e = m ? e / 10 : e < 10000000000000LL ? e * 10 : e;
    }
    *v = signe * e;
    return i;
}

#define FIN 1024
struct Contexte { struct Cascade *c; int corps, racine; const struct Style *s; };   /* pour em et rem, en 1 024es de pixel ; s : celui dont « ch » prend la police, NULL sans */

static int zero(const struct Contexte *x)                /* « ch » : la largeur du chiffre 0, en dix-millièmes de cadratin */
{
    static const short connus[4] = {5562, 5000, 6001, 6001};
    int k = 0;
    if (x->s && x->s->police && x->c->zero) x->c->zero_vu = 1, k = x->c->zero(x->c->zero_ctx, x->s);
    return k ? k : connus[x->s ? x->s->famille & 3 : 0];
}

/* S184 : la largeur (haut : la hauteur) du plus proche conteneur, en 64es de pixel ; celle de la fenêtre sans lui, ou tant qu'il n'est pas disposé. */
static int conteneur_de(struct Cascade *c, int haut)
{
    const struct Conteneur *q;
    int v;
    for (q = c->ici; q && q->genre <= haut; q = q->parent) {}
    if (q) c->conteneurs_lus = 1;
    v = !q ? -1 : haut ? q->h : q->l;
    return v >= 0 ? v : (haut ? c->vue_h : c->vue_l) * PX;
}

/* v millionièmes de cette unité, en 64es de pixel ; 1 si elle est connue. */
static int unite(const struct Contexte *x, const char *t, int n, long long v, struct Lg *r)
{
    static const struct { const char *u; int num, den; } fixes[] = {{"px", 1, 1}, {"pt", 4, 3}, {"pc", 16, 1}, {"in", 96, 1}, {"cm", 9600, 254},
                                                                     {"mm", 960, 254}, {"q", 240, 254}, {0, 0, 0}};
    int k;
    long long base;
    r->px = r->pc = 0;
    if (n == 1 && *t == '%') {
        r->pc = (int)(v * LG_UN / 100000000LL);
        return 1;
    }
    for (k = 0; fixes[k].u; k++)
        if (est(t, n, fixes[k].u)) {
            v = v * PX * fixes[k].num / fixes[k].den;
            if (v > 2000000000000000LL) v = 2000000000000000LL;
            if (v < -2000000000000000LL) v = -2000000000000000LL;
            r->px = (int)((v + (v < 0 ? -500000 : 500000)) / 1000000);
            return 1;
        }
    if (!x->c) return 0;                                 /* dans une couleur : ni em ni vw */
    if (est(t, n, "em")) base = x->corps;
    else if (est(t, n, "rem")) base = x->racine;
    else if (est(t, n, "ex")) base = x->corps * 53 / 100;
    else if (est(t, n, "ch")) base = x->corps * (long long)zero(x) / 10000;
    else if (est(t, n, "lh")) base = x->corps * 115 / 100;
    else {                                               /* un centième de la fenêtre ou du conteneur, exact */
        int l, h;
        if (est(t, n, "vw") || est(t, n, "vi") || est(t, n, "svw") || est(t, n, "dvw") || est(t, n, "lvw")) l = x->c->vue_l * PX;
        else if (est(t, n, "vh") || est(t, n, "vb") || est(t, n, "svh") || est(t, n, "dvh") || est(t, n, "lvh")) l = x->c->vue_h * PX;
        else if (est(t, n, "vmin") || est(t, n, "vmax")) l = (est(t, n, "vmin") == (x->c->vue_l < x->c->vue_h) ? x->c->vue_l : x->c->vue_h) * PX;
        else if (est(t, n, "cqw") || est(t, n, "cqi")) l = conteneur_de(x->c, 0);
        else if (est(t, n, "cqh") || est(t, n, "cqb")) l = conteneur_de(x->c, 1);
        else if (est(t, n, "cqmin") || est(t, n, "cqmax")) {
            l = conteneur_de(x->c, 0);
            h = conteneur_de(x->c, 1);
            if (est(t, n, "cqmin") != (l < h)) l = h;
        } else return 0;
        if (v > 2000000000000LL) v = 2000000000000LL;
        if (v < -2000000000000LL) v = -2000000000000LL;
        r->px = (int)(v * l / 100000000);
        return 1;
    }
    v = v / 100 * base;                                  /* dix-millièmes : sans débordement */
    r->px = (int)(v / (10000 * FIN / PX));               /* tronqué, comme Chrome */
    return 1;
}

/* calc(), min(), max(), clamp() : une valeur est un nombre (millionièmes) ou une longueur. */
struct Val { int nombre; long long v; struct Lg l; };
static int expr(const struct Contexte *x, const char *t, int n, int *i, struct Val *r, int prof);

static void sauter_blancs(const char *t, int n, int *i) { while (*i < n && blanc((unsigned char)t[*i])) (*i)++; }

static int comparer_lg(const struct Contexte *x, struct Lg a, struct Lg b)   /* la base est inconnue : la fenêtre */
{
    int base = x->c ? x->c->vue_l * PX : 1000 * PX, u = lg(a, base), v = lg(b, base);
    return u < v ? -1 : u > v;
}

static int facteur(const struct Contexte *x, const char *t, int n, int *i, struct Val *r, int prof)
{
    int k, d;
    sauter_blancs(t, n, i);
    if (*i >= n || prof > 12) return 0;
    if (t[*i] == '(') {
        (*i)++;
        if (!expr(x, t, n, i, r, prof + 1)) return 0;
        sauter_blancs(t, n, i);
        if (*i < n && t[*i] == ')') (*i)++;
        return 1;
    }
    d = *i;
    if ((t[d] >= 'a' && t[d] <= 'z') || (t[d] >= 'A' && t[d] <= 'Z') || (t[d] == '-' && d + 1 < n && t[d + 1] == 'w')) {
        int f = 0, nb = 0;
        struct Val w, res;
        while (*i < n && ident(t[*i])) (*i)++;
        if (est(t + d, *i - d, "calc") || est(t + d, *i - d, "-webkit-calc")) f = 1;
        else if (est(t + d, *i - d, "min")) f = 2;
        else if (est(t + d, *i - d, "max")) f = 3;
        else if (est(t + d, *i - d, "clamp")) f = 4;
        else if (est(t + d, *i - d, "round")) f = 5;
        if (!f || *i >= n || t[*i] != '(') return 0;
        if (f == 5) {                                    /* round(nearest, up, down ou to-zero ; valeur ; pas) */
            int e = *i + 1, sens = 0;
            long long v, p;
            sauter_blancs(t, n, &e);
            for (k = e; k < n && ident(t[k]); k++) {}
            if (est(t + e, k - e, "up")) sens = 1;
            else if (est(t + e, k - e, "down") || est(t + e, k - e, "to-zero")) sens = -1;
            if (sens || est(t + e, k - e, "nearest")) {
                *i = k;
                sauter_blancs(t, n, i);
            }
            (*i)++;
            if (!expr(x, t, n, i, &w, prof + 1)) return 0;
            sauter_blancs(t, n, i);
            res.nombre = 1;
            res.v = 1000000;
            if (*i < n && t[*i] == ',') {
                (*i)++;
                if (!expr(x, t, n, i, &res, prof + 1)) return 0;
                sauter_blancs(t, n, i);
            }
            if (*i < n && t[*i] == ')') (*i)++;
            if (res.nombre != w.nombre) return 0;
            v = w.nombre ? w.v : w.l.px;
            p = w.nombre ? res.v : res.l.px;
            if (p > 0) {
                long long q = v / p - (v % p < 0), m = v - q * p;
                if (sens > 0 ? m > 0 : !sens && 2 * m >= p) q++;
                v = q * p;
            }
            if (w.nombre) w.v = v;
            else w.l.px = (int)v;
            *r = w;
            return 1;
        }
        do {
            (*i)++;
            if (!expr(x, t, n, i, &w, prof + 1)) return 0;
            sauter_blancs(t, n, i);
            if (!nb) res = w;
            else if (w.nombre) {
                if (f == 2 ? w.v < res.v : f == 3 ? w.v > res.v : nb == 1 ? w.v > res.v : w.v < res.v) res = w;
            } else {
                int q = comparer_lg(x, w.l, res.l);
                if (f == 2 ? q < 0 : f == 3 ? q > 0 : nb == 1 ? q > 0 : q < 0) res = w;
            }
            nb++;
        } while (*i < n && t[*i] == ',');
        if (*i < n && t[*i] == ')') (*i)++;
        *r = res;
        return 1;
    }
    k = nombre(t + *i, n - *i, &r->v);
    if (!k) return 0;
    *i += k;
    d = *i;
    if (*i < n && t[*i] == '%') (*i)++;
    else while (*i < n && ((t[*i] >= 'a' && t[*i] <= 'z') || (t[*i] >= 'A' && t[*i] <= 'Z'))) (*i)++;
    r->nombre = *i == d;
    r->l.px = r->l.pc = 0;
    return r->nombre || unite(x, t + d, *i - d, r->v, &r->l);
}

static int terme(const struct Contexte *x, const char *t, int n, int *i, struct Val *r, int prof)
{
    if (!facteur(x, t, n, i, r, prof)) return 0;
    for (;;) {
        struct Val b;
        char o;
        sauter_blancs(t, n, i);
        if (*i >= n || (t[*i] != '*' && t[*i] != '/')) return 1;
        o = t[(*i)++];
        if (!facteur(x, t, n, i, &b, prof)) return 0;
        if (o == '*' && r->nombre && !b.nombre) {        /* le nombre à droite */
            struct Val z = *r;
            *r = b;
            b = z;
        }
        if (!b.nombre) return 0;
        if (o == '/') {
            if (!b.v) return 0;
            if (r->nombre) r->v = r->v * 1000 / b.v * 1000;
            else r->l.px = (int)(r->l.px * 1000000LL / b.v), r->l.pc = (int)(r->l.pc * 1000000LL / b.v);
        } else if (r->nombre) {
            r->v = r->v / 1000 * b.v / 1000;
        } else {
            r->l.px = (int)(r->l.px * b.v / 1000000), r->l.pc = (int)(r->l.pc * b.v / 1000000);
        }
    }
}

static int expr(const struct Contexte *x, const char *t, int n, int *i, struct Val *r, int prof)
{
    if (!terme(x, t, n, i, r, prof)) return 0;
    for (;;) {
        struct Val b;
        int s;
        sauter_blancs(t, n, i);
        if (*i >= n || (t[*i] != '+' && t[*i] != '-')) return 1;
        s = t[(*i)++] == '-' ? -1 : 1;
        if (!terme(x, t, n, i, &b, prof)) return 0;
        if (r->nombre != b.nombre) {                     /* un zéro sans unité vaut une longueur */
            if (r->nombre && !r->v) r->nombre = 0, r->l.px = r->l.pc = 0;
            else if (b.nombre && !b.v) b.nombre = 0, b.l.px = b.l.pc = 0;
            else return 0;
        }
        if (r->nombre) r->v += s * b.v;
        else r->l.px += s * b.l.px, r->l.pc += s * b.l.pc;
    }
}

/* Une longueur, pour-cent et calculs compris ; mots : auto, none, min-content… Rend 0 si ce n'en est pas une. */
static int longueur(const struct Contexte *x, const char *t, int n, struct Lg *r)
{
    struct Val v;
    int i = 0;
    rogner(&t, &n);
    r->pc = 0;
    if (n <= 0) return 0;
    if ((t[0] >= 'a' && t[0] <= 'z') || (t[0] >= 'A' && t[0] <= 'Z') || (t[0] == '-' && n > 1 && !chiffre(t[1]) && t[1] != '.')) {
        if (est(t, n, "auto")) r->px = LG_AUTO;
        else if (est(t, n, "none")) r->px = LG_AUCUNE;
        else if (est(t, n, "min-content") || est(t, n, "-webkit-min-content")) r->px = LG_MIN;
        else if (est(t, n, "max-content") || est(t, n, "-webkit-max-content") || est(t, n, "intrinsic")) r->px = LG_MAX;
        else if (debute(t, n, "fit-content") || est(t, n, "-webkit-fit-content") || est(t, n, "-moz-fit-content")) r->px = LG_FIT;
        else if (est(t, n, "content")) r->px = LG_CONTENU;
        else if (est(t, n, "-webkit-fill-available") || est(t, n, "stretch") || est(t, n, "-moz-available")) r->px = 0, r->pc = LG_UN;
        else if (est(t, n, "thin")) r->px = PX;
        else if (est(t, n, "medium")) r->px = 3 * PX;
        else if (est(t, n, "thick")) r->px = 5 * PX;
        else if (expr(x, t, n, &i, &v, 0) && (!v.nombre || !v.v)) {
            *r = v.nombre ? (struct Lg){0, 0} : v.l;
            return 1;
        } else return 0;
        return 1;
    }
    if (!expr(x, t, n, &i, &v, 0)) return 0;
    sauter_blancs(t, n, &i);
    if (i < n) return 0;
    if (v.nombre) {
        if (v.v) return 0;
        r->px = 0;
        return 1;
    }
    *r = v.l;
    return 1;
}

/* --- les couleurs --- */

/* Un canal de rgb() ou hsl() : en millionièmes, ou en pour-cent de plein. */
static int canal(const char *t, int n, int *i, long long plein, long long *v)
{
    int k;
    while (*i < n && (blanc((unsigned char)t[*i]) || t[*i] == ',' || t[*i] == '/')) (*i)++;
    if (debute(t + *i, n - *i, "none")) {
        *i += 4;
        *v = 0;
        return 1;
    }
    if (*i < n && minus(t[*i]) >= 'a' && minus(t[*i]) <= 'z') {   /* calc(var(--l) - 10%) : XenForo (S182) */
        static const struct Contexte x;
        struct Val w;
        if (!expr(&x, t, n, i, &w, 0) || (!w.nombre && w.l.px)) return 0;
        *v = w.nombre ? w.v : (long long)w.l.pc * 1000000 * plein / LG_UN;
        return w.nombre ? 1 : 2;
    }
    if (!(k = nombre(t + *i, n - *i, v))) return 0;
    *i += k;
    if (*i < n && t[*i] == '%') {
        (*i)++;
        *v = *v * plein / 100;
        return 2;
    }
    while (*i < n && minus(t[*i]) >= 'a' && minus(t[*i]) <= 'z') (*i)++;   /* deg */
    return 1;
}

static int borne(long long v)
{
    v = (v + 500000) / 1000000;
    return v < 0 ? 0 : v > 255 ? 255 : (int)v;
}

/* color-mix(in espace, a x%, b y%) : rend 1, et 2 si la couleur courante y est mêlée à du transparent (alpha seul est alors dit). */
static int couleur_melee(const char *t, int n, unsigned *rvb, int *alpha)
{
    unsigned c[2] = {0, 0};
    int al[2] = {0, 0}, courante[2] = {0, 0}, k, i = 10, total;
    long long part[2] = {-1, -1};
    if (!debute(t, n, "color-mix(")) return 0;
    while (i < n && t[i] != ',') i++;
    for (k = 0; k < 2; k++) {
        int d, e;
        i++;
        while (i < n && blanc((unsigned char)t[i])) i++;
        for (d = i; i < n && t[i] != ',' && t[i] != ')'; i++) if (t[i] == '(') i = parenthese(t, n, i + 1);
        for (e = i; e > d && blanc((unsigned char)t[e - 1]); e--) {}
        if (e > d && t[e - 1] == '%') {                  /* couleur x% */
            int q = e - 1;
            while (q > d && (chiffre(t[q - 1]) || t[q - 1] == '.')) q--;
            if (nombre(t + q, e - 1 - q, &part[k])) e = q;
        } else if (chiffre(t[d])) {                      /* x% couleur */
            int q = d + nombre(t + d, e - d, &part[k]);
            if (q < e && t[q] == '%') d = q + 1;
        }
        while (e > d && blanc((unsigned char)t[e - 1])) e--;
        while (d < e && blanc((unsigned char)t[d])) d++;
        if (est(t + d, e - d, "currentcolor")) courante[k] = 1, al[k] = 255;
        else if (!cascade_couleur(t + d, e - d, &c[k], &al[k])) return 0;
    }
    if (part[0] < 0 && part[1] < 0) part[0] = part[1] = 50000000;
    else if (part[0] < 0) part[0] = 100000000 - part[1];
    else if (part[1] < 0) part[1] = 100000000 - part[0];
    total = (int)((part[0] + part[1]) / 100000);         /* millièmes */
    if (total <= 0) return 0;
    {
        int a = (int)(part[0] / 100000) * 1000 / total, b = 1000 - a, m = total < 1000 ? total : 1000, av = al[0] * a + al[1] * b;
        *alpha = (int)((long long)av * m / 1000000);
        if (courante[0] || courante[1]) {
            *rvb = 0;
            return courante[0] ? al[1] || courante[1] ? a >= 500 ? 3 : 1 : 2 : al[0] ? b >= 500 ? 3 : 1 : 2;
        }
        for (*rvb = 0, k = 0; k < 24; k += 8) {
            long long x = (long long)(c[0] >> k & 255) * al[0] * a + (long long)(c[1] >> k & 255) * al[1] * b;
            *rvb |= (unsigned)(av ? (x + av / 2) / av : 0) << k;
        }
    }
    return 1;
}

int cascade_couleur(const char *t, int n, unsigned *rvb, int *alpha)
{
    int i, k;
    long long v[4];
    rogner(&t, &n);
    *alpha = 255;
    if (n < 3) return 0;
    if (t[0] == '#') {
        int h[8];
        if (n != 4 && n != 5 && n != 7 && n != 9) return 0;
        for (i = 1; i < n; i++) if ((h[i - 1] = hexa((unsigned char)t[i])) < 0) return 0;
        if (n < 7) {
            *rvb = (unsigned)(h[0] * 17 << 16 | h[1] * 17 << 8 | h[2] * 17);
            if (n == 5) *alpha = h[3] * 17;
        } else {
            *rvb = (unsigned)(h[0] << 20 | h[1] << 16 | h[2] << 12 | h[3] << 8 | h[4] << 4 | h[5]);
            if (n == 9) *alpha = h[6] << 4 | h[7];
        }
        return 1;
    }
    if (est(t, n, "transparent")) {
        *rvb = 0;
        *alpha = 0;
        return 1;
    }
    v[3] = 1000000;
    if (debute(t, n, "rgb")) {
        for (i = 3; i < n && t[i] != '('; i++) {}
        i++;
        for (k = 0; k < 3; k++) if (!canal(t, n, &i, 255, &v[k])) return 0;
        while (i < n && blanc((unsigned char)t[i])) i++;
        if (i < n && t[i] != ')') canal(t, n, &i, 1, &v[3]);
        *rvb = (unsigned)(borne(v[0]) << 16 | borne(v[1]) << 8 | borne(v[2]));
        *alpha = borne(v[3] * 255);
        return 1;
    }
    if (debute(t, n, "hsl")) {
        int h, s, l, c, m, z, r[3];
        for (i = 3; i < n && t[i] != '('; i++) {}
        i++;
        if (!canal(t, n, &i, 360, &v[0]) || !canal(t, n, &i, 1000, &v[1]) || !canal(t, n, &i, 1000, &v[2])) return 0;
        while (i < n && blanc((unsigned char)t[i])) i++;
        if (i < n && t[i] != ')') canal(t, n, &i, 1, &v[3]);
        h = (int)(v[0] / 1000 % 360000);
        if (h < 0) h += 360000;
        s = (int)(v[1] / 1000000);
        l = (int)(v[2] / 1000000);
        c = (1000 - (2 * l > 1000 ? 2 * l - 1000 : 1000 - 2 * l)) * s / 1000;
        z = h % 120000;
        z = z > 60000 ? 120000 - z : z;
        z = c * (z / 60) / 1000;
        m = l - c / 2;
        r[0] = h < 60000 || h >= 300000 ? c : h < 120000 || h >= 240000 ? z : 0;
        r[1] = h >= 60000 && h < 180000 ? c : h < 240000 ? z : 0;
        r[2] = h >= 180000 && h < 300000 ? c : h >= 120000 ? z : 0;
        for (k = 0; k < 3; k++) r[k] = ((r[k] + m) * 255 + 500) / 1000;
        *rvb = (unsigned)(r[0] << 16 | r[1] << 8 | r[2]);
        *alpha = borne(v[3] * 255);
        return 1;
    }
    if (debute(t, n, "color-mix(")) return couleur_melee(t, n, rvb, alpha) != 0;
    if (debute(t, n, "light-dark(")) {
        i = 11;
        for (k = i; k < n && t[k] != ','; k++) if (t[k] == '(') k = parenthese(t, n, k + 1);
        return cascade_couleur(t + i, k - i, rvb, alpha);
    }
    for (i = 0; i < n; i++) if (!ident(t[i])) return 0;
    {
        long w = css_couleur(t, n);
        if (w < 0) return 0;
        *rvb = (unsigned)w;
        return 1;
    }
}

/* --- les déclarations --- */

enum { V_MOT, V_LG, V_EM, V_REM, V_CORPS, V_NB, V_RVB, V_COURANTE, V_TEXTE, V_VAR, V_HERITE, V_INITIAL, V_RETRAIT };   /* V_CORPS : font-size en pixels, en 1 024es */

static const struct { unsigned char prop; const char *mot; signed char v; } mots[] = {
    {P_ANIMATION_FILL_MODE, "none", 0}, {P_ANIMATION_FILL_MODE, "backwards", 0}, {P_ANIMATION_FILL_MODE, "forwards", 1}, {P_ANIMATION_FILL_MODE, "both", 1},
    {P_DISPLAY, "none", D_AUCUN}, {P_DISPLAY, "block", D_BLOC}, {P_DISPLAY, "inline", D_EN_LIGNE}, {P_DISPLAY, "inline-block", D_BLOC_EN_LIGNE},
    {P_DISPLAY, "flex", D_FLEX}, {P_DISPLAY, "inline-flex", D_FLEX_EN_LIGNE}, {P_DISPLAY, "grid", D_GRILLE}, {P_DISPLAY, "inline-grid", D_GRILLE_EN_LIGNE},
    {P_DISPLAY, "contents", D_CONTENU}, {P_DISPLAY, "list-item", D_ELEMENT_LISTE}, {P_DISPLAY, "flow-root", D_RACINE_FLUX}, {P_DISPLAY, "table", D_TABLE},
    {P_DISPLAY, "inline-table", D_TABLE_EN_LIGNE}, {P_DISPLAY, "table-row", D_RANGEE}, {P_DISPLAY, "table-row-group", D_GROUPE},
    {P_DISPLAY, "table-header-group", D_ENTETE}, {P_DISPLAY, "table-footer-group", D_PIED}, {P_DISPLAY, "table-cell", D_CASE},
    {P_DISPLAY, "table-column", D_COLONNE}, {P_DISPLAY, "table-column-group", D_COLONNES}, {P_DISPLAY, "table-caption", D_LEGENDE},
    {P_DISPLAY, "-webkit-box", D_BLOC}, {P_DISPLAY, "-webkit-flex", D_FLEX}, {P_DISPLAY, "-webkit-inline-flex", D_FLEX_EN_LIGNE},
    {P_POSITION, "static", POS_STATIQUE}, {P_POSITION, "relative", POS_RELATIVE}, {P_POSITION, "absolute", POS_ABSOLUE}, {P_POSITION, "fixed", POS_FIXE},
    {P_POSITION, "sticky", POS_COLLANTE}, {P_POSITION, "-webkit-sticky", POS_COLLANTE},
    {P_FLOAT, "none", F_AUCUN}, {P_FLOAT, "left", F_GAUCHE}, {P_FLOAT, "right", F_DROITE}, {P_FLOAT, "inline-start", F_GAUCHE}, {P_FLOAT, "inline-end", F_DROITE},
    {P_CLEAR, "none", 0}, {P_CLEAR, "left", 1}, {P_CLEAR, "right", 2}, {P_CLEAR, "both", 3}, {P_CLEAR, "inline-start", 1}, {P_CLEAR, "inline-end", 2},
    {P_BOX_SIZING, "content-box", 0}, {P_BOX_SIZING, "border-box", 1},
    {P_OVERFLOW_X, "visible", DEB_VISIBLE}, {P_OVERFLOW_X, "hidden", DEB_CACHE}, {P_OVERFLOW_X, "clip", DEB_CACHE}, {P_OVERFLOW_X, "scroll", DEB_DEFILE},
    {P_OVERFLOW_X, "auto", DEB_DEFILE}, {P_OVERFLOW_X, "overlay", DEB_DEFILE},
    {P_BORDER_TOP_STYLE, "none", BS_AUCUN}, {P_BORDER_TOP_STYLE, "hidden", BS_AUCUN}, {P_BORDER_TOP_STYLE, "solid", BS_PLEIN},
    {P_BORDER_TOP_STYLE, "dotted", BS_POINTILLE}, {P_BORDER_TOP_STYLE, "dashed", BS_TIRETS}, {P_BORDER_TOP_STYLE, "double", BS_DOUBLE},
    {P_BORDER_TOP_STYLE, "groove", BS_CREUX}, {P_BORDER_TOP_STYLE, "ridge", BS_RELIEF}, {P_BORDER_TOP_STYLE, "inset", BS_DEDANS}, {P_BORDER_TOP_STYLE, "outset", BS_DEHORS},
    {P_BACKGROUND_REPEAT, "repeat", 3}, {P_BACKGROUND_REPEAT, "repeat-x", 1}, {P_BACKGROUND_REPEAT, "repeat-y", 2}, {P_BACKGROUND_REPEAT, "no-repeat", 0},
    {P_BACKGROUND_REPEAT, "round", 3}, {P_BACKGROUND_REPEAT, "space", 3}, {P_BACKGROUND_CLIP, "text", 1}, {P_BACKGROUND_CLIP, "border-box", 0},
    {P_BACKGROUND_ATTACHMENT, "fixed", 1}, {P_BACKGROUND_ATTACHMENT, "scroll", 0}, {P_BACKGROUND_ATTACHMENT, "local", 0}, {P_BACKGROUND_CLIP, "padding-box", 0}, {P_BACKGROUND_CLIP, "content-box", 0},
    {P_FONT_SIZE, "xx-small", 1}, {P_FONT_SIZE, "x-small", 2}, {P_FONT_SIZE, "small", 3}, {P_FONT_SIZE, "medium", 4}, {P_FONT_SIZE, "large", 5},
    {P_FONT_SIZE, "x-large", 6}, {P_FONT_SIZE, "xx-large", 7}, {P_FONT_SIZE, "xxx-large", 8}, {P_FONT_SIZE, "smaller", 9}, {P_FONT_SIZE, "larger", 10},
    {P_FONT_WEIGHT, "normal", 0}, {P_FONT_WEIGHT, "bold", 1}, {P_FONT_WEIGHT, "bolder", 1}, {P_FONT_WEIGHT, "lighter", 0},
    {P_FONT_STYLE, "normal", 0}, {P_FONT_STYLE, "italic", 1}, {P_FONT_STYLE, "oblique", 1},
    {P_LINE_HEIGHT, "normal", 0}, {P_LETTER_SPACING, "normal", 0}, {P_WORD_SPACING, "normal", 0},
    {P_TEXT_ALIGN, "start", AL_DEBUT}, {P_TEXT_ALIGN, "left", AL_GAUCHE}, {P_TEXT_ALIGN, "center", AL_CENTRE}, {P_TEXT_ALIGN, "right", AL_DROITE},
    {P_TEXT_ALIGN, "end", AL_FIN}, {P_TEXT_ALIGN, "justify", AL_JUSTIFIE}, {P_TEXT_ALIGN, "-webkit-center", AL_CENTRE_BLOCS},
    {P_TEXT_ALIGN, "-webkit-right", AL_DROITE_BLOCS}, {P_TEXT_ALIGN, "-webkit-left", AL_GAUCHE}, {P_TEXT_ALIGN, "-webkit-auto", AL_DEBUT},
    {P_TEXT_ALIGN, "-webkit-match-parent", 126},
    {P_TEXT_TRANSFORM, "none", CA_AUCUNE}, {P_TEXT_TRANSFORM, "uppercase", CA_MAJ}, {P_TEXT_TRANSFORM, "lowercase", CA_MIN}, {P_TEXT_TRANSFORM, "capitalize", CA_INITIALES},
    {P_WHITE_SPACE, "normal", BL_NORMAL}, {P_WHITE_SPACE, "nowrap", BL_NOWRAP}, {P_WHITE_SPACE, "pre", BL_PRE}, {P_WHITE_SPACE, "pre-wrap", BL_PRE_WRAP},
    {P_WHITE_SPACE, "pre-line", BL_PRE_LINE}, {P_WHITE_SPACE, "break-spaces", BL_PRE_WRAP},
    {P_VERTICAL_ALIGN, "baseline", VA_BASE}, {P_VERTICAL_ALIGN, "sub", VA_SOUS}, {P_VERTICAL_ALIGN, "super", VA_SUR}, {P_VERTICAL_ALIGN, "middle", VA_MILIEU},
    {P_VERTICAL_ALIGN, "text-top", VA_HAUT_TEXTE}, {P_VERTICAL_ALIGN, "text-bottom", VA_BAS_TEXTE}, {P_VERTICAL_ALIGN, "top", VA_HAUT}, {P_VERTICAL_ALIGN, "bottom", VA_BAS},
    {P_LIST_STYLE_TYPE, "none", M_AUCUNE}, {P_LIST_STYLE_TYPE, "disc", M_DISQUE}, {P_LIST_STYLE_TYPE, "circle", M_CERCLE}, {P_LIST_STYLE_TYPE, "square", M_CARRE},
    {P_LIST_STYLE_TYPE, "decimal", M_DECIMAL}, {P_LIST_STYLE_TYPE, "decimal-leading-zero", M_DECIMAL}, {P_LIST_STYLE_TYPE, "lower-alpha", M_ALPHA},
    {P_LIST_STYLE_TYPE, "lower-latin", M_ALPHA}, {P_LIST_STYLE_TYPE, "upper-alpha", M_ALPHA_MAJ}, {P_LIST_STYLE_TYPE, "upper-latin", M_ALPHA_MAJ},
    {P_LIST_STYLE_TYPE, "lower-roman", M_ROMAIN}, {P_LIST_STYLE_TYPE, "upper-roman", M_ROMAIN_MAJ},
    {P_LIST_STYLE_POSITION, "outside", 0}, {P_LIST_STYLE_POSITION, "inside", 1},
    {P_VISIBILITY, "visible", 0}, {P_VISIBILITY, "hidden", 1}, {P_VISIBILITY, "collapse", 1}, {P_Z_INDEX, "auto", 0},
    {P_FLEX_DIRECTION, "row", 0}, {P_FLEX_DIRECTION, "row-reverse", 1}, {P_FLEX_DIRECTION, "column", 2}, {P_FLEX_DIRECTION, "column-reverse", 3},
    {P_FLEX_WRAP, "nowrap", 0}, {P_FLEX_WRAP, "wrap", 1}, {P_FLEX_WRAP, "wrap-reverse", 2},
    {P_JUSTIFY_CONTENT, "normal", A_NORMAL}, {P_JUSTIFY_CONTENT, "start", A_DEBUT}, {P_JUSTIFY_CONTENT, "flex-start", A_DEBUT}, {P_JUSTIFY_CONTENT, "self-start", A_DEBUT},
    {P_JUSTIFY_CONTENT, "left", A_DEBUT}, {P_JUSTIFY_CONTENT, "end", A_FIN}, {P_JUSTIFY_CONTENT, "flex-end", A_FIN}, {P_JUSTIFY_CONTENT, "self-end", A_FIN},
    {P_JUSTIFY_CONTENT, "right", A_FIN}, {P_JUSTIFY_CONTENT, "center", A_CENTRE}, {P_JUSTIFY_CONTENT, "stretch", A_ETIRE}, {P_JUSTIFY_CONTENT, "baseline", A_BASE},
    {P_JUSTIFY_CONTENT, "space-between", A_ENTRE}, {P_JUSTIFY_CONTENT, "space-around", A_AUTOUR}, {P_JUSTIFY_CONTENT, "space-evenly", A_EGAL}, {P_JUSTIFY_CONTENT, "auto", A_AUTO},
    {P_ROW_GAP, "normal", 0}, {P_BORDER_COLLAPSE, "separate", 0}, {P_BORDER_COLLAPSE, "collapse", 1}, {P_TABLE_LAYOUT, "auto", 0}, {P_TABLE_LAYOUT, "fixed", 1},
    {P_OBJECT_FIT, "fill", AJ_REMPLIT}, {P_OBJECT_FIT, "contain", AJ_CONTIENT}, {P_OBJECT_FIT, "cover", AJ_COUVRE}, {P_OBJECT_FIT, "none", AJ_AUCUN},
    {P_OBJECT_FIT, "scale-down", AJ_REDUIT}, {P_APPEARANCE, "none", 1}, {P_APPEARANCE, "auto", 0}, {P_APPEARANCE, "button", 0}, {P_APPEARANCE, "textfield", 0}, {P_APPEARANCE, "menulist", 0},
    {P_APPEARANCE, "menulist-button", 0}, {P_DIRECTION, "ltr", 0}, {P_DIRECTION, "rtl", 1}, {P_CONTAINER_TYPE, "normal", 0}, {P_CONTAINER_TYPE, "inline-size", 1}, {P_CONTAINER_TYPE, "size", 2}, {P_BREAK_INSIDE, "auto", 0}, {P_BREAK_INSIDE, "avoid", 1}, {P_BREAK_INSIDE, "avoid-column", 1}, {P_FILL, "none", 2}, {P_CAPTION_SIDE, "top", 0}, {P_CAPTION_SIDE, "bottom", 1}, {P_TEXT_OVERFLOW, "clip", 0}, {P_TEXT_OVERFLOW, "ellipsis", 1},
    {P_OVERFLOW_WRAP, "normal", 0}, {P_OVERFLOW_WRAP, "break-word", 1}, {P_OVERFLOW_WRAP, "anywhere", 1}, {P_OVERFLOW_WRAP, "break-all", 2}, {P_OVERFLOW_WRAP, "keep-all", 0}
};
#define NB_MOTS ((int)(sizeof(mots) / sizeof(mots[0])))

static int famille_mots(int p)                           /* la propriété dont elle partage les mots */
{
    switch (p) {
    case P_OVERFLOW_Y: return P_OVERFLOW_X;
    case P_BORDER_RIGHT_STYLE: case P_BORDER_BOTTOM_STYLE: case P_BORDER_LEFT_STYLE: return P_BORDER_TOP_STYLE;
    case P_ALIGN_ITEMS: case P_ALIGN_CONTENT: case P_ALIGN_SELF: case P_JUSTIFY_ITEMS: case P_JUSTIFY_SELF: return P_JUSTIFY_CONTENT;
    case P_COLUMN_GAP: return P_ROW_GAP;
    }
    return p;
}

static int mot_de(int prop, const char *t, int n, int *v)
{
    static short debuts[P_LONGUES + 1];
    int i, f;
    if (prop >= P_LONGUES) return 0;
    f = famille_mots(prop);
    if (!debuts[0]) {
        for (i = NB_MOTS - 1; i >= 0; i--) debuts[mots[i].prop] = (short)(i + 1);
        debuts[0] = 1;
    }
    for (i = debuts[f] - 1; i >= 0 && i < NB_MOTS && mots[i].prop == f; i++)
        if (est(t, n, mots[i].mot)) {
            *v = mots[i].v;
            return 1;
        }
    return 0;
}

struct Lecture {
    struct Cascade *c;
    void (*recevoir)(struct Lecture *l, const struct Decl *d);   /* où vont les déclarations lues */
    int important;
    const struct Contexte *x;                            /* em et rem connus : à l'application ; NULL à la lecture d'une feuille */
    void *ctx;
};

static void rendre(struct Lecture *l, int prop, int genre, int a, int b, const char *t)
{
    struct Decl d;
    d.prop = (unsigned char)prop;
    d.genre = (unsigned char)genre;
    d.important = (unsigned char)l->important;
    d.a = a;
    d.b = b;
    d.t = t;
    l->recevoir(l, &d);
}

/* Le morceau suivant de la valeur : un mot, une fonction entière, une chaîne ; « / » et « , » seuls. */
static int morceau(const char *t, int n, int *i, int *d)
{
    int prof = 0;
    while (*i < n && blanc((unsigned char)t[*i])) (*i)++;
    *d = *i;
    if (*i >= n) return 0;
    if (t[*i] == '/' || t[*i] == ',') return (*i)++, 1;
    while (*i < n) {
        char c = t[*i];
        if (c == '"' || c == '\'') {
            for ((*i)++; *i < n && t[*i] != c; (*i)++) if (t[*i] == '\\') (*i)++;
            (*i)++;
            continue;
        }
        if (c == '(') prof++;
        else if (c == ')') prof--;
        else if (!prof && (blanc((unsigned char)c) || c == '/' || c == ',' || (c == '#' && *i > *d))) break;   /* « solid#ccc » */
        (*i)++;
    }
    if (*i > n) *i = n;
    return *i - *d;
}

static int genre_longueur(int p)
{
    return (p >= P_TOP && p <= P_BORDER_LEFT_WIDTH) || p == P_FLEX_BASIS || p == P_ROW_GAP || p == P_COLUMN_GAP || p == P_TEXT_INDENT ||
           p == P_LETTER_SPACING || p == P_WORD_SPACING || p == P_VERTICAL_ALIGN || p == P_FONT_SIZE || p == P_LINE_HEIGHT ||
           (p >= P_BORDER_TOP_LEFT_RADIUS && p <= P_BORDER_BOTTOM_LEFT_RADIUS) || p == P_BACKGROUND_POSITION_X || p == P_BACKGROUND_POSITION_Y || p == P_MASK_POSITION_X || p == P_MASK_POSITION_Y || p == P_COLUMN_WIDTH ||
           p == P_OBJECT_POSITION_X || p == P_OBJECT_POSITION_Y;
}
static int genre_couleur(int p)
{
    return p == P_COLOR || p == P_BACKGROUND_COLOR || (p >= P_BORDER_TOP_COLOR && p <= P_BORDER_LEFT_COLOR) || p == P_TEXT_DECORATION_COLOR || p == P_FILL || p == P_WEBKIT_TEXT_FILL_COLOR;
}
static int genre_nombre(int p)
{
    return p == P_OPACITY || p == P_Z_INDEX || p == P_FLEX_GROW || p == P_FLEX_SHRINK || p == P_ORDER || p == P_LINE_HEIGHT || p == P_FONT_WEIGHT ||
           p == P_WEBKIT_LINE_CLAMP || p == P_COLUMN_COUNT;
}

static void lire_decl(struct Lecture *l, int p, const char *t, int n);

static int lire_longueur(struct Lecture *l, int p, const char *t, int n)
{
    long long v;
    struct Lg r;
    struct Contexte sans;
    int k = nombre(t, n, &v), i;
    if (p == P_FONT_SIZE && k && v >= 0 && v < 2000000000LL && est(t + k, n - k, "px")) {
        rendre(l, p, V_CORPS, (int)((v * FIN + 500000) / 1000000), 0, 0);
        return 1;
    }
    if (l->x) {
        if (!longueur(l->x, t, n, &r)) return 0;
        rendre(l, p, V_LG, r.px, r.pc, 0);
        return 1;
    }
    if (k && v > -30000000000LL && v < 30000000000LL && (est(t + k, n - k, "em") || est(t + k, n - k, "rem"))) {   /* selon l'élément */
        rendre(l, p, minus(t[k]) == 'e' ? V_EM : V_REM, (int)((v * 65536 + (v < 0 ? -500000 : 500000)) / 1000000), 0, 0);
        return 1;
    }
    for (i = 0; i + 1 < n; i++) {                        /* un calcul qui en contient : à l'application */
        int a = minus(t[i]), b = minus(t[i + 1]);
        if (i && (chiffre(t[i - 1]) || t[i - 1] == '.') && ((a == 'e' && (b == 'm' || b == 'x')) || (a == 'r' && b == 'e') || (a == 'c' && (b == 'h' || b == 'q')))) break;
    }
    if (i + 1 < n) {
        sans.c = l->c;
        sans.corps = sans.racine = 16 * FIN;
        sans.s = 0;
        if (!longueur(&sans, t, n, &r)) return 0;        /* pas une longueur : la propriété garde l'ancienne */
        rendre(l, p, V_TEXTE, n, 0, t);
        return 1;
    }
    sans.c = l->c;
    sans.corps = sans.racine = 16 * FIN;
    sans.s = 0;
    if (!longueur(&sans, t, n, &r)) return 0;
    rendre(l, p, V_LG, r.px, r.pc, 0);
    return 1;
}

static int lire_couleur(struct Lecture *l, int p, const char *t, int n)
{
    unsigned c;
    int a;
    if (est(t, n, "currentcolor")) {
        rendre(l, p, V_COURANTE, 0, 255, 0);
        return 1;
    }
    if (debute(t, n, "color-mix(")) {
        int g = couleur_melee(t, n, &c, &a);
        if (!g) return 0;
        rendre(l, p, g > 1 ? V_COURANTE : V_RVB, g > 1 ? 0 : (int)c, g == 3 ? 255 : a, 0);
        return 1;
    }
    if (!cascade_couleur(t, n, &c, &a)) return 0;
    rendre(l, p, V_RVB, (int)c, a, 0);
    return 1;
}

static void quatre(struct Lecture *l, int p0, const char *t, int n)   /* haut, droite, bas, gauche */
{
    const char *m[4];
    int k[4], nb = 0, i = 0, d, q;
    while (nb < 4 && (q = morceau(t, n, &i, &d)) > 0) {
        if (t[d] == '/') break;
        m[nb] = t + d;
        k[nb++] = q;
    }
    if (!nb) return;
    lire_decl(l, p0, m[0], k[0]);
    lire_decl(l, p0 + 1, m[nb > 1 ? 1 : 0], k[nb > 1 ? 1 : 0]);
    lire_decl(l, p0 + 2, m[nb > 2 ? 2 : 0], k[nb > 2 ? 2 : 0]);
    lire_decl(l, p0 + 3, m[nb > 3 ? 3 : nb > 1 ? 1 : 0], k[nb > 3 ? 3 : nb > 1 ? 1 : 0]);
}

static void deux(struct Lecture *l, int p, int q, const char *t, int n)
{
    int i = 0, d, k = morceau(t, n, &i, &d), d2, k2;
    if (k <= 0) return;
    lire_decl(l, p, t + d, k);
    k2 = morceau(t, n, &i, &d2);
    lire_decl(l, q, t + (k2 > 0 ? d2 : d), k2 > 0 ? k2 : k);
}

static void bordure(struct Lecture *l, int cote, const char *t, int n)   /* cote : 0 à 3, -1 pour tous */
{
    int i, d, k, q, v;
    for (q = cote < 0 ? 0 : cote; q <= (cote < 0 ? 3 : cote); q++) {
        int largeur = 0, style = 0, couleur = 0;
        for (i = 0; (k = morceau(t, n, &i, &d)) > 0;) {
            if (!style && mot_de(P_BORDER_TOP_STYLE, t + d, k, &v)) rendre(l, P_BORDER_TOP_STYLE + q, V_MOT, v, 0, 0), style = 1;
            else if (!largeur && lire_longueur(l, P_BORDER_TOP_WIDTH + q, t + d, k)) largeur = 1;
            else if (!couleur && lire_couleur(l, P_BORDER_TOP_COLOR + q, t + d, k)) couleur = 1;
        }
        if (!style) rendre(l, P_BORDER_TOP_STYLE + q, V_MOT, BS_AUCUN, 0, 0);
        if (!largeur) rendre(l, P_BORDER_TOP_WIDTH + q, V_LG, 3 * PX, 0, 0);
        if (!couleur) rendre(l, P_BORDER_TOP_COLOR + q, V_COURANTE, 0, 255, 0);
    }
}

static int couche_fin(const char *t, int n, int i)       /* S171 : la virgule qui finit la couche commencée en i ; n sans */
{
    for (; i < n && t[i] != ','; i++) if (t[i] == '(') i = parenthese(t, n, i + 1);
    return i < n ? i : n;
}

static int repete_de(const char *t, int n)               /* « repeat-x », « no-repeat repeat » : 1 en largeur, 2 en hauteur ; -1 : rien */
{
    int i = 0, d, k, v, w, r = -1;
    while ((k = morceau(t, n, &i, &d)) > 0 && t[d] != ',')
        if (mot_de(P_BACKGROUND_REPEAT, t + d, k, &v)) {
            w = r;
            r = w < 0 ? v : (w & 1) | (v & 2);
        }
    return r;
}

static int est_image(const char *t, int n)
{
    int i;
    if (debute(t, n, "url(") || debute(t, n, "image-set(") || debute(t, n, "-webkit-image-set(")) return 1;
    for (i = 0; i < n && t[i] != '('; i++) if (debute(t + i, n - i, "gradient(")) return 1;
    return 0;
}

/* « center », « left », « 50% », « 10px » d'une position de fond ; rend 1 en largeur, 2 en hauteur, 3 pour l'un ou l'autre, 0 sinon. */
static int position_fond(const char *t, int n, const char **v, int *k)
{
    static const struct { const char *m, *v; int axe; } m[] = {{"left", "0%", 1}, {"right", "100%", 1}, {"top", "0%", 2}, {"bottom", "100%", 2}, {"center", "50%", 3}, {0, 0, 0}};
    int i;
    for (i = 0; m[i].m; i++)
        if (est(t, n, m[i].m)) {
            *v = m[i].v;
            for (*k = 0; m[i].v[*k]; (*k)++) {}
            return m[i].axe;
        }
    if (chiffre(t[0]) || t[0] == '-' || t[0] == '+' || t[0] == '.' || debute(t, n, "calc(")) {
        *v = t;
        *k = n;
        return 3;
    }
    return 0;
}

#define MASQUE (P_MASK_IMAGE - P_BACKGROUND_IMAGE)       /* les propriétés d'un masque sont rangées comme celles d'un fond */
static void positions(struct Lecture *l, const char *const *t, const int *n, int nb, int dec)
{
    const char *x = "50%", *y = "50%", *v, *w;
    int nx = 3, ny = 3, i, k, axe, vu_x = 0, vu_y = 0, nw, e;
    int croise = nb == 2 && (est(t[1], n[1], "left") || est(t[1], n[1], "right"));   /* « center right », « top left » */
    for (i = 0; i < nb && i < 4; i++) {
        axe = position_fond(t[i], n[i], &v, &k);
        if (!axe) continue;
        if (nb >= 3 && axe == 3 && i && t[i] == v) continue;   /* « right 10px » : l'écart, lu avec son bord */
        if (nb >= 3 && axe != 3 && i + 1 < nb && i < 3 && position_fond(t[i + 1], n[i + 1], &w, &nw) == 3 && w == t[i + 1]) {   /* S162 */
            if (v[0] == '0') v = w, k = nw;              /* depuis la gauche ou le haut */
            else if (nw < 40) {
                static const char debut[] = "calc(100% - ";
                char b[64];
                for (k = 0; debut[k]; k++) b[k] = debut[k];
                for (e = 0; e < nw; e++) b[k++] = w[e];
                b[k++] = ')';
                v = arbre_interner(l->c->arbre, b, k);
            }
        }
        if (axe == 1 || (axe == 3 && !vu_x && !(croise && !i))) x = v, nx = k, vu_x = 1;
        else if (!vu_y) y = v, ny = k, vu_y = 1;
    }
    lire_decl(l, P_BACKGROUND_POSITION_X + dec, x, nx);
    lire_decl(l, P_BACKGROUND_POSITION_Y + dec, y, ny);
}

/* S171 : un dégradé que Chrome refuse, et avec lui la déclaration : « linear-gradient(bottom, … » sans « to », ou d'un autre navigateur. */
static int degrade_faux(const char *t, int n)
{
    static const char *const cotes[] = {"left", "right", "top", "bottom", "center", 0};
    int i, k, j;
    for (i = 0; i < n; i++) {
        if (t[i] == '"' || t[i] == '\'') for (k = t[i++]; i < n && t[i] != k; i++) {}
        if (i && ident(t[i - 1])) continue;
        if (debute(t + i, n - i, "url(")) i = parenthese(t, n, i + 4);
        else if (debute(t + i, n - i, "-moz-") || debute(t + i, n - i, "-o-") || debute(t + i, n - i, "-ms-")) return 1;
        else if (debute(t + i, n - i, "linear-gradient(")) {
            for (k = i + 16; k < n && blanc((unsigned char)t[k]); k++) {}
            for (j = 0; cotes[j]; j++) if (debute(t + k, n - k, cotes[j])) return 1;
        }
    }
    return 0;
}

/* S171 : les couches de « background », mises en listes comme si chaque propriété les avait dites. */
static void fond_couches(struct Lecture *l, const char *t, int n)
{
    static const char *const defauts[4] = {"none", "auto", "0% 0%", "repeat"};
    char *z[4];
    const char *w;
    int k[4] = {0, 0, 0, 0}, i = 0, j, d, q, v, nw;
    for (j = 0; j < 4; j++) if (!(z[j] = (char *)prendre(l->c, (unsigned long)n * 4 + 32))) return;   /* « a,b » : au plus deux fois plus long, par couche */
    while (i < n) {
        int fin = couche_fin(t, n, i), apres = 0, vus = 0;
        while (i < fin && (q = morceau(t, fin, &i, &d)) > 0) {
            int o = -1;
            if (t[d] == '/') {
                apres = 1;
                continue;
            }
            if (est_image(t + d, q)) o = 0;
            else if (mot_de(P_BACKGROUND_REPEAT, t + d, q, &v)) o = 3;
            else if (apres && (est(t + d, q, "auto") || est(t + d, q, "cover") || est(t + d, q, "contain") || (position_fond(t + d, q, &w, &nw) == 3 && w == t + d))) o = 1;
            else if (position_fond(t + d, q, &w, &nw)) o = 2;
            if (o < 0) continue;
            vus |= 1 << o;
            for (v = 0; v < q; v++) z[o][k[o]++] = t[d + v];
            z[o][k[o]++] = ' ';
        }
        for (j = 0; j < 4; j++) {
            if (!(vus & 1 << j)) for (w = defauts[j]; *w; w++) z[j][k[j]++] = *w;
            if (fin < n) z[j][k[j]++] = ',';
        }
        i = fin + 1;
        if (fin < n && n - fin < 4) break;
    }
    lire_decl(l, P_BACKGROUND_IMAGE, z[0], k[0]);
    lire_decl(l, P_BACKGROUND_SIZE, z[1], k[1]);
    rendre(l, P_C_POSITION, V_TEXTE, k[2], 0, z[2]);     /* celle de la première est déjà dite */
    rendre(l, P_C_REPEAT, V_TEXTE, k[3], 0, z[3]);
}

static void fond(struct Lecture *l, const char *t, int n, int dec)   /* dec : 0, ou MASQUE */
{
    int i = 0, d, k, v, image = 0, couleur = 0, repete = 0, taille = 0, fixe = 0, np = 0, apres = 0, prof = 0, fin = n, nw;
    const char *p[4], *w;
    int q[4];
    for (k = 0; k < n && fin == n; k++) {                /* plusieurs couches : la première, et la couleur de la dernière */
        if (t[k] == '(') prof++;
        else if (t[k] == ')') prof--;
        else if (t[k] == ',' && !prof) fin = k;
    }
    if (dec) couleur = 1;                                /* un masque n'a pas de couleur */
    if (fin < n && !dec) {
        int j = fin;
        while ((k = morceau(t, n, &j, &d)) > 0) if (!est_image(t + d, k) && lire_couleur(l, P_BACKGROUND_COLOR, t + d, k)) couleur = 1;
    }
    while ((k = morceau(t, fin, &i, &d)) > 0) {
        if (t[d] == '/') {
            apres = 1;
            continue;
        }
        if (est_image(t + d, k)) {
            lire_decl(l, P_BACKGROUND_IMAGE + dec, t + d, k);
            image = 1;
        } else if (apres == 1) {
            int f = i, d2, k2 = morceau(t, fin, &f, &d2);
            if (k2 > 0 && (est(t + d2, k2, "auto") || (position_fond(t + d2, k2, &w, &nw) == 3 && w == t + d2))) i = f, k = d2 + k2 - d;
            lire_decl(l, P_BACKGROUND_SIZE + dec, t + d, k);
            taille = 1;
            apres = 2;
        } else if (mot_de(P_BACKGROUND_REPEAT, t + d, k, &v)) {
            rendre(l, P_BACKGROUND_REPEAT + dec, V_MOT, v, 0, 0);
            repete = 1;
        } else if (est(t + d, k, "none") || est(t + d, k, "scroll") || (est(t + d, k, "fixed") && (fixe = 1)) || est(t + d, k, "local") || est(t + d, k, "border-box") ||
                   est(t + d, k, "padding-box") || est(t + d, k, "content-box")) {
            continue;
        } else if (np < 4 && position_fond(t + d, k, &w, &nw)) {
            p[np] = t + d;
            q[np++] = k;
        } else if (!couleur && lire_couleur(l, P_BACKGROUND_COLOR, t + d, k)) {
            couleur = 1;
        }
    }
    if (!image) rendre(l, P_BACKGROUND_IMAGE + dec, V_INITIAL, 0, 0, 0);
    if (!couleur) rendre(l, P_BACKGROUND_COLOR, V_INITIAL, 0, 0, 0);
    if (!repete) rendre(l, P_BACKGROUND_REPEAT + dec, V_INITIAL, 0, 0, 0);
    if (!taille) rendre(l, P_BACKGROUND_SIZE + dec, V_INITIAL, 0, 0, 0);
    if (np) positions(l, p, q, np, dec);
    else rendre(l, P_BACKGROUND_POSITION_X + dec, V_INITIAL, 0, 0, 0), rendre(l, P_BACKGROUND_POSITION_Y + dec, V_INITIAL, 0, 0, 0);
    if (!dec) rendre(l, P_BACKGROUND_CLIP, V_INITIAL, 0, 0, 0), rendre(l, P_BACKGROUND_ATTACHMENT, V_MOT, fixe, 0, 0);
    if (fin < n && !dec && image) fond_couches(l, t, n);
}

static void police(struct Lecture *l, const char *t, int n)
{
    int i = 0, d, k, taille = 0, gras = 0, italique = 0, m;
    long long v;
    if (est(t, n, "caption") || est(t, n, "menu") || est(t, n, "icon") || est(t, n, "message-box") || est(t, n, "small-caption") || est(t, n, "status-bar")) return;
    while (!taille && (k = morceau(t, n, &i, &d)) > 0) {
        if (est(t + d, k, "normal") || est(t + d, k, "small-caps")) continue;
        if (est(t + d, k, "italic") || est(t + d, k, "oblique")) italique = 1;
        else if (mot_de(P_FONT_WEIGHT, t + d, k, &m)) gras = m;
        else if (nombre(t + d, k, &v) == k && v >= 100000000LL) gras = v >= 600000000LL;
        else {
            lire_decl(l, P_FONT_SIZE, t + d, k);
            taille = 1;
        }
    }
    if (!taille) return;
    rendre(l, P_FONT_WEIGHT, V_MOT, gras, 0, 0);
    rendre(l, P_FONT_STYLE, V_MOT, italique, 0, 0);
    while (i < n && blanc((unsigned char)t[i])) i++;
    if (i < n && t[i] == '/') {
        i++;
        if ((k = morceau(t, n, &i, &d)) > 0) lire_decl(l, P_LINE_HEIGHT, t + d, k);
    } else {
        rendre(l, P_LINE_HEIGHT, V_MOT, 0, 0, 0);
    }
    if (i < n) lire_decl(l, P_FONT_FAMILY, t + i, n - i);
}

static void lignes_grille(struct Lecture *l, int debut, int fin, const char *t, int n)
{
    int k, m = n;
    const char *u = t;
    long long v;
    for (k = 0; k < n && t[k] != '/'; k++) {}
    lire_decl(l, debut, t, k);
    if (k < n) {
        lire_decl(l, fin, t + k + 1, n - k - 1);
        return;
    }
    rogner(&u, &m);
    if (m && !nombre(u, m, &v) && !debute(u, m, "span") && !est(u, m, "auto")) lire_decl(l, fin, t, k);   /* un nom : sa fin aussi */
    else rendre(l, fin, V_INITIAL, 0, 0, 0);
}

static int decoration(const char *t, int k)
{
    return est(t, k, "underline") ? DECO_SOUS : est(t, k, "line-through") ? DECO_BARRE : est(t, k, "overline") ? DECO_SUR : 0;
}

static void lire_decl(struct Lecture *l, int p, const char *t, int n)
{
    int v, i, d, k;
    long long x;
    rogner(&t, &n);
    if (n <= 0) return;
    if (!l->x) {
        for (i = 0; i + 4 <= n; i++)
            if (t[i] == 'v' && debute(t + i, n - i, "var(")) {
                rendre(l, p, V_VAR, n, 0, t);
                return;
            }
    }
    v = est(t, n, "inherit") ? V_HERITE : est(t, n, "initial") ? V_INITIAL : est(t, n, "unset") || est(t, n, "revert") || est(t, n, "revert-layer") ? V_RETRAIT : -1;
    if (v >= 0) {                                        /* pour chaque propriété que la courte couvre */
        static const unsigned char couvre[][3] = {{S_MARGIN, P_MARGIN_TOP, 4}, {S_PADDING, P_PADDING_TOP, 4}, {S_BORDER, P_BORDER_TOP_WIDTH, 12},
            {S_BORDER_WIDTH, P_BORDER_TOP_WIDTH, 4}, {S_BORDER_STYLE, P_BORDER_TOP_STYLE, 4}, {S_BORDER_COLOR, P_BORDER_TOP_COLOR, 4},
            {S_BORDER_RADIUS, P_BORDER_TOP_LEFT_RADIUS, 4}, {S_BACKGROUND, P_BACKGROUND_COLOR, 6}, {S_MASK, P_MASK_IMAGE, 5}, {S_FONT, P_FONT_SIZE, 5}, {S_LIST_STYLE, P_LIST_STYLE_TYPE, 2},
            {S_FLEX, P_FLEX_GROW, 3}, {S_GAP, P_ROW_GAP, 2}, {S_OVERFLOW, P_OVERFLOW_X, 2}, {S_INSET, P_TOP, 4}, {S_TEXT_DECORATION, P_TEXT_DECORATION_LINE, 2},
            {S_GRID_AREA, P_GRID_COLUMN_START, 4}, {S_ANIMATION, P_ANIMATION_NAME, 2}, {S_ALL, P_DISPLAY, P_LONGUES - P_DISPLAY}};
        if (p < P_LONGUES) {
            rendre(l, p, v, 0, 0, 0);
            return;
        }
        for (i = 0; i < (int)(sizeof(couvre) / sizeof(couvre[0])); i++)
            if (couvre[i][0] == p) for (k = 0; k < couvre[i][2]; k++) rendre(l, couvre[i][1] + k, v, 0, 0, 0);
        return;
    }
    if (p < P_LONGUES && mot_de(p == P_MASK_REPEAT ? P_BACKGROUND_REPEAT : p, t, n, &v)) {
        rendre(l, p, V_MOT, v, 0, 0);
        return;
    }
    if (p == P_LINE_HEIGHT && nombre(t, n, &x) == n) {   /* en millionièmes : sa hauteur est comparée au 64e de pixel */
        rendre(l, p, V_NB, (int)(x < 0 ? 0 : x > 2000000000LL ? 2000000000LL : x), 0, 0);
        return;
    }
    if (p < P_LONGUES && genre_nombre(p) && nombre(t, n, &x) == n) {
        rendre(l, p, V_NB, (int)(x > 2000000000000LL ? 2000000000LL : x < -2000000000000LL ? -2000000000LL : x / 1000), 0, 0);
        return;
    }
    if (p < P_LONGUES && genre_longueur(p)) {
        lire_longueur(l, p, t, n);
        return;
    }
    if (p < P_LONGUES && genre_couleur(p)) {
        lire_couleur(l, p, t, n);
        return;
    }
    switch (p) {
    case P_BACKGROUND_IMAGE:
        if (!degrade_faux(t, n)) rendre(l, p, V_TEXTE, n, 0, t);
        return;
    case P_BACKGROUND_REPEAT: case P_MASK_REPEAT:
        k = couche_fin(t, n, 0);
        if ((v = repete_de(t, k)) < 0) return;
        rendre(l, p, V_MOT, v, 0, 0);
        if (k < n && p == P_BACKGROUND_REPEAT) rendre(l, P_C_REPEAT, V_TEXTE, n, 0, t);
        return;
    case P_OPACITY:
        if ((k = nombre(t, n, &x)) != 0 && k < n && t[k] == '%') rendre(l, p, V_NB, (int)(x / 100000), 0, 0);
        return;
    case P_CONTAINER_NAME: case S_CONTAINER: {           /* « nom nom / genre » */
        unsigned noms[2] = {0, 0};
        for (i = 0, v = 0; (k = morceau(t, n, &i, &d)) > 0 && t[d] != '/';)
            if (v < 2 && !est(t + d, k, "none")) noms[v++] = empreinte(t + d, k);
        rendre(l, P_CONTAINER_NAME, V_NB, (int)noms[0], (int)noms[1], 0);
        if (p == S_CONTAINER && k > 0) lire_decl(l, P_CONTAINER_TYPE, t + i, n - i);
        else if (p == S_CONTAINER) rendre(l, P_CONTAINER_TYPE, V_MOT, 0, 0, 0);
        return;
    }
    case P_ANIMATION_NAME: case S_ANIMATION: {           /* la première animation de la liste ; sans ses durées, seul son dernier état compte */
        static const char *const autres[] = {"none", "linear", "ease", "ease-in", "ease-out", "ease-in-out", "step-start", "step-end", "infinite", "normal",
                                             "reverse", "alternate", "alternate-reverse", "running", "paused"};
        unsigned nom = 0;
        int garde = 0;
        for (i = 0; (k = morceau(t, n, &i, &d)) > 0;) {
            int fin = t[d + k - 1] == ',', j;
            if (fin) k--;
            for (j = 0; j < (int)(sizeof(autres) / sizeof(autres[0])) && !est(t + d, k, autres[j]); j++) {}
            if (j < (int)(sizeof(autres) / sizeof(autres[0])) || !k || nombre(t + d, k, &x)) {}
            else if (p == S_ANIMATION && mot_de(P_ANIMATION_FILL_MODE, t + d, k, &v)) garde = v;
            else if (!nom && t[d + k - 1] != ')') nom = css_empreinte(t + d, k);
            if (fin) break;
        }
        rendre(l, P_ANIMATION_NAME, V_NB, (int)nom, 0, 0);
        if (p == S_ANIMATION) rendre(l, P_ANIMATION_FILL_MODE, V_MOT, garde, 0, 0);
        return;
    }
    case P_TEXT_DECORATION_LINE:
        for (v = i = 0; (k = morceau(t, n, &i, &d)) > 0;) v |= decoration(t + d, k);
        rendre(l, p, V_MOT, v, 0, 0);
        return;
    case P_ALIGN_ITEMS: case P_ALIGN_CONTENT: case P_ALIGN_SELF: case P_JUSTIFY_CONTENT: case P_JUSTIFY_ITEMS: case P_JUSTIFY_SELF: case P_DISPLAY:
        for (i = 0; (k = morceau(t, n, &i, &d)) > 0;) if (mot_de(p, t + d, k, &v)) rendre(l, p, V_MOT, v, 0, 0);   /* « safe center », « block flex » */
        return;
    case P_BACKGROUND_SIZE: case P_MASK_IMAGE: case P_MASK_SIZE: case P_FONT_FAMILY: case P_GRID_TEMPLATE_COLUMNS: case P_GRID_TEMPLATE_ROWS: case P_GRID_TEMPLATE_AREAS:
    case P_GRID_AUTO_COLUMNS: case P_GRID_AUTO_ROWS: case P_GRID_AUTO_FLOW: case P_GRID_COLUMN_START: case P_GRID_COLUMN_END: case P_GRID_ROW_START:
    case P_GRID_ROW_END: case P_BORDER_SPACING: case P_CONTENT: case P_COUNTER_RESET: case P_COUNTER_INCREMENT: case P_TRANSFORM: case P_TRANSLATE: case P_SCALE: case P_BOX_SHADOW: case P_TEXT_SHADOW: case P_FILTER: case P_ASPECT_RATIO: case P_CLIP: case P_CLIP_PATH:
        rendre(l, p, V_TEXTE, n, 0, t);
        return;
    case S_MARGIN: quatre(l, P_MARGIN_TOP, t, n); return;
    case S_PADDING: quatre(l, P_PADDING_TOP, t, n); return;
    case S_INSET: quatre(l, P_TOP, t, n); return;
    case S_BORDER_WIDTH: quatre(l, P_BORDER_TOP_WIDTH, t, n); return;
    case S_BORDER_STYLE: quatre(l, P_BORDER_TOP_STYLE, t, n); return;
    case S_BORDER_COLOR: quatre(l, P_BORDER_TOP_COLOR, t, n); return;
    case S_BORDER_RADIUS: quatre(l, P_BORDER_TOP_LEFT_RADIUS, t, n); return;
    case S_BORDER: bordure(l, -1, t, n); return;
    case S_BORDER_TOP: case S_BORDER_RIGHT: case S_BORDER_BOTTOM: case S_BORDER_LEFT: bordure(l, p - S_BORDER_TOP, t, n); return;
    case S_BORDER_INLINE: bordure(l, 1, t, n); bordure(l, 3, t, n); return;
    case S_BORDER_BLOCK: bordure(l, 0, t, n); bordure(l, 2, t, n); return;
    case S_MARGIN_INLINE: deux(l, P_MARGIN_LEFT, P_MARGIN_RIGHT, t, n); return;
    case S_MARGIN_BLOCK: deux(l, P_MARGIN_TOP, P_MARGIN_BOTTOM, t, n); return;
    case S_PADDING_INLINE: deux(l, P_PADDING_LEFT, P_PADDING_RIGHT, t, n); return;
    case S_PADDING_BLOCK: deux(l, P_PADDING_TOP, P_PADDING_BOTTOM, t, n); return;
    case S_INSET_INLINE: deux(l, P_LEFT, P_RIGHT, t, n); return;
    case S_INSET_BLOCK: deux(l, P_TOP, P_BOTTOM, t, n); return;
    case S_OVERFLOW: deux(l, P_OVERFLOW_X, P_OVERFLOW_Y, t, n); return;
    case S_GAP: deux(l, P_ROW_GAP, P_COLUMN_GAP, t, n); return;
    case S_PLACE_ITEMS: deux(l, P_ALIGN_ITEMS, P_JUSTIFY_ITEMS, t, n); return;
    case S_PLACE_CONTENT: deux(l, P_ALIGN_CONTENT, P_JUSTIFY_CONTENT, t, n); return;
    case S_PLACE_SELF: deux(l, P_ALIGN_SELF, P_JUSTIFY_SELF, t, n); return;
    case S_BACKGROUND: if (!degrade_faux(t, n)) fond(l, t, n, 0); return;
    case S_MASK: fond(l, t, n, MASQUE); return;
    case S_BACKGROUND_POSITION: case S_MASK_POSITION: case S_OBJECT_POSITION: {
        const char *m[4];
        int q[4], nb = 0;
        for (i = 0; nb < 4 && (k = morceau(t, n, &i, &d)) > 0 && t[d] != ',';) m[nb] = t + d, q[nb++] = k;
        positions(l, m, q, nb, p == S_MASK_POSITION ? MASQUE : p == S_OBJECT_POSITION ? P_OBJECT_POSITION_X - P_BACKGROUND_POSITION_X : 0);
        if (p == S_BACKGROUND_POSITION && couche_fin(t, n, 0) < n) rendre(l, P_C_POSITION, V_TEXTE, n, 0, t);
        return;
    }
    case S_FONT: police(l, t, n); return;
    case S_TEXT_DECORATION: {
        int vu = 0, m;
        for (v = i = 0; (k = morceau(t, n, &i, &d)) > 0;) {
            if ((m = decoration(t + d, k)) != 0) v |= m;
            else if (!vu && lire_couleur(l, P_TEXT_DECORATION_COLOR, t + d, k)) vu = 1;
        }
        rendre(l, P_TEXT_DECORATION_LINE, V_MOT, v, 0, 0);
        return;
    }
    case S_LIST_STYLE: {
        int type = est(t, n, "none") ? M_AUCUNE : M_DISQUE, dedans = 0;
        for (i = 0; (k = morceau(t, n, &i, &d)) > 0;) {
            if (est(t + d, k, "inside")) dedans = 1;
            else if (mot_de(P_LIST_STYLE_TYPE, t + d, k, &v)) type = v;
        }
        rendre(l, P_LIST_STYLE_TYPE, V_MOT, type, 0, 0);
        rendre(l, P_LIST_STYLE_POSITION, V_MOT, dedans, 0, 0);
        return;
    }
    case S_FLEX: {
        int nb = 0, base = 0;
        if (est(t, n, "none")) {
            rendre(l, P_FLEX_GROW, V_NB, 0, 0, 0);
            rendre(l, P_FLEX_SHRINK, V_NB, 0, 0, 0);
            rendre(l, P_FLEX_BASIS, V_LG, LG_AUTO, 0, 0);
            return;
        }
        for (i = 0; (k = morceau(t, n, &i, &d)) > 0;) {
            if (nombre(t + d, k, &x) == k && nb < 2) rendre(l, nb++ ? P_FLEX_SHRINK : P_FLEX_GROW, V_NB, (int)(x / 1000), 0, 0);
            else if (t[d] == '0' && t[d + k - 1] == '%' && (k == 2 || t[d + 1] == '.')) base = 0;   /* 0% : comme sans base, juste après */
            else if (lire_longueur(l, P_FLEX_BASIS, t + d, k)) base = 1;
        }
        if (!nb) rendre(l, P_FLEX_GROW, V_NB, 1000, 0, 0);
        if (nb < 2) rendre(l, P_FLEX_SHRINK, V_NB, 1000, 0, 0);
        if (!base) rendre(l, P_FLEX_BASIS, V_LG, 0, 1, 0);   /* « 0% », et non 0 : dans une colonne sans hauteur, c'est celle du contenu (S182) */
        return;
    }
    case S_FLEX_FLOW:
        for (i = 0; (k = morceau(t, n, &i, &d)) > 0;) {
            if (mot_de(P_FLEX_DIRECTION, t + d, k, &v)) rendre(l, P_FLEX_DIRECTION, V_MOT, v, 0, 0);
            else if (mot_de(P_FLEX_WRAP, t + d, k, &v)) rendre(l, P_FLEX_WRAP, V_MOT, v, 0, 0);
        }
        return;
    case S_GRID_COLUMN: lignes_grille(l, P_GRID_COLUMN_START, P_GRID_COLUMN_END, t, n); return;
    case S_GRID_ROW: lignes_grille(l, P_GRID_ROW_START, P_GRID_ROW_END, t, n); return;
    case S_GRID_AREA: {
        const char *m[4];
        int q[4], nb = 0, a = 0;
        for (i = 0; i <= n && nb < 4; i++) if (i == n || t[i] == '/') m[nb] = t + a, q[nb++] = i - a, a = i + 1;
        lire_decl(l, P_GRID_ROW_START, m[0], q[0]);
        if (nb == 1) {
            lire_decl(l, P_GRID_ROW_END, m[0], q[0]);
            lire_decl(l, P_GRID_COLUMN_START, m[0], q[0]);
            lire_decl(l, P_GRID_COLUMN_END, m[0], q[0]);
            return;
        }
        lire_decl(l, P_GRID_COLUMN_START, m[1], q[1]);
        if (nb > 2) lire_decl(l, P_GRID_ROW_END, m[2], q[2]);
        else rendre(l, P_GRID_ROW_END, V_INITIAL, 0, 0, 0);
        if (nb > 3) lire_decl(l, P_GRID_COLUMN_END, m[3], q[3]);
        else rendre(l, P_GRID_COLUMN_END, V_INITIAL, 0, 0, 0);
        return;
    }
    case S_GRID_TEMPLATE: case S_GRID: {                 /* « rangées / colonnes », ou des zones nommées avec leurs rangées */
        int barre = -1, prof = 0, zones = 0;
        for (i = 0; i < n; i++) {
            if (t[i] == '"' || t[i] == '\'') {
                char g = t[i];
                zones = 1;
                for (i++; i < n && t[i] != g; i++) {}
                continue;
            }
            if (t[i] == '(') prof++;
            else if (t[i] == ')') prof--;
            else if (t[i] == '/' && !prof) barre = i;
        }
        if (zones) rendre(l, P_GRID_TEMPLATE_AREAS, V_TEXTE, barre < 0 ? n : barre, 0, t);
        else if (barre >= 0) lire_decl(l, P_GRID_TEMPLATE_ROWS, t, barre);
        if (barre >= 0) lire_decl(l, P_GRID_TEMPLATE_COLUMNS, t + barre + 1, n - barre - 1);
        return;
    }
    case S_COLUMNS:
        for (i = 0; (k = morceau(t, n, &i, &d)) > 0;)
            if (!est(t + d, k, "auto")) lire_decl(l, nombre(t + d, k, &x) == k ? P_COLUMN_COUNT : P_COLUMN_WIDTH, t + d, k);
        return;
    default:
        return;
    }
}
