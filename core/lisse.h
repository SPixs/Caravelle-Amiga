/* lisse.h : les lettres lissées de la page (RF85, sonde S159), pour Rivage Horizon et pour les essais sur le PC.
 *
 * Douze polices (trois familles, maigre, gras, italique, gras italique), chargées au premier besoin par l'appelant. Une « sorte »
 * est une famille à une taille (en dixièmes de pixel) et à un interlettrage : son numéro, de 1 à LISSE_SORTES - 1, voyage avec le
 * style du texte (MEP_POLICE) et reste valable jusqu'à lisse_vider. Les avances sont en 64es de pixel, comme chez Chrome ; les
 * dessins, gardés à quatre positions dans le pixel. Même code et mêmes nombres sur l'Amiga et sur le PC. */
#ifndef LISSE_H
#define LISSE_H
#include "reserve.h"
#include "truetype.h"

#define LISSE_FACES 48               /* famille × 4 + STYLE_GRAS (1) + STYLE_ITALIQUE (2) */
#define LISSE_WEB 4                  /* S160 : la première des huit familles qu'une page apporte (@font-face) */
#define LISSE_WEBS 8
#define LISSE_SORTES 128
enum { LISSE_SANS, LISSE_SERIF, LISSE_MONO, LISSE_FIXE };   /* S160 : LISSE_FIXE : « monospace », sans autre nom */

/* RF86 : les signes hors du Latin-1 que ces polices dessinent, dans des codes qui n'y sont jamais écrits. */
enum {
    SIGNE_TIRET = 0x0E, SIGNE_CADRATIN, SIGNE_APOS_G, SIGNE_APOS, SIGNE_GUIL_G, SIGNE_GUIL_D, SIGNE_PUCE, SIGNE_OE_MAJ, SIGNE_OE,
    SIGNE_SUSPENSION, SIGNE_MARQUE, SIGNE_VIRGULE_B, SIGNE_GUIL_B, SIGNE_CHEVRON_G, SIGNE_CHEVRON_D, SIGNE_MOINS, SIGNE_FIN,
    SIGNE_EURO = 0x80
};
/* S160 : les autres caractères de ces polices (latin étendu, grec, cyrillique, flèches, signes) prennent, dans la page qui les emploie, un des
   codes que rien n'écrit ; ils sont dessinés par douze polices de plus, lues à ce moment-là (face LISSE_ETENDUE + face). */
#define LISSE_ETENDUE 100
/* Le code de page d'un point Unicode hors du Latin-1, 0 sans ; et l'inverse (un code Latin-1 est son propre point). */
int lisse_code(unsigned long point);
unsigned long lisse_point(unsigned char code);

struct LisseGlyphe {
    short x, y;                      /* le coin de son dessin, depuis l'origine sur la ligne de base */
    unsigned char l, h;              /* 0 : vide */
    unsigned char fait;              /* sa boîte est connue */
    unsigned char *parts[4];         /* les parts couvertes, décalées de 0, 1/4, 1/2 et 3/4 de pixel ; NULL : pas encore */
};

struct LisseSorte {
    short px10, espacement;          /* la taille, en dixièmes de pixel ; l'interlettrage en 64es de pixel */
    short px64;                      /* S160 : la taille exacte, en 64es (tronquée comme FreeType chez Chrome) */
    unsigned char famille;
    unsigned char montee, descente, normale;   /* pixels au-dessus et au-dessous de la ligne de base ; line-height: normal */
    long *fines[4];                  /* S160 : les avances en 4 096es de pixel ; NULL ou négative : pas encore */
    short *avances[4];               /* par gras et italique, puis par code (sans l'interlettrage) ; NULL ou négative : pas encore */
    struct LisseGlyphe *glyphes[4];
};

struct Lisse {
    struct Tt tt[LISSE_FACES];
    unsigned char etat[LISSE_FACES]; /* 0 : à charger, 1 : prête, 2 : absente (la face maigre de sa famille, ou la première) */
    unsigned char crene[LISSE_FACES][32];   /* un bit par code qui a des paires à crénage à sa droite */
    unsigned short numeros[LISSE_FACES][256];   /* le glyphe de chaque code */
    short **rangs[LISSE_FACES];      /* par code de gauche puis glyphe de droite : le crénage, en unités de la police ; NULL : pas encore */
    struct LisseSorte sortes[LISSE_SORTES];
    int nb;                          /* sortes prises ; la 0 n'existe pas */
    int webs;                        /* des polices de la page sont ouvertes */
    unsigned short signes[256];      /* le point Unicode qu'un code vaut dans cette page, 0 sans */
    int nb_signes;
    unsigned char *figees[LISSE_WEBS * 4];   /* les polices variables de la page, à leur graisse ; NULL : lue dans ses octets d'origine */
    unsigned long figees_n[LISSE_WEBS * 4];
    struct Tt tt_x[LISSE_WEB * 4];   /* leurs polices */
    unsigned char etat_x[LISSE_WEB * 4];
    int derniere;                    /* la dernière rendue par lisse_sorte ; 0 sans */
    unsigned long octets;            /* mémoire des avances et des dessins */
    /* Les octets d'une face (gardés par l'appelant tant que ce Lisse vit), ou NULL. */
    const unsigned char *(*charger)(void *ctx, int face, unsigned long *n);
    Allouer allouer;
    Liberer liberer;
    void *ctx;
};

