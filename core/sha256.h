/* sha256.h : SHA-256 (FIPS 180-4), pour fabriquer la graine de 32 octets que demande HTTPS.
 *
 * Écrit pour Caravelle, sans dépendance. Les données peuvent arriver par morceaux de n'importe quelle taille. */
#ifndef SHA256_H
#define SHA256_H

struct Sha256 {
    unsigned long etat[8];
    unsigned long long longueur;   /* octets reçus */
    unsigned char bloc[64];
    unsigned n;                    /* octets en attente dans bloc */
};

void sha256_ouvrir(struct Sha256 *s);
void sha256_ajouter(struct Sha256 *s, const void *donnees, unsigned long n);
void sha256_finir(struct Sha256 *s, unsigned char empreinte[32]);
#endif
