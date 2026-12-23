/* langue.h : les textes de l'application, en anglais intégré ou traduits par son catalogue. Les textes sont dans
   textes.json ; make le compile avec outils/catalogue.py du kit en textes.h (identifiants et anglais) et en
   Catalogs/français/<nom>.catalog. */
#ifndef LANGUE_H
#define LANGUE_H
#include <exec/types.h>
#include "textes.h"

void langue_ouvrir(void);                          /* au début de main */
const char *texte(LONG id, const char *anglais);   /* le texte traduit, ou l'anglais */
void langue_fermer(void);                          /* à la fin, sur tous les chemins */

/* TEXTE(MESSAGE) : le texte de la clé MESSAGE de textes.json, dans la langue choisie au lancement. */
#define TEXTE(cle) texte(MSG_##cle, MSG_##cle##_TEXTE)
#endif
