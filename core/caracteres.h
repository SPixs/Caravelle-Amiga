/* caracteres.h : des octets d'une page aux caractères Latin-1 des polices Amiga.
 *
 * Une page arrive en UTF-8 (le plus souvent), en Windows-1252 ou en ISO-8859-15. Le décodeur rend des points de
 * code Unicode, octet par octet, ce qui permet de couper le flux n'importe où. latin1_ecrire les ramène au jeu des
 * polices Amiga (ISO-8859-1) : les guillemets et tirets typographiques deviennent leurs équivalents simples, les
 * lettres latines hors Latin-1 sont ramenées à leur lettre de base (avec son accent si le Latin-1 l'a), le
 * cyrillique et le grec sont translittérés (sonde S16) ; le reste est « inconnu » (LATIN1_INCONNU). */
#ifndef CARACTERES_H
#define CARACTERES_H

enum { CODAGE_UTF8, CODAGE_WIN1252, CODAGE_LATIN9 };

struct Decodeur {
    int codage;
    unsigned long point;     /* point de code en cours de lecture (UTF-8) */
    int restants;            /* octets de suite attendus */
};

#define CARACTERE_INCOMPLET (-1L)
#define CARACTERE_REMPLACEMENT 0xFFFDUL

void decodeur_ouvrir(struct Decodeur *d, int codage);
/* Le point de code complété par cet octet, ou CARACTERE_INCOMPLET. Un octet invalide rend CARACTERE_REMPLACEMENT. */
long decodeur_octet(struct Decodeur *d, unsigned char octet);
/* Le codage nommé par une étiquette (« utf-8 », « iso-8859-1 », « windows-1252 »…), ou -1 si inconnue. */
int codage_nomme(const char *nom, int n);

/* Écrit dans sortie 0 à 4 octets Latin-1 pour ce point de code et rend leur nombre ; rend LATIN1_INCONNU, sans
   rien écrire, pour un caractère sans équivalent (arabe, chinois, emoji…) : à l'appelant d'écrire un seul « ? »
   pour toute une suite de ces caractères. */
#define LATIN1_INCONNU (-1)
int latin1_ecrire(unsigned long point, char sortie[4]);
/* Le point de code d'une entité nommée (« eacute » sans & ni ;), ou 0 si elle est inconnue. */
unsigned long entite_nommee(const char *nom, int n);
int entite_ancienne(const char *nom, int n);             /* une de celles que HTML lit aussi sans leur point-virgule */
#endif
