/* css_selecteurs.inc : les sélecteurs du CSS, sur l'arbre du document (inclus par cascade.c, sonde S160). */

enum { T_TOUT, T_BALISE, T_ID, T_CLASSE, T_ATTR, T_NIEME, T_RACINE, T_VIDE, T_NON, T_EST, T_A, T_LIEN, T_COCHE, T_INACTIF, T_ACTIF, T_JAMAIS };
struct Selecteur;
struct TestLu {                                          /* pendant la lecture */
    unsigned char genre, op, sans_casse, nieme;          /* nieme : 1 depuis la fin, 2 du même type ; 4 et 5 : seul (de son type) */
    short a, b;
    unsigned nom;
    const char *val;
    int n;
    const struct Selecteur *liste;
};
/* Gardé : une grande page en a cent mille. */
struct TestAttribut { unsigned nom; const char *val; int n; };
struct Test {
    unsigned char genre, op, sans_casse, nieme;
    union {
        unsigned nom;                                    /* T_BALISE, T_ID, T_CLASSE ; T_ATTR sans op */
        const struct TestAttribut *attribut;             /* T_ATTR comparé */
        const struct Selecteur *liste;                   /* T_NON, T_EST, T_A */
        struct { short a, b; } rang;                     /* T_NIEME */
    } u;
};
struct Compose { unsigned char debut, nb; char combi, vide; };   /* combi : avec celui de gauche */
#define SELECTEUR_FILTRES 4
struct Selecteur {                                       /* suivi de ses nb_c composés, puis de leurs tests */
    const struct Selecteur *suivant;
    unsigned poids;
    unsigned short filtres[SELECTEUR_FILTRES];           /* rangs dans Cascade.filtre */
    unsigned char nb_c, pseudo, nb_f, jamais;            /* pseudo : 1 ::before, 2 ::after, 3 un autre */
};
#define COMPOSES_OCTETS(nb) (((unsigned long)(nb) * sizeof(struct Compose) + sizeof(void *) - 1) & ~(sizeof(void *) - 1))
static inline const struct Compose *composes(const struct Selecteur *s) { return (const struct Compose *)(s + 1); }
static inline const struct Test *tests(const struct Selecteur *s) { return (const struct Test *)((const char *)(s + 1) + COMPOSES_OCTETS(s->nb_c)); }
static inline const struct Compose *dernier_compose(const struct Selecteur *s) { return composes(s) + s->nb_c - 1; }
/* Le nom d'un test d'attribut, de balise, d'identifiant ou de classe. */
static inline unsigned nom_de(const struct Test *x) { return x->genre == T_ATTR && x->op ? x->u.attribut->nom : x->u.nom; }

static void nommer(struct Cascade *c, unsigned e, int attribut)
{
    e = (e ^ e >> 11 ^ e >> 22) + (attribut ? 977U : 0U);
    c->noms[e >> 5 & 63] |= 1U << (e & 31);
}

/* Une règle dont un élément change l'effet sur d'autres que lui et ce qu'il contient : cet élément est le k-ième du sélecteur s ; x, ce que doit porter
   celui de ses ancêtres dont le style change alors (« x:has(s) »), NULL pour ses frères (« .a .t + .b »). */
struct Engage { const struct Engage *suivant; const struct Selecteur *s; const struct Test *x; unsigned char k, nb_x, op; };
static void nommer_autres(struct Cascade *c, const struct Test *x, int nb, int partout)   /* d'abord un filtre ; d'un attribut comparé, le mot qu'il lui faut contenir */
{
    const struct Selecteur *s;
    int k;
    for (k = 0; k < nb; k++) {
        if (x[k].genre == T_ATTR && x[k].op && x[k].u.attribut->n > 0 && c->nb_mots < CASCADE_MOTS) {
            struct MotAttribut *m = &c->mots[c->nb_mots++];
            m->nom = x[k].u.attribut->nom, m->partout = partout, m->t = x[k].u.attribut->val, m->n = x[k].u.attribut->n;
        } else if (x[k].genre == T_CLASSE || x[k].genre == T_ATTR || x[k].genre == T_ID) {
            unsigned e = nom_de(&x[k]);
            e = (e ^ e >> 11 ^ e >> 22) + (x[k].genre == T_ATTR ? 977U : x[k].genre == T_ID ? 1961U : 0U);
            c->autres[partout][e >> 5 & 63] |= 1U << (e & 31);
        }
        for (s = x[k].genre == T_NON || x[k].genre == T_EST ? x[k].u.liste : 0; s; s = s->suivant) nommer_autres(c, tests(s), dernier_compose(s)->debut + dernier_compose(s)->nb, partout);
    }
}
static void engager(struct Cascade *c, const struct Selecteur *s, int k, const struct Test *x, int nb_x, int op)
{
    struct Engage *e = (struct Engage *)prendre(c, sizeof(*e));
    if (!e) return;
    nommer_autres(c, tests(s) + composes(s)[k].debut, composes(s)[k].nb, x != 0);
    e->s = s, e->k = (unsigned char)k, e->x = x, e->nb_x = (unsigned char)nb_x, e->op = (unsigned char)op;
    e->suivant = c->engages;
    c->engages = e;
}

