/* scripts.c (PC) : les scripts d'une page relevée, exécutés hors ligne (sonde S173).
 *
 * scripts [options] PAGE.html > PAGE-js.html
 *   --adresse URL ; --index FICHIER : « URL <tab> fichier <tab> type » par ligne ; --largeur N, --hauteur N ; --mesure COMMANDE : la page numérotée
 *   sur son entrée, sa géométrie sur sa sortie (rendu --geometrie) ; --clic N, --sur SÉLECTEUR (un clic aussi), --valeur N=TEXTE : après le chargement, dans l'ordre ;
 *   --avance MS : le temps des minuteries (3 000) ; --patience MS ; --reseau ; -v, -vv. Un résumé va sur la sortie d'erreur. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "hote.h"
#include "places.h"

static struct { char *url, *fichier, *type; int servi; } *index_r;
static int nb_index, manques, lus;
static const char *mesure;
static int bavard, nb_mesures;
static unsigned long ms_mesures, heure(void *ctx);

static char *lire_fichier(const char *nom, unsigned long *n)
{
    FILE *f = fopen(nom, "rb");
    char *t;
    long l;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    l = ftell(f);
    rewind(f);
    t = malloc((size_t)l + 1);
    *n = t ? fread(t, 1, (size_t)l, f) : 0;
    if (t) t[*n] = 0;
    fclose(f);
    return t;
}

static int reseau;                                      /* --reseau : ce que l'index n'a pas, par curl */
static int demander(const struct DemandeJs *d, struct ReponseJs *r)
{
    const char *adresse = d->adresse;
    static char type[200];
    char ligne[8192], *fin, corps[] = "/tmp/caravelle-corps-XXXXXX", champs[] = "/tmp/caravelle-champs-XXXXXX";
    int poste = !strcmp(d->methode, "POST"), c = mkstemp(corps), h = mkstemp(champs);
    size_t place = 1 << 16, t = 0, l;
    FILE *f;
    if (c < 0 || h < 0 || strchr(adresse, '\'') || write(c, d->corps, d->corps_n) != (ssize_t)d->corps_n || write(h, d->champs, strlen(d->champs)) < 0) return 0;
    close(c), close(h);
    snprintf(ligne, sizeof(ligne), "curl -sL -m 30 --compressed -A 'Mozilla/5.0 (AmigaOS; Rivage) Caravelle/0.5' -H @%s %s%s -w '\n%%{http_code} %%{content_type}' '%s'", champs, poste ? "--data-binary @" : "", poste ? corps : "", adresse);
    if (!(f = popen(ligne, "r"))) return 0;
    r->texte = malloc(place + 1);
    while ((l = fread(r->texte + t, 1, place - t, f)) > 0) if ((t += l) == place) r->texte = realloc(r->texte, (place *= 2) + 1);
    pclose(f);
    remove(corps), remove(champs);
    r->texte[t] = 0;
    for (fin = r->texte + t; fin > r->texte && *fin != '\n'; fin--) {}
    if (sscanf(fin, "\n%d %199[^\n]", &r->etat, type) < 1 || !r->etat) {
        free(r->texte);
        r->texte = NULL;
        return 0;
    }
    r->type = type;
    r->n = (unsigned long)(fin - r->texte);
    *fin = 0;
    return 1;
}

/* La même adresse, à l'heure près : un nombre d'au moins dix chiffres y vaut tous les autres. */
static int pareilles(const char *a, const char *b, size_t n)
{
    const char *fin = b + n;
    while (*a && b < fin) {
        size_t p = strspn(a, "0123456789"), q = strspn(b, "0123456789");
        if (p >= 10 && q >= 10) a += p, b += q;
        else if (*a++ != *b++) return 0;
    }
    return !*a && b >= fin;
}