/* Rend 0 si la face maigre sans empattements manque : pas de lettres lissées. */
int lisse_ouvrir(struct Lisse *l, const unsigned char *(*charger)(void *, int, unsigned long *), Allouer allouer,
                 Liberer liberer, void *ctx);
/* Charge cette face d'avance ; rend 0 si rien n'était à faire. */
int lisse_avancer(struct Lisse *l, int face);
/* S160 : la police d'une page, pour la famille LISSE_WEB + rang et ce style ; ses octets doivent durer jusqu'à lisse_web_oublier. Rend 0
   si elle n'est pas lisible ou n'a pas les lettres. */
int lisse_web(struct Lisse *l, int rang, int style, const unsigned char *d, unsigned long n, int poids, int corps);   /* poids, corps : la graisse et la taille optique où figer une police variable (S182) */
/* La largeur du chiffre 0 de cette police de page, en dix-millièmes de cadratin : ce que vaut « ch » ; 0 si elle n'est pas là. */
int lisse_zero(const struct Lisse *l, int rang, int style);
/* Le code, pour cette page, d'un point que lisse_code ne connaît pas ; 0 si les polices ne l'ont pas, ou si elle en emploie déjà trop. */
int lisse_signe(struct Lisse *l, unsigned long point);
void lisse_web_oublier(struct Lisse *l, int signes);   /* la page change ; oublie aussi les sortes s'il y en avait ; signes : et les signes rares (lisse_signe) */
/* Oublie sortes et dessins ; aucune page ne doit plus s'en servir. */
void lisse_vider(struct Lisse *l);
/* Le numéro de la sorte voulue, faite au besoin ; table pleine : la plus proche de la même famille. */
int lisse_sorte(struct Lisse *l, int px10, int famille, int espacement);
int lisse_sorte_fine(struct Lisse *l, int px64, int famille, int espacement);   /* S160 : la taille en 64es de pixel */
/* L'avance du code c après avant (0 : rien, ou un blanc) : crénage et interlettrage compris, en 64es de pixel. */
long lisse_avance(struct Lisse *l, int sorte, int style, unsigned char avant, unsigned char c);
/* La même, sans appel dans le cas courant : avances déjà lues, et aucune paire à crénage après avant. */
static inline long lisse_avance_vite(struct Lisse *l, int sorte, int style, unsigned char avant, unsigned char c)
{
    const struct LisseSorte *r = &l->sortes[sorte];
    int k = style & 3, f = r->famille * 4 + k;
    if (!r->avances[k] || r->avances[k][c] < 0 || l->etat[f] != 1 || (avant && (l->crene[f][avant >> 3] & (1 << (avant & 7)))))
        return lisse_avance(l, sorte, style, avant, c);
    return (long)r->avances[k][c] + r->espacement;
}
/* La largeur d'un texte qui suit le code avant (0 : rien, ou un blanc), en 64es de pixel. */
long lisse_largeur(struct Lisse *l, int sorte, int style, unsigned char avant, const char *t, int n);
/* S160 : les mêmes en 4 096es de pixel, pour le moteur d'Horizon : Chrome ajoute les avances d'une suite de texte sans les arrondir, et
   n'arrondit que sa largeur. */
#define LISSE_FIN 6                  /* de 64 à 4 096 */
long lisse_avance_fine(struct Lisse *l, int sorte, int style, unsigned char avant, unsigned char c);
long lisse_largeur_fine(struct Lisse *l, int sorte, int style, unsigned char avant, const char *t, int n);
/* Rien ne change-t-il entre avant et c : pas de crénage ? */
static inline int lisse_libre(const struct Lisse *l, int face, unsigned char avant, unsigned char c)
{
    const short *rang;
    if (l->nb_signes && (l->signes[avant] || l->signes[c])) return 0;
    if (!(l->crene[face][avant >> 3] & (1 << (avant & 7)))) return 1;
    return l->rangs[face] && (rang = l->rangs[face][avant]) != 0 && !rang[l->numeros[face][c]];
}
/* Le dessin du code c, à quart de pixel vers la droite (0 à 3) ; NULL s'il est vide. */
const struct LisseGlyphe *lisse_glyphe(struct Lisse *l, int sorte, int style, unsigned char c, int quart);
#endif
