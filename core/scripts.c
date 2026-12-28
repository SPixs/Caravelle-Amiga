/* scripts.c : voir scripts.h (sonde S173). */
#include "scripts.h"

/* Rien d'eux ne sert à lire la page, et ils pèsent souvent plus qu'elle. Un morceau du nom de l'hôte. */
static const char *const traceurs[] = {"googletagmanager.", "google-analytics.", "googlesyndication.", "doubleclick.", "googleadservices.", "adservice.", "connect.facebook.",
    "analytics.", "hotjar.", "segment.", "clarity.ms", "matomo.", "piwik.", "chartbeat.", "scorecardresearch.", "quantserve.", "criteo.", "taboola.", "outbrain.", "amazon-adsystem.",
    "newrelic.", "nr-data.", "sentry", "bugsnag.", "datadoghq", "optimizely.", "didomi.", "cookielaw.", "onetrust.", "consensu.", "cookiebot.", "mouseflow.", "fullstory.", "pubmatic.",
    "adnxs.", "rubiconproject.", "stats.wp.", "snowplow", "plausible.", "umami.", "poool.", "batch.com", "braze", "intercom", "recaptcha", "hcaptcha", "challenges.cloudflare.",
    "privacy-center.", "tagcommander.", "trustcommander.", "abtasty.", "mediarithmics.", "usabilla.", "kameleoon.", "contentsquare.", "eulerian.", "smartadserver.", "adsafeprotected.", 0};

