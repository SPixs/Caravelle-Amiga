/* url.c : lire une adresse, résoudre un lien relatif (url.h). */
#include "url.h"

#define TAMPON (URL_CHEMIN + URL_HOTE)

static char minuscule(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + 'a' - 'A') : c;
}

static int commence(const char *t, const char *debut)
{
    while (*debut) if (minuscule(*t++) != *debut++) return 0;
    return 1;
}

/* Copie t sans blancs au début ni à la fin, sans tabulations ni fins de ligne (règle des URL). */
static int nettoyer(const char *t, char *sortie, int taille)
{
    int n = 0;
    while (*t == ' ' || *t == '\t' || *t == '\n' || *t == '\r' || *t == '\f') t++;
    for (; *t; t++) {
        if (*t == '\t' || *t == '\n' || *t == '\r') continue;
        if (n >= taille - 1) return -1;
        sortie[n++] = *t;
    }
    while (n && (sortie[n - 1] == ' ' || sortie[n - 1] == '\f')) n--;
    sortie[n] = 0;
    return n;
}

/* Retire les segments « . » et « .. » de la partie chemin (avant « ? »), sur place. */
static void normaliser(char *chemin, int garde)            /* garde : les premiers segments que « .. » ne retire pas (le volume d'un fichier) */
{
    char resultat[URL_CHEMIN];
    short debuts[64];                          /* début de chaque segment gardé, pour remonter avec « .. » */
    int n = 0, nb = 0, i;
    char *requete = chemin;
    while (*requete && *requete != '?') requete++;
    const char *s = chemin;
    while (s < requete && *s == '/') {
        const char *seg = s + 1, *fin = seg;
        while (fin < requete && *fin != '/') fin++;
        int l = (int)(fin - seg), dernier = fin == requete;
        if (l == 1 && seg[0] == '.') {
            if (dernier) resultat[n++] = '/';
        } else if (l == 2 && seg[0] == '.' && seg[1] == '.') {
            if (nb > garde) n = debuts[--nb];
            if (dernier) resultat[n++] = '/';
        } else {
            if (n + 1 + l >= URL_CHEMIN - 1) break;
            if (nb < 64) debuts[nb++] = (short)n;
            resultat[n++] = '/';
            for (i = 0; i < l; i++) resultat[n++] = seg[i];
        }
        s = fin;
    }
    if (n == 0) resultat[n++] = '/';
    for (i = 0; requete[i] && n < URL_CHEMIN - 1; i++) resultat[n++] = requete[i];
    resultat[n] = 0;
    for (i = 0; i <= n; i++) chemin[i] = resultat[i];
}

/* Ajoute un octet au chemin, encodé s'il le faut ; rend 0 si le chemin est plein. */
static int ajouter(char *chemin, int *n, unsigned char c)
{
    static const char hexa[] = "0123456789ABCDEF";
    if (c == ' ' || c >= 0x80 || c < 0x20 || c == '"' || c == '<' || c == '>' || c == '`') {
        unsigned char octets[2];
        int nb = 1, i;
        if (c >= 0x80) {                       /* Latin-1 vers UTF-8 */
            octets[0] = (unsigned char)(0xC0 | (c >> 6));
            octets[1] = (unsigned char)(0x80 | (c & 0x3F));
            nb = 2;
        } else {
            octets[0] = c;
        }
        if (*n + 3 * nb >= URL_CHEMIN) return 0;
        for (i = 0; i < nb; i++) {
            chemin[(*n)++] = '%';
            chemin[(*n)++] = hexa[octets[i] >> 4];
            chemin[(*n)++] = hexa[octets[i] & 15];
        }
        return 1;
    }
    if (*n + 1 >= URL_CHEMIN) return 0;
    chemin[(*n)++] = (char)c;
    return 1;
}