static struct Selecteur *lire_selecteurs(struct Cascade *c, const char *t, int n, int indulgent);

/* Un nom, échappements défaits, dans b ; rend la place après lui. */
static int nom_echappe(const char *t, int n, int i, char *b, int taille, int *k)
{
    *k = 0;
    while (i < n && ident(t[i])) {
        int c = (unsigned char)t[i++];
        if (c == '\\' && i < n) {
            if (hexa((unsigned char)t[i]) >= 0) {
                int v = 0, q = 0;
                while (i < n && q < 6 && hexa((unsigned char)t[i]) >= 0) v = v * 16 + hexa((unsigned char)t[i++]), q++;
                if (i < n && blanc((unsigned char)t[i])) i++;
                c = v < 256 ? v : '?';
            } else {
                c = (unsigned char)t[i++];
            }
        }
        if (*k < taille) b[(*k)++] = (char)c;
    }
    return i;
}

static int an_plus_b(const char *t, int n, short *a, short *b)
{
    int i = 0, s = 1, v = 0, vu = 0;
    rogner(&t, &n);
    *a = *b = 0;
    if (est(t, n, "odd")) {
        *a = 2;
        *b = 1;
        return 1;
    }
    if (est(t, n, "even")) {
        *a = 2;
        return 1;
    }
    if (i < n && (t[i] == '+' || t[i] == '-')) s = t[i++] == '-' ? -1 : 1;
    for (; i < n && chiffre(t[i]); i++, vu = 1) v = v < 3000 ? v * 10 + t[i] - '0' : v;
    if (i < n && minus(t[i]) == 'n') {
        *a = (short)(s * (vu ? v : 1));
        i++;
        while (i < n && blanc((unsigned char)t[i])) i++;
        if (i >= n) return 1;
        s = t[i] == '-' ? -1 : t[i] == '+' ? 1 : 0;
        if (!s) return 0;
        i++;
        while (i < n && blanc((unsigned char)t[i])) i++;
        for (v = 0; i < n && chiffre(t[i]); i++) v = v < 3000 ? v * 10 + t[i] - '0' : v;
        *b = (short)(s * v);
        return 1;
    }
    *b = (short)(s * v);
    return vu;
}

