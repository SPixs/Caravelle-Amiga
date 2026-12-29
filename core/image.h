/* image.h : d'un fichier JPEG, PNG, GIF ou WebP (RC4) à l'image affichée, en stylos de l'écran (étape « Images »,
 * sondes S21 et S22).
 *
 * Le format est reconnu à ses premiers octets. Le décodeur JPEG (jpeg.h) travaille à l'échelle 1/8, 1/4, 1/2 ou
 * 1/1 la plus petite qui donne au moins la taille affichée ; PNG (png.h), GIF (gif.h) et WebP (webp.h) à pleine
 * taille. Chaque
 * ligne décodée est réduite (ou agrandie) à la taille affichée (echelle.h), puis tramée vers la palette
 * (trame.h). L'image finale est un octet (un stylo) par pixel ; sans palette (Rivage Horizon, S81), trois octets R,
 * V, B par pixel, sans trame. Aucune allocation : l'appelant fournit la zone de travail (image_travail) et l'image
 * finale. */
#ifndef IMAGE_H
#define IMAGE_H
#include "jpeg.h"
#include "trame.h"

enum { IMAGE_INCONNU, IMAGE_JPEG, IMAGE_PNG, IMAGE_GIF, IMAGE_WEBP, IMAGE_SVG };   /* SVG (RF88) : en couleurs vraies seulement */
/* Le format d'après les premiers octets du fichier. */
int image_format(const unsigned char *octets, unsigned long n);

/* Les octets de travail pour afficher le fichier en largeur × hauteur pixels ; 0 si le fichier est illisible ou
   d'une variante non prise (son code dans *erreur, si erreur n'est pas NULL). */
unsigned long image_travail(const unsigned char *octets, unsigned long n, int largeur, int hauteur, int *erreur);
/* Rend JPEG_OK, ou un code d'erreur de jpeg.h. Les rangées de stylos sont espacées de rangee octets (au moins
   largeur : WritePixelArray8 veut des rangées de 16 pixels entiers). p NULL : des rangées RVB24, espacées de rangee
   octets (au moins largeur × 3 ; S81). fond : la couleur de la page, en RVB, sous les pixels transparents (PNG,
   GIF). */
int image_preparer(const unsigned char *octets, unsigned long n, int largeur, int hauteur, struct Palette *p,
                   void *travail, unsigned long taille, unsigned char *stylos, int rangee,
                   const unsigned char *fond);
/* La même, suivie (S200) : suivi est appelée à chaque rangée finie, de haut en bas, sans en sauter (y), et de temps en temps quand il n'y en a pas (y < 0). Elle peut disposer de cette rangée de
   stylos, qui ne sera plus touchée ; non nulle, on s'arrête : JPEG_ARRETE. */
typedef int (*ImageSuivi)(void *ctx, int y);
int image_preparer_suivie(const unsigned char *octets, unsigned long n, int largeur, int hauteur, struct Palette *p,
                          void *travail, unsigned long taille, unsigned char *stylos, int rangee,
                          const unsigned char *fond, ImageSuivi suivi, void *ctx);
/* S170 : les mêmes en RVB24, à l'échelle de Chrome, pour la partie k de l'image (echelle.h ; NULL : entière). a_part, si on le donne :
   ce qu'une réserve peut fournir par morceaux, non compté dans le travail ; NULL et une réserve NULL : tout d'un bloc. rangee négative : en bandes, sauf un SVG
   (JPEG_TRAVAIL). */
struct Partie;
struct Reserve;
unsigned long image_travail_fin(const unsigned char *octets, unsigned long n, int largeur, int hauteur, const struct Partie *k, int *erreur, unsigned long *a_part);
int image_preparer_fin(const unsigned char *octets, unsigned long n, int largeur, int hauteur, const struct Partie *k, void *travail,
                       unsigned long taille, unsigned char *rvb, long rangee, const unsigned char *fond, struct Reserve *reserve);
/* La taille à pleine échelle d'après le début du fichier (S47) : 1 si elle est lue (GIF, PNG, JPEG, WebP), 0 s'il faut
   plus d'octets ou si le format n'est pas reconnu. */
/* Rend 2 pour un <svg> qui n'a que des proportions (S171) : la place offerte fait sa taille ; svg_proportions (svg.h) les donne plus justes. */
int image_dimensions(const unsigned char *octets, unsigned long n, int *largeur, int *hauteur);
/* La taille d'une image dont la page ne donne qu'une partie (S47) : l'image fait largeur × hauteur pixels ; la page
   donne attr_largeur et attr_hauteur (0 s'ils sont absents). Ce qui manque suit les proportions de l'image. */