/* Lit « schema://autorité/chemin » déjà nettoyée. */
static int lire_complete(struct Url *u, const char *t)
{
    if (commence(t, "http://")) { u->schema = SCHEMA_HTTP; t += 7; }
    else if (commence(t, "https://")) { u->schema = SCHEMA_HTTPS; t += 8; }
    else return URL_SCHEMA;
    const char *a = t, *fin = t;
    while (*fin && *fin != '/' && *fin != '?' && *fin != '#') fin++;
    const char *arobase = 0, *p;
    for (p = a; p < fin; p++) if (*p == '@') arobase = p;
    if (arobase) a = arobase + 1;              /* identifiants dans l'adresse : ignorés */
    if (*a == '[') return URL_INVALIDE;        /* IPv6 : le transport ne le connaît pas */
    const char *deux_points = 0;
    for (p = a; p < fin; p++) if (*p == ':') deux_points = p;
    const char *fin_hote = deux_points ? deux_points : fin;
    int n = 0;
    if (fin_hote == a) return URL_INVALIDE;
    for (p = a; p < fin_hote; p++) {
        char c = minuscule(*p);
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_'))
            return URL_INVALIDE;
        if (n >= URL_HOTE - 1) return URL_TROP_LONGUE;
        u->hote[n++] = c;
    }
    u->hote[n] = 0;
    u->port = 0;
    if (deux_points) {
        unsigned long v = 0;
        for (p = deux_points + 1; p < fin; p++) {
            if (*p < '0' || *p > '9') return URL_INVALIDE;
            v = v * 10 + (unsigned long)(*p - '0');
            if (v > 65535) return URL_INVALIDE;
        }
        if (deux_points + 1 < fin && v == 0) return URL_INVALIDE;
        u->port = (unsigned short)v;
        if ((u->schema == SCHEMA_HTTP && v == 80) || (u->schema == SCHEMA_HTTPS && v == 443)) u->port = 0;
    }
    n = 0;
    if (*fin != '/') u->chemin[n++] = '/';
    for (p = fin; *p && *p != '#'; p++)
        if (!ajouter(u->chemin, &n, (unsigned char)*p)) return URL_TROP_LONGUE;
    u->chemin[n] = 0;
    normaliser(u->chemin, 0);
    return URL_OK;
}

/* « file:///Work:Docs/page.html », « file://localhost/… » ou « file:/… », déjà nettoyée. */
static int lire_fichier(struct Url *u, const char *t)
{
    int n = 0, volume = 0;
    t += 5;
    if (t[0] == '/' && t[1] == '/') {
        t += 2;
        if (commence(t, "localhost/")) t += 9;
        if (*t != '/') return URL_INVALIDE;              /* le disque d'une autre machine */
    }
    u->schema = SCHEMA_FICHIER;
    u->hote[0] = 0;
    u->port = 0;
    u->chemin[n++] = '/';
    while (*t == '/') t++;
    for (; *t && *t != '#'; t++) {
        if (!ajouter(u->chemin, &n, (unsigned char)*t)) return URL_TROP_LONGUE;
        if (*t == '?') volume = 1;                       /* plus de volume à trouver */
        if (*t == ':' && !volume) {
            volume = 1;
            if (!ajouter(u->chemin, &n, '/')) return URL_TROP_LONGUE;
            while (t[1] == '/') t++;
        } else if (*t == '/' && !volume) {
            return URL_INVALIDE;                         /* « file:///usr/x » : pas de volume */
        }
    }
    u->chemin[n] = 0;
    if (n > 1 && !volume) return URL_INVALIDE;
    normaliser(u->chemin, 1);
    return URL_OK;
}

int url_fichier(const char *nom, struct Url *u)
{
    static const char hexa[] = "0123456789ABCDEF";
    char t[3 * URL_CHEMIN];
    const char *p = "file:///";
    int n = 0;
    while (*p) t[n++] = *p++;
    for (; *nom; nom++) {
        char c = *nom;
        if (n + 4 > (int)sizeof(t)) return URL_TROP_LONGUE;
        if (c == '%' || c == '#' || c == '?') {          /* des caractères comme les autres dans un nom */
            t[n++] = '%';
            t[n++] = hexa[c >> 4];
            t[n++] = hexa[c & 15];
        } else {
            t[n++] = c;
        }
    }
    t[n] = 0;
    return lire_fichier(u, t);
}

