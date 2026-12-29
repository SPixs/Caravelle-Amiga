/* plans.h : des pixels d'un octet (des numéros de stylos) mis en plans de bits, comme les lit l'écran de l'Amiga (S200). */
#ifndef PLANS_H
#define PLANS_H
/* n pixels d'une rangée dans profondeur plans (4 à 8), à partir de l'octet debut de chacun (un multiple de 4), le premier pixel gauche rangs plus loin (0 à 31). */
void plans_rangee(const unsigned char *pixels, long n, unsigned char *const *plans, unsigned long debut, int gauche, int profondeur);
/* Une image gardée en plans : chaque rangée est faite de groupes de 32 pixels, un mot long par plan (le plan 0 d'abord). plans_ranger range ainsi, sur place, hauteur rangées de
   mots × 32 octets ; elles se suivent alors tous les mots × profondeur × 4 octets. plans_ranger_vers range ailleurs, ou plus bas dans le même bloc. plans_lire en retrouve n pixels d'une rangée, à
   partir du pixel x. */
void plans_ranger(unsigned char *pixels, long mots, long hauteur, int profondeur);
void plans_ranger_vers(unsigned char *groupes, const unsigned char *pixels, long mots, long hauteur, int profondeur);
void plans_lire(const unsigned char *groupes, long x, long n, int profondeur, unsigned char *pixels);
#endif