static int minuscule(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* Où m commence dans t[0, n), sans la casse ; -1 sans. */
static long chercher(const char *t, long n, const char *m)
{
    long i;
    int k;
    for (i = 0; i < n; i++) {
        if (minuscule(t[i]) != m[0]) continue;
        for (k = 1; m[k] && i + k < n && minuscule(t[i + k]) == m[k]; k++) {}
        if (!m[k]) return i;
    }
    return -1;
}

int scripts_traceur(const char *a, int n)
{
    long h = chercher(a, n, "//"), f;
    int k;
    if (h < 0) return 0;
    for (f = h += 2; f < n && a[f] != '/' && a[f] != '?' && a[f] != '#'; f++) {}
    for (k = 0; traceurs[k]; k++) if (chercher(a + h, f - h, traceurs[k]) >= 0) return 1;
    return 0;
}

/* La valeur de l'attribut nom dans une balise ; sa longueur, -1 sans. */
static long valeur(const char *b, long n, const char *nom, const char **v)
{
    long i = 0, d;
    char g;
    while ((d = chercher(b + i, n - i, nom)) >= 0) {
        i += d;
        for (d = 0; nom[d]; d++) {}
        if (i && (b[i - 1] == ' ' || b[i - 1] == '\n' || b[i - 1] == '\t' || b[i - 1] == '\r' || b[i - 1] == '"' || b[i - 1] == '\'')) {
            for (i += d; i < n && b[i] == ' '; i++) {}
            if (i < n && b[i] == '=') {
                for (i++; i < n && b[i] == ' '; i++) {}
                g = i < n && (b[i] == '"' || b[i] == '\'') ? b[i++] : 0;
                *v = b + i;
                for (d = 0; i + d < n && (g ? b[i + d] != g : b[i + d] > ' ' && b[i + d] != '>'); d++) {}
                return d;
            }
        } else i += d;
    }
    return -1;
}

/* Une balise <script : est-ce du JavaScript ? */
static int executable(const char *b, long f)
{
    const char *v;
    long l = valeur(b, f, "type", &v);
    return l <= 0 || chercher(v, l, "javascript") >= 0 || chercher(v, l, "ecmascript") >= 0 || (l == 6 && !chercher(v, l, "module"));
}

/* <script nomodule> : la version pour les navigateurs qui n'ont pas les modules ; elle n'est pas exécutée. */
static int d_avant_les_modules(const char *b, long f)
{
    const char *v;
    long d = chercher(b, f, "nomodule"), l;
    if (d <= 0 || (b[d - 1] != ' ' && b[d - 1] != '\n' && b[d - 1] != '\t' && b[d - 1] != '\r' && b[d - 1] != '"' && b[d - 1] != '\'')) return 0;
    l = valeur(b, f, "type", &v);
    return l != 6 || chercher(v, l, "module");
}

static int ici(const char *t, const char *m)              /* m commence-t-il là, sans la casse ? */
{
    while (*m && minuscule(*t) == *m) t++, m++;
    return !*m;
}
/* La balise suivante, d'un seul passage : où elle s'ouvre, et laquelle dans *quoi ; -1 sans. */
enum { BALISE_SCRIPT, BALISE_COMMENTAIRE };
static long balise(const char *t, long n, int *quoi)
{
    const char *p = t, *fin = t + n;
    for (; p < fin; p++) {
        if (*p != '<' || fin - p < 7) continue;
        if (p[1] == '!' && p[2] == '-' && p[3] == '-') return *quoi = BALISE_COMMENTAIRE, (long)(p - t);
        if (ici(p + 1, "script")) return *quoi = BALISE_SCRIPT, (long)(p - t);
    }
    return -1;
}

const char *scripts_suivant(const char *t, unsigned long taille, unsigned long *i, int *l)
{
    long n = (long)taille, d;
    int quoi;
    while ((d = balise(t + *i, n - (long)*i, &quoi)) >= 0) {
        const char *b, *v;
        long f = 0, k;
        *i += (unsigned long)d;
        if (quoi == BALISE_COMMENTAIRE) {                /* <!--[if lt IE 9]><script…> */
            for (*i += 4; *i + 2 < taille && !(t[*i] == '-' && t[*i + 1] == '-' && t[*i + 2] == '>'); (*i)++) {}
            continue;
        }
        b = t + (*i += 7);
        while ((long)*i + f < n && b[f] != '>') f++;
        for (*i += (unsigned long)f; *i + 8 <= taille && !(t[*i] == '<' && ici(t + *i + 1, "/script")); (*i)++) {}   /* ce qu'il écrit n'est pas la page, même s'il y nomme des scripts */
        if (*i + 8 > taille) *i = taille;
        if (!executable(b, f) || d_avant_les_modules(b, f) || (k = valeur(b, f, "src", &v)) <= 0 || scripts_traceur(v, (int)k)) continue;
        *l = (int)k;
        return v;
    }
    return 0;
}

int scripts_adresse(const struct Url *base, const char *v, int l, char *a, int taille)
{
    struct Url u;
    int k, n = 0;
    for (k = 0; k < l && n < taille - 1; k++) {
        a[n++] = v[k];
        if (v[k] == '&' && k + 4 < l && v[k + 1] == 'a' && v[k + 2] == 'm' && v[k + 3] == 'p' && v[k + 4] == ';') k += 4;
    }
    a[n] = 0;
    return k == l && url_resoudre(base, a, &u) == URL_OK && url_ecrire(&u, a, taille) > 0;
}

int scripts_utiles(const char *t, unsigned long taille)
{
    long n = (long)taille, i = 0, d;
    while ((d = chercher(t + i, n - i, "<script")) >= 0) {
        const char *b = t + (i += d + 7), *v;
        long l, f = 0;
        while (i + f < n && b[f] != '>') f++;
        i += f;
        if (!executable(b, f)) continue;
        l = valeur(b, f, "src", &v);
        if (l > 0) {
            if (!scripts_traceur(v, (int)l)) return 1;
            continue;
        }
        l = chercher(t + i, n - i, "</script");
        if (l < 0) return 0;
        for (d = 1; d < l && (unsigned char)t[i + d] <= ' '; d++) {}
        if (d >= l) continue;
        if (chercher(t + i, l, "gtag(") >= 0 || chercher(t + i, l, "gtm.start") >= 0 || chercher(t + i, l, "_paq") >= 0 || chercher(t + i, l, "googleanalytics") >= 0) continue;   /* le démarrage d'un traceur */
        return 1;
    }
    return 0;
}

/* Un dixième de perte passe toujours. Au-delà : une petite page change beaucoup avec une seule phrase ; jusqu'à 200 lettres, si la moitié au moins reste, et
   jusqu'à 40 (« Chargement… ») même sinon. Une page qui garde tout son texte et en cache moins de la moitié range ses onglets et ses menus (S182). */
int scripts_acceptable(unsigned long avant, unsigned long apres, unsigned long texte_avant, unsigned long texte_apres)
{
    unsigned long perte = apres < avant ? avant - apres : 0;
    return 10 * perte <= avant || (perte <= 200 && 2 * apres >= avant) || (perte <= 40 && apres) ||
           (2 * apres >= avant && texte_apres >= texte_avant - texte_avant / 10);
}

static int debut_de(const char *t, unsigned long n, const char *mot)
{
    unsigned long i;
    for (i = 0; mot[i]; i++) if (i >= n || (t[i] | 32) != mot[i]) return 0;
    return i < n && !((t[i] | 32) >= 'a' && (t[i] | 32) <= 'z');
}

void scripts_texte_suite(struct TexteCompte *c, const char *t, unsigned long n)
{
    static const char *const muets[] = {"style", "script", "svg", "noscript", "template", "title", 0};
    unsigned long i;
    int k;
    for (i = 0; i < n; i++) {
        const char o = t[i];
        if (c->etat == 0) {                              /* du texte */
            if (o == '<') c->etat = 1, c->n = 0, c->avant = 0;
            else c->nb += (unsigned char)o > ' ' && ((unsigned char)o & 0xC0) != 0x80;
            continue;
        }
        if (c->etat == 1) {                              /* une balise, jusqu'à « > » ; son nom d'abord */
            if (c->n < sizeof(c->nom)) c->nom[c->n++] = o;
            if (o != '>') {
                c->avant = o;
                continue;
            }
            for (k = 0; muets[k] && !debut_de(c->nom, c->n, muets[k]); k++) {}
            c->muet = (unsigned char)k;
            c->etat = muets[k] && c->avant != '/' ? 2 : 0;
            c->n = 0;
            continue;
        }
        if (o == '<') c->n = 1;                          /* le contenu d'un muet, jusqu'à sa fermante : « < » compte pour le premier signe gardé */
        else if (c->n && c->n <= sizeof(c->nom)) {
            c->nom[c->n++ - 1] = o;
            if (c->nom[0] == '/' && debut_de(c->nom + 1, c->n - 2UL, muets[c->muet])) c->etat = o == '>' ? 0 : 1, c->avant = 0, c->n = sizeof(c->nom), c->nom[0] = '/';
        }
    }
}

unsigned long scripts_texte(const char *t, unsigned long n)
{
    struct TexteCompte c = {0};
    scripts_texte_suite(&c, t, n);
    return c.nb;
}
