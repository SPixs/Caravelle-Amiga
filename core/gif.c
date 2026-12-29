/* gif.c : le décodeur GIF (gif.h). */
#include "gif.h"

struct Gif {
    unsigned short prefixe[4096];
    unsigned char suffixe[4096];
    unsigned char pile[4097];
    unsigned palette[256];               /* 0xRRVVBB00 ; la couleur transparente déjà remplacée par le fond */
    const unsigned char *o;
    unsigned long n, pos;                /* le premier octet des données de l'image (taille de sous-bloc) */
    int ecran_l, ecran_h, gauche, haut, l, h, entrelace;
    int x, y, rang;                      /* le pixel suivant du cadre ; rang : la rangée dans l'ordre d'arrivée */
    unsigned char *indices;              /* une rangée du cadre, ou le cadre entier s'il est entrelacé */
    unsigned char *courant;              /* la rangée en cours, dans indices */
    unsigned char *rvb;                  /* une rangée de l'écran */
    unsigned char fond[3];
    JpegLigne ligne;
    LigneIndices lignes_indices;         /* NULL : tout sort en RVB */
    void *ctx;
    int y_sorti;                         /* les rangées de l'écran déjà envoyées */
};

static unsigned long arrondi(unsigned long n) { return (n + 7) & ~7UL; }
static int le16(const unsigned char *p) { return p[0] | (p[1] << 8); }

int gif_signature(const unsigned char *o, unsigned long n)
{
    return n >= 6 && o[0] == 'G' && o[1] == 'I' && o[2] == 'F' && o[3] == '8' && (o[4] == '7' || o[4] == '9') &&
           o[5] == 'a';
}

/* Saute des sous-blocs ; rend la position qui suit le bloc de fin, ou 0 si le fichier finit avant. */
static unsigned long sauter(const unsigned char *o, unsigned long n, unsigned long pos)
{
    while (pos < n) {
        unsigned long k = o[pos];
        if (!k) return pos + 1;
        pos += k + 1;
    }
    return 0;
}

/* Jusqu'au descripteur de la première image : rend sa position (0 s'il manque), la palette globale, la couleur
   transparente (-1 sans). */
static unsigned long chercher(const unsigned char *o, unsigned long n, int *transparente)
{
    if (!gif_signature(o, n) || n < 13) return 0;
    unsigned long pos = 13;
    if (o[10] & 0x80) pos += 3UL << ((o[10] & 7) + 1);
    *transparente = -1;
    while (pos < n) {
        if (o[pos] == 0x2C) return pos + 10 <= n ? pos : 0;
        if (o[pos] != 0x21 || pos + 2 > n) return 0;
        if (o[pos + 1] == 0xF9 && pos + 7 < n && o[pos + 2] >= 4) {   /* contrôle graphique */
            *transparente = (o[pos + 3] & 1) ? o[pos + 6] : -1;
        }
        pos = sauter(o, n, pos + 2);
        if (!pos) return 0;
    }
    return 0;
}

int gif_info(const unsigned char *o, unsigned long n, struct GifInfo *info)
{
    int t;
    unsigned long d = chercher(o, n, &t);
    if (!d) return JPEG_ABIME;
    int el = le16(o + 6), eh = le16(o + 8), l = le16(o + d + 5), h = le16(o + d + 7);
    if (!el || !eh) {                                     /* écran logique nul : celui du cadre */
        el = le16(o + d + 1) + l;
        eh = le16(o + d + 3) + h;
    }
    if (el <= 0 || eh <= 0 || l <= 0 || h <= 0) return JPEG_ABIME;
    if (el > GIF_LARGEUR_MAX || l > GIF_LARGEUR_MAX) return JPEG_NON_PRIS;
    info->largeur = el;
    info->hauteur = eh;
    info->entrelace = (o[d + 9] & 0x40) != 0;
    unsigned long cadre = info->entrelace ? (unsigned long)l * (unsigned long)h : (unsigned long)l;
    if (info->entrelace && cadre > GIF_ENTRELACE_MAX) return JPEG_NON_PRIS;
    info->travail = arrondi(sizeof(struct Gif)) + arrondi(cadre) + arrondi((unsigned long)el * 3);
    return JPEG_OK;
}

/* Une rangée de l'écran : les nb premiers pixels d'une rangée du cadre (rangee_cadre, ou NULL), le fond ailleurs.
   Les valeurs de la structure sont copiées en variables locales (sonde S22). */