static int pseudo_classe(struct Cascade *c, const char *t, int n, int *i, struct TestLu *x, unsigned *poids, unsigned char *pseudo)
{
    static const struct { const char *nom; unsigned char genre, nieme; short b; } simples[] = {
        {"root", T_RACINE, 0, 0}, {"first-child", T_NIEME, 0, 1}, {"last-child", T_NIEME, 1, 1}, {"first-of-type", T_NIEME, 2, 1}, {"last-of-type", T_NIEME, 3, 1},
        {"only-child", T_NIEME, 4, 0}, {"only-of-type", T_NIEME, 5, 0}, {"empty", T_VIDE, 0, 0}, {"link", T_LIEN, 0, 0}, {"any-link", T_LIEN, 0, 0},
        {"-webkit-any-link", T_LIEN, 0, 0}, {"checked", T_COCHE, 0, 0}, {"disabled", T_INACTIF, 0, 0}, {"enabled", T_ACTIF, 0, 0}, {"scope", T_RACINE, 0, 0},
        {"defined", T_TOUT, 0, 0}, {0, 0, 0, 0}};
    int d = *i, k, f, q;
    while (*i < n && ident(t[*i])) (*i)++;
    k = *i - d;
    x->genre = T_JAMAIS;                                 /* :hover, :focus, et tout ce qui dépend de l'usage */
    *poids += 1 << 10;
    if (*i < n && t[*i] == '(') {
        const char *m = t + d;
        q = *i + 1;
        f = parenthese(t, n, q);
        *i = f + 1;
        if (est(m, k, "not") || est(m, k, "is") || est(m, k, "where") || est(m, k, "matches") || est(m, k, "-webkit-any") || est(m, k, "has")) {
            const struct Selecteur *s;
            unsigned fort = 0;
            x->genre = est(m, k, "not") ? T_NON : est(m, k, "has") ? T_A : T_EST;
            if (x->genre == T_A) {
                while (q < f && blanc((unsigned char)t[q])) q++;
                x->op = ' ';
                if (q < f && (t[q] == '>' || t[q] == '+' || t[q] == '~')) x->op = (unsigned char)t[q++];
            }
            x->liste = lire_selecteurs(c, t + q, f - q, x->genre == T_EST);
            if (!x->liste && x->genre != T_EST) return 0;
            for (s = x->liste; s; s = s->suivant) if (s->poids > fort) fort = s->poids;
            *poids += (est(m, k, "where") ? 0 : fort) - (1 << 10);
            if (!x->liste) x->genre = T_JAMAIS;
        } else if (debute(m, k, "nth-")) {
            int e = q;
            while (e < f && !debute(t + e, f - e, " of ")) e++;
            x->genre = T_NIEME;
            x->nieme = (unsigned char)(est(m, k, "nth-child") ? 0 : est(m, k, "nth-last-child") ? 1 : est(m, k, "nth-of-type") ? 2 : 3);
            if (!an_plus_b(t + q, e - q, &x->a, &x->b)) return 0;
        } else if (est(m, k, "lang")) {
            x->genre = T_ATTR;
            x->op = '|';
            x->nom = empreinte("lang", 4);
            x->val = t + q;
            x->n = f - q;
            rogner(&x->val, &x->n);
            if (x->n > 1 && (x->val[0] == '"' || x->val[0] == '\'')) x->val++, x->n -= 2;
        }
        return 1;
    }
    if (est(t + d, k, "before") || est(t + d, k, "after")) {   /* l'ancienne écriture */
        *pseudo = est(t + d, k, "before") ? 1 : 2;
        x->genre = T_TOUT;
        *poids -= (1 << 10) - 1;
        return 1;
    }
    if (est(t + d, k, "first-line") || est(t + d, k, "first-letter")) {
        *pseudo = 3;
        return 1;
    }
    for (q = 0; simples[q].nom; q++)
        if (est(t + d, k, simples[q].nom)) {
            x->genre = simples[q].genre;
            x->nieme = simples[q].nieme;
            x->b = simples[q].b;
            return 1;
        }
    return k > 0;
}

/* « :is(…) » ou « :where(…) » d'un seul sélecteur : lui. */
static const struct Selecteur *seule(const struct Test *x) { return x->genre == T_EST && x->u.liste && !x->u.liste->suivant ? x->u.liste : 0; }
static void filtre_noter(struct Selecteur *s, unsigned nom)
{
    int k;
    nom &= 1023;
    for (k = 0; k < s->nb_f && s->filtres[k] != nom; k++) {}
    if (k == s->nb_f && k < SELECTEUR_FILTRES) s->filtres[s->nb_f++] = (unsigned short)nom;
}
static void filtre_compose(struct Selecteur *s, const struct Test *x, int nb)   /* un ancêtre doit passer ces tests */
{
    const struct Selecteur *q;
    int k;
    for (; nb-- > 0; x++) {
        if (x->genre == T_CLASSE || x->genre == T_ID || x->genre == T_BALISE) filtre_noter(s, x->u.nom);
        else if ((q = seule(x)) != 0) {
            filtre_compose(s, tests(q) + dernier_compose(q)->debut, dernier_compose(q)->nb);
            for (k = 0; k < q->nb_f; k++) filtre_noter(s, q->filtres[k]);
        }
    }
}

