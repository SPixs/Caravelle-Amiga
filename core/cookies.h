/* cookies.h : les cookies reçus des sites.
 *
 * Ce que fait Caravelle, d'après la RFC 6265 : Domain respecté (un suffixe de l'hôte qui le pose, point initial
 * ignoré, jamais un nom sans point sauf l'hôte lui-même), Path par préfixe à une barre près, Secure seulement en
 * HTTPS (ni posé ni renvoyé en HTTP clair), Max-Age prioritaire sur Expires, effacement par Max-Age ≤ 0 ou un
 * Expires passé. Ceux qui ont une durée peuvent être écrits en un texte et relus d'une séance à l'autre ; les autres
 * durent ce que dure Caravelle. SameSite, HttpOnly et Partitioned sont lus sans effet : Caravelle n'exécute pas de script et ne demande rien pour un autre site.
 *
 * Bornes : COOKIES_MAX cookies, COOKIES_OCTETS de texte en tout (noms, valeurs, domaines, chemins) ; un cookie dont
 * « nom=valeur » dépasse COOKIE_MAX octets est ignoré. Plein, le jar oublie d'abord les cookies expirés, puis les
 * plus anciens. Un nom ou une valeur avec un caractère de commande ou hors ASCII est refusé : rivagehttp.library
 * refuserait toute la demande. */
#ifndef COOKIES_H
#define COOKIES_H

#define COOKIES_MAX 200
#define COOKIES_OCTETS 32768U
#define COOKIES_ECRIT (COOKIES_OCTETS + COOKIES_MAX * 24)   /* le texte de cookies_ecrire, au plus */
#define COOKIE_MAX 1024

struct Cookie {
    unsigned short debut;            /* dans texte : nom, valeur, domaine, chemin, à la suite, sans zéro */
    unsigned short n_nom, n_valeur, n_domaine, n_chemin;
    unsigned char hote_seul;         /* sans Domain : l'hôte qui l'a posé, et lui seul */
    unsigned char securise;          /* Secure */
    unsigned char session;           /* ni Max-Age ni Expires : jusqu'à la fin de Caravelle */
    unsigned long expire;            /* heure Unix UTC à partir de laquelle il n'existe plus (sauf session) */
    unsigned long ordre;             /* ordre de création (le remplacer garde le sien, RFC 6265 5.3) */
};

struct Cookies {
    struct Cookie t[COOKIES_MAX];
    int nb;
    unsigned pris;                   /* octets de texte occupés, au début de texte */
    unsigned long ordre;
    int change;                      /* un cookie qui dure a été posé, remplacé ou effacé depuis la dernière écriture */
    char texte[COOKIES_OCTETS];
};

void cookies_ouvrir(struct Cookies *j);
/* Les champs Set-Cookie d'une réponse, joints par « , » comme les rend RH_Header. hote : en minuscules ; chemin :
   celui de la demande (requête comprise, elle est ôtée) ; https : 1 si la réponse est arrivée en HTTPS ;
   maintenant : heure Unix UTC. Rend le nombre de cookies posés, remplacés ou effacés. */
int cookies_recevoir(struct Cookies *j, const char *set_cookie, const char *hote, const char *chemin, int https,
                     unsigned long maintenant);
/* De même ; date : l'en-tête Date de la réponse (vide sans). Un Expires se compte depuis elle : une horloge en avance d'une heure (un Amiga à l'heure de
   Paris, prise pour l'heure universelle) tuait à la naissance les cookies d'une demi-heure (S182). */
int cookies_recevoir_date(struct Cookies *j, const char *set_cookie, const char *hote, const char *chemin, int https,
                          unsigned long maintenant, const char *date);
/* La ligne « Cookie: a=1; b=2\r\n » d'une demande, terminée par un zéro : le plus long chemin d'abord, puis l'ordre
   de création. Un cookie qui ne tient pas dans taille (zéro compris) n'est pas envoyé. Rend la longueur, 0 sans
   cookie à envoyer (sortie vide). */
int cookies_entete(const struct Cookies *j, const char *hote, const char *chemin, int https, unsigned long maintenant,
                   char *sortie, int taille);
int cookies_nombre(const struct Cookies *j);
/* Ceux qui durent, un par ligne : « domaine TAB chemin TAB h ou - TAB s ou - TAB expire TAB nom TAB valeur » (h : cet hôte seul ; s : en HTTPS
   seulement). Rend la longueur, sans zéro à la fin ; sortie : COOKIES_ECRIT octets. cookies_relire : une ligne abîmée est sautée. */
int cookies_ecrire(struct Cookies *j, char *sortie, int taille, unsigned long maintenant);
int cookies_relire(struct Cookies *j, const char *t, int n, unsigned long maintenant);
/* Une date de cookie (RFC 6265, 5.1.1) : 1 si elle est lue, et l'heure Unix UTC dans heure, bornée à 0 (avant
   1970) et à 0xFFFFFFFF (après 2106) ; 0 si elle ne l'est pas. */
int cookies_date(const char *t, int n, unsigned long *heure);
#endif
