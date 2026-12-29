/* gif.h : le décodeur GIF de Caravelle (étape « Images », sonde S22).
 *
 * GIF87a et GIF89a, la première image seulement : palette locale ou globale (sans palette, des gris), couleur
 * transparente (extension de contrôle) remplacée par le fond, entrelacement, cadre décalé dans l'écran logique
 * (le reste au fond). L'image sort ligne par ligne en RVB 8 bits, à la taille de l'écran logique ; entrelacée,
 * ses indices sont gardés (un octet par pixel du cadre). Aucune allocation : l'appelant fournit gif_info().travail
 * octets. Les codes de retour et le receveur de lignes sont ceux de jpeg.h. */
#ifndef GIF_H
#define GIF_H
#include "jpeg.h"

#define GIF_LARGEUR_MAX 4096
#define GIF_ENTRELACE_MAX (512UL * 1024UL)   /* octets d'indices d'une image entrelacée gardée entière */

struct GifInfo {
    int largeur, hauteur;                    /* l'écran logique */
    int entrelace;
    unsigned long travail;
};

int gif_signature(const unsigned char *octets, unsigned long n);
int gif_info(const unsigned char *octets, unsigned long n, struct GifInfo *info);
int gif_decoder(const unsigned char *octets, unsigned long n, const unsigned char *fond, void *travail,
                unsigned long taille, JpegLigne ligne, void *ctx);
/* Avec indices, s'il n'est pas NULL, au lieu de ligne pour chaque ligne que le cadre remplit. */
int gif_decoder_indices(const unsigned char *octets, unsigned long n, const unsigned char *fond, void *travail,
                        unsigned long taille, JpegLigne ligne, LigneIndices indices, void *ctx);
#endif
