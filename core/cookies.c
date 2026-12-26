/* cookies.c : les cookies reçus des sites, en mémoire seulement (cookies.h). */
#include "cookies.h"

static char minuscule(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + 'a' - 'A') : c;
}

/* Deux morceaux égaux sans tenir compte de la casse ASCII. */
static int egal(const char *a, int na, const char *b, int nb)
{
    int i;
    if (na != nb) return 0;
    for (i = 0; i < na; i++) if (minuscule(a[i]) != minuscule(b[i])) return 0;
    return 1;
}

static int longueur(const char *t)
{
    int n = 0;
    while (t[n]) n++;
    return n;
}

static int blanc(char c)
{
    return c == ' ' || c == '\t';
}

/* Ôte les blancs autour de t[0..n[. */
static void rogner(const char **t, int *n)
{
    while (*n && blanc(**t)) (*t)++, (*n)--;
    while (*n && blanc((*t)[*n - 1])) (*n)--;
}

/* --- Les dates (RFC 6265, 5.1.1) --- */

static int delimiteur(unsigned char c)
{
    return c == 0x09 || (c >= 0x20 && c <= 0x2F) || (c >= 0x3B && c <= 0x40) || (c >= 0x5B && c <= 0x60) ||
           (c >= 0x7B && c <= 0x7E);
}

static int chiffre(char c)
{
    return c >= '0' && c <= '9';
}

/* Un nombre de min à max chiffres au début de t (n caractères), suivi de rien ou d'un non-chiffre ; -1 sinon.
   *lu : les chiffres lus. */
static long nombre(const char *t, int n, int min, int max, int *lu)
{
    long v = 0;
    int i = 0;
    while (i < n && chiffre(t[i]) && i < max) v = v * 10 + (t[i++] - '0');
    if (i < min || (i < n && chiffre(t[i]))) return -1;
    *lu = i;
    return v;
}

/* Jours depuis le 1er janvier 1970 du jour civil (algorithme de Howard Hinnant), années ≥ 1601. */
static long jours_civils(long a, long m, long j)
{
    long ere, an_ere, jour_an, jour_ere;
    a -= m <= 2;
    ere = a / 400;
    an_ere = a - ere * 400;
    jour_an = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + j - 1;
    jour_ere = an_ere * 365 + an_ere / 4 - an_ere / 100 + jour_an;
    return ere * 146097 + jour_ere - 719468;
}

static int jours_du_mois(long a, long m)
{
    static const unsigned char jours[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && ((a % 4 == 0 && a % 100 != 0) || a % 400 == 0)) return 29;
    return jours[m - 1];
}

