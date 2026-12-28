/* scripts.c (PC) : les scripts d'une page relevée, exécutés hors ligne (sonde S173).
 *
 * scripts [options] PAGE.html > PAGE-js.html
 *   --adresse URL ; --index FICHIER : « URL <tab> fichier <tab> type » par ligne ; --largeur N, --hauteur N ; --mesure COMMANDE : la page numérotée
 *   sur son entrée, sa géométrie sur sa sortie (rendu --geometrie) ; --clic N, --sur SÉLECTEUR (un clic aussi), --valeur N=TEXTE : après le chargement, dans l'ordre ;
 *   --avance MS : le temps des minuteries (3 000) ; --patience MS ; --reseau ; --a-l-etroit ; --nu ; -v, -vv. Un résumé va sur la sortie d'erreur.
 *   --echange : le code qui dort dans un fichier ; --serre, --refus N : la place manque à chaque mesure ; --borne N : le tas n'a que N Kio, et se rend compte qu'ils baissent comme sur
 *   l'Amiga : ce que la page devient alors dépend de N, mais rien ne doit s'arrêter net. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "hote.h"
#include "image.h"
#include "masque.h"
#include "places.h"
#include "source.h"
#include "tas.h"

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

static int nu;                                          /* --nu : la page écrite une fois ses scripts oubliés (js_oublier_scripts) */
static unsigned refus, refusees;                        /* --refus N, avec --serre : une feuille relue s'arrête en chemin tous les N morceaux ; et un script sur trois est refusé une fois */
static int etroit;                                      /* --a-l-etroit : comme sur un Amiga qui manque de mémoire (js_presser) */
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
    snprintf(ligne, sizeof(ligne), "curl -sL -m 30 --compressed -A 'Mozilla/5.0 (AmigaOS; Rivage) Caravelle/0.6.1' -H @%s %s%s -w '\n%%{http_code} %%{content_type}' '%s'", champs, poste ? "--data-binary @" : "", poste ? corps : "", adresse);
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

