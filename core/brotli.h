/* brotli.h : le décompresseur Brotli de Caravelle (RFC 7932, sonde S170), pour les polices WOFF2.
 *
 * La sortie entière est dans la mémoire de l'appelant : elle sert de fenêtre. La mémoire de travail (les tables des codes) est la sienne
 * aussi ; un flux qui en demande plus est refusé. Le dictionnaire du format (122 784 octets, ressources/Brotli.mots) est donné à part :
 * beaucoup de flux s'en passent. */
#ifndef BROTLI_H
#define BROTLI_H

enum {
    BROTLI_OK = 0,
    BROTLI_ABIME = -1,               /* flux incohérent ou tronqué, ou plus long que la sortie */
    BROTLI_DICTIONNAIRE = -2,        /* il emploie le dictionnaire, qui n'a pas été donné */
    BROTLI_MEMOIRE = -3
};
#define BROTLI_MOTS 122784UL
#define BROTLI_TRAVAIL 393216UL

/* Décompresse d[0..n) dans sortie, *taille octets au plus ; rend la longueur dans *taille. mots : le dictionnaire, ou NULL. */
int brotli_lire(const unsigned char *d, unsigned long n, unsigned char *sortie, unsigned long *taille, const unsigned char *mots, void *travail,
                unsigned long n_travail);
#endif