int cookies_date(const char *t, int n, unsigned long *heure)
{
    static const char mois[] = "janfebmaraprmayjunjulaugsepoctnovdec";
    long h = -1, mi = 0, s = 0, jour = -1, m = -1, an = -1;
    int i = 0;
    while (i < n) {
        int d, k, lu;
        while (i < n && delimiteur((unsigned char)t[i])) i++;
        d = i;
        while (i < n && !delimiteur((unsigned char)t[i])) i++;
        k = i - d;
        if (!k) continue;
        const char *j = t + d;
        if (h < 0) {                                   /* hh:mm:ss, chacun d'un ou deux chiffres */
            long a, b, c;
            int l1, l2, l3;
            if ((a = nombre(j, k, 1, 2, &l1)) >= 0 && l1 < k && j[l1] == ':' &&
                (b = nombre(j + l1 + 1, k - l1 - 1, 1, 2, &l2)) >= 0 && l1 + 1 + l2 < k && j[l1 + 1 + l2] == ':' &&
                (c = nombre(j + l1 + l2 + 2, k - l1 - l2 - 2, 1, 2, &l3)) >= 0) {
                h = a;
                mi = b;
                s = c;
                continue;
            }
        }
        if (jour < 0) {
            long v = nombre(j, k, 1, 2, &lu);
            if (v >= 0) {
                jour = v;
                continue;
            }
        }
        if (m < 0 && k >= 3) {
            int x;
            for (x = 0; x < 12; x++)
                if (minuscule(j[0]) == mois[3 * x] && minuscule(j[1]) == mois[3 * x + 1] &&
                    minuscule(j[2]) == mois[3 * x + 2]) break;
            if (x < 12) {
                m = x + 1;
                continue;
            }
        }
        if (an < 0) {
            long v = nombre(j, k, 2, 4, &lu);
            if (v >= 0) {
                an = v;
                continue;
            }
        }
    }
    if (an >= 70 && an <= 99) an += 1900;
    else if (an >= 0 && an <= 69) an += 2000;
    if (h < 0 || jour < 1 || jour > 31 || m < 0 || an < 1601 || h > 23 || mi > 59 || s > 59) return 0;
    if (jour > jours_du_mois(an, m)) return 0;
    {
        long j70 = jours_civils(an, m, jour);
        if (j70 < 0) *heure = 0;
        else if (j70 > 49710L) *heure = 0xFFFFFFFFUL;   /* le 7 février 2106 : au-delà de 32 bits */
        else {
            unsigned long v = (unsigned long)j70 * 86400UL + (unsigned long)(h * 3600 + mi * 60 + s);
            *heure = v > 0xFFFFFFFFUL || v < (unsigned long)j70 * 86400UL ? 0xFFFFFFFFUL : v;
        }
    }
    return 1;
}

/* --- Le jar --- */

void cookies_ouvrir(struct Cookies *j)
{
    j->nb = 0;
    j->pris = 0;
    j->ordre = 0;
    j->change = 0;
}

int cookies_nombre(const struct Cookies *j)
{
    return j->nb;
}

static const char *texte_de(const struct Cookies *j, const struct Cookie *c)
{
    return j->texte + c->debut;
}

/* Oublie le cookie k : son texte est retiré de la réserve, les suivants avancent. */
static void oublier(struct Cookies *j, int k)
{
    struct Cookie *c = &j->t[k];
    unsigned debut = c->debut, n = (unsigned)c->n_nom + c->n_valeur + c->n_domaine + c->n_chemin, i;
    for (i = debut; i + n < j->pris; i++) j->texte[i] = j->texte[i + n];
    j->pris -= n;
    for (i = 0; i < (unsigned)j->nb; i++) if (j->t[i].debut > debut) j->t[i].debut = (unsigned short)(j->t[i].debut - n);
    for (i = (unsigned)k; i + 1 < (unsigned)j->nb; i++) j->t[i] = j->t[i + 1];
    j->nb--;
}

static int expire(const struct Cookie *c, unsigned long maintenant)
{
    return !c->session && c->expire <= maintenant;
}

static void purger(struct Cookies *j, unsigned long maintenant)
{
    int k = 0;
    while (k < j->nb) {
        if (expire(&j->t[k], maintenant)) oublier(j, k);
        else k++;
    }
}

/* Le plus ancien (ordre de création le plus petit). */
static int plus_ancien(const struct Cookies *j)
{
    int k, m = 0;
    for (k = 1; k < j->nb; k++) if (j->t[k].ordre < j->t[m].ordre) m = k;
    return m;
}

/* Le domaine d (n octets, en minuscules) convient à l'hôte : égal, ou l'hôte finit par « .d ». */
static int domaine_convient(const char *hote, int nh, const char *d, int n)
{
    int i;
    if (n > nh) return 0;
    for (i = 0; i < n; i++) if (hote[nh - n + i] != d[i]) return 0;
    return n == nh || hote[nh - n - 1] == '.';
}

/* Le chemin p (n octets) convient au chemin de la demande (sans requête, nc octets) : RFC 6265, 5.1.4. */
static int chemin_convient(const char *chemin, int nc, const char *p, int n)
{
    int i;
    if (n > nc) return 0;
    for (i = 0; i < n; i++) if (chemin[i] != p[i]) return 0;
    return n == nc || p[n - 1] == '/' || chemin[n] == '/';
}

