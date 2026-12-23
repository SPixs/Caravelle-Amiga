/* trame.h : des pixels RVB aux stylos de l'écran (étape « Images », sonde S20).
 *
 * La palette est celle dont Caravelle dispose : les couleurs présentes sur l'écran du bureau, plus quelques
 * stylos libres obtenus aux couleurs les plus mal servies (palette_combler). La couleur la plus proche (distance
 * pondérée 2·ΔR² + 4·ΔV² + 3·ΔB²) de chaque couleur sur 15 bits est rangée dans une table de 32 Kio, remplie au
 * fil des besoins. Le tramage est une diffusion d'erreur « Sierra Lite », ligne par ligne : la sonde S20 l'a
 * trouvée nettement meilleure que les trames ordonnées sur la palette du bureau, et un peu meilleure que
 * Floyd-Steinberg, pour moins de calcul. Tout en entiers : le PC rend les mêmes stylos que l'Amiga. */
#ifndef TRAME_H
#define TRAME_H

#define PALETTE_MAX 256

struct Palette {
    int nb;
    unsigned char rvb[PALETTE_MAX][3];
    unsigned char stylo[PALETTE_MAX];     /* le stylo de l'écran de chaque couleur */
    unsigned char table[32768];           /* couleur sur 15 bits -> indice dans rvb */
    unsigned char connue[4096];           /* un bit par entrée de la table : déjà calculée */
    /* Les candidats de chacun des 512 cubes de 32 × 32 × 32 : les seules couleurs qui peuvent être la plus proche
       d'un point du cube (calculés au premier besoin) ; une liste qui ne tient pas dans la réserve : tout. Ils sont
       cherchés parmi ceux du grand cube de 64 × 64 × 64 qui le contient (sonde S21 : passer les 256 couleurs en
       revue pour chaque cube faisait l'essentiel du coût d'une table vide). */
    unsigned short region_debut[512];
    unsigned char region_nb[512];
    unsigned char region_faite[64], region_toutes[64];
    unsigned char candidats[16384];
    unsigned int nb_candidats;
    unsigned short parent_debut[64], parent_nb[64];     /* parent_nb = PARENT_TOUTES : la liste n'a pas tenu */
    unsigned char parent_fait[8];
    unsigned char parents[8192];
    unsigned int nb_parents;
};

void palette_ouvrir(struct Palette *p);
/* Oublie la table et les candidats (les couleurs restent) : pour chronométrer une table vide. */
void palette_vider(struct Palette *p);
/* Ajoute une couleur (dans l'ordre : elles sont départagées par leur rang) ; rend 0 si la palette est pleine. */
int palette_ajouter(struct Palette *p, int stylo, int r, int v, int b);
/* Les n couleurs (n ≤ 8) de la grille 8×8×8 les plus mal servies, choisies une à une comme si chacune avait été
   ajoutée : couleurs à demander pour les stylos libres. Rend le nombre écrit dans rvb. (La grille 16×16×16 de la
   sonde S2 coûtait 2,1 s sur 68020 ; sonde S20.) */
int palette_combler(struct Palette *p, int n, unsigned char rvb[][3]);
/* L'indice de la couleur la plus proche. */
int palette_proche(struct Palette *p, int r, int v, int b);

/* Le tramage d'une image de largeur pixels : travail fournit 2 × (largeur + 2) × 3 entiers courts. */
struct Trame {
    struct Palette *p;
    int largeur;
    short *ligne, *suivante;              /* erreurs à ajouter à la ligne en cours et à la suivante */
};
void trame_ouvrir(struct Trame *t, struct Palette *p, int largeur, short *travail);
/* Une ligne de largeur pixels RVB vers largeur stylos. */
void trame_ligne(struct Trame *t, const unsigned char *rvb, unsigned char *stylos);
#endif
