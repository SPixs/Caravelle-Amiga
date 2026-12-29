/* webp.h : le décodeur WebP de Caravelle (étape « Rendus corrects », RC4).
 *
 * L'enveloppe RIFF (« VP8 », « VP8L », « VP8X » avec « ALPH ») ; VP8 avec perte, images clés (les seules d'un WebP)
 * : segments, filtres de boucle simple et normal, partitions de coefficients, prédiction 16 × 16, 8 × 8 et 4 × 4 ;
 * VP8L sans perte (vp8l.h), aussi pour le canal alpha compressé. Les couleurs sont interpolées comme libwebp
 * (« fancy upsampling ») et converties de YUV en RVB avec ses constantes. L'image sort ligne par ligne en RVB 8 bits,
 * la transparence fondue sur la couleur de la page. Pas encore d'animation (JPEG_NON_PRIS). Aucune allocation :
 * l'appelant fournit une zone de travail de webp_info().travail octets. */
#ifndef WEBP_H
#define WEBP_H
#include "jpeg.h"

struct WebpInfo {
    int largeur, hauteur;
    int alpha;                   /* 1 : l'image a un canal alpha */
    unsigned long travail;
};

/* Les premiers octets sont-ils ceux d'un WebP (RIFF….WEBP) ? */
int webp_signature(const unsigned char *octets, unsigned long n);
/* La taille d'après le début du fichier (S47) : 1 si elle est lue, 0 s'il faut plus d'octets. */
int webp_dimensions(const unsigned char *octets, unsigned long n, int *largeur, int *hauteur);
int webp_info(const unsigned char *octets, unsigned long n, struct WebpInfo *info);
/* Les lignes RVB, la transparence fondue sur fond (la couleur de la page). Rend un code de jpeg.h. */
int webp_decoder(const unsigned char *octets, unsigned long n, const unsigned char *fond, void *travail,
                 unsigned long taille, JpegLigne ligne, void *ctx);
/* Pour un écran à palette (S200) : les lignes en voies (trame.h ; ligne reçoit des mots de 32 bits), et sans le lissage des bords de blocs, que la trame cache et qui prend la moitié du temps. Avant la
   première, ligne est appelée avec y = -1, sans pixels : faut-il s'arrêter ? */
int webp_decoder_ecran(const unsigned char *octets, unsigned long n, const unsigned char *fond, void *travail,
                       unsigned long taille, JpegLigne ligne, void *ctx);
/* Pour les essais : l'image en RVBA 8 bits (largeur × hauteur × 4 octets), sans fond. */
int webp_decoder_rvba(const unsigned char *octets, unsigned long n, void *travail, unsigned long taille,
                      unsigned char *rvba);
#endif