/* Le chemin de la demande, sans sa requête. */
static int sans_requete(const char *chemin)
{
    int n = 0;
    while (chemin[n] && chemin[n] != '?' && chemin[n] != '#') n++;
    return n;
}

static int octet_permis(unsigned char c)
{
    return c > 0x20 && c < 0x7F && c != ';' && c != ',';
}

static int valeur_permise(unsigned char c)
{
    return c >= 0x20 && c < 0x7F && c != ';';
}

/* Range un cookie. La place : d'abord les expirés, puis les plus anciens. */
static int poser(struct Cookies *j, const char *nom, int n_nom, const char *valeur, int n_valeur, const char *d, int n_dom, const char *chem, int n_chem,
                 int hote_seul, int securise, int session, unsigned long fin_vie, unsigned long ordre, unsigned long maintenant)
{
    int i;
    unsigned besoin = (unsigned)n_nom + (unsigned)n_valeur + (unsigned)n_dom + (unsigned)n_chem;
    if (besoin > COOKIES_OCTETS) return 0;
    if (j->nb == COOKIES_MAX || j->pris + besoin > COOKIES_OCTETS) purger(j, maintenant);
    while (j->nb && (j->nb == COOKIES_MAX || j->pris + besoin > COOKIES_OCTETS)) oublier(j, plus_ancien(j));
    struct Cookie *c = &j->t[j->nb++];
    char *o = j->texte + j->pris;
    c->debut = (unsigned short)j->pris;
    c->n_nom = (unsigned short)n_nom;
    c->n_valeur = (unsigned short)n_valeur;
    c->n_domaine = (unsigned short)n_dom;
    c->n_chemin = (unsigned short)n_chem;
    for (i = 0; i < n_nom; i++) *o++ = nom[i];
    for (i = 0; i < n_valeur; i++) *o++ = valeur[i];
    for (i = 0; i < n_dom; i++) *o++ = d[i];
    for (i = 0; i < n_chem; i++) *o++ = chem[i];
    j->pris += besoin;
    c->hote_seul = (unsigned char)hote_seul;
    c->securise = (unsigned char)securise;
    c->session = (unsigned char)session;
    c->expire = fin_vie;
    c->ordre = ordre;
    return 1;
}

