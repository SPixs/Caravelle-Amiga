/* inflate.h : le décompresseur zlib de Caravelle, pour les PNG (étape « Images », sonde S22).
 *
 * Blocs stockés, Huffman fixe et dynamique (RFC 1950 et 1951). Les codes de 9 bits au plus sont lus d'un coup dans
 * une table ; les plus longs, rares, bit par bit. Les octets sortent par la fenêtre circulaire de la taille que
 * l'en-tête zlib annonce (32 Kio au plus), donnée par l'appelant : aucune allocation. L'entrée peut venir par
 * morceaux (les blocs IDAT d'un PNG sont séparés dans le fichier). La somme Adler-32 n'est pas vérifiée. */
#ifndef INFLATE_H
#define INFLATE_H

enum {
    INFLATE_OK = 0,
    INFLATE_ABIME = -1,          /* flux incohérent ou tronqué */
    INFLATE_ARRETE = -4          /* le receveur a demandé l'arrêt */
};

/* Le morceau d'entrée suivant ; rend 0 quand il n'y en a plus. */
typedef int (*InflateSuite)(void *ctx, const unsigned char **debut, const unsigned char **fin);
/* Des octets décompressés, dans l'ordre ; rend non zéro pour arrêter. */
typedef int (*InflateSortie)(void *ctx, const unsigned char *octets, unsigned long n);

struct InflateHuffman {
    unsigned short rapide[512];  /* les 9 prochains bits -> (symbole << 4) | longueur ; 0 : code plus long */
    unsigned short premier[16];  /* le premier code canonique de chaque longueur */
    unsigned short debut[16];    /* l'indice, dans symboles, du premier symbole de chaque longueur */
    unsigned short nombre[16];   /* le nombre de codes de chaque longueur */
    unsigned short symboles[320];
};

struct Inflate {
    const unsigned char *p, *fin;
    unsigned long bits;          /* les bits lus d'avance, le prochain en poids faible */
    int nb_bits;
    int exces;                   /* bits nuls ajoutés après la fin de l'entrée */
    InflateSuite suite;
    void *ctx_entree;
    unsigned char *fenetre;
    unsigned long masque, pos;
    unsigned long deja;          /* les octets déjà passés au receveur (fenêtres pleines) */
    InflateSortie sortie;
    void *ctx_sortie;
    struct InflateHuffman lit, dist;
};

/* La taille de la fenêtre annoncée par les deux octets d'en-tête zlib ; 0 si l'en-tête n'est pas valable. */
unsigned long inflate_fenetre(const unsigned char *entete);
/* Décompresse un flux zlib dont l'entrée commence en [debut, fin), suivie des morceaux que donne suite (qui peut
   être NULL) ; fenetre doit avoir inflate_fenetre() octets au moins. */
int inflate_zlib(struct Inflate *z, const unsigned char *debut, const unsigned char *fin, InflateSuite suite,
                 void *ctx_entree, unsigned char *fenetre, unsigned long taille, InflateSortie sortie,
                 void *ctx_sortie);
#endif
