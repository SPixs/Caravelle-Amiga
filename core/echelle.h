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
    short *bornes;               /* dl : les pixels de départ de chaque colonne d'arrivée ; à l'agrandissement, le rang du sien */
    int large;                   /* la plus petite de ces largeurs */
    int y_dep, y_arr;            /* la ligne de départ qui vient, celle d'arrivée qui se prépare */
    int y0, y1;                  /* les lignes de départ de celle-ci */
    EchelleSortie sortie;
    void *ctx;
};

/* Les tampons : sommes de dl × 3 entiers longs, ligne de dl × 3 octets, bornes de dl entiers courts. */
void echelle_ouvrir(struct Echelle *e, int sl, int sh, int dl, int dh, long *sommes, unsigned char *ligne,
                    short *bornes, EchelleSortie sortie, void *ctx);
void echelle_ligne(struct Echelle *e, const unsigned char *rvb);   /* une ligne de départ, sl pixels */
int echelle_quotient(int x, int n);                                 /* x / n arrondi, comme la moyenne le calcule (pour les essais) */

/* La même chose comme le fait Chrome (S170, moteur d'Horizon) : l'image est d'abord divisée par deux tant qu'elle reste plus grande que
   voulu, puis chaque pixel d'arrivée est pris entre les quatre plus proches. Et une partie seulement peut en être montrée (object-fit) :
   l × h, la taille de l'image entière ; (x, y), le coin de la partie, dans cette image ; en 64es de pixel. */
struct Partie { int l, h, x, y; };
#define PARTIE_ENTIERE(k, dl, dh) ((k)->l == (dl) * 64 && (k)->h == (dh) * 64 && !(k)->x && !(k)->y)
struct Fine {
    int sl, sh, ml, mh, dl, dh;      /* départ, moitiés, arrivée */
    int nl, nh, pas;                 /* l'image entière : un pixel des moitiés en couvre pas × pas */
    int n;                           /* les moitiés : 2^n lignes de départ pour une */
    struct Partie partie;
    long *sommes;                    /* ml × 3 */
    unsigned char *moitie;           /* ml × 3 */
    unsigned char *rangs[2];         /* dl × 3 : les deux dernières lignes des moitiés, déjà à la largeur voulue */
    unsigned char *ligne;            /* dl × 3 */
    short *colonnes;                 /* dl */
    unsigned char *poids;            /* dl : la part du pixel suivant, sur 256 */
    int y_dep, y_moitie, y_arr;
    EchelleSortie sortie;
    void *ctx;
};
/* Les octets de tampons pour cette réduction ; puis son ouverture, avec ces tampons (alignés sur 8). Une image de nl × nh pixels, dont
   arrivent sl × sh, déjà réduits s fois (jpeg.h). */
unsigned long fine_travail(int sl, int sh, int dl, const struct Partie *k);
void fine_ouvrir(struct Fine *e, int nl, int nh, int s, int sl, int sh, int dl, int dh, const struct Partie *k, void *tampons, EchelleSortie sortie, void *ctx);
void fine_ligne(struct Fine *e, const unsigned char *rvb);
#endif