/* Ce qui est demandé d'avance doit servir, et un billet n'être lu qu'une fois, par celui qui l'a pris : --avances le dit. */
static struct Avance { struct Avance *suivante; unsigned billet; int lue; char adresse[1]; } *avances;
static struct Avance *avance_de(unsigned billet, const char *adresse)
{
    struct Avance *a;
    for (a = avances; a && (a->billet != billet || (!billet && strcmp(a->adresse, adresse))); a = a->suivante) {}
    return a;
}
static void avance_noter(unsigned billet, const char *adresse, size_t n)
{
    struct Avance *a = malloc(sizeof(*a) + n);
    memcpy(a->adresse, adresse, n);
    a->adresse[n] = 0;
    a->billet = billet;
    a->lue = 0;
    a->suivante = avances;
    avances = a;
}
static void prevoir(void *ctx, const char *l)
{
    (void)ctx;
    while (*l) {
        size_t n = strcspn(l, "\n");
        avance_noter(0, l, n);
        l += n + (l[n] != 0);
    }
}
/* --morceaux (et --serre) : un script vient comme sur l'Amiga, en morceaux de toutes tailles, une fois sur deux dans un gzip, où rien n'est comprimé. */
static int morceaux;
static void morceler(struct ReponseJs *r)
{
    static unsigned tour;
    struct Bout **fin = (struct Bout **)&r->morceaux;
    unsigned long n = r->n, k = 0, m = 0;
    unsigned char *t = (unsigned char *)r->texte;
    if (++tour & 1) {
        unsigned char *g = malloc(n + 5 * (n / 40000 + 1) + 18);
        static const unsigned char tete[10] = {0x1F, 0x8B, 8};
        memcpy(g, tete, 10);
        m = 10;
        do {
            const unsigned long l = n - k > 40000 ? 40000 : n - k;
            g[m++] = k + l == n;                         /* un bloc stocké : sa longueur, et son complément */
            g[m++] = l & 255, g[m++] = l >> 8, g[m++] = ~l & 255, g[m++] = ~l >> 8 & 255;
            memcpy(g + m, t + k, l);
            m += l, k += l;
        } while (k < n);
        memset(g + m, 0, 4);
        for (m += 4, k = 0; k < 4; k++) g[m++] = n >> 8 * k & 255;
        free(t);
        t = g, n = m;
        r->gzip = 1;
    }
    for (k = 0; k < n; k += m) {
        struct Bout *q;
        m = 1 + (unsigned)(k * 7919 + n * 31 + tour * 104729) % 9000;
        if (m > n - k) m = n - k;
        q = malloc(sizeof(*q) + m);
        q->suivant = NULL;
        q->n = m;
        memcpy(q->o, t + k, m);
        *fin = q;
        fin = &q->suivant;
    }
    r->n = n;
    free(t);
    r->texte = NULL;
}
static int lire(void *ctx, const struct DemandeJs *d, struct ReponseJs *r)
{
    const char *adresse = d->adresse, *methode = d->methode, *genre = d->genre;
    int k, i, mieux = -1, poste = !strcmp(methode, "POST");
    struct Avance *a;
    (void)ctx;
    if (d->partir == DEMANDE_PARTIR) {
        if (avance_de(d->billet, 0)) fprintf(stderr, "billet %u donné deux fois\n", d->billet), exit(3);
        avance_noter(d->billet, adresse, strlen(adresse));
        return 1;
    }
    if (refus && d->partir == DEMANDE_LIRE && !d->billet && !strcmp(genre, "script")) {   /* un script sur trois refusé faute de place, la première fois */
        static unsigned fois;
        if (++fois % 3 == 1) {
            r->manque = 1;
            return 0;
        }
    }
    a = avance_de(d->billet, adresse);
    if (d->billet && (!a || a->lue || strcmp(a->adresse, adresse))) fprintf(stderr, "billet %u : pas le sien\n", d->billet), exit(3);
    if (a) a->lue = 1;
    if (d->partir == DEMANDE_OUBLIER) return 1;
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
            if (morceaux && r->texte && r->n && (!strcmp(genre, "script") || !strcmp(genre, "module"))) morceler(r);
            return 1;
        }
        manques++;
        if (bavard) fprintf(stderr, "absent (%s) : %.160s\n", genre, adresse);
        return 0;
    }
    lus++;
    r->etat = 200;
    r->type = index_r[k].type;
    if (morceaux && (!strcmp(genre, "script") || !strcmp(genre, "module"))) morceler(r);
    return 1;
}
static void rendre(void *ctx, struct ReponseJs *r)
{
    struct Bout *m = (struct Bout *)r->morceaux, *q;
    (void)ctx;
    for (; m; m = q) q = m->suivant, free(m);
    free(r->texte);
    r->texte = NULL, r->morceaux = NULL;
}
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
static const char *lisses, *cherche;
static int d_affilee;
static void *allouer(unsigned long n, void *ctx) { (void)ctx; return malloc(n); }
static void liberer(void *p, unsigned long n, void *ctx) { (void)ctx, (void)n; free(p); }
/* --serre : des trous de toutes tailles, comme ceux d'un tas en miettes (reserve.h, Trouer) ; chacun doit revenir par combler. */
#define TROU 0x54524F55UL
static int serre;
static void *trouer(unsigned long mini, unsigned long *n, void *ctx)
{
    static unsigned long hasard = 1;
    unsigned long *p, t;
    (void)ctx;
    hasard = hasard * 1103515245UL + 12345;
    if (!serre || !(hasard >> 16 & 7)) return NULL;
    t = mini + (hasard >> 20) % 3000;
    t = t > *n ? *n : (t + 7) & ~7UL;
    if (!(p = malloc(t + 16))) return NULL;
    *n = t;
    p[0] = TROU;
    return p + 2;
}
static void combler(void *p, void *ctx)
{
    (void)ctx;
    if (((unsigned long *)p)[-2] != TROU) fprintf(stderr, "ce n'est pas un trou\n"), exit(3);
    free((unsigned long *)p - 2);
}
static const unsigned char *face(void *ctx, int k, unsigned long *n)
{
    char nom[4096];
    (void)ctx;
    snprintf(nom, sizeof(nom), "%s/Caravelle%c%d", lisses, k >= LISSE_ETENDUE ? 'X' : 'L', k % LISSE_ETENDUE);
    return (const unsigned char *)lire_fichier(nom, n);
}
/* Les feuilles, gardées jusqu'à la fin ; à l'étroit, leur texte s'en va dès qu'elles sont lues, et revient ailleurs si on le redemande. */
static struct { char *adresse, *t; unsigned long n; int absente, relue; } feuilles[400];
static int nb_feuilles;
static const char *feuille(void *ctx, const char *adresse, unsigned long *n)
{
    struct DemandeJs d = {adresse, "GET", "", 0, "", "feuille", DEMANDE_LIRE, 0};
    struct ReponseJs r;
    int k;
    for (k = 0; k < nb_feuilles && strcmp(feuilles[k].adresse, adresse); k++) {}
    if (k == nb_feuilles) {
        memset(&r, 0, sizeof(r));
        if (k == 400 || !lire(ctx, &d, &r)) return NULL;
        feuilles[k].adresse = strdup(adresse);
        feuilles[k].t = r.texte;
        feuilles[k].n = r.n;
        nb_feuilles++;
    }
    *n = feuilles[k].n;
    return feuilles[k].absente ? feuille_absente : feuilles[k].t;
}
static int image_ici(void *ctx, const char *adresse, int chercher, int *l, int *h)   /* dans son adresse, ou dans l'index */
{
    struct DemandeJs d = {adresse, "GET", "", 0, "", "image", DEMANDE_LIRE, 0};
    struct ReponseJs r;
    unsigned long n = source_taille(adresse);
    int bon;
    memset(&r, 0, sizeof(r));
    if (n && (r.texte = malloc(n))) r.n = source_ecrire(adresse, (unsigned char *)r.texte);
    if (!n && (!chercher || !lire(ctx, &d, &r))) return 0;
    bon = r.texte && image_dimensions((const unsigned char *)r.texte, r.n, l, h);
    free(r.texte);
    return bon;
}
/* --echange : le code des fonctions jamais appelées dans un fichier, comme là où la mémoire est comptée. */
static FILE *echange;
static unsigned long echanges, repris, reprises;
static unsigned int echange_ecrire(void *ctx, const void *t, unsigned int n)
{
    unsigned int ou = (unsigned int)echanges;
    (void)ctx;
    if (!echange && !(echange = tmpfile())) return 0xFFFFFFFFu;
    if (fseek(echange, 0, SEEK_END)) return 0xFFFFFFFFu;
    if (n <= 8) {
        if (fwrite(t, 1, n, echange) != n) return 0xFFFFFFFFu;
        echanges += n;
    } else {                                             /* sans ses octets nuls, comme js/amiga.c */
        unsigned char *o = malloc(n + (n + 7) / 8);
        const unsigned long m = masque_ecrire(o, t, n);
        const int bon = fwrite(o, 1, m, echange) == m;
        free(o);
        if (!bon) return 0xFFFFFFFFu;
        echanges += m;
    }
    return ou;
}
static unsigned long pages_lues;                         /* de 1 Kio, avec les 384 dernières en mémoire : ce que fait js/amiga.c */
static void echange_page(unsigned long no)
{
    static unsigned long nos[384], ages[384], age;
    int i, vieux = 0;
    for (i = 0; i < 384 && nos[i] != no + 1; i++) if (ages[i] < ages[vieux]) vieux = i;
    if (i == 384) pages_lues++, nos[i = vieux] = no + 1;
    ages[i] = ++age;
}
static int echange_lire(void *ctx, unsigned int ou, void *t, unsigned int n)
{
    unsigned long k, m = n;
    unsigned char *o, *d = t;
    const unsigned char *p;
    (void)ctx;
    repris += n, reprises++;
    if (fseek(echange, (long)ou, SEEK_SET)) return -1;
    if (n <= 8) {
        for (k = ou >> 10; k <= (ou + n - 1) >> 10; k++) echange_page(k);
        return fread(t, 1, n, echange) != n;
    }
    o = calloc(1, n + (n + 7) / 8 + MASQUE_GROUPE);
    k = fread(o, 1, n + (n + 7) / 8, echange);
    p = masque_lire(o, o + k + MASQUE_GROUPE, &d, &m);
    for (k = ou >> 10; k <= (ou + (unsigned long)(p - o) - 1) >> 10; k++) echange_page(k);
    free(o);
    return m != 0;
}
static struct PageJs *page;
static void feuilles_lacher(int relues);
static const char *relire(void *ctx, const char *adresse, unsigned long *n)
{
    int k;
    (void)ctx;
    if (adresse[0] == 1) return page ? js_feuille(page, adresse, n) : NULL;
    for (k = 0; k < nb_feuilles && strcmp(feuilles[k].adresse, adresse); k++) {}
    if (k == nb_feuilles) return NULL;
    if (etroit && feuilles[k].absente && !mesure_reglee(ici)) feuilles_lacher(1);   /* comme js/amiga.c */
    if (feuilles[k].absente) feuilles[k].relue = 1;
    feuilles[k].absente = 0;
    *n = feuilles[k].n;
    return feuilles[k].t;
}
/* --serre : comme js/amiga.c depuis le disque, par morceaux de toutes tailles, chacun dans un bloc à lui. */
static int relire_morceaux(void *ctx, const char *adresse, long (*recevoir)(void *r, const char *t, unsigned long n, int fin), void *r)
{
    static unsigned hasard = 7, fois;
    unsigned long de = 0, a = 0, n;
    int k;
    (void)ctx;
    for (k = 0; k < nb_feuilles && strcmp(feuilles[k].adresse, adresse); k++) {}
    if (!etroit || k == nb_feuilles || !feuilles[k].absente || !feuilles[k].t) return 0;
    for (n = feuilles[k].n;;) {
        char *q;
        long lu;
        if (de && refus && ++fois % refus == 0) {          /* la mémoire a manqué en chemin : la mesure se refait, et tout y est */
            refusees++;
            return -1;
        }
        hasard = hasard * 1103515245U + 12345U;
        a = a + 300 + (hasard >> 16) % 40000;
        if (a > n) a = n;
        q = malloc(a - de + 1);
        memcpy(q, feuilles[k].t + de, a - de);
        lu = recevoir(r, q, a - de, a == n);
        free(q);
        if (a == n) return 1;
        de += (unsigned long)lu;
    }
}
static void feuilles_lacher(int relues)
{
    int k;
    for (k = 0; k < nb_feuilles; k++) {
        char *t;
        if (relues && !feuilles[k].relue) continue;
        feuilles[k].relue = 0;
        if (feuilles[k].absente || !feuilles[k].t || mesure_feuille_sert(feuilles[k].t, feuilles[k].n) || !(t = malloc(feuilles[k].n + 1))) continue;
        memcpy(t, feuilles[k].t, feuilles[k].n + 1);
        memset(feuilles[k].t, 'x', feuilles[k].n);       /* qui s'en servirait encore se verrait */
        free(feuilles[k].t);
        feuilles[k].t = t;
        feuilles[k].absente = 1;
    }
}
static unsigned long debut_ici;
static int serre;
static int ici_debut(void *ctx, const char *adresse, int largeur, int hauteur)
{
    (void)ctx;
    nb_mesures++;
    debut_ici = heure(NULL);
    if (serre && hauteur >= 0 && nb_mesures % 3 == 0) mesure_alleger(ici);
    return mesure_debut(ici, adresse, largeur, hauteur);
}
static void ici_suite(void *ctx, const char *html, unsigned long n) { (void)ctx; mesure_suite(ici, html, n); }
static void ici_lue(void *ctx) { (void)ctx; mesure_lue(ici); }
static const struct TexteMesure *ici_fin(void *ctx, int nombre, unsigned long *m)
{
    const struct TexteMesure *g = mesure_fin(ici, nombre, m);
    (void)ctx;
    if (g && etroit) feuilles_lacher(0);
    ms_mesures += heure(NULL) - debut_ici;
    return g;
}

