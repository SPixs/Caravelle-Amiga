/* echelle.h : une image RVB réduite (ou agrandie) à la taille affichée, au fil des lignes (étape « Images », S21).
 *
 * Chaque pixel d'arrivée est la moyenne des pixels de départ qu'il couvre (au moins un) : une boîte de
 * sl × sh / (dl × dh) pixels. Les lignes de départ arrivent une à une ; une ligne d'arrivée sort dès qu'elle est
 * complète. Aucune allocation : l'appelant fournit les tampons. Tout en entiers. */
#ifndef ECHELLE_H
#define ECHELLE_H

typedef void (*EchelleSortie)(void *ctx, int y, const unsigned char *rvb);

struct Echelle {
    int sl, sh, dl, dh;          /* tailles de départ et d'arrivée */
    long *sommes;                /* dl × 3 */
    unsigned char *ligne;        /* dl × 3 : la dernière ligne sortie */
    short *bornes;               /* 2 × dl : premier pixel de départ de chaque colonne d'arrivée, et le suivant du
                                    dernier (au moins un pixel ; les colonnes se chevauchent à l'agrandissement) */
    int y_dep, y_arr, compte;
    EchelleSortie sortie;
    void *ctx;
};

/* Les tampons : sommes de dl × 3 entiers longs, ligne de dl × 3 octets, bornes de 2 × dl entiers courts. */
void echelle_ouvrir(struct Echelle *e, int sl, int sh, int dl, int dh, long *sommes, unsigned char *ligne,
                    short *bornes, EchelleSortie sortie, void *ctx);
void echelle_ligne(struct Echelle *e, const unsigned char *rvb);   /* une ligne de départ, sl pixels */
#endif