static int chiffre_hexa(char c)
{
    c = minuscule(c);
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

int url_nom_fichier(const char *chemin, char *nom, int taille)
{
    int n = 0, volume = 0;
    while (*chemin && *chemin != '?') {
        unsigned char c = (unsigned char)*chemin++;
        if (c == '/' && (!n || nom[n - 1] == '/' || nom[n - 1] == ':')) continue;   /* « // » remonterait d'un tiroir */
        if (c == '%' && chiffre_hexa(chemin[0]) >= 0 && chiffre_hexa(chemin[1]) >= 0) {
            c = (unsigned char)(chiffre_hexa(chemin[0]) << 4 | chiffre_hexa(chemin[1]));
            chemin += 2;
            if ((c == 0xC2 || c == 0xC3) && chemin[0] == '%' && chiffre_hexa(chemin[1]) >= 8 && chiffre_hexa(chemin[1]) < 12 && chiffre_hexa(chemin[2]) >= 0) {
                c = (unsigned char)((c & 3) << 6 | (chiffre_hexa(chemin[1]) & 3) << 4 | chiffre_hexa(chemin[2]));   /* UTF-8 vers Latin-1 */
                chemin += 3;
            }
            if (!c || c == '/') return -1;               /* un nom AmigaDOS n'en a pas */
        }
        if (c == ':') {
            if (volume) return -1;
            volume = 1;
        }
        if (n >= taille - 1) return -1;
        nom[n++] = (char)c;
    }
    while (n && nom[n - 1] == '/') n--;
    if (n >= taille || (n && !volume)) return -1;
    nom[n] = 0;
    return n;
}

/* « lettres: » au début, avant tout « / », « ? » ou « # » */
static int a_un_schema(const char *t)
{
    const char *p = t;
    if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z'))) return 0;
    while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '+' ||
           *p == '-' || *p == '.') p++;
    return *p == ':';
}

int url_lire(struct Url *u, const char *texte)
{
    char t[TAMPON];
    if (nettoyer(texte, t, TAMPON) <= 0) return URL_INVALIDE;
    if (commence(t, "file:")) return lire_fichier(u, t);
    if (a_un_schema(t) && (commence(t, "http:") || commence(t, "https:"))) return lire_complete(u, t);
    if (a_un_schema(t)) {
        /* « localhost:8080/x » n'a pas de schéma : ce qui suit les deux-points est un port */
        const char *p = t;
        while (*p != ':') p++;
        if (!(p[1] >= '0' && p[1] <= '9')) return URL_SCHEMA;
    }
    char complete[TAMPON + 8];
    const char *debut = "http://";
    int n = 0, i;
    for (i = 0; debut[i]; i++) complete[n++] = debut[i];
    for (i = 0; t[i]; i++) complete[n++] = t[i];
    complete[n] = 0;
    return lire_complete(u, complete);
}

int url_resoudre(const struct Url *base, const char *ref, struct Url *u)
{
    char t[TAMPON];
    int n = nettoyer(ref, t, TAMPON);
    if (n < 0) return URL_TROP_LONGUE;
    if (n == 0 || t[0] == '#') {
        *u = *base;
        return URL_FRAGMENT;
    }
    if (commence(t, "file:")) return base->schema == SCHEMA_FICHIER ? lire_fichier(u, t) : URL_SCHEMA;   /* PD5 (S167) */
    if (a_un_schema(t)) return lire_complete(u, t);
    if (base->schema == SCHEMA_FICHIER) {
        int n = 0, i, dernier = 0;
        if (t[0] == '/' && t[1] == '/') return URL_SCHEMA;   /* comme Chrome : le disque d'une autre machine */
        *u = *base;
        for (i = 0; u->chemin[i] && u->chemin[i] != '?'; i++) if (u->chemin[i] == '/') dernier = i;
        if (t[0] == '?') n = i;
        else if (t[0] != '/') n = dernier + 1;
        else for (n = 1; u->chemin[n] && u->chemin[n] != '/'; n++) {}   /* la racine : celle du volume */
        for (i = 0; t[i] && t[i] != '#'; i++) if (!ajouter(u->chemin, &n, (unsigned char)t[i])) return URL_TROP_LONGUE;
        u->chemin[n] = 0;
        normaliser(u->chemin, 1);
        return URL_OK;
    }
    char complete[TAMPON + URL_HOTE + URL_CHEMIN + 16];
    int k = 0, i;
    if (t[0] == '/' && t[1] == '/') {
        const char *s = base->schema == SCHEMA_HTTPS ? "https:" : "http:";
        for (i = 0; s[i]; i++) complete[k++] = s[i];
    } else {
        const char *s = base->schema == SCHEMA_HTTPS ? "https://" : "http://";
        for (i = 0; s[i]; i++) complete[k++] = s[i];
        for (i = 0; base->hote[i]; i++) complete[k++] = base->hote[i];
        if (base->port) {
            char chiffres[6];
            int nb = 0;
            unsigned v = base->port;
            do { chiffres[nb++] = (char)('0' + v % 10); v /= 10; } while (v);
            complete[k++] = ':';
            while (nb) complete[k++] = chiffres[--nb];
        }
        if (t[0] == '?') {
            for (i = 0; base->chemin[i] && base->chemin[i] != '?'; i++) complete[k++] = base->chemin[i];
        } else if (t[0] != '/') {
            int dernier = 0;
            for (i = 0; base->chemin[i] && base->chemin[i] != '?'; i++) if (base->chemin[i] == '/') dernier = i;
            for (i = 0; i <= dernier; i++) complete[k++] = base->chemin[i];
        }
    }
    for (i = 0; t[i]; i++) complete[k++] = t[i];
    complete[k] = 0;
    return lire_complete(u, complete);
}