/* Un seul Set-Cookie, t[0..n[. Rend 1 s'il a posé, remplacé ou effacé un cookie. */
static int recevoir_un(struct Cookies *j, const char *t, int n, const char *hote, const char *chemin, int https,
                       unsigned long maintenant, unsigned long serveur)
{
    const char *nom, *valeur, *dom = 0, *chem = 0;
    int n_nom, n_valeur, n_dom = 0, n_chem = 0, i, fin, securise = 0, a_age = 0, a_expire = 0;
    long age = 0;
    unsigned long date = 0;
    char d[128];
    int nh = longueur(hote), nc = sans_requete(chemin);
    for (fin = 0; fin < n && t[fin] != ';'; fin++) {}
    for (i = 0; i < fin && t[i] != '='; i++) {}
    if (i == fin) return 0;                               /* sans « = » : ignoré */
    nom = t;
    n_nom = i;
    valeur = t + i + 1;
    n_valeur = fin - i - 1;
    rogner(&nom, &n_nom);
    rogner(&valeur, &n_valeur);
    if (!n_nom || n_nom + 1 + n_valeur > COOKIE_MAX) return 0;
    for (i = 0; i < n_nom; i++) if (!octet_permis((unsigned char)nom[i]) || nom[i] == '=') return 0;
    for (i = 0; i < n_valeur; i++) if (!valeur_permise((unsigned char)valeur[i])) return 0;
    /* Les attributs. */
    while (fin < n) {
        const char *a = t + fin + 1, *v;
        int k, na, nv;
        for (k = fin + 1; k < n && t[k] != ';'; k++) {}
        na = k - fin - 1;
        fin = k;
        for (k = 0; k < na && a[k] != '='; k++) {}
        v = a + k + (k < na);
        nv = na - k - (k < na);
        na = k;
        rogner(&a, &na);
        rogner(&v, &nv);
        if (egal(a, na, "expires", 7)) {
            unsigned long h;
            if (cookies_date(v, nv, &h)) {
                a_expire = 1;
                date = h;
            }
        } else if (egal(a, na, "max-age", 7)) {
            int x = 0, signe = 1;
            long w = 0;
            if (nv && v[0] == '-') signe = -1, x = 1;
            if (x < nv) {
                for (; x < nv && chiffre(v[x]); x++) if (w < 100000000L) w = w * 10 + (v[x] - '0');
                if (x == nv) {
                    a_age = 1;
                    age = signe * w;
                }
            }
        } else if (egal(a, na, "domain", 6)) {
            if (nv && v[0] == '.') v++, nv--;
            dom = v;
            n_dom = nv;
        } else if (egal(a, na, "path", 4)) {
            chem = v;
            n_chem = nv;
        } else if (egal(a, na, "secure", 6)) {
            securise = 1;
        }
    }
    if (securise && !https) return 0;                     /* RFC 6265bis : pas posé en HTTP clair */
    /* Le domaine : celui de l'attribut s'il convient à l'hôte (le cookie vaut alors aussi pour ses sous-domaines) ;
       sans attribut, ou un nom sans point qui est l'hôte lui-même (localhost), l'hôte seul. */
    int hote_seul = 1;
    if (n_dom) {
        if (n_dom >= (int)sizeof(d)) return 0;
        for (i = 0; i < n_dom; i++) d[i] = minuscule(dom[i]);
        if (!domaine_convient(hote, nh, d, n_dom)) return 0;
        for (i = 0; i < n_dom && d[i] != '.'; i++) {}
        if (i < n_dom) hote_seul = 0;
        else if (n_dom != nh) return 0;                   /* un nom sans point qui n'est pas l'hôte : refusé */
    }
    if (hote_seul) {
        if (nh >= (int)sizeof(d)) return 0;
        for (i = 0; i < nh; i++) d[i] = hote[i];
        n_dom = nh;
    }
    /* Le chemin : celui de l'attribut s'il commence par « / », le dossier de la demande sinon. */
    if (!n_chem || chem[0] != '/') {
        int dernier = 0;
        for (i = 0; i < nc; i++) if (chemin[i] == '/') dernier = i;
        if (!nc || chemin[0] != '/' || !dernier) {
            chem = "/";
            n_chem = 1;
        } else {
            chem = chemin;
            n_chem = dernier;
        }
    }
    if (n_chem > 255) return 0;
    /* Expiré dès maintenant : il efface le cookie de même nom, domaine et chemin. */
    unsigned long fin_vie = 0;
    int session = !a_age && !a_expire, mort = 0;
    if (a_age) {
        if (age <= 0) mort = 1;
        else fin_vie = maintenant + (unsigned long)age < maintenant ? 0xFFFFFFFFUL : maintenant + (unsigned long)age;
    } else if (a_expire) {
        if (date <= serveur) mort = 1;                    /* la durée que donne le serveur, à notre heure (S182) */
        else fin_vie = maintenant + (date - serveur) < maintenant ? 0xFFFFFFFFUL : maintenant + (date - serveur);
    }
    unsigned long ordre = ++j->ordre;
    int k;
    for (k = 0; k < j->nb; k++) {
        const struct Cookie *c = &j->t[k];
        const char *ct = texte_de(j, c);
        if (c->n_nom == n_nom && c->n_domaine == n_dom && c->n_chemin == n_chem) {
            int x, pareil = 1;
            for (x = 0; x < n_nom && pareil; x++) pareil = ct[x] == nom[x];
            for (x = 0; x < n_dom && pareil; x++) pareil = ct[c->n_nom + c->n_valeur + x] == d[x];
            for (x = 0; x < n_chem && pareil; x++) pareil = ct[c->n_nom + c->n_valeur + n_dom + x] == chem[x];
            if (pareil) break;
        }
    }
    if (k < j->nb) {
        ordre = j->t[k].ordre;                            /* remplacé : il garde son rang */
        if (!j->t[k].session) j->change = 1;
        oublier(j, k);
        if (mort) return 1;
    } else if (mort) {
        return 0;
    }
    if (!session) j->change = 1;
    return poser(j, nom, n_nom, valeur, n_valeur, d, n_dom, chem, n_chem, hote_seul, securise, session, fin_vie, ordre, maintenant);
}

