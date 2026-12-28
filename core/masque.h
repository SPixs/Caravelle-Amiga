/* masque.h : des octets dont la moitié sont nuls, comme le code des scripts que Caravelle.js pose sur le disque : huit par huit, un octet dit lesquels ne le sont pas, puis ceux-là viennent.
 * Un groupe tient dans neuf octets au plus ; il n'y a pas d'en-tête : qui relit sait combien il en veut. */
#ifndef MASQUE_H
#define MASQUE_H
#define MASQUE_GROUPE 9

/* Rend combien d'octets sont dans o, qui a la place de n + (n + 7) / 8. */
unsigned long masque_ecrire(unsigned char *o, const unsigned char *t, unsigned long n);
/* Un groupe après l'autre, tant qu'il en reste à rendre (*n) et que MASQUE_GROUPE octets se lisent avant fin ; avance *d et rend où elle s'est arrêtée. */
const unsigned char *masque_lire(const unsigned char *p, const unsigned char *fin, unsigned char **d, unsigned long *n);
#endif