void image_taille_html(int largeur, int hauteur, int attr_largeur, int attr_hauteur, int *l, int *h);
/* L'espacement des rangées qu'attend WritePixelArray8 : la largeur arrondie à 16. */
#define IMAGE_RANGEE(largeur) ((((largeur) + 15) >> 4) << 4)
/* L'espacement des rangées d'une image en couleurs vraies (S81) : trois octets par pixel. */
#define IMAGE_RANGEE_RVB(largeur) ((largeur) * 3)
/* RF81 : les pixels en couleurs vraies sont suivis de IMAGE_CLE octets : 1 si l'image a des pixels transparents, 2 s'ils peuvent
   l'être à demi (l'image ne va alors qu'à ce fond : sur_ce_fond, main.c), puis la
   couleur sur laquelle ils ont été fondus : le peintre laisse voir ce qui est derrière là où il la trouve. image_cle les écrit
   (en p), et rend cette couleur : fond, à une unité de bleu près, pour qu'une couleur ordinaire de l'image ne soit pas prise
   pour elle. image_transparente : le fichier dit-il qu'il a des pixels transparents (1 : GIF ; 2 :
   PNG, WebP, SVG) ? */
#define IMAGE_CLE 4
/* S160 : 3 : l'image porte l'opacité de chaque pixel : l × h octets après ces IMAGE_CLE. image_opacite la tire de deux rendus de la
   même image, sur du noir (rvb, dont les couleurs sont alors remises à pleine force) et sur du blanc. */
#define IMAGE_AVEC_OPACITE 3
void image_opacite(unsigned char *rvb, const unsigned char *blanc, long pixels, unsigned char *opacite);
void image_cle(unsigned char *p, int transparente, unsigned char *fond);
int image_transparente(const unsigned char *octets, unsigned long n);
/* S194 : là où la mémoire n'a pas de bloc à la taille d'une image, elle tient en bandes de 1 << dec lignes. Partout où des pixels RVB sont espacés de rangee octets, une
   rangee négative dit que leur pointeur est celui d'une struct ImageBandes. Dans chaque bande : ses lignes, puis leurs opacités si l'image en a (IMAGE_AVEC_OPACITE). */
struct ImageBandes { unsigned char cle[IMAGE_CLE]; int dec, nb; unsigned char *b[1]; };   /* b NULL : aucune de ses lignes ne se montre */
/* S200 : sur un écran à plans de bits, une image est gardée telle que l'écran la lit : ses rangées en plans (plans.h) suivent cette tête. decalage : la place de son premier pixel dans son
   premier groupe, celle qu'il a dans un mot long de l'écran quand l'image arrive : elle s'y pose alors par mots longs entiers. Son adresse plus deux la distingue. */
struct ImagePlans { unsigned short decalage, profondeur; unsigned long rangee; };
#define IMAGE_EN_PLANS(p) ((unsigned long)(p) & 2UL)
#define IMAGE_PLANS(p) ((struct ImagePlans *)((unsigned long)(p) & ~2UL))
/* Les lignes d'une image qui se montrent, par paquets de 32 (IMAGE_COTE_MAX en a 250) : une planche d'icônes n'en a souvent que quelques-unes. */
#define IMAGE_SERT 8
static inline int image_sert(const unsigned long *sert, long de, long a)
{
    long k;
    for (k = de >> 5; k <= (a - 1) >> 5 && k < IMAGE_SERT * 32; k++) if (sert[k >> 5] >> (k & 31) & 1) return 1;
    return 0;
}
#define IMAGE_EN_BANDES(p) ((unsigned long)(p) & 1UL)     /* gardée, son adresse plus un la distingue d'un bloc de pixels */
#define IMAGE_BANDES(p) ((struct ImageBandes *)((unsigned long)(p) & ~1UL))
static inline unsigned char *image_ligne(const unsigned char *p, long rangee, long y)
{
    const struct ImageBandes *q = (const struct ImageBandes *)p;
    if (rangee >= 0) return (unsigned char *)p + y * rangee;
    return q->b[y >> q->dec] ? q->b[y >> q->dec] - (y & ((1L << q->dec) - 1)) * rangee : 0;
}
int image_couvre(const struct ImageBandes *q, const unsigned long *sert);   /* a-t-elle toutes ces lignes (NULL : toutes) ? */
static inline const unsigned char *image_cle_lue(const unsigned char *p, long rangee, long hauteur)
{
    return rangee >= 0 ? p + hauteur * rangee : ((const struct ImageBandes *)p)->cle;
}
static inline unsigned char *image_opacites(const unsigned char *p, long rangee, long largeur, long hauteur, long y)
{
    const struct ImageBandes *q = (const struct ImageBandes *)p;
    return rangee >= 0 ? (unsigned char *)p + hauteur * rangee + IMAGE_CLE + y * largeur : q->b[y >> q->dec] - rangee * (1L << q->dec) + (y & ((1L << q->dec) - 1)) * largeur;
}
#endif