/* Combien de mots d'au moins 24 signes de cette demande se retrouvent dans cette réponse. */
static int communs(const char *corps, const char *fichier)
{
    static const char mot[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-";
    unsigned long n;
    char *t = lire_fichier(fichier, &n), m[200];
    int c = 0;
    for (; t && corps && *(corps += strcspn(corps, mot)); corps += n) {
        n = strspn(corps, mot);
        if (n >= 24 && n < sizeof(m)) memcpy(m, corps, n), m[n] = 0, c += strstr(t, m) != NULL;
    }
    free(t);
    return c;
}

static int lire(void *ctx, const struct DemandeJs *d, struct ReponseJs *r)
{
    const char *adresse = d->adresse, *methode = d->methode, *genre = d->genre;
    int k, i, mieux = -1, poste = !strcmp(methode, "POST");
    (void)ctx;
    size_t n = strcspn(adresse, "#");                    /* sans son fragment, comme un navigateur la demande */
    for (k = 0; k < nb_index && (strncmp(index_r[k].url, adresse, n) || index_r[k].url[n]); k++) {}
    for (i = k; poste && i < nb_index; i++) {            /* la même demandée plusieurs fois : la réponse qui redit le plus de mots de la demande, puis la première */
        int c = index_r[i].servi || strncmp(index_r[i].url, adresse, n) || index_r[i].url[n] ? -1 : communs(d->corps, index_r[i].fichier);
        if (c > mieux) mieux = c, k = i;
    }
    if (mieux >= 0) index_r[k].servi = 1;
    if (k == nb_index && !poste) for (k = 0; k < nb_index && !pareilles(index_r[k].url, adresse, n); k++) {}
    if (k == nb_index && poste) {     /* une réponse enregistrée sous une autre heure, un autre tirage : la suivante de la même adresse */
        size_t q = strcspn(adresse, "?#");
        for (k = 0; k < nb_index && (index_r[k].servi || strncmp(index_r[k].url, adresse, q) || index_r[k].url[q] != '?'); k++) {}
        if (k < nb_index) index_r[k].servi = 1;
    }
    if (k == nb_index || (strcmp(methode, "GET") && strcmp(methode, "POST")) || !(r->texte = lire_fichier(index_r[k].fichier, &r->n)) || !r->n) {
        if (reseau && (!strcmp(methode, "GET") || !strcmp(methode, "POST")) && demander(d, r)) {
            lus++;
            if (bavard) fprintf(stderr, "réseau (%s) : %d %lu %s\n", genre, r->etat, r->n, adresse);
            return 1;
        }
        manques++;
        if (bavard) fprintf(stderr, "absent (%s) : %.160s\n", genre, adresse);
        return 0;
    }
    lus++;
    r->etat = 200;
    r->type = index_r[k].type;
    return 1;
}
static void rendre(void *ctx, struct ReponseJs *r) { (void)ctx; free(r->texte); r->texte = NULL; }
static void journal(void *ctx, const char *t) { (void)ctx; fprintf(stderr, "js : %s\n", t); }
static unsigned long heure(void *ctx) { struct timespec t; (void)ctx; clock_gettime(CLOCK_MONOTONIC, &t); return (unsigned long)t.tv_sec * 1000UL + (unsigned long)t.tv_nsec / 1000000UL; }

static const char *adresse_page;
static struct Mesure *ici;
static const char *mesurer(void *ctx, const char *html, unsigned long n, const char *adresse, int largeur, int hauteur, unsigned long *m)
{
    static char *g;
    char nom[] = "/tmp/caravelle-js-XXXXXX", ligne[4096];
    int fd = mkstemp(nom);
    FILE *f;
    size_t place = 1 << 16, l, t = 0;
    (void)ctx;
    unsigned long debut = heure(NULL);
    (void)largeur, (void)hauteur;
    if (adresse && strcmp(adresse, adresse_page)) {      /* un cadre : la commande n'en connaît pas la taille */
        close(fd);
        remove(nom);
        return NULL;
    }
    if (fd < 0) return NULL;
    f = fdopen(fd, "wb");
    fwrite(html, 1, n, f);
    fclose(f);
    snprintf(ligne, sizeof(ligne), "%s %s", mesure, nom);
    free(g);
    g = malloc(place + 1);
    f = popen(ligne, "r");
    while (f && (l = fread(g + t, 1, place - t, f)) > 0) if ((t += l) == place) g = realloc(g, (place *= 2) + 1);
    if (f) pclose(f);
    remove(nom);
    g[t] = 0;
    *m = t;
    nb_mesures++;
    ms_mesures += heure(NULL) - debut;
    return g;
}

/* --lisses DOSSIER : la mise en page faite ici, comme dans le programme de l'Amiga (places.h), à la place de --mesure ; ses feuilles sont celles de
   l'index ; ni polices de la page, ni tailles d'images. */
static const char *lisses;
static void *allouer(unsigned long n, void *ctx) { (void)ctx; return malloc(n); }
static void liberer(void *p, unsigned long n, void *ctx) { (void)ctx, (void)n; free(p); }
static const unsigned char *face(void *ctx, int k, unsigned long *n)
{
    char nom[4096];
    (void)ctx;
    snprintf(nom, sizeof(nom), "%s/Caravelle%c%d", lisses, k >= LISSE_ETENDUE ? 'X' : 'L', k % LISSE_ETENDUE);
    return (const unsigned char *)lire_fichier(nom, n);
}
static const char *feuille(void *ctx, const char *adresse, unsigned long *n)
{
    struct DemandeJs d = {adresse, "GET", "", 0, "", "feuille"};
    struct ReponseJs r;
    memset(&r, 0, sizeof(r));
    if (!lire(ctx, &d, &r)) return NULL;
    *n = r.n;
    return r.texte;                                      /* gardée jusqu'à la fin */
}
static unsigned long debut_ici;
static int ici_debut(void *ctx, const char *adresse, int largeur, int hauteur)
{
    (void)ctx;
    nb_mesures++;
    debut_ici = heure(NULL);
    return mesure_debut(ici, adresse, largeur, hauteur);
}
static void ici_suite(void *ctx, const char *html, unsigned long n) { (void)ctx; mesure_suite(ici, html, n); }
static const char *ici_fin(void *ctx, int nombre, unsigned long *m)
{
    const char *g = mesure_fin(ici, nombre, m);
    (void)ctx;
    ms_mesures += heure(NULL) - debut_ici;
    return g;
}

static int nomme_ici(void *ctx, const char *adresse, const char *nom) { (void)ctx; return !ici || mesure_nomme(ici, adresse, nom); }

static int vise_ici(void *ctx, int prof, const struct Passant *p) { (void)ctx; return ici ? mesure_vise(ici, prof, p) : 0; }
static int porte_ici(void *ctx, const char *nom, const struct Passant *e, int nb, unsigned char *qui) { (void)ctx; return ici ? mesure_porte(ici, nom, e, nb, qui) : -1; }

int main(int argc, char **argv)
{
    struct HoteJs h = {lire, rendre, NULL, NULL, NULL, NULL, NULL, NULL, NULL, journal, heure, NULL, NULL, 1702, 1000, 12, 256UL << 20, 4UL << 20, 60000, 0, "Mozilla/5.0 (AmigaOS; Rivage) Caravelle/0.5", NULL, 0, NULL, 0, NULL, NULL};
    const char *adresse = "http://localhost/", *nom = NULL, *actes[64];
    int nb_actes = 0, i, fin;
    long avance = 3000;
    unsigned long n, m, t0, t1;
    struct PageJs *p;
    char *t, *a;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-v")) bavard = h.bavard = 1;
        else if (!strcmp(argv[i], "--reseau")) reseau = 1;
        else if (!strcmp(argv[i], "-vv")) bavard = 1, h.bavard = 2;
        else if (argv[i][0] != '-') nom = argv[i];
        else if (i + 1 >= argc) return 2;
        else if (!strcmp(argv[i], "--adresse")) adresse = argv[++i];
        else if (!strcmp(argv[i], "--largeur")) h.largeur = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--heure")) h.maintenant = atof(argv[++i]) * 1000;   /* secondes depuis 1970 */
        else if (!strcmp(argv[i], "--hauteur")) h.hauteur = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--mesure")) mesure = argv[++i], h.mesurer = mesurer;
        else if (!strcmp(argv[i], "--lisses")) lisses = argv[++i];
        else if (!strcmp(argv[i], "--mesures")) h.mesures = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--avance")) avance = atol(argv[++i]);
        else if (!strcmp(argv[i], "--patience")) h.patience = (unsigned long)atol(argv[++i]);
        else if (!strcmp(argv[i], "--memoire")) h.memoire = (unsigned long)atol(argv[++i]) << 20;
        else if ((!strcmp(argv[i], "--clic") || !strcmp(argv[i], "--valeur") || !strcmp(argv[i], "--sur") || !strcmp(argv[i], "--defile")) && nb_actes < 63) actes[nb_actes++] = argv[i][2] == 'd' ? "defile" : argv[i][2] == 'c' ? "clic" : argv[i][2] == 's' ? "sur" : "valeur", actes[nb_actes++] = argv[++i];
        else if (!strcmp(argv[i], "--index")) {
            char *d = lire_fichier(argv[++i], &n), *l;
            for (l = d ? strtok(d, "\n") : NULL; l; l = strtok(NULL, "\n")) {
                char *f = strchr(l, '\t'), *y = f ? strchr(f + 1, '\t') : NULL;
                if (!y) continue;
                *f = *y = 0;
                index_r = realloc(index_r, (size_t)(nb_index + 1) * sizeof(*index_r));
                index_r[nb_index].url = l, index_r[nb_index].fichier = f + 1, index_r[nb_index].servi = 0, index_r[nb_index++].type = y + 1;
            }
        } else return 2;
    }
    if (!nom || !(t = lire_fichier(nom, &n))) return 2;
    if (lisses) {
        struct FichiersMesure f = {feuille, NULL, NULL, face, NULL, allouer, liberer, 256UL << 20};
        if (!(ici = mesure_ouvrir(&f, adresse, h.largeur, h.hauteur))) return 1;
        fprintf(stderr, "%lu lettres sans\n", mesure_lettres(ici, t, n));
    }
    adresse_page = adresse;
    if (ici && !h.mesurer) h.mesure_debut = ici_debut, h.mesure_suite = ici_suite, h.mesure_fin = ici_fin, h.nomme = nomme_ici, h.vise = vise_ici, h.porte = porte_ici;
    t0 = heure(NULL);
    if (!(p = js_ouvrir(&h, adresse))) return 1;
    fin = js_charger(p, t, n);
    js_avancer(p, avance);
    t1 = heure(NULL);
    for (i = 0; i < nb_actes; i += 2) {
        const char *v = strchr(actes[i + 1], '=');
        int r;
        free(js_html(p, &m));                            /* ce que l'utilisateur voit, et ce qui s'y clique */
        r = !strcmp(actes[i], "sur") ? js_evenement(p, "clic", 0, actes[i + 1]) : js_evenement(p, actes[i], atoi(actes[i + 1]), v ? v + 1 : NULL);
        fprintf(stderr, "%s %s : %s\n", actes[i], actes[i + 1], r > 0 ? "la page change" : r ? "arrêté" : "rien");
    }
    if ((a = js_aller(p)) != NULL) fprintf(stderr, "aller : %s\n", a), free(a);
    t = js_html(p, &m);
    fprintf(stderr, "%s : %lu octets, puis %lu ; %d fichiers lus, %d absents, %d mesures en %lu ms ; %lu Kio, %lu ms%s\n", nom, n, t ? m : 0, lus, manques, nb_mesures, ms_mesures, js_memoire(p) / 1024, t1 - t0, fin ? "" : " ; ARRÊTÉ");
    if (t && ici) fprintf(stderr, "%lu lettres\n", mesure_lettres(ici, t, m));
    mesure_fermer(ici);
    if (t) fwrite(t, 1, m, stdout);
    free(t);
    js_fermer(p);
    return t ? 0 : 1;
}
