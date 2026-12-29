/* image.c : décode une image avec le cœur de Caravelle, sur le PC (étape « Images », sonde S19).
 *
 *   image [--echelle 1|2|4|8] [--fond R,V,B] [--trame PALETTE_S2] FICHIER SORTIE
 *   image --palette LISTE --taille LxH FICHIER SORTIE
 *
 * Écrit l'image décodée en PPM (P6) ; avec --trame, tramée vers la palette relevée par la sonde S2 (les couleurs
 * présentes, plus les stylos libres sauf un, placés par palette_combler) et écrite en PGM (P5) : l'indice de la
 * couleur de chaque pixel dans cette palette (sonde S20). Code de retour : 0, ou le code d'erreur en valeur
 * absolue.
 * La seconde forme (sonde S21) fait ce que fait Caravelle pour une image de la page : décodage à la bonne échelle,
 * réduction à L × H, tramage vers la palette LISTE (écrite par Caravelle, SORTIE=…, une ligne « stylo r v b » par
 * couleur dans l'ordre, et « fond r v b » pour la couleur de la page) ; écrit l'image en PPM avec les couleurs de
 * ces stylos.
 * FICHIER est un JPEG, un PNG ou un GIF (sonde S22) ; --echelle ne vaut que pour le JPEG, --fond (la couleur sous
 * les pixels transparents, 187,204,221 par défaut) pour le PNG et le GIF. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "jpeg.h"
#include "gif.h"
#include "png.h"
#include "trame.h"
#include "image.h"

static unsigned char fond[3] = {187, 204, 221};

struct Sortie {
    FILE *f;
    struct Trame *trame;
    unsigned char *stylos;
};

static int ligne(void *ctx, int y, const unsigned char *rvb, int largeur)
{
    (void)y;
    struct Sortie *s = (struct Sortie *)ctx;
    if (s->trame) {
        static unsigned voies[16384];
        int x;
        for (x = 0; x < largeur; x++) voies[x] = VOIES(rvb[3 * x], rvb[3 * x + 1], rvb[3 * x + 2]);
        trame_ligne(s->trame, voies, s->stylos);
        return fwrite(s->stylos, 1, (size_t)largeur, s->f) != (size_t)largeur;
    }
    return fwrite(rvb, 3, (size_t)largeur, s->f) != (size_t)largeur;
}

static struct Palette palette;

/* La palette de la sonde S2 : « palette=RRVVBB… » et « stylos_libres=N : a b c… ». */
static int lire_palette(const char *nom)
{
    static char ligne_[4096];
    char hexa[1600] = "";
    int libres[16], nl = 0, i;
    FILE *f = fopen(nom, "r");
    if (!f) return 0;
    while (fgets(ligne_, sizeof(ligne_), f)) {
        if (!strncmp(ligne_, "palette=", 8)) sscanf(ligne_ + 8, "%1599s", hexa);
        if (!strncmp(ligne_, "stylos_libres=", 14)) {
            char *p = strchr(ligne_, ':');
            int v, n;
            while (p && nl < 16 && sscanf(p + 1, "%d%n", &v, &n) == 1) {
                libres[nl++] = v;
                p += n;
            }
        }
    }
    fclose(f);
    if (strlen(hexa) != 256 * 6) return 0;
    palette_ouvrir(&palette);
    for (i = 0; i < 256; i++) {
        int k, libre = 0;
        unsigned r, v, b;
        for (k = 0; k < nl; k++) libre |= libres[k] == i;
        if (libre) continue;
        sscanf(hexa + 6 * i, "%2x%2x%2x", &r, &v, &b);
        palette_ajouter(&palette, palette.nb, (int)r, (int)v, (int)b);
    }
    unsigned char ajout[8][3];
    int n = palette_combler(&palette, nl - 1, ajout);     /* un stylo libre va à la couleur des titres (S17) */
    for (i = 0; i < n; i++) palette_ajouter(&palette, palette.nb, ajout[i][0], ajout[i][1], ajout[i][2]);
    return 1;
}

/* La palette écrite par Caravelle : « stylo r v b » par ligne, et « fond r v b ». */
static int lire_liste(const char *nom)
{
    FILE *f = fopen(nom, "r");
    char l[128];
    int st, r, v, b;
    if (!f) return 0;
    palette_ouvrir(&palette);
    while (fgets(l, sizeof(l), f)) {
        if (sscanf(l, "fond %d %d %d", &r, &v, &b) == 3) {
            fond[0] = (unsigned char)r;
            fond[1] = (unsigned char)v;
            fond[2] = (unsigned char)b;
        } else if (sscanf(l, "%d %d %d %d", &st, &r, &v, &b) == 4) {
            palette_ajouter(&palette, st, r, v, b);
        }
    }
    fclose(f);
    return palette.nb > 0;
}

