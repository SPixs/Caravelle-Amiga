/* url.h : lire une adresse, résoudre un lien relatif.
 *
 * http et https, et file pour les disques de la machine (S167). Une adresse de fichier s'écrit « file:///Work:Docs/page.html » ; son chemin gardé met une
 * barre après le volume, « /Work:/Docs/page.html » : la racine d'un disque est alors un segment comme un autre, dont « .. » et « / » ne sortent pas. Le fragment (#…) est retiré : il ne change pas la page demandée. Les octets
 * Latin-1 au-delà de l'ASCII sont réécrits en UTF-8 encodé (%C3%A9), les espaces en %20. */
#ifndef URL_H
#define URL_H

#define URL_HOTE 128
#define URL_CHEMIN 4096               /* 512 avant S173 : des scripts sont demandés par des adresses de 1 500 et de 2 500 lettres ; rivagehttp 2.5 s'arrête là */

enum { SCHEMA_HTTP = 1, SCHEMA_HTTPS = 2, SCHEMA_FICHIER = 3 };
enum { URL_OK = 0, URL_FRAGMENT = 1, URL_INVALIDE = -1, URL_SCHEMA = -2, URL_TROP_LONGUE = -3 };

struct Url {
    int schema;
    char hote[URL_HOTE];         /* en minuscules */
    unsigned short port;         /* 0 : le port par défaut du schéma */
    char chemin[URL_CHEMIN];     /* commence par « / », requête comprise */
};

/* Ce qui est tapé dans la barre d'adresse : 1 si ce sont des mots à chercher (« amiga 1200 », « amiga », « ?aminet.net »), 0 si c'est une adresse
   (« aminet.net », « localhost », « nas:8080 », « 192.168.0.1 »). */
int url_a_chercher(const char *t);
/* L'adresse de la recherche de ces mots : modele, dont %s devient les mots, codés comme un formulaire en UTF-8. Rend sa longueur, -1 si elle ne tient
   pas dans sortie. */
int url_recherche(const char *modele, const char *t, char *sortie, int taille);
/* Une adresse complète ; sans schéma (« aminet.net/recent »), http est supposé. */
int url_lire(struct Url *u, const char *texte);
/* Le lien ref, lu depuis la page base. URL_FRAGMENT : ref ne désigne qu'un endroit de la même page. Une page du réseau ne mène pas aux disques :
   URL_SCHEMA. */
int url_resoudre(const struct Url *base, const char *ref, struct Url *u);
/* L'adresse du fichier de ce nom AmigaDOS, complet (« Work:Docs/Une page.html », en Latin-1). */
int url_fichier(const char *nom, struct Url *u);
/* L'inverse : le nom AmigaDOS que désigne ce chemin d'une adresse de fichier, sans requête ; vide : la liste des volumes. Rend sa longueur, -1 s'il ne tient
   pas ou n'a pas de volume. */
int url_nom_fichier(const char *chemin, char *nom, int taille);
/* L'adresse en texte ; rend sa longueur, ou -1 si sortie est trop petite. */
int url_ecrire(const struct Url *u, char *sortie, int taille);
/* Le Referer d'une demande de cible faite depuis la page (règle « strict-origin-when-cross-origin » des navigateurs) :
   l'adresse de la page vers la même origine, sa seule origine (« https://hote/ ») vers une autre, rien de HTTPS vers
   HTTP. Rend sa longueur, 0 sans Referer à envoyer ou s'il ne tient pas dans sortie (laissée vide). */
int url_referent(const struct Url *page, const struct Url *cible, char *sortie, int taille);
/* Un « refresh » (en-tête Refresh ou <meta http-equiv="refresh">, règles de HTML) : « 2; url=/suite », « 0 »…
   Rend 1 s'il est lisible : le délai en secondes (borné à 99 999 999) et l'adresse à suivre, telle qu'écrite (vide :
   la même page) ; 0 sinon, ou si l'adresse ne tient pas dans ref (taille octets, zéro compris). */
int url_refresh(const char *t, int *delai, char *ref, int taille);
#endif