static int nomme_ici(void *ctx, const char *adresse, const char *nom) { (void)ctx; return !ici || mesure_nomme(ici, adresse, nom); }

static int vise_ici(void *ctx, int prof, const struct Passant *p) { (void)ctx; return ici ? mesure_vise(ici, prof, p) : 0; }
static int porte_ici(void *ctx, const char *nom, const struct Passant *e, int nb, unsigned char *qui) { (void)ctx; return ici ? mesure_porte(ici, nom, e, nb, qui) : -1; }

/* --serre : jamais assez de place pour une mesure entière : avant chacune, tout ce qui peut dormir dort ; et ses règles se perdent parfois. */
static unsigned long peu(void *ctx) { (void)ctx; return 4UL << 20; }
static unsigned long trop(void *ctx) { (void)ctx; return 1UL << 30; }

/* Le tas de js/amiga.c, sur une mémoire comptée (--borne) : js_presser à 6 Mio de la fin, puis au premier refus. */
static struct Tas *tas;
static unsigned long borne = ~0UL, donne, plus_haut;
static int presses;
static unsigned long borne_libre(void *ctx) { (void)ctx; return borne - donne + (tas ? tas_pris(tas) - tas_utiles(tas) : 0); }
static unsigned long borne_besoin(void *ctx) { (void)ctx; return 3UL << 20; }
static void *tas_allouer(unsigned long n, void *ctx)
{
    const int refuse = n > borne - donne;
    void *p;
    (void)ctx;
    if (page && borne != ~0UL && ((!presses && borne - donne < 6UL << 20) || (refuse && presses < 2))) presses = refuse ? 2 : 1, js_presser(page);
    if (refuse || !(p = malloc(n))) return NULL;
    if ((donne += n) > plus_haut) plus_haut = donne;
    return p;
}
static void tas_liberer(void *p, unsigned long n, void *ctx) { (void)ctx; donne -= n; free(p); }

