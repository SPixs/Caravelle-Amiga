/* vp8l.h : le décodeur WebP sans perte (VP8L) de Caravelle (étape « Rendus corrects », RC4).
 *
 * D'après la RFC 9649 (« WebP Image Format », section 3) : codes préfixes (codes simples à 1 ou 2 symboles, codes
 * normaux par longueurs de codes, longueur 15 au plus), références arrière LZ77 et leurs 120 distances proches,
 * cache de couleurs, image d'entropie (plusieurs groupes de codes), et les quatre transformations (prédicteur,
 * couleur, soustraction du vert, indexation de couleurs avec pixels regroupés), défaites dans l'ordre inverse de
 * leur lecture. Les pixels sortent en ARGB (0xAARRGGBB), rangée après rangée.
 *
 * Aucune allocation, aucune fonction de la libc : l'appelant fournit la sortie (largeur × hauteur unsigned long) et
 * une zone de travail, où le décodeur prend en pile ce qu'il lui faut (tables des codes, images des transformations,
 * image d'entropie, cache). Quand elle ne suffit pas : VP8L_TRAVAIL, sans rien écrire au-delà. */
#ifndef VP8L_H
#define VP8L_H

enum {
    VP8L_OK = 0,
    VP8L_ABIME = -1,             /* données incohérentes ou tronquées */
    VP8L_NON_PRIS = -2,          /* une version du format autre que 0 */
    VP8L_TRAVAIL = -3,           /* zone de travail trop petite */
    VP8L_ARRETE = -4             /* arret l'a demandé */
};

/* L'en-tête d'un flux VP8L complet (le contenu du chunk 'VP8L' : signature 0x2F, 14 + 14 bits de taille moins un,
   1 bit d'alpha, 3 bits de version qui doivent valoir 0). alpha : l'indication du codeur, pas une garantie. */
int vp8l_info(const unsigned char *d, unsigned long n, int *largeur, int *hauteur, int *alpha);

/* Une borne des octets de travail pour décoder une image de cette taille, SANS la sortie ARGB (que l'appelant fournit
   à part). Elle couvre les images des codeurs courants (libwebp) : trois images de sous-résolution au plus fin
   (blocs de 4 × 4), la palette, le cache de couleurs le plus grand (2 048 couleurs), et
   16 + min(t, 4096) / 16 groupes de codes de 4 Kio (t : le nombre de blocs de 4 × 4). Ce n'est pas une garantie :
   un flux qui déclare beaucoup plus de groupes, ou des codes très longs, peut demander plus (VP8L_TRAVAIL) ;
   l'appelant peut alors réessayer avec une zone plus grande. */
unsigned long vp8l_travail(int largeur, int hauteur);

/* Décode un flux VP8L complet (avec son en-tête de 5 octets) en pixels ARGB dans argb (largeur × hauteur unsigned
   long, la taille donnée par vp8l_info) ; travail : la zone de travail, taille octets. */
int vp8l_decoder(const unsigned char *d, unsigned long n, unsigned long *argb, void *travail, unsigned long taille);
/* Le même ; arret, s'il n'est pas NULL, est appelée à chaque rangée : non nul, on s'arrête. */
int vp8l_decoder_arret(const unsigned char *d, unsigned long n, unsigned long *argb, void *travail, unsigned long taille, int (*arret)(void *ctx), void *ctx);

/* Le même, pour un flux d'image SANS l'en-tête de 5 octets, de largeur et hauteur données : le canal alpha compressé
   d'un chunk 'ALPH' (la valeur alpha est alors dans la composante verte de chaque pixel, avant le filtre de l'ALPH,
   que l'appelant défait). */
int vp8l_decoder_brut(const unsigned char *d, unsigned long n, int largeur, int hauteur, unsigned long *argb,
                      void *travail, unsigned long taille);

/* Le même encore, où seul le vert est gardé, sur un octet (S171 : quatre fois moins de mémoire) : vert, largeur × hauteur octets. VP8L_NON_PRIS si les
   autres composantes ne sont pas constantes ; elles le sont dans l'alpha que fait libwebp. */
int vp8l_decoder_vert(const unsigned char *d, unsigned long n, int largeur, int hauteur, unsigned char *vert,
                      void *travail, unsigned long taille);
#endif