int url_ecrire(const struct Url *u, char *sortie, int taille)
{
    const char *s = u->schema == SCHEMA_FICHIER ? "file://" : u->schema == SCHEMA_HTTPS ? "https://" : "http://";
    int n = 0, i, volume = u->schema == SCHEMA_FICHIER;
    char port[8];
    int np = 0;
    if (u->port) {
        unsigned v = u->port;
        char chiffres[6];
        int nb = 0;
        do { chiffres[nb++] = (char)('0' + v % 10); v /= 10; } while (v);
        port[np++] = ':';
        while (nb) port[np++] = chiffres[--nb];
    }
    for (i = 0; s[i]; i++) { if (n >= taille - 1) return -1; sortie[n++] = s[i]; }
    for (i = 0; u->hote[i]; i++) { if (n >= taille - 1) return -1; sortie[n++] = u->hote[i]; }
    for (i = 0; i < np; i++) { if (n >= taille - 1) return -1; sortie[n++] = port[i]; }
    for (i = 0; u->chemin[i]; i++) {
        if (volume && i && u->chemin[i] == '/' && u->chemin[i - 1] == ':') {   /* « Work:Docs » */
            volume = 0;
            continue;
        }
        if (n >= taille - 1) return -1;
        sortie[n++] = u->chemin[i];
    }
    sortie[n] = 0;
    return n;
}

int url_refresh(const char *t, int *delai, char *ref, int taille)
{
    long d = 0;
    int chiffres = 0, n = 0;
    char guillemet = 0;
    while (*t == ' ' || *t == '\t' || *t == '\n' || *t == '\r' || *t == '\f') t++;
    while (*t >= '0' && *t <= '9') {
        if (d < 99999999L) d = d * 10 + (*t - '0');
        t++;
        chiffres++;
    }
    if (!chiffres && *t != '.') return 0;
    while ((*t >= '0' && *t <= '9') || *t == '.') t++;   /* les fractions de seconde sont ignorées */
    if (*t && *t != ';' && *t != ',' && *t != ' ' && *t != '\t' && *t != '\n' && *t != '\r' && *t != '\f') return 0;
    while (*t == ' ' || *t == '\t' || *t == '\n' || *t == '\r' || *t == '\f') t++;
    if (*t == ';' || *t == ',') t++;
    while (*t == ' ' || *t == '\t' || *t == '\n' || *t == '\r' || *t == '\f') t++;
    if (commence(t, "url")) {                             /* « url = » facultatif */
        const char *u = t + 3;
        while (*u == ' ' || *u == '\t') u++;
        if (*u == '=') {
            u++;
            while (*u == ' ' || *u == '\t') u++;
            t = u;
        }
    }
    if (*t == '\'' || *t == '"') guillemet = *t++;
    while (t[n] && t[n] != guillemet) n++;
    if (!guillemet) while (n && (t[n - 1] == ' ' || t[n - 1] == '\t' || t[n - 1] == '\n' || t[n - 1] == '\r')) n--;
    if (n >= taille) return 0;
    for (chiffres = 0; chiffres < n; chiffres++) ref[chiffres] = t[chiffres];
    ref[n] = 0;
    *delai = (int)d;
    return 1;
}

