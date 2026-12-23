/* langue.c : la langue des textes, choisie au lancement (accord « format 1 » entre le kit et Rivage, 15/12/2026).
 *
 *   ENV:RivageLanguage vaut « fr » : le catalogue français, et lui seul (cat_Language est vérifié, car OC_Language
 *                                    peut retomber sur une autre langue préférée du système) ;
 *                       vaut « en » : l'anglais intégré ;
 *                       absente ou autre : la langue du système (locale.library, sans OC_Language).
 * Sans locale.library, sans catalogue ou avec un catalogue d'une autre version (OC_Version exige la même), l'anglais
 * intégré : le programme marche toujours. locale.library cherche le catalogue dans PROGDIR:Catalogs/français/ puis
 * dans LOCALE:Catalogs/français/ ; son nom, CATALOGUE, vient de textes.h. */
#include <string.h>
#include <dos/var.h>
#include <libraries/locale.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/locale.h>
#include "langue.h"

struct LocaleBase *LocaleBase;
static struct Catalog *catalogue;

/* 'f', 'e', ou 0 sans préférence reconnue */
static LONG preference_rivage(void)
{
    char valeur[8];
    LONG n = GetVar("RivageLanguage", valeur, sizeof(valeur), GVF_GLOBAL_ONLY);
    while (n > 0 && (valeur[n - 1] == '\n' || valeur[n - 1] == ' ')) n--;
    if (n == 2 && valeur[0] == 'f' && valeur[1] == 'r') return 'f';
    if (n == 2 && valeur[0] == 'e' && valeur[1] == 'n') return 'e';
    return 0;
}

void langue_ouvrir(void)
{
    LocaleBase = (struct LocaleBase *)OpenLibrary("locale.library", 38);
    if (!LocaleBase) return;
    LONG choix = preference_rivage();
    if (choix == 'e') return;
    struct TagItem francais[] = {{OC_Language, (ULONG)"français"}, {OC_Version, CATALOGUE_VERSION}, {TAG_DONE, 0}};
    struct TagItem systeme[] = {{OC_Version, CATALOGUE_VERSION}, {TAG_DONE, 0}};
    catalogue = OpenCatalogA(NULL, CATALOGUE, choix == 'f' ? francais : systeme);
    if (catalogue && choix == 'f' && strcmp((const char *)catalogue->cat_Language, "français") != 0) {
        CloseCatalog(catalogue);
        catalogue = NULL;
    }
}

const char *texte(LONG id, const char *anglais)
{
    return catalogue ? (const char *)GetCatalogStr(catalogue, id, (CONST_STRPTR)anglais) : anglais;
}

void langue_fermer(void)
{
    if (catalogue) CloseCatalog(catalogue);
    catalogue = NULL;
    if (LocaleBase) CloseLibrary((struct Library *)LocaleBase);
    LocaleBase = NULL;
}