static int sortir(struct Gif *e, int y, const unsigned char *rangee_cadre, int nb)
{
    const int largeur = e->ecran_l, debut = rangee_cadre && e->gauche < largeur ? e->gauche : largeur;
    const unsigned char f0 = e->fond[0], f1 = e->fond[1], f2 = e->fond[2];
    const unsigned *const pal = e->palette;
    unsigned char *const rvb = e->rvb, *d = rvb;
    int x, fin;
    if (e->lignes_indices && rangee_cadre && !e->gauche && nb >= largeur) return e->lignes_indices(e->ctx, y, rangee_cadre, pal, largeur);
    if (debut >= largeur) nb = 0;                         /* pas de cadre dans cette rangée */
    else if (nb > largeur - debut) nb = largeur - debut;
    fin = debut + nb;
    for (x = 0; x < debut; x++, d += 3) {
        d[0] = f0;
        d[1] = f1;
        d[2] = f2;
    }
    for (x = 0; x < nb; x++, d += 3) {
        const unsigned c = pal[rangee_cadre[x]];
        d[0] = (unsigned char)(c >> 24);
        d[1] = (unsigned char)(c >> 16);
        d[2] = (unsigned char)(c >> 8);
    }
    for (x = fin; x < largeur; x++, d += 3) {
        d[0] = f0;
        d[1] = f1;
        d[2] = f2;
    }
    return e->ligne(e->ctx, y, rvb, largeur);
}

/* Les rangées de l'écran jusqu'à y (exclu), sans cadre. */
static int sortir_fond(struct Gif *e, int y)
{
    if (y > e->ecran_h) y = e->ecran_h;
    while (e->y_sorti < y)
        if (sortir(e, e->y_sorti++, 0, 0)) return 1;
    return 0;
}

/* La rangée du cadre d'indice (dans l'ordre d'arrivée) rang : sa place dans l'image entrelacée. */
static int place_entrelacee(int rang, int h)
{
    int n1 = (h + 7) / 8, n2 = (h + 3) / 8, n3 = (h + 1) / 4;
    if (rang < n1) return rang * 8;
    rang -= n1;
    if (rang < n2) return 4 + rang * 8;
    rang -= n2;
    if (rang < n3) return 2 + rang * 4;
    rang -= n3;
    return 1 + rang * 2;
}

/* Le rang d'arrivée de la rangée yc d'un cadre entrelacé de h rangées (l'inverse de place_entrelacee). */
static int rang_entrelace(int yc, int h)
{
    int n1 = (h + 7) / 8, n2 = (h + 3) / 8, n3 = (h + 1) / 4;
    if (yc % 8 == 0) return yc / 8;
    if (yc % 8 == 4) return n1 + yc / 8;
    if (yc % 4 == 2) return n1 + n2 + yc / 4;
    return n1 + n2 + n3 + yc / 2;
}

/* La rangée du cadre en cours est complète : l'envoie (sans entrelacement), puis désigne la suivante. Rend 1 quand
   le cadre est complet ou que le receveur demande l'arrêt (e->rang < 0). La place d'une rangée entrelacée est
   calculée ici, une fois par rangée (sonde S22 : à chaque pixel, elle coûtait l'essentiel du décodage). */
static int rangee_finie(struct Gif *e)
{
    e->x = 0;
    if (!e->entrelace) {
        int ye = e->haut + e->rang;
        if (sortir_fond(e, ye)) {
            e->rang = -1;
            return 1;
        }
        if (ye < e->ecran_h) {
            if (sortir(e, ye, e->indices, e->l)) {
                e->rang = -1;
                return 1;
            }
            e->y_sorti = ye + 1;
        }
    }
    if (++e->rang >= e->h) return 1;
    e->courant = e->entrelace ? e->indices + (unsigned long)place_entrelacee(e->rang, e->h) * e->l : e->indices;
    return 0;
}

/* Le décodage LZW ; rend 1 si le cadre est complet, 0 si les données manquent ou sont fausses. Les bits et la
   rangée en cours sont tenus dans des variables locales (sonde S22). */
static int lzw(struct Gif *e, int min)
{
    int effacement = 1 << min, fin = effacement + 1, taille = min + 1, prochain = fin + 1, precedent = -1;
    int complet = 0, nb = 0, reste = e->l - e->x;
    unsigned long bits = 0, bloc = 0;                     /* bloc : octets restants du sous-bloc en cours */
    unsigned char premier = 0, *d = e->courant + e->x, *pile = e->pile;
    const unsigned char *p = e->o + e->pos, *const fin_fichier = e->o + e->n;
    for (;;) {
        while (nb < taille) {                             /* un octet, à travers les sous-blocs */
            if (!bloc) {
                if (p >= fin_fichier || !*p) goto fini;
                bloc = *p++;
            }
            if (p >= fin_fichier) goto fini;
            bits |= (unsigned long)*p++ << nb;
            nb += 8;
            bloc--;
        }
        int c = (int)(bits & ((1UL << taille) - 1));
        bits >>= taille;
        nb -= taille;
        if (c == fin) goto fini;
        if (c == effacement) {
            taille = min + 1;
            prochain = fin + 1;
            precedent = -1;
            continue;
        }
        int sommet = 0, k = c;
        if (precedent < 0) {
            if (c >= effacement) goto fini;
        } else if (c > prochain || (c == prochain && prochain >= 4096)) {
            goto fini;
        }
        if (c == prochain) {                              /* le cas KwKwK : la chaîne précédente et sa 1re lettre */
            pile[sommet++] = premier;
            k = precedent;
        }
        while (k >= effacement) {
            pile[sommet++] = e->suffixe[k];
            k = e->prefixe[k];
        }
        pile[sommet++] = (unsigned char)k;
        premier = (unsigned char)k;
        if (precedent >= 0 && prochain < 4096) {
            e->prefixe[prochain] = (unsigned short)precedent;
            e->suffixe[prochain] = premier;
            prochain++;
            if (prochain == (1 << taille) && taille < 12) taille++;
        }
        precedent = c;
        while (sommet) {                                  /* la chaîne, à l'endroit, jusqu'à la fin de la rangée */
            int k = sommet < reste ? sommet : reste;
            reste -= k;
            while (k--) *d++ = pile[--sommet];
            if (!reste) {
                if (rangee_finie(e)) return e->rang >= 0;
                d = e->courant;
                reste = e->l;
            }
        }
    }
fini:
    e->x = e->l - reste;
    return complet;
}

