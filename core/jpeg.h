/* jpeg.h : le décodeur JPEG de Caravelle (étape « Images », sonde S19).
 *
 * JPEG de base et séquentiel étendu en 8 bits (codage de Huffman), 1 composante (gris) ou 3 (YCbCr),
 * sous-échantillonnages courants (4:4:4, 4:2:2, 4:2:0, 4:1:1), intervalles de reprise. L'image est réduite dans le
 * domaine DCT, à l'échelle 1/1, 1/2, 1/4 ou 1/8 : à 1/8, seule la composante continue de chaque bloc sert.
 * Les octets du fichier sont donnés d'un bloc ; l'image sort ligne par ligne, en RVB 8 bits, sans être gardée.
 * Aucune allocation : l'appelant fournit une zone de travail de jpeg_info().travail octets au plus, et une réserve s'il veut.
 * Progressif (RC3) : tous les balayages, approximations successives comprises ; ses coefficients sont gardés pour
 * toute l'image (64 entiers de 16 bits par bloc, dans la zone de travail ; à l'échelle réduite, ceux qui servent), et un fichier tronqué rend ce que ses
 * balayages lus donnent, avec JPEG_ABIME.
 * Refusés proprement : arithmétique, sans perte, hiérarchique, 12 bits, plusieurs balayages d'un JPEG de base. */
#ifndef JPEG_H
#define JPEG_H

enum {
    JPEG_OK = 0,
    JPEG_ABIME = -1,             /* données incohérentes ou tronquées */
    JPEG_NON_PRIS = -2,          /* une variante que Caravelle ne décode pas (arithmétique…) */
    JPEG_TRAVAIL = -3,           /* zone de travail trop petite */
    JPEG_ARRETE = -4             /* le receveur de lignes a demandé l'arrêt */
};

struct JpegInfo {
    int largeur, hauteur;        /* à l'échelle 1/1 */
    int composantes;             /* 1 ou 3 */
    unsigned long travail;       /* octets de travail nécessaires, pour l'échelle demandée à jpeg_info */
    unsigned long coefs;         /* dont ceux des coefficients d'un progressif, qu'une réserve peut donner à la place */
};

/* Une ligne décodée : y de 0 à la hauteur réduite - 1, rvb sur largeur pixels ; rend non zéro pour arrêter. */
typedef int (*JpegLigne)(void *ctx, int y, const unsigned char *rvb, int largeur);

/* Lit les en-têtes jusqu'au début des données : taille, composantes, travail pour cette échelle (1, 2, 4 ou 8). */
int jpeg_info(const unsigned char *octets, unsigned long n, int echelle, struct JpegInfo *info);
/* Décode à l'échelle demandée ; la largeur rendue est (largeur + echelle - 1) / echelle, de même pour la hauteur. */
int jpeg_decoder(const unsigned char *octets, unsigned long n, int echelle, void *travail, unsigned long taille,
                 JpegLigne ligne, void *ctx);
/* De même, les coefficients pris rangée par rangée dans une réserve : une mémoire en miettes suffit. travail : le reste. */
struct Reserve;
int jpeg_decoder_reserve(const unsigned char *octets, unsigned long n, int echelle, void *travail, unsigned long taille,
                         JpegLigne ligne, void *ctx, struct Reserve *coefs);
#endif