int url_referent(const struct Url *page, const struct Url *cible, char *sortie, int taille)
{
    struct Url o;
    int i, n;
    if (taille > 0) sortie[0] = 0;
    if (page->schema == SCHEMA_FICHIER || cible->schema == SCHEMA_FICHIER) return 0;
    if (page->schema == SCHEMA_HTTPS && cible->schema != SCHEMA_HTTPS) return 0;
    for (i = 0; page->hote[i] && page->hote[i] == cible->hote[i]; i++) {}
    if (page->schema == cible->schema && page->port == cible->port && page->hote[i] == cible->hote[i]) {
        n = url_ecrire(page, sortie, taille);
    } else {
        o = *page;                                       /* une autre origine : la seule origine de la page */
        o.chemin[0] = '/';
        o.chemin[1] = 0;
        n = url_ecrire(&o, sortie, taille);
    }
    if (n < 0) {
        if (taille > 0) sortie[0] = 0;
        return 0;
    }
    return n;
}

/* --- les mots tapés dans la barre d'adresse (S162) --- */

static int blanc(char c) { return c == ' ' || c == '\t'; }
static int chiffre(char c) { return c >= '0' && c <= '9'; }

int url_a_chercher(const char *t)
{
    const char *fin, *p, *debut, *bout;
    int points = 0, chiffres = 1;
    while (blanc(*t)) t++;
    if (*t == '?') return 1;
    if (commence(t, "http://") || commence(t, "https://")) return 0;
    for (fin = t; *fin; fin++) {}
    while (fin > t && blanc(fin[-1])) fin--;
    if (fin == t) return 0;
    bout = fin;
    for (p = t; p < fin && *p != '/' && *p != ':'; p++) {   /* le nom de l'hôte */
        char c = minuscule(*p);
        if (!((c >= 'a' && c <= 'z') || chiffre(c) || c == '-' || c == '.' || c == '_')) return 1;
    }
    if (p == t) return 1;
    if (*p == ':' && !chiffre(p[1])) return 0;               /* un autre schéma : refusé avec son message */
    if (*p == ':') return 0;                                 /* « nas:8080 » */
    if (p - t == 9 && commence(t, "localhost")) return 0;
    if (*t == '.' || p[-1] == '.') return 1;
    for (debut = fin = t; fin < p; fin++) {
        if (*fin == '.') {
            if (fin[1] == '.') return 1;
            points++;
            debut = fin + 1;
        } else if (!chiffre(*fin)) {
            chiffres = 0;
        }
    }
    if (!points) return *p != '/' || p + 1 != bout;          /* « amiga » et « TCP/IP » se cherchent, « nas/ » s'ouvre */
    if (chiffres) return points != 3;                        /* « 3.14 », mais 192.168.0.1 */
    for (; debut < p; debut++) if (!chiffre(*debut)) return 0;
    return 1;                                                /* « os3.1 » */
}

int url_recherche(const char *modele, const char *t, char *sortie, int taille)
{
    static const char hexa[] = "0123456789ABCDEF";
    const char *fin;
    int n = 0, mis = 0;
    while (blanc(*t)) t++;
    if (*t == '?') t++;
    while (blanc(*t)) t++;
    for (fin = t; *fin; fin++) {}
    while (fin > t && blanc(fin[-1])) fin--;
    while (*modele || !mis) {
        if (!*modele || (!mis && modele[0] == '%' && modele[1] == 's')) {   /* sans %s : à la fin */
            const char *p;
            if (*modele) modele += 2;
            mis = 1;
            for (p = t; p < fin; p++) {
                unsigned char c = (unsigned char)*p, o[2];
                int nb = 1, i;
                char m = minuscule((char)c);
                if (n + 7 > taille) return -1;
                if (blanc((char)c)) { sortie[n++] = '+'; continue; }
                if ((m >= 'a' && m <= 'z') || chiffre(m) || m == '-' || m == '.' || m == '_') { sortie[n++] = (char)c; continue; }
                o[0] = c;
                if (c >= 0x80) o[0] = (unsigned char)(0xC0 | (c >> 6)), o[1] = (unsigned char)(0x80 | (c & 0x3F)), nb = 2;
                for (i = 0; i < nb; i++) {
                    sortie[n++] = '%';
                    sortie[n++] = hexa[o[i] >> 4];
                    sortie[n++] = hexa[o[i] & 15];
                }
            }
            continue;
        }
        if (n + 2 > taille) return -1;
        sortie[n++] = *modele++;
    }
    sortie[n] = 0;
    return n;
}
