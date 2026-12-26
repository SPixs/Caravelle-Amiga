/* telecharge.h : ce qu'est une réponse (une page, du texte, une image, un fichier à garder) et le nom sous lequel
   ranger un fichier. Sans AmigaOS. */
#ifndef CARAVELLE_TELECHARGE_H
#define CARAVELLE_TELECHARGE_H

#define FICHIER_NOM 31              /* 30 lettres au plus : la limite de l'OFS et du FFS */

enum { CONTENU_PAGE, CONTENU_TEXTE, CONTENU_IMAGE, CONTENU_FICHIER };

/* Selon Content-Type et Content-Disposition (vides s'ils manquent), et les premiers octets quand le type ne dit
   rien de sûr. */
int contenu_genre(const char *type, const char *disposition, const unsigned char *octets, unsigned long n);

/* Le chemin d'une adresse finit comme une archive ou un fichier que Caravelle ne montre pas (.lha, .adf, .zip...). */
int chemin_a_garder(const char *chemin);

/* Le genre d'un fichier du disque, qui n'a pas de type : CONTENU_TEXTE, CONTENU_IMAGE, sinon CONTENU_PAGE. */
int chemin_genre(const char *chemin);

/* Le nom du fichier : celui du serveur, sinon la fin du chemin, sinon « defaut ». Jamais de tiroir, de volume ni de
   caractère de contrôle, au plus FICHIER_NOM - 1 lettres, extension gardée. Latin-1. */
void fichier_nom(char *sortie, const char *disposition, const char *chemin, const char *defaut);

/* « nom.lha » et 2 : « nom_2.lha », dans la même limite. */
void fichier_numerote(char *sortie, const char *nom, int numero);

/* « nom.lha » : « nom.lha.part », le fichier tant qu'il n'est pas entier. */
void fichier_partiel(char *sortie, const char *nom);

#endif
