/* texte_mesure.h : la réponse d'une mesure (places.h, hote.h), par morceaux : elle fait souvent 200 Kio, et la mémoire n'a pas toujours un bloc de cette taille. */
#ifndef TEXTE_MESURE_H
#define TEXTE_MESURE_H
struct TexteMesure { struct TexteMesure *suivant; char *t; unsigned long n, place; };
/* Ce que hote.c demande de places.h et de moteur.h à propos d'un <style> : faut-il son texte à chaque mesure ? et sa clé. */
int mesure_feuille_sert(const char *texte, unsigned long n);
unsigned long moteur_cle_texte(const char *t, unsigned long n);
#endif