static struct Selecteur *lire_selecteur(struct Cascade *c, const char *t, int n)
{
    const struct Selecteur *q;
    struct TestLu lus[48];
    struct Compose comp[20];
    int nt = 0, nc = 0, i = 0, k;
    char combi = 0, b[128];
    unsigned poids = 0;
    unsigned char pseudo = 0;
    struct Selecteur *s;
    struct Test *pt;
    rogner(&t, &n);
    if (n <= 0) return 0;
    while (i < n) {
        int debut = nt;
        while (i < n && blanc((unsigned char)t[i])) i++;
        if (i < n && (t[i] == '>' || t[i] == '+' || t[i] == '~')) {
            if (combi || !nc) return 0;
            combi = t[i++];
            continue;
        }
        if (nc >= 20) return 0;
        while (i < n && !blanc((unsigned char)t[i]) && t[i] != '>' && t[i] != '+' && t[i] != '~') {
            struct TestLu *x;
            if (nt >= 48) return 0;
            x = &lus[nt++];
            x->genre = T_TOUT;
            x->op = x->sans_casse = x->nieme = 0;
            x->a = x->b = 0;
            x->nom = 0;
            x->val = 0;
            x->n = 0;
            x->liste = 0;
            if (t[i] == '*') {
                i++;
                if (i < n && t[i] == '|') i++;
            } else if (t[i] == '.' || t[i] == '#') {
                x->genre = t[i] == '.' ? T_CLASSE : T_ID;
                poids += t[i] == '.' ? 1 << 10 : 1 << 20;
                i = nom_echappe(t, n, i + 1, b, (int)sizeof(b), &k);
                if (!k) return 0;
                x->nom = empreinte(b, k);
                if (x->genre == T_CLASSE) nommer(c, x->nom, 0);
            } else if (t[i] == '[') {
                x->genre = T_ATTR;
                poids += 1 << 10;
                i++;
                while (i < n && blanc((unsigned char)t[i])) i++;
                i = nom_echappe(t, n, i, b, (int)sizeof(b), &k);
                if (!k) return 0;
                x->nom = empreinte_min(b, k);
                nommer(c, x->nom, 1);
                while (i < n && blanc((unsigned char)t[i])) i++;
                if (i < n && t[i] != ']') {
                    x->op = '=';
                    if (t[i] != '=') x->op = (unsigned char)t[i++];
                    if (i >= n || t[i] != '=') return 0;
                    i++;
                    while (i < n && blanc((unsigned char)t[i])) i++;
                    if (i < n && (t[i] == '"' || t[i] == '\'')) {
                        char g = t[i++];
                        x->val = t + i;
                        while (i < n && t[i] != g) i++;
                        x->n = (int)(t + i - x->val);
                        i++;
                    } else {
                        x->val = t + i;
                        while (i < n && t[i] != ']' && !blanc((unsigned char)t[i])) i++;
                        x->n = (int)(t + i - x->val);
                    }
                    while (i < n && t[i] != ']') if (minus(t[i++]) == 'i') x->sans_casse = 1;
                }
                if (i >= n) return 0;
                i++;
            } else if (t[i] == ':' && i + 1 < n && t[i + 1] == ':') {
                int d = i += 2;
                while (i < n && ident(t[i])) i++;
                pseudo = (unsigned char)(est(t + d, i - d, "before") ? 1 : est(t + d, i - d, "after") ? 2 : 3);
                if (i < n && t[i] == '(') i = parenthese(t, n, i + 1) + 1;
                poids++;
            } else if (t[i] == ':') {
                i++;
                if (!pseudo_classe(c, t, n, &i, x, &poids, &pseudo)) return 0;
            } else if (ident(t[i])) {
                i = nom_echappe(t, n, i, b, (int)sizeof(b), &k);
                x->genre = T_BALISE;
                x->nom = empreinte_min(b, k);
                poids++;
            } else {
                return 0;                                /* « & », « % »… */
            }
        }
        if (nt == debut) break;
        comp[nc].debut = (unsigned char)debut;
        comp[nc].nb = (unsigned char)(nt - debut);
        comp[nc].combi = nc ? combi ? combi : ' ' : 0;
        comp[nc].vide = 0;
        nc++;
        combi = 0;
    }
    if (!nc || combi) return 0;
    if (!(s = (struct Selecteur *)prendre(c, sizeof(*s) + COMPOSES_OCTETS(nc) + (unsigned long)nt * sizeof(struct Test)))) return 0;
    s->suivant = 0;
    s->nb_c = (unsigned char)nc;
    s->poids = poids;
    s->pseudo = pseudo;
    s->nb_f = s->jamais = 0;
    for (k = 0; k < SELECTEUR_FILTRES; k++) s->filtres[k] = 0;
    pt = (struct Test *)tests(s);
    for (k = 0; k < nc; k++) ((struct Compose *)composes(s))[k] = comp[k];
    for (k = 0; k < nt; k++) {
        const struct TestLu *x = &lus[k];
        struct TestAttribut *a;
        pt[k].genre = x->genre, pt[k].op = x->op, pt[k].sans_casse = x->sans_casse, pt[k].nieme = x->nieme;
        if (x->genre == T_JAMAIS) s->jamais = 1;
        if (x->genre == T_NON || x->genre == T_EST || x->genre == T_A) pt[k].u.liste = x->liste;
        else if (x->genre == T_NIEME) pt[k].u.rang.a = x->a, pt[k].u.rang.b = x->b;
        else if (x->genre != T_ATTR || !x->op) pt[k].u.nom = x->nom;
        else {
            if (!(a = (struct TestAttribut *)prendre(c, sizeof(*a)))) return 0;
            a->nom = x->nom, a->val = tenir(c, x->val, x->n), a->n = x->n;
            pt[k].u.attribut = a;
        }
    }
    for (k = 0; k < comp[nc - 1].nb; k++) if ((q = seule(&pt[comp[nc - 1].debut + k])) != 0) for (i = 0; i < q->nb_f; i++) filtre_noter(s, q->filtres[i]);
    for (i = 0; i < nc; i++)                             /* « x:has(a b) » : x change si l'un de ceux que nomme la liste change */
        for (k = comp[i].debut; k < comp[i].debut + comp[i].nb; k++)
            for (q = pt[k].genre == T_A ? pt[k].u.liste : 0; q; q = q->suivant) {
                int j;
                for (j = 0; j < q->nb_c; j++) engager(c, q, j, pt + comp[i].debut, comp[i].nb, pt[k].op);
            }
    for (i = nc - 1; i > 0; i--) {                       /* ce qu'un ancêtre doit porter */
        if (comp[i].combi == '+' || comp[i].combi == '~') {
            engager(c, s, i - 1, 0, 0, comp[i].combi);
            continue;
        }
        filtre_compose(s, &pt[comp[i - 1].debut], comp[i - 1].nb);
    }
    return s;
}

