/* trame.h : des pixels RVB aux stylos de l'écran (étape « Images », sonde S20).
 *
 * La palette est celle dont Caravelle dispose : les couleurs présentes sur l'écran du bureau, plus quelques
 * stylos libres obtenus aux couleurs les plus mal servies (palette_combler). La couleur la plus proche (distance
 * pondérée 2·ΔR² + 4·ΔV² + 3·ΔB²) de chaque couleur sur 13 bits est rangée dans une table de 8 Kio, remplie au
 * fil des besoins. Le tramage est une diffusion d'erreur « Sierra Lite », ligne par ligne : la sonde S20 l'a
 * trouvée nettement meilleure que les trames ordonnées sur la palette du bureau, et un peu meilleure que
 * Floyd-Steinberg, pour moins de calcul. Tout en entiers : le PC rend les mêmes stylos que l'Amiga. */
#ifndef TRAME_H
#define TRAME_H

#define PALETTE_MAX 256

/* Trois composantes dans un mot de 32 bits, dix bits chacune : elles s'ajoutent et se divisent d'un coup. */
#define VOIES(r, v, b) ((unsigned)(r) << 20 | (unsigned)(v) << 10 | (unsigned)(b))
#define PARTOUT(n) VOIES(n, n, n)
/* x : 256 de plus que la valeur dans chaque voie ; la voici, ramenée entre 0 et 255. Le bit 9 mis : 255 ; ni lui ni le bit 8 : 0. */
#define BORNER_VOIES(x)                                                                     \
    do {                                                                                    \
        if (((x) ^ PARTOUT(256)) & PARTOUT(768)) {                                          \
            const unsigned trop_ = (x) >> 1 & PARTOUT(256), bon_ = ((x) & PARTOUT(256)) | trop_; \
            (x) = ((x) & (bon_ - (bon_ >> 8))) | (trop_ - (trop_ >> 8));                    \
        }                                                                                   \
        (x) &= PARTOUT(255);                                                                \
    } while (0)

struct Palette {
    int nb;
    unsigned char rvb[PALETTE_MAX][3];
    unsigned char stylo[PALETTE_MAX];     /* le stylo de l'écran de chaque couleur */
    /* Le reste, trame.c le prépare au premier besoin, et l'oublie quand une couleur s'ajoute (S200). */
    int prete;
    unsigned char table[8192];            /* couleur sur 13 bits -> indice dans rvb */
    unsigned char connue[128];            /* un bit pour huit entrées de la table : déjà calculées */
    struct ParVert { unsigned char v, r, b, k; } tri[PALETTE_MAX];   /* les couleurs par vert croissant ; k : l'indice dans rvb */
    short depuis[32];                     /* où y commencent les verts de chaque trente-deuxième de l'échelle */
    unsigned contre[PALETTE_MAX];         /* 256 moins chaque composante, dix bits pour chacune */
};

void palette_ouvrir(struct Palette *p);
/* Oublie la table (les couleurs restent) : pour chronométrer une table vide. */
void palette_vider(struct Palette *p);
/* Ajoute une couleur (dans l'ordre : elles sont départagées par leur rang) ; rend 0 si la palette est pleine. */
int palette_ajouter(struct Palette *p, int stylo, int r, int v, int b);
/* Les n couleurs (n ≤ 8) de la grille 8×8×8 les plus mal servies, choisies une à une comme si chacune avait été
   ajoutée : couleurs à demander pour les stylos libres. Rend le nombre écrit dans rvb. (La grille 16×16×16 de la
   sonde S2 coûtait 2,1 s sur 68020 ; sonde S20.) */
int palette_combler(struct Palette *p, int n, unsigned char rvb[][3]);
/* L'indice de la couleur la plus proche de celle-ci, exactement : pour une couleur de la page. La trame, elle, se contente du milieu de la case. */
int palette_proche(const struct Palette *p, int r, int v, int b);

/* Le tramage d'une image de largeur pixels : travail fournit autant d'entiers. */
struct Trame {
    struct Palette *p;
    int largeur;
    unsigned *erreurs;                    /* ce que la ligne d'en haut laisse à chaque pixel */
};
void trame_ouvrir(struct Trame *t, struct Palette *p, int largeur, unsigned *travail);
/* Une ligne de largeur pixels, en voies (de 0 à 255 chacune), vers largeur stylos. */
void trame_ligne(struct Trame *t, const unsigned *voies, unsigned char *stylos);
#endif
