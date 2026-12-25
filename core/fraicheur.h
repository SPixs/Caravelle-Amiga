/* fraicheur.h : combien de temps une réponse HTTP peut resservir sans être redemandée (RFC 9111, en réduit). */
#ifndef FRAICHEUR_H
#define FRAICHEUR_H

#define FRAIS_INCONNU (-1L)
#define FRAIS_AN 31536000L
/* Les champs de la réponse, "" ou NULL s'ils manquent. Rend des secondes : 0, à ne pas resservir ; FRAIS_INCONNU, le site n'en dit rien ; un an au
   plus. garder : 0 si la réponse ne doit pas quitter la mémoire (no-store, private). */
long fraicheur(const char *cache_control, const char *expires, const char *date, const char *age, const char *vary, unsigned long maintenant, int *garder);
#endif