static struct Selecteur *lire_selecteurs(struct Cascade *c, const char *t, int n, int indulgent)
{
    struct Selecteur *premier = 0, *dernier = 0, *s;
    int d = 0, i, p = 0;
    for (i = 0; i <= n; i++) {
        if (i < n) {
            if (t[i] == '"' || t[i] == '\'') {
                char g = t[i];
                for (i++; i < n && t[i] != g; i++) if (t[i] == '\\') i++;
                continue;
            }
            if (t[i] == '\\') {
                i++;
                continue;
            }
            if (t[i] == '(' || t[i] == '[') p++;
            if (t[i] == ')' || t[i] == ']') p--;
            if (t[i] != ',' || p > 0) continue;
        }
        s = lire_selecteur(c, t + d, i - d);
        d = i + 1;
        if (!s) {
            if (!indulgent) return 0;
            continue;
        }
        if (dernier) dernier->suivant = s;
        else premier = s;
        dernier = s;
    }
    return premier;
}

static const struct Noeud *element_avant(const struct Noeud *n)
{
    do n = n->precedent; while (n && n->genre != N_ELEMENT);
    return n;
}
static const struct Noeud *element_apres(const struct Noeud *n)
{
    do n = n->suivant; while (n && n->genre != N_ELEMENT);
    return n;
}

static int attribut_va(const struct Test *x, const struct Noeud *n)
{
    const struct Attr *a;
    const unsigned nom = nom_de(x);
    const char *v, *w;
    int nv, i, k, m;
    for (a = n->u.e.attrs; a && a->nom != nom; a = a->suivant) {}
    if (!a) return x->op == '|' && n->parent && nom == empreinte("lang", 4) ? attribut_va(x, n->parent) : 0;
    if (!x->op) return 1;
    w = x->u.attribut->val;
    m = x->u.attribut->n;
    v = a->valeur;
    nv = a->n;
#define EGAL(p, q) ((p) == (q) || (x->sans_casse && minus((unsigned char)(p)) == minus((unsigned char)(q))))
    switch (x->op) {
    case '=': case '|':
        if (nv < m || (x->op == '=' && nv != m)) return 0;
        for (i = 0; i < m; i++) if (!EGAL(v[i], w[i])) return 0;
        return nv == m || v[m] == '-';
    case '^':
        if (!m || nv < m) return 0;
        for (i = 0; i < m; i++) if (!EGAL(v[i], w[i])) return 0;
        return 1;
    case '$':
        if (!m || nv < m) return 0;
        for (i = 0; i < m; i++) if (!EGAL(v[nv - m + i], w[i])) return 0;
        return 1;
    case '*': case '~': {
        const char p = m ? w[0] : 0, g = x->sans_casse && minus((unsigned char)(p | 32)) >= 'a' && minus((unsigned char)(p | 32)) <= 'z' ? (char)(p ^ 32) : p;   /* sa première lettre, dans les deux casses */
        for (i = 0; m && i + m <= nv; i++) {
            if (v[i] != p && v[i] != g) continue;
            if (x->op == '~' && i && !blanc((unsigned char)v[i - 1])) continue;
            for (k = 0; k < m && EGAL(v[i + k], w[k]); k++) {}
            if (k == m && (x->op == '*' || i + m == nv || blanc((unsigned char)v[i + m]))) return 1;
        }
        return 0;
    }
    }
#undef EGAL
    return 0;
}