/* Une virgule sépare deux Set-Cookie joints si ce qui la suit commence par « nom= » : celle d'un Expires
   (« Sat, 19 Dec… ») est suivie d'un nombre et d'un blanc. */
static int separe(const char *t, int i, int n)
{
    int k = i + 1, d;
    while (k < n && blanc(t[k])) k++;
    d = k;
    while (k < n && octet_permis((unsigned char)t[k]) && t[k] != '=') k++;
    return k > d && k < n && t[k] == '=';
}

int cookies_recevoir(struct Cookies *j, const char *set_cookie, const char *hote, const char *chemin, int https,
                     unsigned long maintenant)
{
    return cookies_recevoir_date(j, set_cookie, hote, chemin, https, maintenant, "");
}

int cookies_recevoir_date(struct Cookies *j, const char *set_cookie, const char *hote, const char *chemin, int https,
                          unsigned long maintenant, const char *date)
{
    int n = longueur(set_cookie), debut = 0, i, faits = 0;
    unsigned long serveur;
    if (!cookies_date(date, longueur(date), &serveur)) serveur = maintenant;
    purger(j, maintenant);
    for (i = 0; i <= n; i++) {
        if (i < n && !(set_cookie[i] == ',' && separe(set_cookie, i, n))) continue;
        if (i > debut) faits += recevoir_un(j, set_cookie + debut, i - debut, hote, chemin, https, maintenant, serveur);
        debut = i + 1;
    }
    return faits;
}

int cookies_entete(const struct Cookies *j, const char *hote, const char *chemin, int https, unsigned long maintenant,
                   char *sortie, int taille)
{
    static const char debut[] = "Cookie: ";
    unsigned char choisi[COOKIES_MAX], envoye[COOKIES_MAX];
    int nh = longueur(hote), nc = sans_requete(chemin), k, n = 0, nb = 0;
    if (taille > 0) sortie[0] = 0;
    for (k = 0; k < j->nb; k++) {
        const struct Cookie *c = &j->t[k];
        const char *t = texte_de(j, c);
        const char *dom = t + c->n_nom + c->n_valeur;
        choisi[k] = !expire(c, maintenant) && (https || !c->securise) &&
                    (c->hote_seul ? c->n_domaine == nh && domaine_convient(hote, nh, dom, c->n_domaine)
                                  : domaine_convient(hote, nh, dom, c->n_domaine)) &&
                    chemin_convient(chemin, nc, dom + c->n_domaine, c->n_chemin);
        envoye[k] = 0;
    }
    for (;;) {                                            /* le suivant : chemin le plus long, puis le plus ancien */
        int m = -1, place;
        for (k = 0; k < j->nb; k++) {
            if (!choisi[k] || envoye[k]) continue;
            if (m < 0 || j->t[k].n_chemin > j->t[m].n_chemin ||
                (j->t[k].n_chemin == j->t[m].n_chemin && j->t[k].ordre < j->t[m].ordre)) m = k;
        }
        if (m < 0) break;
        envoye[m] = 1;
        const struct Cookie *c = &j->t[m];
        const char *t = texte_de(j, c);
        /* « Cookie: » ou « ; » avant, « nom=valeur », puis « \r\n » et le zéro à la fin. */
        place = (nb ? 2 : (int)sizeof(debut) - 1) + c->n_nom + 1 + c->n_valeur;
        if (n + place + 3 > taille) continue;             /* ne tient pas : pas envoyé */
        const char *s = nb ? "; " : debut;
        while (*s) sortie[n++] = *s++;
        for (k = 0; k < c->n_nom; k++) sortie[n++] = t[k];
        sortie[n++] = '=';
        for (k = 0; k < c->n_valeur; k++) sortie[n++] = t[c->n_nom + k];
        nb++;
    }
    if (!nb) return 0;
    sortie[n++] = '\r';
    sortie[n++] = '\n';
    sortie[n] = 0;
    return n;
}