int gif_decoder(const unsigned char *o, unsigned long n, const unsigned char *fond, void *travail,
                unsigned long taille, JpegLigne ligne, void *ctx)
{
    return gif_decoder_indices(o, n, fond, travail, taille, ligne, 0, ctx);
}

int gif_decoder_indices(const unsigned char *o, unsigned long n, const unsigned char *fond, void *travail,
                        unsigned long taille, JpegLigne ligne, LigneIndices indices, void *ctx)
{
    struct GifInfo info;
    int r = gif_info(o, n, &info), i, t;
    if (r != JPEG_OK) return r;
    if (info.travail > taille) return JPEG_TRAVAIL;
    unsigned char *z = (unsigned char *)travail;
    struct Gif *e = (struct Gif *)z;
    z += arrondi(sizeof(struct Gif));
    unsigned long d = chercher(o, n, &t);
    e->o = o;
    e->n = n;
    e->fond[0] = fond[0];
    e->fond[1] = fond[1];
    e->fond[2] = fond[2];
    e->ligne = ligne;
    e->lignes_indices = indices;
    e->ctx = ctx;
    e->ecran_l = info.largeur;
    e->ecran_h = info.hauteur;
    e->gauche = le16(o + d + 1);
    e->haut = le16(o + d + 3);
    e->l = le16(o + d + 5);
    e->h = le16(o + d + 7);
    e->entrelace = info.entrelace;
    e->indices = z;
    z += arrondi(e->entrelace ? (unsigned long)e->l * e->h : (unsigned long)e->l);
    e->rvb = z;
    /* la palette : locale, sinon globale, sinon des gris ; au-delà de sa taille, du noir */
    const unsigned char *pal = 0;
    int nb = 0;
    unsigned long pos = d + 10;
    if (o[d + 9] & 0x80) {
        nb = 2 << (o[d + 9] & 7);
        pal = o + pos;
        pos += 3UL * nb;
    } else if (o[10] & 0x80) {
        nb = 2 << (o[10] & 7);
        pal = o + 13;
    }
    for (i = 0; i < 256; i++) {
        int k;
        e->palette[i] = 0;
        for (k = 0; k < 3; k++) e->palette[i] |= (unsigned)(!pal ? i : i < nb && pal + 3 * i + k < o + n ? pal[3 * i + k] : 0) << (24 - 8 * k);
    }
    if (t >= 0) e->palette[t] = (unsigned)fond[0] << 24 | (unsigned)fond[1] << 16 | (unsigned)fond[2] << 8;
    e->x = e->y = e->rang = 0;
    e->courant = e->indices;
    e->y_sorti = 0;
    int complet = 0;
    if (pos < n && o[pos] >= 1 && o[pos] <= 11) {
        e->pos = pos + 1;
        complet = lzw(e, o[pos]);
    }
    if (e->rang < 0) return JPEG_ARRETE;
    if (e->entrelace) {                                   /* les rangées pas encore arrivées restent au fond */
        int y;
        for (y = 0; y < e->ecran_h; y++) {
            int yc = y - e->haut, r = yc >= 0 && yc < e->h ? rang_entrelace(yc, e->h) : e->h;
            int nb = r < e->rang ? e->l : r == e->rang && !complet ? e->x : 0;
            if (sortir(e, y, nb ? e->indices + (unsigned long)yc * e->l : 0, nb)) return JPEG_ARRETE;
        }
    } else {
        if (!complet && e->x) {                           /* la rangée commencée */
            int ye = e->haut + e->rang;
            if (sortir_fond(e, ye)) return JPEG_ARRETE;
            if (ye < e->ecran_h) {
                if (sortir(e, ye, e->indices, e->x)) return JPEG_ARRETE;
                e->y_sorti = ye + 1;
            }
        }
        if (sortir_fond(e, e->ecran_h)) return JPEG_ARRETE;
    }
    return complet ? JPEG_OK : JPEG_ABIME;
}