static int va(const struct Selecteur *s, int k, const struct Noeud *n);

static int un_va(const struct Selecteur *s, const struct Noeud *n)
{
    for (; s; s = s->suivant) if (!s->jamais && va(s, s->nb_c - 1, n)) return 1;
    return 0;
}

static int contient_va(const struct Test *x, const struct Noeud *n)   /* :has() */
{
    const struct Noeud *m = x->op == '+' || x->op == '~' ? element_apres(n) : n->premier;
    for (; m; m = m->suivant) {
        if (m->genre != N_ELEMENT) continue;
        if (un_va(x->u.liste, m)) return 1;
        if (x->op == '+') return 0;
        if (x->op == ' ' && m->premier && contient_va(x, m)) return 1;
    }
    return 0;
}

static int nieme_va(const struct Test *x, const struct Noeud *n)
{
    const struct Noeud *m;
    const int pas = x->u.rang.a, reste = x->u.rang.b;
    int r = 1;
    if (!n->parent) return !pas && reste == 1;
    if (x->nieme == 4) return !element_avant(n) && !element_apres(n);
    if (x->nieme == 5) {
        for (m = n->parent->premier; m; m = m->suivant) if (m != n && m->genre == N_ELEMENT && m->u.e.nom == n->u.e.nom) return 0;
        return 1;
    }
    if (x->nieme < 2 && !pas && reste == 1) return x->nieme ? !element_apres(n) : !element_avant(n);
    if (!x->nieme && n->rang) {
        r = n->rang;
    } else {
        for (m = x->nieme & 1 ? element_apres(n) : element_avant(n); m; m = x->nieme & 1 ? element_apres(m) : element_avant(m))
            if (x->nieme < 2 || m->u.e.nom == n->u.e.nom) r++;
    }
    r -= reste;
    return pas ? r % pas == 0 && r / pas >= 0 : !r;
}

static int test_va(const struct Test *x, const struct Noeud *n)
{
    int i;
    switch (x->genre) {
    case T_TOUT: return 1;
    case T_BALISE: return n->u.e.nom == x->u.nom;
    case T_ID: return n->u.e.id == x->u.nom;
    case T_CLASSE:
        for (i = 0; i < n->nb_classes; i++) if (n->u.e.classes[i] == x->u.nom) return 1;
        return 0;
    case T_ATTR: return attribut_va(x, n);
    case T_NIEME: return nieme_va(x, n);
    case T_RACINE: return n->balise == B_HTML || (n->cadre && n->parent && n->parent->cadre != n->cadre);
    case T_VIDE: return !n->premier;
    case T_NON: return !un_va(x->u.liste, n);
    case T_EST: return un_va(x->u.liste, n);
    case T_A: return contient_va(x, n);
    case T_LIEN: return n->balise == B_A && noeud_attr(n, AT_HREF) != 0;
    case T_COCHE: return noeud_attr(n, AT_CHECKED) != 0 || noeud_attr(n, AT_SELECTED) != 0;
    case T_INACTIF: return noeud_attr(n, AT_DISABLED) != 0;
    case T_ACTIF: return (n->balise == B_INPUT || n->balise == B_BUTTON || n->balise == B_SELECT || n->balise == B_TEXTAREA) && !noeud_attr(n, AT_DISABLED);
    }
    return 0;
}

static int va(const struct Selecteur *s, int k, const struct Noeud *n)
{
    int i;
    const struct Compose *c = composes(s) + k;
    const struct Test *x = tests(s) + c->debut;
    for (i = 0; i < c->nb; i++) if (!test_va(x + i, n)) return 0;
    if (!k) return 1;
    switch (c->combi) {
    case '>': return n->parent && va(s, k - 1, n->parent);
    case '+':
        n = element_avant(n);
        return n && va(s, k - 1, n);
    case '~':
        while ((n = element_avant(n)) != 0) if (va(s, k - 1, n)) return 1;
        return 0;
    }
    while ((n = n->parent) != 0) if (va(s, k - 1, n)) return 1;
    return 0;
}
