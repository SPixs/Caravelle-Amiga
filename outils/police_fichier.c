/* police_fichier.c : une police bitmap Amiga lue sur le PC (police_fichier.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "police_fichier.h"

static unsigned long l32(const unsigned char *p)
{
    return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 | (unsigned long)p[2] << 8 | p[3];
}

static unsigned l16(const unsigned char *p)
{
    return (unsigned)p[0] << 8 | p[1];
}

void police_fichier_liberer(struct PoliceFichier *pf)
{
    free(pf->donnees);
    free(pf->position);
    free(pf->chasse);
    free(pf->approche);
    memset(pf, 0, sizeof(*pf));
}

int police_fichier_lire(struct PoliceFichier *pf, const char *chemin)
{
    memset(pf, 0, sizeof(*pf));
    FILE *f = fopen(chemin, "rb");
    if (!f) return -1;
    unsigned char *tout = NULL;
    long n = 0;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0 && (tout = malloc((size_t)n)))
        if (fread(tout, 1, (size_t)n, f) != (size_t)n) n = 0;
    fclose(f);
    long o = 4, premier, dernier, k;
    if (!tout || n < 32 || l32(tout) != 0x3F3) goto echec;
    while (o + 4 <= n && l32(tout + o)) o += 4 + 4 * (long)l32(tout + o);   /* noms de bibliothèques résidentes */
    o += 4;
    if (o + 12 > n) goto echec;
    premier = (long)l32(tout + o + 4);
    dernier = (long)l32(tout + o + 8);
    o += 12 + 4 * (dernier - premier + 1);
    if (o + 8 > n || ((l32(tout + o) & 0x3FFFFFFF) != 0x3E9 && (l32(tout + o) & 0x3FFFFFFF) != 0x3EA)) goto echec;
    long taille = 4 * (long)(l32(tout + o + 4) & 0x3FFFFFFF);
    const unsigned char *d = tout + o + 8;
    if (o + 8 + taille > n || taille < 110) goto echec;
    const unsigned char *tf = d + 58;                    /* la TextFont, après le DiskFontHeader */
    struct PoliceDessin *p = &pf->d;
    p->hauteur = (int)l16(tf + 20);
    p->largeur_fixe = (int)l16(tf + 24);
    p->base = (int)l16(tf + 26);
    p->gras = (int)l16(tf + 28);
    p->premier = tf[32];
    p->dernier = tf[33];
    unsigned long a_bande = l32(tf + 34), a_loc = l32(tf + 40), a_space = l32(tf + 44), a_kern = l32(tf + 48);
    p->modulo = (int)l16(tf + 38);
    int nb = p->dernier - p->premier + 2;
    if (nb < 1 || a_bande >= (unsigned long)taille || a_loc + 4UL * nb > (unsigned long)taille ||
        (a_space && a_space + 2UL * nb > (unsigned long)taille) || (a_kern && a_kern + 2UL * nb > (unsigned long)taille) ||
        a_bande + (unsigned long)p->modulo * p->hauteur > (unsigned long)taille)
        goto echec;
    pf->donnees = malloc((size_t)taille);
    pf->position = malloc(sizeof(unsigned short) * 2 * (size_t)nb);
    if (!pf->donnees || !pf->position) goto echec;
    memcpy(pf->donnees, d, (size_t)taille);
    for (k = 0; k < 2 * nb; k++) pf->position[k] = (unsigned short)l16(d + a_loc + 2 * k);
    if (a_space) {
        if (!(pf->chasse = malloc(sizeof(short) * (size_t)nb))) goto echec;
        for (k = 0; k < nb; k++) pf->chasse[k] = (short)l16(d + a_space + 2 * k);
    }
    if (a_kern) {
        if (!(pf->approche = malloc(sizeof(short) * (size_t)nb))) goto echec;
        for (k = 0; k < nb; k++) pf->approche[k] = (short)l16(d + a_kern + 2 * k);
    }
    p->bande = pf->donnees + a_bande;
    p->position = pf->position;
    p->chasse = pf->chasse;
    p->approche = pf->approche;
    free(tout);
    return 0;
echec:
    free(tout);
    police_fichier_liberer(pf);
    return -1;
}