int cookies_ecrire(struct Cookies *j, char *sortie, int taille, unsigned long maintenant)
{
    int k, n = 0;
    purger(j, maintenant);
    for (k = 0; k < j->nb; k++) {
        const struct Cookie *c = &j->t[k];
        const char *t = texte_de(j, c), *domaine = t + c->n_nom + c->n_valeur;
        unsigned long e = c->expire;
        char chiffres[12];
        int i, nc = 0, l = c->n_nom + c->n_valeur + c->n_domaine + c->n_chemin;
        if (c->session) continue;
        for (i = 0; i < l && t[i] != '\t' && t[i] != '\n' && t[i] != '\r'; i++) ;
        if (i < l || n + l + 22 > taille) continue;
        for (i = 0; i < c->n_domaine; i++) sortie[n++] = domaine[i];
        sortie[n++] = '\t';
        for (i = 0; i < c->n_chemin; i++) sortie[n++] = domaine[c->n_domaine + i];
        sortie[n++] = '\t';
        sortie[n++] = c->hote_seul ? 'h' : '-';
        sortie[n++] = '\t';
        sortie[n++] = c->securise ? 's' : '-';
        sortie[n++] = '\t';
        do chiffres[nc++] = (char)('0' + e % 10); while ((e /= 10) != 0);
        while (nc) sortie[n++] = chiffres[--nc];
        sortie[n++] = '\t';
        for (i = 0; i < c->n_nom; i++) sortie[n++] = t[i];
        sortie[n++] = '\t';
        for (i = 0; i < c->n_valeur; i++) sortie[n++] = t[c->n_nom + i];
        sortie[n++] = '\n';
    }
    j->change = 0;
    return n;
}

int cookies_relire(struct Cookies *j, const char *t, int n, unsigned long maintenant)
{
    int i = 0, lus = 0;
    while (i < n) {
        const char *m[7];
        int l[7], k = 0, x, bon = 1;
        unsigned long e = 0;
        m[0] = t + i;
        l[0] = 0;
        for (; i < n && t[i] != '\n'; i++) {
            if (t[i] != '\t') l[k]++;
            else if (++k > 6) k = 6, bon = 0;
            else m[k] = t + i + 1, l[k] = 0;
        }
        i++;
        if (!bon || k != 6 || !l[0] || l[0] > 255 || !l[1] || l[1] > 255 || m[1][0] != '/' || l[2] != 1 || l[3] != 1 || !l[4] || l[4] > 10 || !l[5] ||
            l[5] + l[6] + 1 > COOKIE_MAX) continue;
        for (x = 0; x < l[4] && bon; x++) {
            unsigned long v = chiffre(m[4][x]) ? (unsigned long)(m[4][x] - '0') : 10;
            bon = v < 10 && e <= (0xFFFFFFFFUL - v) / 10;
            e = e * 10 + v;
        }
        for (x = 0; x < l[5] && bon; x++) bon = octet_permis((unsigned char)m[5][x]);
        for (x = 0; x < l[6] && bon; x++) bon = valeur_permise((unsigned char)m[6][x]);
        if (bon && e > maintenant) lus += poser(j, m[5], l[5], m[6], l[6], m[0], l[0], m[1], l[1], m[2][0] == 'h', m[3][0] == 's', 0, e, ++j->ordre, maintenant);
    }
    return lus;
}
