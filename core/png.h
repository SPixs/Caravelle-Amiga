/* png.h : le décodeur PNG de Caravelle (étape « Images », sonde S22).
 *
 * Tous les types de couleur (gris, RVB, palette, gris + alpha, RVBA), profondeurs 1 à 16, les cinq filtres,
 * l'entrelacement Adam7 et la transparence tRNS. Les échantillons de 16 bits sont ramenés à leur octet de poids
 * fort ; la transparence est fusionnée avec la couleur du fond, (c·a + f·(255 − a) + 127) / 255. L'image sort
 * ligne par ligne en RVB 8 bits ; entrelacée, elle est gardée entière en RVB avant de sortir (plafond
 * PNG_ENTRELACE_MAX). Les CRC ne sont pas vérifiés. Aucune allocation : l'appelant fournit png_info().travail
 * octets. Les codes de retour et le receveur de lignes sont ceux de jpeg.h. */
#ifndef PNG_H
#define PNG_H
#include "jpeg.h"

#define PNG_LARGEUR_MAX 16384
#define PNG_ENTRELACE_MAX (768UL * 1024UL)   /* octets RVB d'une image entrelacée gardée entière */

struct PngInfo {
    int largeur, hauteur;
    int profondeur, couleur, entrelace;
    unsigned long travail;
};

/* Les premiers octets sont-ils ceux d'un PNG ? */
int png_signature(const unsigned char *octets, unsigned long n);
int png_info(const unsigned char *octets, unsigned long n, struct PngInfo *info);
/* fond : la couleur de la page, en RVB, sous les pixels transparents. */
int png_decoder(const unsigned char *octets, unsigned long n, const unsigned char *fond, void *travail,
                unsigned long taille, JpegLigne ligne, void *ctx);
/* Avec indices, s'il n'est pas NULL, au lieu de ligne quand l'image a une palette, ou des gris, de 8 bits au plus et sans entrelacement ; sauf pour les lignes qu'un fichier abîmé ne donne pas. */
int png_decoder_indices(const unsigned char *octets, unsigned long n, const unsigned char *fond, void *travail,
                        unsigned long taille, JpegLigne ligne, LigneIndices indices, void *ctx);
#endif
