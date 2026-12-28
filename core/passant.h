/* passant.h : un élément du programme des scripts, comme les règles d'une page le voient (cascade.h, js/hote.c). */
#ifndef PASSANT_H
#define PASSANT_H
/* Un élément vu du dehors : ses noms, en empreintes (cascade_passant). */
struct Passant { unsigned nom, id, classes[24], attrs[16]; int nb_classes, nb_attrs; };
void cascade_passant(struct Passant *p, const char *balise);
void cascade_passant_mot(struct Passant *p, int genre, const char *t, int n);   /* '.', '#' ou '[' */
/* Au-delà de cette longueur, seuls les attributs que le cœur connaît sont lus ; lui en écrire d'autres ne sert à rien. */
#define ATTRIBUT_LONG 200
int arbre_attribut_long_lu(const char *nom, int n);
#endif