int main(int argc, char **argv)
{
    struct HoteJs h = {.lire = lire, .rendre = rendre, .prevoir = prevoir, .partir = 1, .journal = journal, .heure = heure, .largeur = 1702, .hauteur = 1000, .mesures = 12,
                       .memoire = 256UL << 20, .pile = 4UL << 20, .patience = 60000, .agent = "Mozilla/5.0 (AmigaOS; Rivage) Caravelle/0.6.1"};
    const char *adresse = "http://localhost/", *nom = NULL, *actes[64];
    int nb_actes = 0, i, fin, dire_avances = 0;
    long avance = 3000;
    unsigned long n, m, t0, t1;
    struct PageJs *p;
    char *t, *a;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-v")) bavard = h.bavard = 1;
        else if (!strcmp(argv[i], "--reseau")) reseau = 1;
        else if (!strcmp(argv[i], "--a-l-etroit")) etroit = 1;
        else if (!strcmp(argv[i], "--nu")) nu = 1;
        else if (!strcmp(argv[i], "-vv")) bavard = 1, h.bavard = 2;
        else if (argv[i][0] != '-') nom = argv[i];
        else if (i + 1 >= argc) return 2;
        else if (!strcmp(argv[i], "--adresse")) adresse = argv[++i];
        else if (!strcmp(argv[i], "--largeur")) h.largeur = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--heure")) h.maintenant = atof(argv[++i]) * 1000;   /* secondes depuis 1970 */
        else if (!strcmp(argv[i], "--hauteur")) h.hauteur = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--mesure")) mesure = argv[++i], h.mesurer = mesurer;
        else if (!strcmp(argv[i], "--lisses")) lisses = argv[++i];
        else if (!strcmp(argv[i], "--d-affilee")) d_affilee = 1;
        else if (!strcmp(argv[i], "--avances")) dire_avances = 1;
        else if (!strcmp(argv[i], "--sans-avance")) h.partir = 0, h.prevoir = NULL;
        else if (!strcmp(argv[i], "--borne")) borne = strtoul(argv[++i], NULL, 10) << 10, h.libre = borne_libre, h.mesure_besoin = borne_besoin;
        else if (!strcmp(argv[i], "--refus")) refus = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--morceaux")) morceaux = 1;
        else if (!strcmp(argv[i], "--serre")) h.libre = peu, h.mesure_besoin = trop, etroit = serre = morceaux = 1;
        else if (!strcmp(argv[i], "--echange")) h.echange_ecrire = echange_ecrire, h.echange_lire = echange_lire;
        else if (!strcmp(argv[i], "--cherche")) cherche = argv[++i];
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
        struct FichiersMesure f = {feuille, relire, relire_morceaux, NULL, NULL, face, NULL, allouer, liberer, 256UL << 20, trouer, combler};
        if (!(ici = mesure_ouvrir(&f, adresse, h.largeur, h.hauteur))) return 1;
        fprintf(stderr, "%lu lettres sans\n", mesure_lettres(ici, t, n));
    }
    adresse_page = adresse;
    if (ici && !h.mesurer) h.mesure_debut = ici_debut, h.mesure_suite = ici_suite, h.mesure_fin = ici_fin, h.mesure_lue = ici_lue, h.jetons = 1, h.nomme = nomme_ici, h.vise = vise_ici, h.porte = porte_ici, h.image = image_ici;
    t0 = heure(NULL);
    h.tas = tas = tas_ouvrir(tas_allouer, tas_allouer, tas_liberer, NULL);
    if (!tas || !(page = p = js_ouvrir(&h, adresse))) return 1;
    if (etroit) js_presser(p);
    fin = js_charger(p, t, n);
    if (etroit) js_presser(p);
    js_avancer(p, avance);
    t1 = heure(NULL);
    for (i = 0; i < nb_actes; i += 2) {
        const char *v = strchr(actes[i + 1], '=');
        int r;
        if (!d_affilee) free(js_html(p, &m));            /* ce que l'utilisateur voit, et ce qui s'y clique ; --d-affilee : sans l'écrire, comme une reprise (js/amiga.c, gestes) */
        r = !strcmp(actes[i], "sur") ? js_evenement(p, "clic", 0, actes[i + 1]) : js_evenement(p, actes[i], atoi(actes[i + 1]), v ? v + 1 : NULL);
        fprintf(stderr, "%s %s : %s\n", actes[i], actes[i + 1], r > 0 ? "la page change" : r ? "arrêté" : "rien");
    }
    if (cherche) {                                       /* chaque élément retrouvé d'après sa place (rendu --chemins) */
        char *c = lire_fichier(cherche, &m), *f;
        int bons = 0, tous = 0;
        free(js_html(p, &m));
        for (; c && *c; c = f + 1) {
            char *b = strchr(c, ' ');
            if (!(f = strchr(c, '\n')) || !b) break;
            *f = 0;
            tous++;
            if (js_evenement(p, "cherche", atoi(c), b + 1) > 0) bons++;
            else if (tous - bons < 6) fprintf(stderr, "pas retrouvé : %s\n", c);
        }
        fprintf(stderr, "retrouvés : %d sur %d\n", bons, tous);
    }
    if ((a = js_aller(p)) != NULL) fprintf(stderr, "aller : %s\n", a), free(a);
    if (nu) {
        const unsigned long avant = js_memoire(p) / 1024;
        js_oublier_scripts(p);
        fprintf(stderr, "nu : %lu Kio, puis %lu\n", avant, js_memoire(p) / 1024);
    }
    t = js_html(p, &m);
    fprintf(stderr, "%s : %lu octets, puis %lu ; %d fichiers lus, %d absents, %d mesures en %lu ms ; %lu Kio, %lu ms%s\n", nom, n, t ? m : 0, lus, manques, nb_mesures, ms_mesures, js_memoire(p) / 1024, t1 - t0, fin ? "" : " ; ARRÊTÉ");
    if (t && ici) fprintf(stderr, "%lu lettres\n", mesure_lettres(ici, t, m));
    if (borne != ~0UL) fprintf(stderr, "borne : %lu Kio au plus haut, %lu utiles sur %lu à la fin\n", plus_haut >> 10, tas_utiles(tas) >> 10, tas_pris(tas) >> 10);
    if (echange) fprintf(stderr, "échange : %lu Kio posés, %lu repris en %lu fois, %lu pages lues\n", echanges >> 10, repris >> 10, reprises, pages_lues);
    if (refus) fprintf(stderr, "refus : %u feuilles arrêtées en chemin\n", refusees);
    mesure_fermer(ici);
    if (t) fwrite(t, 1, m, stdout);
    free(t);
    if (dire_avances) {
        const struct Avance *q;
        for (q = avances; q; q = q->suivante) fprintf(stderr, "avance %s : %s\n", q->lue ? "lue" : "PERDUE", q->adresse);
    }
    js_fermer(p);
    tas_fermer(tas);
    return t ? 0 : 1;
}
