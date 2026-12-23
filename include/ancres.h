/* ancres.h : les autorités de confiance de HTTPS, lues dans un fichier (outils/ancres.py, sonde S7).
 *
 * rivagehttp.library attend un tableau de br_x509_trust_anchor de BearSSL 0.6. Caravelle ne lie pas BearSSL :
 * les structures ci-dessous reprennent exactement les siennes (mêmes types, même ordre ; bearssl_x509.h,
 * bearssl_rsa.h et bearssl_ec.h, BearSSL 0.6, licence MIT, Thomas Pornin), pour que le même compilateur leur donne
 * la même disposition en mémoire. */
#ifndef ANCRES_H
#define ANCRES_H
#include <stddef.h>

typedef struct { unsigned char *data; size_t len; } AncreNom;                         /* br_x500_name */
typedef struct { unsigned char *n; size_t nlen; unsigned char *e; size_t elen; } AncreRsa; /* br_rsa_public_key */
typedef struct { int curve; unsigned char *q; size_t qlen; } AncreEc;                     /* br_ec_public_key */
typedef struct {                                                                          /* br_x509_pkey */
    unsigned char key_type;
    union { AncreRsa rsa; AncreEc ec; } key;
} AncreCle;
typedef struct { AncreNom dn; unsigned flags; AncreCle pkey; } Ancre;                     /* br_x509_trust_anchor */

struct Ancres {
    Ancre *tableau;
    unsigned long nombre;
    unsigned char *donnees;      /* le fichier en mémoire : les noms et les clés pointent dedans */
    unsigned long taille;
};

enum { ANCRES_OK = 0, ANCRES_ABSENT = -1, ANCRES_FORMAT = -2, ANCRES_MEMOIRE = -3 };

int ancres_charger(struct Ancres *a, const char *fichier);   /* la structure doit être à zéro */
void ancres_liberer(struct Ancres *a);
#endif