static int comme_caravelle(int argc, char **argv)
{
    int l = 0, h = 0, i;
    const char *liste = 0, *taille = 0;
    for (i = 1; i + 1 < argc - 2; i += 2) {
        if (!strcmp(argv[i], "--palette")) liste = argv[i + 1];
        else if (!strcmp(argv[i], "--taille")) taille = argv[i + 1];
    }
    if (!liste || !taille || sscanf(taille, "%dx%d", &l, &h) != 2 || !lire_liste(liste)) return 2;
    FILE *f = fopen(argv[argc - 2], "rb");
    if (!f) return 2;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *d = malloc((size_t)n);
    if (!d || fread(d, 1, (size_t)n, f) != (size_t)n) return 2;
    fclose(f);
    int erreur = 0;
    unsigned long t = image_travail(d, (unsigned long)n, l, h, &erreur);
    if (!t) return -erreur;
    void *travail = malloc(t);
    unsigned char *stylos = malloc((size_t)l * h);
    int r = image_preparer(d, (unsigned long)n, l, h, &palette, travail, t, stylos, l, fond);
    FILE *o = fopen(argv[argc - 1], "wb");
    fprintf(o, "P6\n%d %d\n255\n", l, h);
    for (i = 0; i < l * h; i++) {
        int k;
        for (k = 0; k < palette.nb && palette.stylo[k] != stylos[i]; k++) {}
        unsigned char c[3] = {0, 0, 0};
        if (k < palette.nb) c[0] = palette.rvb[k][0], c[1] = palette.rvb[k][1], c[2] = palette.rvb[k][2];
        fwrite(c, 1, 3, o);
    }
    fclose(o);
    free(travail);
    free(stylos);
    free(d);
    return r ? -r : 0;
}

int main(int argc, char **argv)
{
    if (argc > 5 && !strcmp(argv[1], "--palette")) return comme_caravelle(argc, argv);
    int echelle = 1, i = 1;
    const char *trame = 0;
    for (;;) {
        if (argc - i > 2 && !strcmp(argv[i], "--echelle")) echelle = atoi(argv[i + 1]);
        else if (argc - i > 2 && !strcmp(argv[i], "--trame")) trame = argv[i + 1];
        else if (argc - i > 2 && !strcmp(argv[i], "--fond")) {
            int r, v, b;
            if (sscanf(argv[i + 1], "%d,%d,%d", &r, &v, &b) != 3) return 2;
            fond[0] = (unsigned char)r;
            fond[1] = (unsigned char)v;
            fond[2] = (unsigned char)b;
        }
        else break;
        i += 2;
    }
    if (trame && !lire_palette(trame)) {
        fprintf(stderr, "palette illisible : %s\n", trame);
        return 2;
    }
    if (argc - i != 2) {
        fprintf(stderr, "usage : image [--echelle 1|2|4|8] [--fond R,V,B] [--trame PALETTE_S2] FICHIER SORTIE\n");
        return 2;
    }
    FILE *f = fopen(argv[i], "rb");
    if (!f) return 2;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *d = malloc((size_t)n + 1);
    if (!d || fread(d, 1, (size_t)n, f) != (size_t)n) return 2;
    fclose(f);
    int format = image_format(d, (unsigned long)n), r;
    struct JpegInfo info;
    if (format == IMAGE_PNG || format == IMAGE_GIF) {        /* sans échelle : la taille et le travail */
        struct PngInfo pi;
        struct GifInfo gi;
        r = format == IMAGE_PNG ? png_info(d, (unsigned long)n, &pi) : gif_info(d, (unsigned long)n, &gi);
        info.largeur = format == IMAGE_PNG ? pi.largeur : gi.largeur;
        info.hauteur = format == IMAGE_PNG ? pi.hauteur : gi.hauteur;
        info.travail = format == IMAGE_PNG ? pi.travail : gi.travail;
        info.composantes = 3;
        echelle = 1;
    } else {
        r = jpeg_info(d, (unsigned long)n, echelle, &info);
    }
    if (r) {
        fprintf(stderr, "info : %d\n", r);
        return -r;
    }
    void *travail = malloc(info.travail);
    struct Sortie s = {fopen(argv[i + 1], "wb"), 0, 0};
    if (!s.f || !travail) return 2;
    int ow = (info.largeur + echelle - 1) / echelle, oh = (info.hauteur + echelle - 1) / echelle;
    struct Trame t;
    unsigned *erreurs = 0;
    if (trame) {
        erreurs = malloc(sizeof(*erreurs) * (size_t)ow);
        s.stylos = malloc((size_t)ow);
        trame_ouvrir(&t, &palette, ow, erreurs);
        s.trame = &t;
    }
    fprintf(s.f, "%s\n%d %d\n255\n", trame ? "P5" : "P6", ow, oh);
    if (format == IMAGE_PNG) r = png_decoder(d, (unsigned long)n, fond, travail, info.travail, ligne, &s);
    else if (format == IMAGE_GIF) r = gif_decoder(d, (unsigned long)n, fond, travail, info.travail, ligne, &s);
    else r = jpeg_decoder(d, (unsigned long)n, echelle, travail, info.travail, ligne, &s);
    fclose(s.f);
    if (r) fprintf(stderr, "décodage : %d\n", r);
    fprintf(stderr, "%d x %d, %d composantes, travail %lu octets\n", info.largeur, info.hauteur, info.composantes,
            info.travail);
    free(travail);
    free(d);
    free(erreurs);
    free(s.stylos);
    return r ? -r : 0;
}
