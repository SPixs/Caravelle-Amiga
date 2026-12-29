/* hote.c : QuickJS et le DOM de dom.js, au service d'une page (hote.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hote.h"
#include "scripts.h"
#include "passant.h"
#include "quickjs/quickjs.h"
#include "dom.inc"                                       /* fait par outils/dom_inclus.py puis outils/dom_compile.c : dom_js, entites_js */

#define RANGER (16UL << 20)
struct Attente { struct Attente *suivant; struct ReponseJs r; char adresse[1]; };
#define NOEUD 14
#define PRESQUE (3UL << 20)
#define FENETRE_SCRIPT 32768                             /* d'un script en morceaux : ce qui est ouvert d'avance, et autant gardé derrière (GZIP_FENETRE) */
#define PLACE_COMPILE (10UL << 20)                       /* garder la version compilée d'un script demande jusqu'à 3 Mio d'un seul tenant : pas quand la mémoire manque */
struct PageJs {
    struct HoteJs h;
    JSRuntime *rt;
    JSContext *c;
    const char *adresse;                                 /* de la page : à l'appelant, jusqu'à js_charger */
    unsigned long debut, tout;                           /* de ce qui s'exécute ; de l'ordre */
    JSContext *cadres[8];                                /* les pages de ses cadres : un contexte chacune */
    int nb_cadres;
    int presse, etroit, tours, sommes;                           /* js_presser ; à l'étroit depuis */
    size_t endormi;                                      /* le tas, la dernière fois que des fonctions jamais appelées ont posé leur code (echange_ecrire) */
    size_t ramasse;                                      /* le tas, après le dernier ramassage fait à l'étroit */
    unsigned long total;                                 /* h.total avant les cadres */
    unsigned long compile;                               /* ms passées à compiler */
    unsigned long range;                                 /* au-delà de cette taille, ranger à nouveau */
    struct Attente *attentes;                      /* rendus par lire, pas encore exécutés */
    unsigned billets;                                    /* le dernier donné à une demande partie sans attendre */
    JSAtom noeud[NOEUD];                                    /* les champs d'un nœud de dom.js, dans l'ordre de JS_WalkNodes */
    int arrete;                                          /* le temps est écoulé : plus rien ne s'exécute */
    struct Tenue *tenues;                                /* les textes de <style> nommés aux mesures */
    unsigned mesuree;                                    /* combien de pages entières */
    unsigned long rate;                                  /* la mémoire qui restait quand une page entière n'a pas pu être mesurée ; 0 : ça va */
};

static struct PageJs *page_de(JSContext *c) { return (struct PageJs *)JS_GetContextOpaque(c); }

/* Un script qui insiste quand la mémoire manque peut y passer une minute : un navigateur, là, tue la page ; ici les scripts s'arrêtent, et elle se montre comme elle est. */
#define REFUS 2000
static unsigned refuses;
#define SOMMEIL (1UL << 20)                              /* à chaque Mio de plus, celles que personne n'a appelées depuis un moment dorment */
#define LARGE (8UL << 20)                                /* tant qu'il reste autant de place, rien ne presse ; à 4 Mio, le tas s'était déjà étalé partout quand le code s'endormait */
static uint32_t echange_ecrire(void *v, const void *t, uint32_t n) { struct PageJs *p = (struct PageJs *)v; return p->h.echange_ecrire(p->h.ctx, t, n); }
static int echange_lire(void *v, uint32_t ou, void *t, uint32_t n) { struct PageJs *p = (struct PageJs *)v; return p->h.echange_lire(p->h.ctx, ou, t, n); }
static int interrompre(JSRuntime *rt, void *v)
{
    struct PageJs *p = (struct PageJs *)v;
    if (refuses > REFUS && !p->arrete) p->arrete = 1;
    if (p->presse) {                                     /* js_presser : ici, aucun objet n'est à moitié fait */
        p->presse = 0;
        p->etroit = 1;
        JS_DropSources(rt);
        JS_RunGC(rt);
        p->ramasse = JS_MallocSize(rt);
    }
    if (p->etroit && p->h.libre && !(++p->tours & 7)) {
        const unsigned long l = p->h.libre(p->h.ctx), n = (unsigned long)JS_MallocSize(rt);
        if (n > p->ramasse + PRESQUE / 4 && l < PRESQUE) {   /* avant de manquer pour de bon */
            JS_RunGC(rt);
            p->ramasse = JS_MallocSize(rt);
        }
        if (l > PRESQUE / 2 && n + l - PRESQUE / 2 > p->h.memoire) {   /* la limite dite au départ ne savait pas ce que Caravelle rendrait */
            p->h.memoire = n + l - PRESQUE / 2;
            JS_SetMemoryLimit(rt, p->h.memoire);
        }
    }
    if (p->h.echange_ecrire && !(++p->sommes & 7)) {
        const size_t n = JS_MallocSize(rt);
        if (n < p->endormi) p->endormi = n;
        if (n > p->endormi + SOMMEIL) JS_SleepFunctions(rt, p->h.libre && p->h.libre(p->h.ctx) > LARGE ? JS_SLEEP_NONE : JS_SLEEP_IDLE), p->endormi = JS_MallocSize(rt);
    }
    if (p->h.arret && *p->h.arret) p->arrete = 2;
    if (!p->arrete) {
        unsigned long t = p->h.heure(p->h.ctx);
        if ((p->h.patience && t - p->debut > p->h.patience) || (p->h.total && t - p->tout > p->h.total)) p->arrete = 1;
    }
    return p->arrete;
}

static void dire(struct PageJs *p, const char *t) { if (p->h.journal) p->h.journal(p->h.ctx, t); }

static void dire_exception(struct PageJs *p, const char *ou)
{
    JSValue e = JS_GetException(p->c);
    const char *s = JS_ToCString(p->c, e), *q;
    char b[400];
    unsigned long n = 0;
    while (*ou && n < 100) b[n++] = *ou++;
    for (q = s; q && *q && n < sizeof(b) - 1; q++) b[n++] = *q;
    b[n] = 0;
    dire(p, b);
    if (p->h.bavard > 1 && JS_IsObject(e)) {
        JSValue t = JS_GetPropertyStr(p->c, e, "stack");
        const char *u = JS_ToCString(p->c, t);
        if (u) dire(p, u);
        JS_FreeCString(p->c, u);
        JS_FreeValue(p->c, t);
    }
    JS_FreeCString(p->c, s);
    JS_FreeValue(p->c, e);
}

static JSValue f_journal(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    const char *s = n ? JS_ToCString(c, v[0]) : 0;
    (void)t;
    if (s) dire(page_de(c), s);
    JS_FreeCString(c, s);
    return JS_UNDEFINED;
}

/* place_faire rendrait-elle quelque chose ? Le tas a repris du poids depuis la dernière fois : du code réveillé, ou neuf. */
static int alourdi(const struct PageJs *p) { return JS_MallocSize(p->rt) > p->endormi + SOMMEIL / 2; }

/* Ce que la mémoire refuse revient une fois de la place faite : sans un script, la page perdait ce qu'il apporte, et personne ne le disait. */
static void place_faire(struct PageJs *p);
static int lire(struct PageJs *p, const struct DemandeJs *d, struct ReponseJs *r)
{
    struct DemandeJs encore = *d;
    if (p->h.lire(p->h.ctx, d, r)) return 1;
    if (!r->manque || strcmp(d->methode, "GET") || !alourdi(p)) return 0;
    encore.billet = 0;                                   /* il n'a servi qu'une fois */
    place_faire(p);
    if (p->h.grand && p->h.grand(p->h.ctx) < r->manque + r->manque / 3) return 0;   /* lui, et ce qui voyage compressé : le télécharger encore ne servirait à rien */
    memset(r, 0, sizeof(*r));
    return p->h.lire(p->h.ctx, &encore, r);
}
static int lire_module(struct PageJs *p, const char *adresse, struct ReponseJs *r)
{
    struct DemandeJs d = {adresse, "GET", "", 0, "", "module", DEMANDE_LIRE, 0};
    return lire(p, &d, r);
}

/* Un script tel qu'il est venu, souvent compressé, en morceaux : l'analyseur le lit par une petite fenêtre, son texte n'est jamais entier en mémoire. */
static void *lecture_commencer(void *v)
{
    const struct ReponseJs *r = (const struct ReponseJs *)v;
    struct LectureBouts *l = (struct LectureBouts *)malloc(sizeof(*l));
    if (l) bouts_commencer(l, r->morceaux, r->gzip);
    return l;
}
static int lecture_suite(void *v, uint8_t *o, int n, int max) { return (int)bouts_lire((struct LectureBouts *)v, o, (unsigned long)n, (unsigned long)max); }

/* Le même en entier, pour qui le veut ainsi (js_free_rt) ; NULL s'il n'y a pas la place, ou s'il est abîmé. */
static char *texte_entier(JSRuntime *rt, const struct ReponseJs *r, unsigned long *n)
{
    struct LectureBouts *l = (struct LectureBouts *)lecture_commencer((void *)r);
    unsigned long place = bouts_longueur(r->morceaux, r->gzip) + 1024;
    char *t = l ? (char *)js_malloc_rt(rt, place) : 0, *g;
    long k = 0;
    *n = 0;
    while (t && (k = bouts_lire(l, (unsigned char *)t, *n, place)) > 0) {
        *n += (unsigned long)k;
        if (place - *n >= 1024) continue;
        if ((g = (char *)js_realloc_rt(rt, t, place *= 2)) == 0) js_free_rt(rt, t);
        t = g;
    }
    if (t && k < 0) js_free_rt(rt, t), t = 0;
    if (t) t[*n] = 0;
    free(l);
    return t;
}

/* __lire(adresse, méthode, corps, genre, en-têtes, billet) : [état, type, texte], ou null si rien ne viendra. Avec un billet, la réponse d'une demande déjà partie. */
static JSValue f_lire(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    struct PageJs *p = page_de(c);
    const char *s[5] = {0, 0, 0, 0, 0};
    size_t l = 0;
    struct ReponseJs r;
    struct DemandeJs d;
    JSValue a = JS_NULL;
    int k;
    (void)t;
    if (n < 5) return JS_NULL;
    for (k = 0; k < 5; k++) if (!(s[k] = JS_ToCStringLen(c, k == 2 ? &l : 0, v[k]))) return JS_EXCEPTION;
    memset(&r, 0, sizeof(r));
    d.adresse = s[0], d.methode = s[1], d.corps = s[2], d.corps_n = (unsigned long)l, d.genre = s[3], d.champs = s[4], d.partir = DEMANDE_LIRE, d.billet = 0;
    if (n > 5) {
        uint32_t b = 0;
        JS_ToUint32(c, &b, v[5]);
        d.billet = b;
    }
    if (p->h.lire && !scripts_traceur(s[0], (int)strlen(s[0])) && lire(p, &d, &r)) {
        a = JS_NewArray(c);
        JS_SetPropertyUint32(c, a, 0, JS_NewInt32(c, r.etat));
        JS_SetPropertyUint32(c, a, 1, JS_NewString(c, r.type ? r.type : ""));
        if ((r.texte || r.morceaux) && r.etat < 400 && (!strcmp(s[3], "script") || !strcmp(s[3], "module"))) {   /* son texte reste vide ; f_evaluer reconnaît l'adresse, et lit les octets sans copie : 3 Mio de script en prenaient 15 */
            struct Attente *q = (struct Attente *)malloc(sizeof(*q) + strlen(s[0]));
            JS_SetPropertyUint32(c, a, 2, JS_NewString(c, ""));
            if (q) {
                strcpy(q->adresse, s[0]);
                q->r = r;
                q->suivant = p->attentes;
                p->attentes = q;
                r.texte = 0, r.morceaux = 0;
            }
        } else if (r.morceaux) {                         /* un script lu comme des données */
            unsigned long m = 0;
            char *g = texte_entier(p->rt, &r, &m);
            JS_SetPropertyUint32(c, a, 2, JS_NewStringLen(c, g ? g : "", m));
            js_free_rt(p->rt, g);
        } else {
            JS_SetPropertyUint32(c, a, 2, JS_NewStringLen(c, r.texte ? r.texte : "", r.texte ? r.n : 0));
        }
        if (p->h.rendre) p->h.rendre(p->h.ctx, &r);
    }
    for (k = 0; k < 5; k++) JS_FreeCString(c, s[k]);
    return a;
}

/* __partir(adresse, méthode, corps, genre, en-têtes) : la demande part tout de suite, sans attendre sa réponse : le billet à donner à __lire ; 0 : à faire à son tour.
   Avec ce billet en plus : cette réponse ne sera pas lue. */
static JSValue f_partir(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    struct PageJs *p = page_de(c);
    const char *s[5] = {0, 0, 0, 0, 0};
    size_t l = 0;
    struct ReponseJs r;
    struct DemandeJs d;
    uint32_t billet = 0;
    int k;
    (void)t;
    for (k = 0; k < 5; k++) if (k >= n || !(s[k] = JS_ToCStringLen(c, k == 2 ? &l : 0, v[k]))) break;
    if (n > 5) JS_ToUint32(c, &billet, v[5]);
    if (k == 5 && !scripts_traceur(s[0], (int)strlen(s[0]))) {
        memset(&r, 0, sizeof(r));
        d.adresse = s[0], d.methode = s[1], d.corps = s[2], d.corps_n = (unsigned long)l, d.genre = s[3], d.champs = s[4];
        d.partir = billet ? DEMANDE_OUBLIER : DEMANDE_PARTIR, d.billet = billet ? billet : ++p->billets;
        billet = p->h.lire(p->h.ctx, &d, &r) ? d.billet : 0;
    }
    for (k = 0; k < 5; k++) JS_FreeCString(c, s[k]);
    return JS_NewUint32(c, billet);
}

/* __coder(texte, attribut) : &, <, > (ou &, \") et l'espace insécable en entités ; le même texte s'il n'y en a pas. */
/* Un texte en octets UTF-8, et le retour : les pages construites par React font passer leurs données par là, des mégaoctets parfois. */
static JSValue f_octets(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    size_t l;
    const char *s = JS_ToCStringLen(c, &l, v[0]);
    JSValue a[3], r;
    (void)t, (void)n;
    if (!s) return JS_EXCEPTION;
    a[0] = JS_NewArrayBufferCopy(c, (const uint8_t *)s, l);
    a[1] = a[2] = JS_UNDEFINED;
    JS_FreeCString(c, s);
    if (JS_IsException(a[0])) return a[0];
    r = JS_NewTypedArray(c, 3, (JSValueConst *)a, JS_TYPED_ARRAY_UINT8);
    JS_FreeValue(c, a[0]);
    return r;
}

static JSValue f_texte(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    size_t l, d, m, e;
    uint8_t *o;
    JSValue b = JS_GetTypedArrayBuffer(c, v[0], &d, &m, &e), r;
    (void)t, (void)n;
    if (JS_IsException(b)) return b;
    o = JS_GetArrayBuffer(c, &l, b);
    r = o && d <= l && m <= l - d ? JS_NewStringLen(c, (const char *)o + d, m) : JS_NewString(c, "");
    JS_FreeValue(c, b);
    return r;
}

/* __lu(nom d'attribut) : le cœur lit-il ses longues valeurs ? */
static JSValue f_lu(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    size_t l;
    const char *s = n ? JS_ToCStringLen(c, &l, v[0]) : 0;
    int r = s && arbre_attribut_long_lu(s, (int)l);
    (void)t;
    if (s) JS_FreeCString(c, s);
    return JS_NewBool(c, r);
}
static JSValue f_coder(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    size_t l, i;
    int large, attribut = n > 1 && JS_ToBool(c, v[1]) > 0;
    const void *s = n ? JS_FlatText(v[0], &l, &large) : 0;
    (void)t;
    if (s) {                                             /* le plus souvent, rien à changer */
        for (i = 0; i < l; i++) {
            const unsigned u = large ? ((const uint16_t *)s)[i] : ((const uint8_t *)s)[i];
            if (u == '&' || u == 0xA0 || (attribut ? u == '"' : u == '<' || u == '>')) break;
        }
        if (i == l) return JS_DupValue(c, v[0]);
    }
    return JS_EscapeText(c, n ? v[0] : JS_UNDEFINED, attribut);
}

static JSValue f_prevoir(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    struct PageJs *p = page_de(c);
    const char *s = n ? JS_ToCString(c, v[0]) : 0;
    (void)t;
    if (s) p->h.prevoir(p->h.ctx, s);
    JS_FreeCString(c, s);
    return JS_UNDEFINED;
}

/* Les scripts qu'une page dit elle-même lire : demandés ensemble, avant qu'ils ne servent un par un. */
static void page_prevoir(struct PageJs *p, const char *adresse, const char *html, unsigned long n)
{
    unsigned long i = 0;
    struct Url base;
    char a[URL_CHEMIN + URL_HOTE + 16], *l = 0, *q;
    const char *s;
    size_t m = 0, k;
    int nb;
    if (!p->h.prevoir || url_lire(&base, adresse) != URL_OK) return;
    while ((s = scripts_suivant(html, n, &i, &nb)) != 0) {
        if (!scripts_adresse(&base, s, nb, a, sizeof(a)) || !(q = (char *)realloc(l, m + (k = strlen(a)) + 2))) continue;
        l = q;
        memcpy(l + m, a, k);
        l[m + k] = '\n';
        l[m += k + 1] = 0;
    }
    if (l) p->h.prevoir(p->h.ctx, l);
    free(l);
}
static JSValue f_annoncer(JSContext *c, JSValueConst t, int n, JSValueConst *v)   /* __annoncer(la page d'un cadre, son adresse) */
{
    size_t l = 0;
    const char *s = n > 1 ? JS_ToCStringLen(c, &l, v[0]) : 0, *u = s ? JS_ToCString(c, v[1]) : 0;
    (void)t;
    if (u) page_prevoir(page_de(c), u, s, (unsigned long)l);
    JS_FreeCString(c, s);
    JS_FreeCString(c, u);
    return JS_UNDEFINED;
}

static JSValue f_nomme(JSContext *c, JSValueConst t, int n, JSValueConst *v)   /* __nomme(« .classe » ou « [attribut », adresse) */
{
    struct PageJs *p = page_de(c);
    const char *s = n > 1 ? JS_ToCString(c, v[0]) : 0, *u = s ? JS_ToCString(c, v[1]) : 0;
    int r = !u || !s[0] || p->h.nomme(p->h.ctx, u, s);
    (void)t;
    JS_FreeCString(c, s);
    JS_FreeCString(c, u);
    return JS_NewBool(c, r);
}

static JSValue f_image(JSContext *c, JSValueConst t, int n, JSValueConst *v)   /* __image(adresse, chercher) : sa largeur × 65536 + sa hauteur, 0 sans */
{
    struct PageJs *p = page_de(c);
    const char *s = n > 1 ? JS_ToCString(c, v[0]) : 0;
    int l = 0, h = 0, r = s && p->h.image(p->h.ctx, s, JS_ToBool(c, v[1]) > 0, &l, &h);
    (void)t;
    JS_FreeCString(c, s);
    return JS_NewInt32(c, r && l > 0 && h > 0 ? (l < 32767 ? l : 32767) << 16 | (h < 32767 ? h : 32767) : 0);
}

/* --- la page, à mesurer ou à montrer, écrite d'après le DOM de dom.js : ce que ferait sa fonction rendre, dix fois plus vite --- */

/* Un champ interne de dom.js, qui l'écrit « _nom » (outils/dom_inclus.py). */
#define CHAMP(nom) "\xC2\xAA" nom
enum { A_NOM, A_T, A_V, A_A, A_C, A_N, A_P, A_I, A_VAL, A_COCHE, A_CHOISI, A_F, A_SH, A_G, A_EV, A_ON, A_CLIC, A_APPUI, A_SURVOL, A_BO, A_NB };
static const char *const champs_dom[A_NB] = {CHAMP("nom"), CHAMP("t"), CHAMP("v"), CHAMP("a"), CHAMP("c"), CHAMP("n"), CHAMP("p"), CHAMP("i"), CHAMP("val"), CHAMP("coche"), "selected", CHAMP("f"), CHAMP("sh"), CHAMP("g"), CHAMP("ev"), CHAMP("on"), "onclick", "onmousedown", "onmouseover", CHAMP("bo")};
struct Ecrit {
    JSContext *c;
    JSAtom a[A_NB];
    JSValueConst rendre, numeroter;                      /* dom.js : ce qui est rare ; le numéro d'un élément qui n'en a pas */
    JSValueConst cliquable;                              /* la page à montrer : seul ce qui se clique porte un data-cvl */
    int montrer, delegue;                                /* delegue : un ancêtre de tous écoute les clics */
    const void *texte;                                   /* la classe des textes, une fois vue */
    int (*flot)(void *ctx, const char *t, unsigned long n);   /* par morceaux, à lui ; rend 0 s'il n'a plus de place. NULL : tout dans t */
    void *flot_ctx;
    char *t;
    size_t n, place;
    int manque, nombre;                                  /* le plus grand data-cvl */
    int partie;                                          /* un morceau seul ; 2 : ses nouvelles feuilles, qui ne s'écrivent qu'à part */
    int svg;                                             /* dans un dessin : tous ses attributs comptent, pour le peindre */
};
#define MORCEAU 12288                                    /* le lecteur ajoute ce qui restait du précédent, dans un tampon de 16 Kio */

static void ecrire(struct Ecrit *e, const char *t, size_t n)
{
    if (e->manque) return;
    if (e->flot && e->n + n > e->place) {
        if (!e->flot(e->flot_ctx, e->t, (unsigned long)e->n)) e->manque = 1;
        e->n = 0;
        for (; !e->manque && n > e->place; t += e->place, n -= e->place) if (!e->flot(e->flot_ctx, t, (unsigned long)e->place)) e->manque = 1;
        if (e->manque) return;
    } else if (!e->flot && e->n + n + 1 > e->place) {
        size_t p = e->place + e->place / 2 + n + 65536;
        char *q = (char *)js_realloc(e->c, e->t, p);
        if (!q) {
            e->manque = 1;
            return;
        }
        e->t = q;
        e->place = p;
    }
    memcpy(e->t + e->n, t, n);
    e->n += n;
}

/* --- Le texte d'un <style> n'accompagne pas chaque mesure : ses règles sont gardées. À sa place, l'octet 1 et un nom ; la mise en page le redemande (js_feuille) s'il lui faut le lire. --- */
#define JETON 1024                                       /* au moins autant de lettres */
struct Tenue { struct Tenue *suivante; JSValue s; const void *p; const char *utf; char nom[28]; int entier; unsigned vue; };   /* p : les lettres de s, qui ne changent pas ; entier : on relit son texte à chaque fois */
static unsigned long cle_latin1(const unsigned char *t, size_t n)   /* moteur_cle_texte de ces lettres en UTF-8, sans les convertir : une feuille fait parfois 90 Kio */
{
    unsigned long l = (unsigned long)n, cle;
    size_t i;
    for (i = 0; i < n; i++) l += t[i] >> 7;
    cle = l * 16777619u;
    for (i = 0; i < n; i++) {
        if (t[i] < 0x80) cle = (cle ^ t[i]) * 16777619u;
        else cle = (((cle ^ (0xC0u | t[i] >> 6)) * 16777619u) ^ (0x80u | (t[i] & 63))) * 16777619u;
    }
    return cle;
}
static int assez(void *ctx, const void *t, size_t n, int large) { (void)ctx, (void)t, (void)large; return n >= JETON; }
static struct Tenue *tenue_de(JSContext *c, JSValueConst s)   /* NULL : à écrire en entier */
{
    struct PageJs *p = page_de(c);
    struct Tenue *q, **ou;
    size_t n, l;
    int large;
    char nom[28];
    const char *u = 0;
    const unsigned char *t = p->h.jetons ? (const unsigned char *)JS_FlatText(s, &n, &large) : 0;
    if (!t && p->h.jetons && JS_WalkText(s, assez, 0) > 0) t = (const unsigned char *)JS_VALUE_GET_PTR(s), large = 1, n = JETON;   /* en morceaux : c'est lui qui le désigne */
    if (!t || n < JETON) return 0;
    for (q = p->tenues; q && q->p != (const void *)t; q = q->suivante) {}
    if (!q) {
        if (!large) l = n;
        else if (!(u = JS_ToCStringLen(c, &l, s))) {
            JS_FreeValue(c, JS_GetException(c));
            return 0;
        }
        snprintf(nom, sizeof(nom), "\001%lx ", large ? moteur_cle_texte(u, (unsigned long)l) : cle_latin1(t, n));
        for (q = p->tenues; q && strcmp(q->nom, nom); q = q->suivante) {}   /* le même, recollé */
        if (!q) {
            if (!(q = (struct Tenue *)js_mallocz(c, sizeof(*q)))) {
                if (u) JS_FreeCString(c, u);
                return 0;
            }
            q->s = JS_UNDEFINED;
            strcpy(q->nom, nom);
            for (ou = &p->tenues; *ou; ou = &(*ou)->suivante) {}
            *ou = q;
            q->entier = mesure_feuille_sert(large ? u : (const char *)t, (unsigned long)l);   /* sa syntaxe est en ASCII */
        }
        if (u) JS_FreeCString(c, u);
        JS_FreeValue(c, q->s);
        q->s = JS_DupValue(c, s);
        q->p = t;
    }
    q->vue = p->mesuree;
    return q->entier ? 0 : q;
}
static void tenues_finir(struct PageJs *p, unsigned garder)   /* après une mesure : ses copies, et celles qu'on n'a plus vues depuis longtemps */
{
    struct Tenue **ou = &p->tenues, *q;
    while ((q = *ou) != 0) {
        if (q->utf) JS_FreeCString(p->c, q->utf);
        q->utf = 0;
        if (garder && p->mesuree - q->vue < garder) {
            ou = &q->suivante;
            continue;
        }
        *ou = q->suivante;
        JS_FreeValue(p->c, q->s);
        js_free(p->c, q);
    }
}
const char *js_feuille(struct PageJs *p, const char *jeton, unsigned long *n)
{
    struct Tenue *q;
    size_t l;
    for (q = p->tenues; q && strcmp(q->nom, jeton); q = q->suivante) {}
    if (!q) return 0;
    if (q->utf) JS_FreeCString(p->c, q->utf);
    if (!(q->utf = JS_ToCStringLen(p->c, &l, q->s))) {
        JS_FreeValue(p->c, JS_GetException(p->c));
        return 0;
    }
    *n = (unsigned long)l;
    return q->utf;
}
static JSValue f_jeton(JSContext *c, JSValueConst t, int n, JSValueConst *v)   /* __jeton(texte d'un <style>) : ce qu'il faut écrire à sa place dans une page à mesurer */
{
    struct Tenue *q = n ? tenue_de(c, v[0]) : 0;
    (void)t;
    return q ? JS_NewString(c, q->nom) : n ? JS_DupValue(c, v[0]) : JS_UNDEFINED;
}

/* Un texte tel que QuickJS le tient, en UTF-8. code : 0 : tel quel ; 1 : un texte ; 2 : un attribut (comme f_coder). */
static void ecrire_texte(struct Ecrit *e, const void *o, size_t n, int large, int code)
{
    const unsigned char *s = (const unsigned char *)o;
    const uint16_t *w = (const uint16_t *)o;
    size_t i, d = 0;
    for (i = 0; i < n; i++) {
        unsigned c = large ? w[i] : s[i];
        const char *x = 0;
        char u[5];
        if (c > '>' && c < 0x80) {
            if (!large) continue;
        } else if (code && c < 0x80) {
            x = c == '&' ? "&amp;" : code == 2 ? c == '"' ? "&quot;" : 0 : c == '<' ? "&lt;" : c == '>' ? "&gt;" : 0;
        } else if (code && c == 0xA0)
            x = "&nbsp;";
        if (!x) {
            int k = 0;
            if (c < 0x80) {
                if (!large) continue;
                u[k++] = (char)c;
            } else {
                if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && w[i + 1] >= 0xDC00 && w[i + 1] < 0xE000) c = 0x10000 + ((c & 0x3FF) << 10 | (w[++i] & 0x3FF));
                if (c < 0x800) u[k++] = (char)(0xC0 | c >> 6);
                else {
                    if (c < 0x10000) u[k++] = (char)(0xE0 | c >> 12);
                    else u[k++] = (char)(0xF0 | c >> 18), u[k++] = (char)(0x80 | (c >> 12 & 63));
                    u[k++] = (char)(0x80 | (c >> 6 & 63));
                }
                u[k++] = (char)(0x80 | (c & 63));
            }
            u[k] = 0;
            x = u;
        }
        if (!large) ecrire(e, (const char *)s + d, i - d);
        ecrire(e, x, strlen(x));
        d = i + 1;
    }
    if (!large) ecrire(e, (const char *)s + d, n - d);
}

/* Un texte en morceaux s'écrit morceau par morceau : le recoller demande une place d'un seul tenant, qui n'existe pas toujours. */
struct Suite { struct Ecrit *e; int code; };
static int paire_coupee(void *ctx, const void *t, size_t n, int large) { (void)ctx; return large && (((const uint16_t *)t)[n - 1] & 0xFC00) == 0xD800; }
static int ecrire_suite(void *ctx, const void *t, size_t n, int large)
{
    struct Suite *s = (struct Suite *)ctx;
    ecrire_texte(s->e, t, n, large, s->code);
    return s->e->manque;
}
static void ecrire_js(struct Ecrit *e, JSValueConst v, int code)   /* 0 : tel quel ; 1 : un texte ; 2 : un attribut ; 3 : du HTML, ses numéros comptés */
{
    size_t n;
    int large;
    const void *o = code == 3 ? 0 : JS_FlatText(v, &n, &large);
    const char *s;
    JSValue w;
    if (o) {
        ecrire_texte(e, o, n, large, code);
        return;
    }
    if ((code != 3 || e->montrer) && !JS_WalkText(v, paire_coupee, 0)) {   /* code 3 : les numéros ne servent qu'aux mesures */
        struct Suite s = {e, code == 3 ? 0 : code};
        JS_WalkText(v, ecrire_suite, &s);
        return;
    }
    w = JS_ToString(e->c, v);                            /* un texte en morceaux, un nombre */
    if (code != 3 && (o = JS_FlatText(w, &n, &large)) != 0) {
        ecrire_texte(e, o, n, large, code);
    } else if ((s = JS_ToCStringLen(e->c, &n, w)) != 0) {
        const char *q = s;
        while ((q = strstr(q, "data-cvl=\"")) != 0) {
            int i = atoi(q += 10);
            if (i > e->nombre) e->nombre = i;
        }
        ecrire(e, s, n);
        JS_FreeCString(e->c, s);
    } else
        e->manque = 1;
    JS_FreeValue(e->c, w);
}

static JSValue champ(struct Ecrit *e, JSValueConst n, int k) { return JS_DupValue(e->c, JS_OwnField(n, e->a[k])); }
static int a_champ(struct Ecrit *e, JSValueConst n, int k) { return !JS_IsUndefined(JS_OwnField(n, e->a[k])); }
static int un_de(const char *t, const char *liste)       /* « |a|b|c| » */
{
    const char *p = liste + 1, *q;
    while (*p) {
        for (q = t; *q && *q == *p; q++, p++) {}
        if (!*q && *p == '|') return 1;
        while (*p != '|') p++;
        p++;
    }
    return 0;
}

static void ecrire_noeuds(struct Ecrit *e, JSValueConst premier, int brut, int prof);

/* Se clique-t-il ? 0 : non, à coup sûr ; 1 : à dom.js de le dire. attributs : un de ses attributs peut le rendre cliquable. */
static int peut_se_cliquer(struct Ecrit *e, JSValueConst n, const char *b, int attributs)
{
    return attributs || un_de(b, e->delegue ? "|input|select|textarea|summary|button|label|a|" : "|input|select|textarea|summary|button|") || a_champ(e, n, A_EV) ||
           a_champ(e, n, A_ON) || a_champ(e, n, A_CLIC) || a_champ(e, n, A_APPUI) || a_champ(e, n, A_SURVOL);
}
static int attribut_clic(const struct Ecrit *e, const char *q)
{
    if (q[0] == 'o' && q[1] == 'n') return !strcmp(q, "onclick") || !strcmp(q, "onmousedown") || !strcmp(q, "onmouseover");
    return e->delegue && (!strcmp(q, "style") || !strcmp(q, "role") || !strncmp(q, "data-", 5) || !strncmp(q, "aria-", 5));
}

static void ecrire_element(struct Ecrit *e, JSValueConst n, const char *b, int prof)
{
    JSContext *c = e->c;
    JSValue a, v, w;
    JSValueConst x;
    JSAtom nom;
    uint32_t k = 0;
    char num[24];
    const int dessin = !strcmp(b, "svg");
    int attributs = 0, numero = !e->montrer, vide = 0, tape = 0;
    if (un_de(b, "|script|noscript|template|") || (e->partie == 1 && un_de(b, "|style|link|"))) return;
    if (a_champ(e, n, A_SH) || (a_champ(e, n, A_F) && !strcmp(b, "style")) || (e->montrer && a_champ(e, n, A_G)) || un_de(b, "|slot|head|") || prof > 200) {
        JSValue z[2] = {JS_DupValue(c, n), JS_NewBool(c, !e->montrer)};
        v = JS_Call(c, e->rendre, JS_UNDEFINED, 2, z);
        JS_FreeValue(c, z[0]);
        if (JS_IsException(v)) e->manque = 1;
        else ecrire_js(e, v, e->montrer ? 0 : 3);
        JS_FreeValue(c, v);
        return;
    }
    e->svg += dessin;
    ecrire(e, "<", 1);
    ecrire(e, b, strlen(b));
    a = champ(e, n, A_A);
    v = champ(e, n, A_VAL);
    w = champ(e, n, A_COCHE);
    while (!e->manque && (nom = JS_NextField(a, &k, &x)) != JS_ATOM_NULL) {
        const char *u = JS_AtomText8(c, nom), *q = u ? u : JS_AtomToCString(c, nom);
        if (!q) {
            e->manque = 1;
            break;
        }
        if (e->montrer && !attributs) attributs = attribut_clic(e, q);
        if (!(q[0] == 'o' && q[1] == 'n') && !(q[0] == 'd' && !strcmp(q, "data-cvl")) && !(q[0] == 's' && (!strcmp(q, "srcdoc") || (!strcmp(q, "selected") && !strcmp(b, "option")))) &&
            !(q[0] == 'v' && !strcmp(q, "value") && !JS_IsUndefined(v)) && !(q[0] == 'c' && !strcmp(q, "checked") && !JS_IsUndefined(w))) {
            size_t l;
            int large;
            if (JS_FlatText(x, &l, &large) && l > ATTRIBUT_LONG && !(e->svg && e->montrer) &&
                (!arbre_attribut_long_lu(q, (int)strlen(q)) || (!e->montrer && un_de(q, "|name|value|content|title|")))) {
                if (!u) JS_FreeCString(c, q);
                continue;
            }
            ecrire(e, " ", 1);
            ecrire(e, q, strlen(q));
            ecrire(e, "=\"", 2);
            ecrire_js(e, x, 2);
            ecrire(e, "\"", 1);
        }
        if (!u) JS_FreeCString(c, q);
    }
    JS_FreeValue(c, a);
    if (!strcmp(b, "input")) {
        if (!JS_IsUndefined(v)) {
            ecrire(e, " value=\"", 8);
            ecrire_js(e, v, 2);
            ecrire(e, "\"", 1);
        }
        if (JS_ToBool(c, w) > 0) ecrire(e, " checked", 8);
    } else if (!strcmp(b, "textarea")) {
        tape = !JS_IsUndefined(v);                       /* ce qu'on y a écrit, à la place de son contenu */
    } else if (!strcmp(b, "option")) {
        JSValue z = JS_GetProperty(c, n, e->a[A_CHOISI]);
        if (JS_ToBool(c, z) > 0) ecrire(e, " selected", 9);
        JS_FreeValue(c, z);
    }
    JS_FreeValue(c, v);
    JS_FreeValue(c, w);
    if (e->montrer && peut_se_cliquer(e, n, b, attributs)) {
        JSValue z[1] = {JS_DupValue(c, n)};
        v = JS_Call(c, e->cliquable, JS_UNDEFINED, 1, z);
        JS_FreeValue(c, z[0]);
        if (JS_IsException(v)) e->manque = 1;
        numero = JS_ToBool(c, v) > 0;
        JS_FreeValue(c, v);
    }
    if (e->partie && !JS_IsUndefined(x = JS_OwnField(n, e->a[A_BO]))) {   /* il n'a pas changé : une boîte de sa taille, vide */
        ecrire(e, " data-cvl-boite=\"", 17);
        ecrire_js(e, x, 0);
        ecrire(e, "\"", 1);
        vide = 1;
    }
    if (!numero) {
        ecrire(e, ">", 1);
        goto dedans;
    }
    v = champ(e, n, A_I);
    if (JS_IsUndefined(v)) {
        JSValue z[1] = {JS_DupValue(c, n)};
        v = JS_Call(c, e->numeroter, JS_UNDEFINED, 1, z);
        JS_FreeValue(c, z[0]);
    }
    {
        int32_t i = 0;
        if (JS_IsException(v)) e->manque = 1;
        else JS_ToInt32(c, &i, v);
        if (i > e->nombre) e->nombre = i;
        {                                                /* des milliers par mesure : pas de printf */
            char *f = num + sizeof(num), *q = f;
            uint32_t r = (uint32_t)i;
            *--q = '>', *--q = '"';
            do *--q = (char)('0' + r % 10); while (r /= 10);
            ecrire(e, " data-cvl=\"", 11);
            ecrire(e, q, (unsigned long)(f - q));
        }
    }
    JS_FreeValue(c, v);
dedans:
    if (un_de(b, "|area|base|br|col|embed|hr|img|input|link|meta|param|source|track|wbr|")) return;
    if (tape) {
        v = champ(e, n, A_VAL);
        ecrire_js(e, v, 1);
        JS_FreeValue(c, v);
    }
    v = vide || tape ? JS_UNDEFINED : champ(e, n, A_C);
    if (!e->montrer && JS_IsObject(v) && !strcmp(b, "style") && !JS_IsObject(JS_OwnField(v, e->a[A_N]))) {
        const struct Tenue *q = tenue_de(c, JS_OwnField(v, e->a[A_V]));
        if (q) {
            ecrire(e, q->nom, strlen(q->nom));
            JS_FreeValue(c, v);
            v = JS_UNDEFINED;
        }
    }
    ecrire_noeuds(e, v, un_de(b, "|style|xmp|iframe|noembed|noframes|"), prof + 1);
    JS_FreeValue(c, v);
    ecrire(e, "</", 2);
    ecrire(e, b, strlen(b));
    ecrire(e, ">", 1);
    e->svg -= dessin;
}

static void ecrire_noeuds(struct Ecrit *e, JSValueConst premier, int brut, int prof)   /* et ses frères */
{
    JSContext *c = e->c;
    JSValue n = JS_DupValue(c, premier), s, v;
    while (JS_IsObject(n) && !e->manque) {
        v = champ(e, n, A_NOM);
        if (JS_IsString(v)) {
            size_t l;
            int large;
            const char *u = (const char *)JS_FlatText(v, &l, &large), *b = u && !large ? u : JS_ToCString(c, v);
            if (b) ecrire_element(e, n, b, prof);
            else e->manque = 1;
            if (b != u) JS_FreeCString(c, b);
        } else {
            int32_t t = 3;
            JSValue x;
            if (JS_PrototypeOf(n) != e->texte) {
                x = JS_GetProperty(c, n, e->a[A_T]);
                JS_ToInt32(c, &t, x);
                JS_FreeValue(c, x);
                if (t == 3) e->texte = JS_PrototypeOf(n);
            }
            if (t == 3) {
                x = champ(e, n, A_V);
                ecrire_js(e, x, brut ? 0 : 1);
                JS_FreeValue(c, x);
            }
        }
        JS_FreeValue(c, v);
        s = champ(e, n, A_N);
        JS_FreeValue(c, n);
        n = s;
    }
    JS_FreeValue(c, n);
}

/* Un morceau de page seul : la balise de chacun de ses ancêtres, du premier au dernier, puis lui. */
static void ecrire_chaine(struct Ecrit *e, JSValueConst n, JSValueConst larges, uint32_t prof)   /* larges : celle de chacun, en 64es, du plus proche au plus lointain ; vide : tels quels */
{
    JSValueConst p = JS_OwnField(n, e->a[A_P]), nom = JS_OwnField(n, e->a[A_NOM]), a = JS_OwnField(n, e->a[A_A]), x;
    size_t l;
    int large;
    const char *b = (const char *)JS_FlatText(nom, &l, &large), *q;
    uint32_t k = 0;
    int32_t l0 = 0;
    char boite[48];
    JSAtom t;
    if (!b || large || prof > 300) return;
    if (JS_IsObject(p)) ecrire_chaine(e, p, larges, prof + 1);
    ecrire(e, "<", 1);
    ecrire(e, b, l);
    while ((t = JS_NextField(a, &k, &x)) != JS_ATOM_NULL) {
        if (!(q = JS_AtomText8(e->c, t)) || (q[0] == 'o' && q[1] == 'n') || !strncmp(q, "data-cvl", 8) || !strcmp(q, "srcdoc")) continue;
        ecrire(e, " ", 1);
        ecrire(e, q, strlen(q));
        ecrire(e, "=\"", 2);
        ecrire_js(e, x, 2);
        ecrire(e, "\"", 1);
    }
    {
        JSValue w = JS_GetPropertyUint32(e->c, larges, prof);
        if (JS_IsNumber(w) && !JS_ToInt32(e->c, &l0, w)) snprintf(boite, sizeof(boite), " data-cvl-boite=\"c%d\"", l0 > 0 ? (int)l0 : 1), ecrire(e, boite, strlen(boite));
        JS_FreeValue(e->c, w);
    }
    ecrire(e, ">", 1);
}

static void ranger(struct PageJs *p, int fini);
static void rendre_octets(JSRuntime *rt, void *ctx, void *p) { (void)ctx; js_free_rt(rt, p); }
static int vers_mesure(void *ctx, const char *t, unsigned long n)
{
    const struct HoteJs *h = (const struct HoteJs *)ctx;
    h->mesure_suite(h->ctx, t, n);
    return 1;
}
/* Celle d'une page entière reste en morceaux, des lignes entières dans chacun : [les textes, la place de chaque numéro, plus un]. Le texte 0 à 4095 de la place, le morceau au-dessus :
   chacun tient dans une arène de quickjs, là où un texte de 200 Kio ne trouverait plus de place. */
#define LIGNES 4060
#define LIGNE 560                                        /* plus qu'une ligne (geometrie.c) */
#define DANS 12
static int lignes_poser(JSContext *c, JSValue l, uint32_t nb, const char *zone, int n)
{
    char *t;
    JSValue s = JS_NewLatin1(c, (size_t)n, &t);
    if (JS_IsException(s)) return 0;
    memcpy(t, zone, (size_t)n);
    return JS_SetPropertyUint32(c, l, nb, s) >= 0;
}
static JSValue lignes_mesure(JSContext *c, const struct TexteMesure *q, unsigned long m, int nombre)
{
    JSValue r, l = JS_NewArray(c), x[3];
    int32_t *places = (int32_t *)js_mallocz(c, ((size_t)nombre + 1) * sizeof(*places));
    char *zone = (char *)js_malloc(c, LIGNES);
    int n = 0, debut = 1, no = 0, max = 0, bon = places && zone && !JS_IsException(l);   /* debut : au début d'une ligne, ou dans son numéro */
    uint32_t nb = 0;
    unsigned long k = 0;
    for (; bon && k < m; k += q->n, q = q->suivant) {
        const char *o = q->t, *fin = o + (q->n < m - k ? q->n : m - k);
        while (o < fin) {
            if (debut) {
                if (!no && n > LIGNES - LIGNE) {
                    if (!(bon = lignes_poser(c, l, nb++, zone, n))) break;
                    n = 0;
                }
                if (*o >= '0' && *o <= '9') {
                    if (!no && *o != '0' && nombre) places[0] = (int32_t)(nb << DANS | (uint32_t)n) + 1;   /* en attendant tout le numéro */
                    no = no * 10 + *o - '0';
                    zone[n++] = *o++;
                    continue;
                }
                if (no && no <= nombre) {
                    places[no] = places[0];
                    if (no > max) max = no;
                }
                debut = 0;
            }
            {
                const char *b = fin - o > LIGNES - n ? o + LIGNES - n : fin;
                char *z = zone + n, d = 0;
                while (o < b && (d = *z++ = *o++) != '\n') {}
                n = (int)(z - zone);
                if (d == '\n') debut = 1, no = 0;
                else if (n == LIGNES) {                  /* une ligne sans fin : pas d'ici */
                    bon = 0;
                    break;
                }
            }
        }
    }
    if (bon && places) places[0] = 0;
    if (bon && n) bon = lignes_poser(c, l, nb, zone, n);
    js_free(c, zone);
    if (!bon) {
        js_free(c, places);
        JS_FreeValue(c, l);
        JS_FreeValue(c, JS_GetException(c));
        return JS_EXCEPTION;
    }
    x[1] = x[2] = JS_UNDEFINED;
    x[0] = JS_NewArrayBuffer(c, (uint8_t *)places, ((size_t)max + 1) * sizeof(*places), rendre_octets, 0, 0);
    r = JS_NewArray(c);
    JS_SetPropertyUint32(c, r, 0, l);
    JS_SetPropertyUint32(c, r, 1, JS_NewTypedArray(c, 3, x, JS_TYPED_ARRAY_INT32));
    JS_FreeValue(c, x[0]);
    return r;
}

/* La réponse d'une mesure, d'un seul tenant : dans le texte que dom.js recevra. */
static char *texte_mesure(struct PageJs *p, JSContext *c, const struct TexteMesure *q, unsigned long m, JSValue *s)
{
    char *t = 0;
    unsigned long k = 0;
    if (!q) return 0;
    *s = m ? JS_NewLatin1(c, m, &t) : JS_NewStringLen(c, "", 0);
    if (JS_IsException(*s)) {
        JS_FreeValue(c, JS_GetException(c));
        return 0;
    }
    for (; k < m; k += q->n, q = q->suivant) memcpy(t + k, q->t, q->n);
    if (p->h.mesure_lue) p->h.mesure_lue(p->h.ctx);
    return m ? t : (char *)"";
}
static char *ecrire_page(struct PageJs *p, struct Ecrit *e, JSValueConst *v, const char *adresse, int largeur, int hauteur, unsigned long *m, JSValue *s)
{
    struct TexteMesure une = {0, 0, 0, 0};
    const struct TexteMesure *g = 0;
    e->flot = 0;
    e->t = 0;
    e->n = e->place = 0;
    e->manque = e->nombre = 0;
    if (p->h.mesure_debut) {
        if (p->h.mesure_debut(p->h.ctx, adresse, largeur, hauteur) && (e->t = (char *)js_malloc(e->c, MORCEAU)) != 0) e->flot = vers_mesure, e->flot_ctx = &p->h, e->place = MORCEAU;
        else e->manque = 1;
    }
    ecrire_js(e, v[0], 0);
    e->partie = hauteur < 0;
    if (hauteur < 0) {
        JSValueConst p = JS_OwnField(v[7], e->a[A_P]);
        JSValueConst nom = JS_OwnField(v[7], e->a[A_NOM]);
        const char *b = JS_ToCString(e->c, nom);
        ecrire_chaine(e, p, v[8], 0);
        if (JS_IsObject(v[9])) {                        /* des feuilles venues depuis la dernière mesure */
            JSValue f;
            uint32_t k;
            e->partie = 2;
            for (k = 0; !JS_IsUndefined(f = JS_GetPropertyUint32(e->c, v[9], k)) && !JS_IsException(f); k++) {
                const char *u = JS_ToCString(e->c, JS_OwnField(f, e->a[A_NOM]));
                if (u) ecrire_element(e, f, u, 0);
                JS_FreeCString(e->c, u);
                JS_FreeValue(e->c, f);
            }
            e->partie = 1;
        }
        if (b) ecrire_element(e, v[7], b, 0);
        JS_FreeCString(e->c, b);
    } else
        ecrire_noeuds(e, v[1], 0, 0);
    if (!e->flot) ecrire(e, "", 1);
    if (p->h.mesure_debut) {
        if (!e->manque) p->h.mesure_suite(p->h.ctx, e->t, (unsigned long)e->n);
        g = p->h.mesure_fin(p->h.ctx, e->manque ? -1 : e->nombre, m);
        if (hauteur >= 0) p->mesuree++;
        tenues_finir(p, 8);
    } else if (!e->manque && (une.t = (char *)p->h.mesurer(p->h.ctx, e->t, (unsigned long)e->n - 1, adresse, largeur, hauteur, m)) != 0) une.n = *m, g = &une;
    js_free(e->c, e->t);
    if (e->manque) JS_FreeValue(e->c, JS_GetException(e->c));
    if (hauteur < 0 || !g) return texte_mesure(p, e->c, g, *m, s);
    *s = lignes_mesure(e->c, g, *m, e->nombre);
    if (p->h.mesure_lue) p->h.mesure_lue(p->h.ctx);
    return JS_IsException(*s) ? 0 : (char *)"";
}

/* La place manque pour une page entière : le code des fonctions que rien n'exécute dort, le reste se range et se rassemble. */
static void place_faire(struct PageJs *p)
{
    if (p->h.echange_ecrire) JS_SleepFunctions(p->rt, JS_SLEEP_ALL);
    ranger(p, 1);
    JS_Gather(p->rt);
    p->endormi = JS_MallocSize(p->rt);
}

/* Ce que les règles voient d'un élément (cascade.h). */
struct Vises { struct PageJs *p; struct Passant e; JSAtom a[A_NB], classe, id; JSValue l; uint32_t nb, max; };
static void vises_ouvrir(struct Vises *z, JSContext *c)
{
    int k;
    z->p = page_de(c);
    for (k = 0; k < A_NB; k++) z->a[k] = JS_NewAtom(c, champs_dom[k]);
    z->classe = JS_NewAtom(c, "class"), z->id = JS_NewAtom(c, "id");
}
static void vises_fermer(struct Vises *z, JSContext *c)
{
    int k;
    for (k = 0; k < A_NB; k++) JS_FreeAtom(c, z->a[k]);
    JS_FreeAtom(c, z->classe), JS_FreeAtom(c, z->id);
}
static void passant_mots(struct Passant *p, JSContext *c, JSValueConst v, int genre)
{
    size_t n, i = 0, d;
    const char *s;
    if (!JS_IsString(v) || !(s = JS_ToCStringLen(c, &n, v))) return;
    while (i < n) {
        while (i < n && (unsigned char)s[i] <= ' ') i++;
        for (d = i; i < n && (unsigned char)s[i] > ' '; i++) {}
        if (i > d) cascade_passant_mot(p, genre, s + d, (int)(i - d));
    }
    JS_FreeCString(c, s);
}
static int passant(struct Vises *z, JSContext *c, JSValueConst n, struct Passant *p)   /* 0 : ce n'est pas un élément */
{
    JSValueConst a = JS_OwnField(n, z->a[A_A]), x;
    uint32_t k = 0;
    const char *q;
    JSAtom t;
    if (!JS_IsObject(a) || !(q = JS_ToCString(c, JS_OwnField(n, z->a[A_NOM])))) return 0;
    cascade_passant(p, q);
    JS_FreeCString(c, q);
    while ((t = JS_NextField(a, &k, &x)) != JS_ATOM_NULL) {
        if ((q = JS_AtomText8(c, t)) != 0) cascade_passant_mot(p, '[', q, (int)strlen(q));
        if (t == z->classe) passant_mots(p, c, x, '.');
        else if (t == z->id) passant_mots(p, c, x, '#');
    }
    return 1;
}

/* __vises(<html>, au plus) : les éléments déjà numérotés que visent les règles arrivées avec le dernier morceau ; true s'il y en a trop, ou si elles visent
   tout ; null s'il n'y en a pas. */
static void vises(struct Vises *z, JSContext *c, JSValueConst n, int prof)
{
    for (; JS_IsObject(n) && z->nb <= z->max; n = JS_OwnField(n, z->a[A_N])) {
        if (!passant(z, c, n, &z->e)) continue;
        if (z->p->h.vise(z->p->h.ctx, prof, &z->e) && !JS_IsUndefined(JS_OwnField(n, z->a[A_I]))) JS_SetPropertyUint32(c, z->l, z->nb++, JS_DupValue(c, n));
        if (prof < 250) vises(z, c, JS_OwnField(n, z->a[A_C]), prof + 1);
    }
}
static JSValue f_vises(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    struct Vises z;
    int32_t max = 0;
    int k = n > 1 ? page_de(c)->h.vise(page_de(c)->h.ctx, 0, 0) : 0;
    (void)t;
    if (k <= 0) return k ? JS_TRUE : JS_NULL;
    JS_ToInt32(c, &max, v[1]);
    z.nb = 0, z.max = (uint32_t)max;
    z.l = JS_NewArray(c);
    vises_ouvrir(&z, c);
    vises(&z, c, v[0], 0);
    vises_fermer(&z, c);
    if (z.nb <= z.max) return z.l;
    JS_FreeValue(c, z.l);
    return JS_TRUE;
}

/* __portent(« .classe », « #identifiant » ou « [attribut=valeur », l'élément qui change, ses classes d'avant) : ceux de ses ancêtres dont le style peut en
   changer (:has), et lui si c'est celui de ses frères ; true : on ne sait pas. */
#define PORTEURS 60
static JSValue f_portent(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    struct Vises z;
    struct Passant *e;
    unsigned char qui[PORTEURS] = {0};
    JSValueConst p[PORTEURS], x;
    const char *nom;
    int nb = 0, k, r = -1;
    JSValue l;
    (void)t;
    if (n < 3 || !(nom = JS_ToCString(c, v[0]))) return JS_TRUE;
    vises_ouvrir(&z, c);
    if ((e = (struct Passant *)js_malloc(c, PORTEURS * sizeof(*e))) != 0) {
        for (x = v[1]; nb < PORTEURS && JS_IsObject(x) && passant(&z, c, x, &e[nb]); x = JS_OwnField(x, z.a[A_P])) p[nb++] = x;
        if (nb) passant_mots(&e[0], c, v[2], '.');
        if (nb && nom[0] == '[') cascade_passant_mot(&e[0], '[', nom + 1, (int)strcspn(nom + 1, "="));
        if (nb && nb < PORTEURS) r = z.p->h.porte(z.p->h.ctx, nom, e, nb, qui);
        js_free(c, e);
    }
    vises_fermer(&z, c);
    JS_FreeCString(c, nom);
    if (r < 0) return JS_TRUE;
    l = JS_NewArray(c);
    for (k = 0, r = 0; k < nb; k++) if (qui[k]) JS_SetPropertyUint32(c, l, (uint32_t)r++, JS_DupValue(c, p[k]));
    return l;
}

/* __mesurer(doctype, <html>, largeur, hauteur, adresse, rendre, numéroter) : [la géométrie, la place de chaque numéro dans ce texte, plus un].
   Avec trois de plus, un morceau de page seul, l'élément donné : la largeur, en 64es, de chacun de ses ancêtres, du plus proche au plus lointain (aucune : c'est <body>) ; les feuilles à ajouter aux
   règles ; rend [la géométrie, [numéro, place, numéro, place…]]. */
static JSValue f_mesurer(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    struct PageJs *p = page_de(c);
    struct Ecrit e;
    int32_t larg = 0, haut = 0, i, no;
    int partie = n > 9 && JS_IsObject(v[7]);
    const char *u;
    char *g = 0;
    unsigned long m = 0, q, libre = 0;
    JSValue r = JS_NULL, x[1], s = JS_UNDEFINED;
    int k;
    (void)t;
    if (n < 7 || !(u = JS_ToCString(c, v[4]))) return JS_NULL;
    JS_ToInt32(c, &larg, v[2]), JS_ToInt32(c, &haut, v[3]);
    if (partie) haut = -haut;
    else if (p->etroit && p->h.libre && p->h.mesure_besoin) {
        libre = p->h.libre(p->h.ctx);
        if (p->rate && libre < p->rate + SOMMEIL / 4 && !alourdi(p)) {   /* elle vient d'échouer, et rien ne s'est libéré depuis */
            JS_FreeCString(c, u);
            return JS_NULL;
        }
        if (p->h.mesure_besoin(p->h.ctx) + SOMMEIL / 2 > libre) place_faire(p);   /* tout ce qui est libre n'est pas bon à prendre */
    }
    memset(&e, 0, sizeof(e));
    e.c = c;
    e.rendre = v[5];
    e.numeroter = v[6];
    for (k = 0; k < A_NB; k++) e.a[k] = JS_NewAtom(c, champs_dom[k]);
    if (!(g = ecrire_page(p, &e, v, u, larg, haut, &m, &s)) && p->h.mesure_debut && !p->arrete && !partie) {   /* faute de place : une seconde fois, le tas ramassé */
        place_faire(p);
        g = ecrire_page(p, &e, v, u, larg, haut, &m, &s);
    }
    if (!partie && p->etroit && p->h.libre) p->rate = g ? 0 : p->h.libre(p->h.ctx);
    for (k = 0; k < A_NB; k++) JS_FreeAtom(c, e.a[k]);
    JS_FreeCString(c, u);
    if (g && partie) {
        uint32_t nb = 0;
        x[0] = JS_NewArray(c);
        for (q = 0; q < m; q++) {
            i = (int32_t)q;
            for (no = 0; q < m && g[q] >= '0' && g[q] <= '9'; q++) no = no * 10 + g[q] - '0';
            if (q > (unsigned long)i) JS_SetPropertyUint32(c, x[0], nb++, JS_NewInt32(c, no)), JS_SetPropertyUint32(c, x[0], nb++, JS_NewInt32(c, i));
            while (q < m && g[q] != '\n') q++;
        }
        r = JS_NewArray(c);
        JS_SetPropertyUint32(c, r, 0, s);
        JS_SetPropertyUint32(c, r, 1, x[0]);
    } else if (g) r = s;
    p->debut = p->h.heure(p->h.ctx);                     /* il avance : pas une boucle sans fin (les mesures sont comptées) */
    return r;
}

/* __evaluer(texte, adresse, module) : l'exception revient à dom.js. */
static void module_ici(JSContext *c, JSModuleDef *m, const char *adresse)   /* import.meta.url : sites construits par Vite */
{
    JSValue meta = JS_GetImportMeta(c, m);
    if (!JS_IsException(meta)) JS_DefinePropertyValueStr(c, meta, "url", JS_NewString(c, adresse), JS_PROP_C_W_E);
    JS_FreeValue(c, meta);
}

/* __evaluer(texte, adresse, module, extérieur) : le quatrième dit que le texte vient de cette adresse, qui le garde compilé. */
/* Un script lu tout à l'heure par __lire : retiré de l'attente. */
static int attendu(struct PageJs *p, const char *adresse, struct ReponseJs *r)
{
    struct Attente **q = &p->attentes, *x;
    while (*q && strcmp((*q)->adresse, adresse)) q = &(*q)->suivant;
    if (!(x = *q)) return 0;
    *q = x->suivant;
    *r = x->r;
    free(x);
    return 1;
}

static int utf8_juste(const char *s, unsigned long n)
{
    const unsigned char *t = (const unsigned char *)s, *f = t + n;
    while (t < f) {
        int k;
        unsigned int w;
        while (f - t >= 4 && (memcpy(&w, t, 4), !(w & 0x80808080u))) t += 4;
        if (t == f) break;
        k = *t < 0x80 ? 0 : *t < 0xC2 ? -1 : *t < 0xE0 ? 1 : *t < 0xF0 ? 2 : *t < 0xF5 ? 3 : -1;
        if (k < 0 || f - t <= k) return 0;
        for (t++; k > 0; k--, t++) if ((*t & 0xC0) != 0x80) return 0;
    }
    return 1;
}

/* Compile les octets d'un script ; un texte qui n'est pas de l'UTF-8 passe d'abord par une chaîne, qui remplace ce qu'elle ne lit pas. */
static JSValue compiler(JSContext *c, const char *s, unsigned long n, const char *adresse, int genre)
{
    JSValue t, r;
    const char *u;
    size_t l;
    if (utf8_juste(s, n)) return JS_Eval(c, s, n, adresse, genre | JS_EVAL_FLAG_COMPILE_ONLY);
    if (JS_IsException(t = JS_NewStringLen(c, s, n))) return t;
    u = JS_ToCStringLen(c, &l, t);
    JS_FreeValue(c, t);
    if (!u) return JS_EXCEPTION;
    r = JS_Eval(c, u, l, adresse, genre | JS_EVAL_FLAG_COMPILE_ONLY);
    JS_FreeCString(c, u);
    return r;
}

/* L'exception posée vient-elle de la mémoire ? Elle est alors oubliée. */
static int faute_de_place(JSContext *c, int error)
{
    JSValue e = JS_GetException(c);
    const char *t = JS_ToCString(c, e);
    const int oui = !t || error == JS_SOURCE_NO_MEMORY || strstr(t, "InternalError: out of memory");
    if (t) JS_FreeCString(c, t);
    else JS_FreeValue(c, JS_GetException(c));
    if (!oui) {
        JS_Throw(c, e);
        return 0;
    }
    JS_FreeValue(c, e);
#ifdef HOTE_TAS
    js_plein();                                          /* rien n'est resté à moitié fait */
#endif
    return 1;
}

/* Le compile, à la fin de la mémoire comme ailleurs : ce qu'il lui faudra, trois fois son texte, se libère d'abord s'il le peut, puis une fois encore. JS_NULL : il n'y a pas la place. */
static void lecture_finie(void *lecture) { free(lecture); }   /* free attend son paramètre sur la pile */
static JSValue compiler_venu(struct PageJs *p, JSContext *c, struct ReponseJs *r, const char *adresse, int genre, unsigned long *lus)
{
    JSSource s;
    JSValue v;
    int essai;
    const unsigned long n = r->morceaux ? bouts_longueur(r->morceaux, r->gzip) : r->n;
    *lus = n;
    if (r->texte) return compiler(c, r->texte, r->n, adresse, genre);
    for (essai = 0; essai < 2; essai++) {
        if (essai || (p->h.libre && p->h.libre(p->h.ctx) < 3 * n + n / 4 && alourdi(p))) place_faire(p);
        memset(&s, 0, sizeof(s));
        s.open = lecture_commencer, s.read = lecture_suite, s.close = lecture_finie, s.opaque = r;
        s.length = (uint32_t)n;
        s.behind = GZIP_FENETRE, s.window = FENETRE_SCRIPT;
        v = JS_EvalSource(c, &s, adresse, genre | JS_EVAL_FLAG_COMPILE_ONLY);
        if (!JS_IsException(v)) return v;
        if (s.error == JS_SOURCE_NOT_UTF8) {             /* rare : il s'ouvre en entier, pour que compiler le convertisse */
            unsigned long m;
            char *t = texte_entier(p->rt, r, &m);
            JS_FreeValue(c, JS_GetException(c));
            v = t ? compiler(c, t, m, adresse, genre) : JS_NULL;
            js_free_rt(p->rt, t);
            return v;
        }
        if (!faute_de_place(c, s.error)) return v;
    }
    return JS_NULL;
}

static void modules_prevoir(JSContext *c, JSModuleDef *m, const char *base);
static JSValue f_evaluer(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    size_t l, k;
    const char *s, *u;
    int module = n > 2 && JS_ToBool(c, v[2]) > 0, dehors = n > 3 && JS_ToBool(c, v[3]) > 0;
    struct PageJs *p = page_de(c);
    struct ReponseJs neuf;
    unsigned long avant;
    uint8_t *o;
    JSValue r = JS_UNDEFINED;
    (void)t;
    if (n < 2 || !(s = JS_ToCStringLen(c, &l, v[0]))) return JS_EXCEPTION;
    if (!(u = JS_ToCString(c, v[1]))) {
        JS_FreeCString(c, s);
        return JS_EXCEPTION;
    }
    p->debut = p->h.heure(p->h.ctx);
    memset(&neuf, 0, sizeof(neuf));
    avant = p->h.heure(p->h.ctx);
    if (dehors && attendu(p, u, &neuf) && neuf.compile) {
        r = JS_ReadObject(c, (const uint8_t *)neuf.texte, neuf.n, JS_READ_OBJ_BYTECODE);
        if (p->h.rendre) p->h.rendre(p->h.ctx, &neuf);
        neuf.texte = 0;
        if (JS_IsException(r)) {                         /* d'une autre version : son texte, comme la première fois */
            JS_FreeValue(c, JS_GetException(c));
            r = JS_UNDEFINED;
            if (p->h.compile) p->h.compile(p->h.ctx, u, 0, 0);
            if (!p->h.lire || !lire_module(p, u, &neuf)) neuf.texte = 0;
        }
    }
    if (JS_IsUndefined(r)) {
        const int genre = module ? JS_EVAL_TYPE_MODULE : JS_EVAL_TYPE_GLOBAL;
        unsigned long lus = l;
        r = neuf.texte || neuf.morceaux ? compiler_venu(p, c, &neuf, u, genre, &lus) : compiler(c, s, l, u, genre);
        if ((neuf.texte || neuf.morceaux) && p->h.rendre) p->h.rendre(p->h.ctx, &neuf);
        if (JS_IsNull(r)) {                              /* comme s'il n'était pas venu : la page continue sans lui */
            JS_FreeCString(c, s);
            JS_FreeCString(c, u);
            return JS_FALSE;
        }
        if (!module && dehors && lus > 2000 && p->h.compile && !JS_IsException(r) && (!p->h.libre || p->h.libre(p->h.ctx) > PLACE_COMPILE + 4 * lus) && (o = JS_WriteObject(c, &k, r, JS_WRITE_OBJ_BYTECODE)) != 0) {
            p->h.compile(p->h.ctx, u, o, (unsigned long)k);
            js_free(c, o);
        }
    }
    p->compile += p->h.heure(p->h.ctx) - avant;
    if (!JS_IsException(r)) {
        if (module) module_ici(c, (JSModuleDef *)JS_VALUE_GET_PTR(r), u), modules_prevoir(c, (JSModuleDef *)JS_VALUE_GET_PTR(r), u);
        r = JS_EvalFunction(c, r);
    }
    JS_FreeCString(c, s);
    JS_FreeCString(c, u);
    if (JS_IsException(r)) return r;
    if (module) return r;                                /* une promesse */
    JS_FreeValue(c, r);
    return JS_UNDEFINED;
}

static JSValue appeler(struct PageJs *p, const char *nom, int n, JSValue *a);
/* Une grosse page : ses objets resserrés de temps en temps, entre deux tâches ; dès le tiers de sa limite, si elle est basse. */
static void ranger(struct PageJs *p, int fini)
{
    unsigned long n = (unsigned long)JS_MallocSize(p->rt);
    if ((n < RANGER && (!p->h.memoire || n < p->h.memoire / 3)) || (!fini && (n < p->range || (p->h.memoire && n < p->h.memoire / 4)))) return;   /* au large : à la fin seulement */
    if (fini) JS_FreeValue(p->c, appeler(p, "__alleger", 0, 0));
    JS_RunGC(p->rt);
    JS_Trim(p->rt);
    n = (unsigned long)JS_MallocSize(p->rt);
    p->range = n + n / 4;
}

static JSValue f_microtaches(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    struct PageJs *p = page_de(c);
    JSContext *q;
    int k, r;
    (void)t, (void)n, (void)v;
    p->debut = p->h.heure(p->h.ctx);
    for (k = 0; k < 100000 && !p->arrete && (r = JS_ExecutePendingJob(p->rt, &q)) != 0; k++) if (r < 0) dire_exception(p, "promesse : ");
    ranger(p, 0);
    return JS_UNDEFINED;
}

/* Les modules : l'adresse par dom.js (importmap comprise), le texte par l'hôte. */
static char *module_nom(JSContext *c, const char *base, const char *nom, void *v)
{
    JSValue g = JS_GetGlobalObject(c), f = JS_GetPropertyStr(c, g, "__resoudre"), a[2], u;
    const char *s;
    char *r = 0;
    (void)v;
    a[0] = JS_NewString(c, nom);
    a[1] = JS_NewString(c, base);
    u = JS_Call(c, f, g, 2, (JSValueConst *)a);
    if (!JS_IsException(u) && (s = JS_ToCString(c, u)) != 0) {
        r = js_strdup(c, s);
        JS_FreeCString(c, s);
    }
    JS_FreeValue(c, u);
    JS_FreeValue(c, a[0]);
    JS_FreeValue(c, a[1]);
    JS_FreeValue(c, f);
    JS_FreeValue(c, g);
    return r;                                            /* sans adresse : l'exception est posée */
}

/* Les modules que celui-ci importe : demandés ensemble, avant d'être lus un par un. */
static void modules_prevoir(JSContext *c, JSModuleDef *m, const char *base)
{
    struct PageJs *p = page_de(c);
    JSAtom a;
    char *l = 0;
    size_t n = 0;
    int i;
    if (!p->h.prevoir || JS_GetModuleRequest(c, m, 1) == JS_ATOM_NULL) return;   /* seul : il est lu tout de suite */
    for (i = 0; (a = JS_GetModuleRequest(c, m, i)) != JS_ATOM_NULL; i++) {
        const char *s = JS_AtomToCString(c, a);
        char *u = s ? module_nom(c, base, s, 0) : 0, *q;
        const size_t k = u ? strlen(u) : 0;
        if (u && !JS_HasModule(c, u) && (q = (char *)realloc(l, n + k + 2)) != 0) {
            l = q;
            memcpy(l + n, u, k);
            l[n + k] = '\n';
            l[n += k + 1] = 0;
        }
        if (u) js_free(c, u);
        else JS_FreeValue(c, JS_GetException(c));        /* sans adresse : l'erreur viendra quand il sera lu */
        JS_FreeCString(c, s);
    }
    if (l) p->h.prevoir(p->h.ctx, l);
    free(l);
}

static JSModuleDef *module_lire(JSContext *c, const char *nom, void *v)
{
    struct PageJs *p = page_de(c);
    struct ReponseJs r;
    unsigned long lus;
    JSValue f;
    JSModuleDef *m;
    (void)v;
    memset(&r, 0, sizeof(r));
    if (!p->h.lire || !lire_module(p, nom, &r) || r.etat >= 400 || (!r.texte && !r.morceaux)) {
        if ((r.texte || r.morceaux) && p->h.rendre) p->h.rendre(p->h.ctx, &r);
        JS_ThrowTypeError(c, "Failed to fetch dynamically imported module: %s", nom);
        return 0;
    }
    f = compiler_venu(p, c, &r, nom, JS_EVAL_TYPE_MODULE, &lus);
    if (JS_IsNull(f)) f = JS_ThrowTypeError(c, "Failed to fetch dynamically imported module: %s", nom);   /* il n'y a pas la place */
    if (p->h.rendre) p->h.rendre(p->h.ctx, &r);
    if (JS_IsException(f)) return 0;
    m = (JSModuleDef *)JS_VALUE_GET_PTR(f);
    module_ici(c, m, nom);
    modules_prevoir(c, m, nom);
    JS_FreeValue(c, f);
    return m;
}

static void rejet(JSContext *c, JSValueConst promesse, JSValueConst raison, int pris, void *v)
{
    const char *s;
    (void)promesse, (void)v;
    if (pris || !(s = JS_ToCString(c, raison))) return;
    if (page_de(c)->h.bavard) dire(page_de(c), s);
    JS_FreeCString(c, s);
}

/* __parcours(racine, après, sélecteur, un) : les éléments sous racine qu'il désigne ; __convient(élément, sélecteur). Sa forme : JS_WalkNodes. */
static JSValue f_parcours(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    (void)t;
    return n < 4 ? JS_NULL : JS_WalkNodes(c, page_de(c)->noeud, v[0], v[1], v[2], JS_ToBool(c, v[3]));
}

static JSValue f_convient(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    (void)t;
    return n < 2 ? JS_FALSE : JS_MatchNode(c, page_de(c)->noeud, v[0], v[1]);
}

/* __proche(nœud, sélecteur) : lui, ou l'ancêtre le plus proche qui convient. __html(nœud, quoi) : 0, ce qu'il contient, en HTML ; 1, lui aussi ; 2, son texte. */
static JSValue f_proche(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    (void)t;
    return n < 2 ? JS_NULL : JS_ClosestNode(c, page_de(c)->noeud, v[0], v[1]);
}
static JSValue f_enfants(JSContext *c, JSValueConst t, int n, JSValueConst *v)   /* les éléments parmi ses enfants */
{
    (void)t;
    return JS_ChildNodes(c, page_de(c)->noeud, n ? v[0] : JS_UNDEFINED);
}
static JSValue f_html(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    (void)t;
    return JS_WriteNodes(c, page_de(c)->noeud, n ? v[0] : JS_UNDEFINED, n > 1 ? JS_VALUE_GET_INT(v[1]) : 0);
}

/* btoa et atob */
static JSValue erreur_texte(JSContext *c, const char *quoi)   /* DOMException, par le constructeur de dom.js */
{
    JSValue g = JS_GetGlobalObject(c), k = JS_GetPropertyStr(c, g, "DOMException"), a[2] = {JS_NewString(c, quoi), JS_NewString(c, "InvalidCharacterError")}, e;
    e = JS_CallConstructor(c, k, 2, a);
    JS_FreeValue(c, a[0]);
    JS_FreeValue(c, a[1]);
    JS_FreeValue(c, k);
    JS_FreeValue(c, g);
    return JS_IsException(e) ? e : JS_Throw(c, e);
}
static JSValue f_base64(JSContext *c, JSValueConst t, int n, JSValueConst *v, int lire)
{
    static const char z[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t l, i, k = 0;
    const char *s;
    char *d;
    unsigned long w = 0;
    int bits = 0, faux = 0, fin = 0, lus = 0;
    JSValue r;
    (void)t;
    if (!n) return JS_ThrowTypeError(c, "1 argument required");
    if (!(s = JS_ToCStringLen(c, &l, v[0]))) return JS_EXCEPTION;
    if (!(d = (char *)js_malloc(c, (lire ? l * 3 / 2 : l * 4 / 3) + 8))) {
        JS_FreeCString(c, s);
        return JS_EXCEPTION;
    }
    for (i = 0; i < l && !faux; i++) {
        unsigned o = (unsigned char)s[i];
        if (!lire) {
            if (o >= 0x80) {                             /* de l'UTF-8 : un caractère sur deux octets, jusqu'à 255 */
                if (o > 0xC3) faux = 1;
                o = (o & 3) << 6 | ((unsigned char)s[++i] & 63);
            }
            w = w << 8 | o;
            for (bits += 8; bits >= 6;) d[k++] = z[w >> (bits -= 6) & 63];
        } else {
            const char *q;
            if (o == ' ' || (o >= 9 && o <= 13 && o != 11)) continue;
            if (o == '=') {
                fin++;
                continue;
            }
            q = o ? strchr(z, (int)o) : 0;
            if (!q || fin) faux = 1;
            else {
                w = w << 6 | (unsigned long)(q - z);
                lus++;
                if ((bits += 6) >= 8) {
                    o = (unsigned)(w >> (bits -= 8)) & 255;
                    if (o >= 0x80) d[k++] = (char)(0xC0 | o >> 6), o = 0x80 | (o & 63);
                    d[k++] = (char)o;
                }
            }
        }
    }
    if (lire && (lus % 4 == 1 || fin > 2 || (fin && (lus + fin) % 4))) faux = 1;
    if (!lire && bits) {
        d[k++] = z[w << (6 - bits) & 63];
        while (k & 3) d[k++] = '=';
    }
    JS_FreeCString(c, s);
    r = faux ? erreur_texte(c, lire ? "The string to be decoded is not correctly encoded." : "The string to be encoded contains characters outside of the Latin1 range.") : JS_NewStringLen(c, d, k);
    js_free(c, d);
    return r;
}

/* __nombres(texte, début) : ceux de cette ligne, après son premier mot. */
static JSValue f_nombres(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    size_t l;
    int large;
    const char *s, *q;
    uint32_t i = n < 2 ? 0 : (uint32_t)JS_VALUE_GET_INT(v[1]), k = 0;
    JSValue a, m = JS_UNDEFINED;
    (void)t;
    if (n > 1 && JS_IsObject(v[0])) m = JS_GetPropertyUint32(c, v[0], i >> DANS), i &= (1U << DANS) - 1;   /* lignes_mesure */
    s = n < 2 ? 0 : (const char *)JS_FlatText(JS_IsUndefined(m) ? v[0] : m, &l, &large);
    JS_FreeValue(c, m);                                  /* v[0] le tient */
    if (!s || large) return JS_ThrowTypeError(c, "__nombres");
    a = JS_NewArray(c);
    while (i < l && s[i] != ' ' && s[i] != '\n') i++;
    while (i < l && s[i] == ' ' && !JS_IsException(a)) {
        int32_t x = 0, moins, chiffres = 0, dix = 0;
        q = s + ++i;
        moins = *q == '-';
        for (q += moins; ((*q >= '0' && *q <= '9') || (*q == '.' && !dix)) && chiffres < 9; q++) {
            if (*q == '.') dix = 1;
            else x = x * 10 + *q - '0', dix *= 10, chiffres++;
        }
        if (*q == ' ' || *q == '\n' || !*q) {            /* une seule division : au plus près */
            JSValue y = x && dix > 1 ? JS_NewFloat64(c, (double)(moins ? -x : x) / dix) : moins && !x ? JS_NewFloat64(c, -0.0) : JS_NewInt32(c, moins ? -x : x);
            if (JS_SetPropertyUint32(c, a, k++, y) < 0) break;
        } else {
            char b[40];
            int m = 0;
            for (q = s + i; *q && *q != ' ' && *q != '\n' && m < 39;) b[m++] = *q++;
            b[m] = 0;
            if (JS_SetPropertyUint32(c, a, k++, JS_NewFloat64(c, strtod(b, 0))) < 0) break;
        }
        i = (uint32_t)(q - s);
    }
    return a;
}

/* __balise(texte, début du nom, svg, sortie) : ses attributs ; la suite, le nom… dans sortie (JS_ReadTag). */
static JSValue f_balise(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    int32_t i = 0;
    (void)t;
    if (n < 4 || JS_ToInt32(c, &i, v[1]) < 0) return JS_EXCEPTION;
    return JS_ReadTag(c, v[0], (uint32_t)i, JS_ToBool(c, v[2]), v[3]);
}

/* Ce que les scripts demandent sans cesse à un nœud, lu dans ses champs : parentNode, firstChild… (quoi : N_…). */
enum { N_ENFANT, N_SUIVANT, N_PARENT, N_AVANT = 7, N_DERNIER, N_ELEMENT = 16 };   /* + N_ELEMENT : le premier élément de ce côté-là ; le parent, s'il en est un */
static JSValue f_voisin(JSContext *c, JSValueConst t, int n, JSValueConst *v, int quoi)
{
    const JSAtom *a = page_de(c)->noeud;
    int k = quoi & 15, suite = k == N_ENFANT ? N_SUIVANT : k == N_DERNIER ? N_AVANT : k;
    JSValueConst r = JS_OwnField(t, a[k]);
    (void)n, (void)v;
    if (quoi & N_ELEMENT)
        while (JS_IsObject(r) && !JS_IsString(JS_OwnField(r, a[3]))) r = k == N_PARENT ? JS_NULL : JS_OwnField(r, a[suite]);
    return JS_IsObject(r) ? JS_DupValue(c, r) : JS_NULL;
}

/* getAttribute ; hasAttribute (vu) : le nom tel quel, puis, en HTML, en minuscules. */
static JSValue f_attribut(JSContext *c, JSValueConst t, int n, JSValueConst *v, int vu)
{
    const JSAtom *a = page_de(c)->noeud;
    JSValueConst tous = JS_OwnField(t, a[4]), r = JS_UNDEFINED;
    JSAtom k = n ? JS_ValueToAtom(c, v[0]) : JS_ATOM_NULL;
    if (k) r = JS_OwnField(tous, k);
    if (k && JS_IsUndefined(r)) {
        size_t l, i;
        const char *s = JS_AtomToCStringLen(c, &l, k);
        for (i = 0; s && i < l && !(s[i] >= 'A' && s[i] <= 'Z'); i++) {}
        if (s && i < l && l < 64) {                      /* l'espace de noms : celui des éléments HTML, ou rien à essayer de plus */
            const char *u = JS_ToCString(c, JS_OwnField(t, a[9]));
            char m[64];
            if (u && !strcmp(u, "http://www.w3.org/1999/xhtml")) {
                JSAtom b;
                for (i = 0; i < l; i++) m[i] = (char)(s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i]);
                b = JS_NewAtomLen(c, m, l);
                r = JS_OwnField(tous, b);
                JS_FreeAtom(c, b);
            }
            JS_FreeCString(c, u);
        }
        JS_FreeCString(c, s);
    }
    JS_FreeAtom(c, k);
    return vu ? JS_NewBool(c, !JS_IsUndefined(r)) : JS_IsUndefined(r) ? JS_NULL : JS_DupValue(c, r);
}

/* contains(nœud) ; isConnected : son dernier ancêtre, ou celui qui porte sa « shadow root », est-il le document (donné) ? */
static JSValue f_contient(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    const JSAtom *a = page_de(c)->noeud;
    JSValueConst q = n ? v[0] : JS_UNDEFINED;
    while (JS_IsObject(q) && JS_VALUE_GET_PTR(q) != JS_VALUE_GET_PTR(t)) q = JS_OwnField(q, a[N_PARENT]);
    return JS_NewBool(c, JS_IsObject(q));
}
static JSValue f_relie(JSContext *c, JSValueConst t, int n, JSValueConst *v, int quoi, JSValue *document)
{
    const JSAtom *a = page_de(c)->noeud;
    JSValueConst q = t, r;
    (void)n, (void)v, (void)quoi;
    if (!JS_IsObject(q)) return JS_FALSE;
    while (JS_IsObject(r = JS_OwnField(q, a[N_PARENT])) || JS_IsObject(r = JS_OwnField(q, a[13]))) q = r;
    return JS_NewBool(c, JS_VALUE_GET_PTR(q) == JS_VALUE_GET_PTR(document[0]));
}

/* __natifs(Node.prototype, Element.prototype, document) : ces fonctions à leur place. */
static JSValue f_natifs(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    static const struct { const char *nom; int quoi, de; } z[] = {
        {"parentNode", N_PARENT, 0}, {"parentElement", N_PARENT | N_ELEMENT, 0}, {"firstChild", N_ENFANT, 0}, {"lastChild", N_DERNIER, 0}, {"nextSibling", N_SUIVANT, 0},
        {"previousSibling", N_AVANT, 0}, {"nextElementSibling", N_SUIVANT | N_ELEMENT, 1}, {"previousElementSibling", N_AVANT | N_ELEMENT, 1},
        {"firstElementChild", N_ENFANT | N_ELEMENT, 1}, {"lastElementChild", N_DERNIER | N_ELEMENT, 1}};
    int k;
    (void)t;
    if (n < 3) return JS_UNDEFINED;
    {
        JSAtom a = JS_NewAtom(c, "isConnected");
        JSValue d = v[2];
        JS_DefinePropertyGetSet(c, v[0], a, JS_NewCFunctionData(c, f_relie, 0, 0, 1, &d), JS_UNDEFINED, JS_PROP_CONFIGURABLE);
        JS_FreeAtom(c, a);
        JS_DefinePropertyValueStr(c, v[0], "contains", JS_NewCFunction(c, f_contient, "contains", 1), JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
    }
    for (k = 0; k < (int)(sizeof(z) / sizeof(z[0])); k++) {
        JSAtom a = JS_NewAtom(c, z[k].nom);
        JS_DefinePropertyGetSet(c, v[z[k].de], a, JS_NewCFunctionMagic(c, f_voisin, z[k].nom, 0, JS_CFUNC_generic_magic, z[k].quoi), JS_UNDEFINED, JS_PROP_CONFIGURABLE);
        JS_FreeAtom(c, a);
    }
    for (k = 0; k < 2; k++) {
        const char *nom = k ? "hasAttribute" : "getAttribute";
        JS_DefinePropertyValueStr(c, v[1], nom, JS_NewCFunctionMagic(c, f_attribut, nom, 1, JS_CFUNC_generic_magic, k), JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
    }
    return JS_UNDEFINED;
}

static JSValue f_cadre(JSContext *c, JSValueConst t, int n, JSValueConst *v);
static void poser_f(JSContext *c, JSValueConst g, const char *nom, JSCFunction *f, int n) { JS_SetPropertyStr(c, g, nom, JS_NewCFunction(c, f, nom, n)); }

/* Le DOM dans ce contexte ; parent : la fenêtre qui contient ce cadre, JS_UNDEFINED pour la page. */
static int installer(struct PageJs *p, JSContext *c, const char *adresse, int largeur, int hauteur, JSValueConst parent, int cadre)
{
    const struct HoteJs *h = &p->h;
    JSValue g, o, r;
    JS_SetContextOpaque(c, p);
    g = JS_GetGlobalObject(c);
    poser_f(c, g, "__journal", f_journal, 1);
    poser_f(c, g, "__lire", f_lire, 6);
    if (h->lire && h->partir) poser_f(c, g, "__partir", f_partir, 6);
    poser_f(c, g, "__coder", f_coder, 2);
    poser_f(c, g, "__lu", f_lu, 1);
    if (h->jetons) poser_f(c, g, "__jeton", f_jeton, 1);
    poser_f(c, g, "__octets", f_octets, 1);
    poser_f(c, g, "__texte", f_texte, 1);
    poser_f(c, g, "__evaluer", f_evaluer, 4);
    poser_f(c, g, "__microtaches", f_microtaches, 0);
    poser_f(c, g, "__parcours", f_parcours, 4);
    poser_f(c, g, "__convient", f_convient, 2);
    poser_f(c, g, "__balise", f_balise, 4);
    poser_f(c, g, "__proche", f_proche, 2);
    poser_f(c, g, "__enfants", f_enfants, 1);
    poser_f(c, g, "__nombres", f_nombres, 2);
    poser_f(c, g, "__html", f_html, 2);
    JS_SetPropertyStr(c, g, "btoa", JS_NewCFunctionMagic(c, f_base64, "btoa", 1, JS_CFUNC_generic_magic, 0));
    JS_SetPropertyStr(c, g, "atob", JS_NewCFunctionMagic(c, f_base64, "atob", 1, JS_CFUNC_generic_magic, 1));
    poser_f(c, g, "__natifs", f_natifs, 2);
    if (h->prevoir) poser_f(c, g, "__prevoir", f_prevoir, 1);
    if (h->prevoir && cadre) poser_f(c, g, "__annoncer", f_annoncer, 2);
    if (h->mesurer || h->mesure_debut) poser_f(c, g, "__mesurer", f_mesurer, 10);
    if (h->vise) poser_f(c, g, "__vises", f_vises, 2);
    if (h->porte) poser_f(c, g, "__portent", f_portent, 3);
    if (h->nomme) poser_f(c, g, "__nomme", f_nomme, 2);
    if (h->image) poser_f(c, g, "__image", f_image, 2);
    if (!cadre) poser_f(c, g, "__cadre", f_cadre, 5);
    o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "url", JS_NewString(c, adresse));
    if (h->maintenant > 0) JS_SetPropertyStr(c, o, "heure", JS_NewFloat64(c, h->maintenant));
    JS_SetPropertyStr(c, o, "agent", JS_NewString(c, h->agent ? h->agent : "Caravelle"));
    JS_SetPropertyStr(c, o, "largeur", JS_NewInt32(c, largeur));
    JS_SetPropertyStr(c, o, "hauteur", JS_NewInt32(c, hauteur));
    JS_SetPropertyStr(c, o, "mesures", JS_NewInt32(c, h->mesures));
    JS_SetPropertyStr(c, o, "console", JS_NewBool(c, h->bavard > 0));
    JS_SetPropertyStr(c, o, "traces", JS_NewBool(c, h->bavard > 1));
    JS_SetPropertyStr(c, o, "entites", JS_NewString(c, entites_js));
    JS_SetPropertyStr(c, o, "parent", JS_DupValue(c, parent));
    JS_SetPropertyStr(c, o, "cadre", JS_NewInt32(c, cadre));
    JS_SetPropertyStr(c, g, "__options", o);
    JS_FreeValue(c, g);
    JS_SetOwnScripts(p->rt, 1);
    r = JS_ReadObject(c, dom_js, sizeof(dom_js), JS_READ_OBJ_BYTECODE);
    JS_SetOwnScripts(p->rt, 0);
    if (!JS_IsException(r)) r = JS_EvalFunction(c, r);
    if (JS_IsException(r)) return 0;
    JS_FreeValue(c, r);
    return 1;
}

/* __cadre(adresse, largeur, hauteur, parent, numéro) : la fenêtre d'un cadre, vide encore ; null s'il y en a trop. */
static JSValue f_cadre(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    struct PageJs *p = page_de(c);
    JSContext *q;
    int32_t l = 0, h = 0, k = 0;
    const char *a;
    (void)t;
    if (n < 5 || p->nb_cadres >= (int)(sizeof(p->cadres) / sizeof(p->cadres[0])) || !(a = JS_ToCString(c, v[0]))) return JS_NULL;
    JS_ToInt32(c, &l, v[1]), JS_ToInt32(c, &h, v[2]), JS_ToInt32(c, &k, v[4]);
    q = JS_NewContext(p->rt);
    if (q) {
        p->cadres[p->nb_cadres++] = q;
        p->h.total += p->total;                          /* son temps à lui, en plus de celui de la page */
        k = installer(p, q, a, l, h, v[3], k);
    }
    JS_FreeCString(c, a);
    if (!q) return JS_NULL;
    if (!k) return JS_EXCEPTION;
    return JS_GetGlobalObject(q);
}

/* La mémoire de QuickJS : celle de tas.h sur l'Amiga, dont malloc est lent et ne rend rien avant la fin du programme ; malloc ailleurs. */
#ifdef HOTE_TAS
#include "tas.h"
/* Un petit bloc refusé : la mémoire est vraiment pleine, et ce qu'un script faisait reste à moitié fait. Un grand, le HTML de la page en un seul texte par exemple :
   lui seul s'en passera. */
static int plein;
static void manquer(size_t n)
{
    refuses++;
    if (n < 65536) plein = 1;
}
int js_plein(void)
{
    const int r = plein;
    plein = 0;
    return r;
}

static void *t_malloc(JSMallocState *s, size_t n)
{
    void *p = n && s->malloc_size + n <= s->malloc_limit - 1 ? tas_prendre((struct Tas *)s->opaque, n) : 0;
    if (p) s->malloc_count++, s->malloc_size += tas_taille(p) + 8;
    else manquer(n);
    return p;
}
static void t_free(JSMallocState *s, void *p)
{
    if (!p) return;
    s->malloc_count--;
    s->malloc_size -= tas_taille(p) + 8;
    tas_rendre((struct Tas *)s->opaque, p);
}
static void *t_realloc(JSMallocState *s, void *p, size_t n)
{
    size_t avant;
    void *q;
    if (!p) return t_malloc(s, n);
    if (!n) {
        t_free(s, p);
        return 0;
    }
    avant = tas_taille(p);
    if (s->malloc_size + n - avant > s->malloc_limit - 1 || !(q = tas_changer((struct Tas *)s->opaque, p, n))) {
        manquer(n);
        return 0;
    }
    p = q;
    s->malloc_size += tas_taille(p) - avant;
    return p;
}
static size_t t_taille(const void *p) { return p ? tas_taille(p) : 0; }
static const JSMallocFunctions memoire = {t_malloc, t_free, t_realloc, t_taille};
static JSRuntime *nouveau_runtime(struct PageJs *p) { return JS_NewRuntime2(&memoire, p->h.tas); }
#else
static JSRuntime *nouveau_runtime(struct PageJs *p) { (void)p; return JS_NewRuntime(); }
#endif

struct PageJs *js_ouvrir(const struct HoteJs *h, const char *adresse)
{
    struct PageJs *p = (struct PageJs *)calloc(1, sizeof(*p));
    if (!p) return 0;
    refuses = 0;
    p->h = *h;
    p->adresse = adresse;
    p->total = h->total;
    p->debut = p->tout = h->heure(h->ctx);
    if (!(p->rt = nouveau_runtime(p))) {
        free(p);
        return 0;
    }
    if (h->memoire) JS_SetMemoryLimit(p->rt, h->memoire);
    if (h->echange_ecrire) JS_SetCodeFile(p->rt, echange_ecrire, echange_lire, p);
    if (h->reste) JS_SetRoom(p->rt, h->reste, h->ctx);
    JS_SetMaxStackSize(p->rt, h->pile);
    JS_SetStripInfo(p->rt, JS_SHORT_SOURCE | (h->bavard > 1 ? 0 : JS_STRIP_LINES));
    JS_SetInterruptHandler(p->rt, interrompre, p);
    JS_SetModuleLoaderFunc(p->rt, module_nom, module_lire, p);
    JS_SetHostPromiseRejectionTracker(p->rt, rejet, p);
    if (!(p->c = JS_NewContext(p->rt))) {
        JS_FreeRuntime(p->rt);
        free(p);
        return 0;
    }
    {
        static const char *const noms[NOEUD] = {CHAMP("c"), CHAMP("n"), CHAMP("p"), CHAMP("nom"), CHAMP("a"), "id", "class", CHAMP("b"), CHAMP("d"), CHAMP("u"), CHAMP("t"), CHAMP("v"), CHAMP("content"), CHAMP("hote")};
        int k;
        for (k = 0; k < NOEUD; k++) p->noeud[k] = JS_NewAtom(p->c, noms[k]);
    }
    if (!installer(p, p->c, adresse, h->largeur, h->hauteur, JS_UNDEFINED, 0)) {
        dire_exception(p, "dom.js : ");
        js_fermer(p);
        return 0;
    }
    return p;
}

/* Appelle une fonction de dom.js ; JS_EXCEPTION si elle échoue. */
static JSValue appeler(struct PageJs *p, const char *nom, int n, JSValue *a)
{
    JSValue g = JS_GetGlobalObject(p->c), f = JS_GetPropertyStr(p->c, g, nom), r = JS_Call(p->c, f, g, n, (JSValueConst *)a);
    int k;
    for (k = 0; k < n; k++) JS_FreeValue(p->c, a[k]);
    if (JS_IsException(r)) dire_exception(p, p->arrete ? "arrêté : " : "échec : ");
    JS_FreeValue(p->c, f);
    JS_FreeValue(p->c, g);
    return r;
}

int js_charger(struct PageJs *p, const char *html, unsigned long n)
{
    JSValue a, r;
    page_prevoir(p, p->adresse, html, n);
    a = JS_NewStringLen(p->c, html, n);
    if (p->h.lu) p->h.lu(p->h.ctx);
    p->debut = p->tout = p->h.heure(p->h.ctx);
    r = appeler(p, "__charger", 1, &a);                  /* une exception d'ici, c'est la mémoire : la page garde ce qui est fait, si le filet l'accepte */
    JS_FreeValue(p->c, r);
    return !p->arrete;
}

void js_avancer(struct PageJs *p, long ms)
{
    JSValue a = JS_NewInt32(p->c, (int)ms);
    if (!p->arrete) JS_FreeValue(p->c, appeler(p, "__avancer", 1, &a));
}

int js_evenement(struct PageJs *p, const char *genre, int numero, const char *valeur)
{
    JSValue a[3], r;
    int v;
    p->arrete = 0, refuses = 0;
    p->debut = p->tout = p->h.heure(p->h.ctx);
    a[0] = JS_NewString(p->c, genre);
    a[1] = JS_NewInt32(p->c, numero);
    a[2] = JS_NewString(p->c, valeur ? valeur : "");
    r = appeler(p, "__evenement", 3, a);
    v = JS_ToBool(p->c, r) > 0;
    JS_FreeValue(p->c, r);
    return p->arrete ? -1 : v;
}

/* La page à montrer, par morceaux ; 0 : la place manque. __montrer rend [doctype, <html>, rendre, numéroter, cliquable, delegue]. */
int js_html_morceaux(struct PageJs *p, int (*recevoir)(void *ctx, const char *t, unsigned long n), void *ctx)
{
    struct Ecrit e;
    JSContext *c = p->c;
    JSValue r, v[6];
    int k, a = p->arrete, bon = 0;
    p->arrete = 0, refuses = 0;                                       /* un script arrêté laisse une page : la rendre quand même, à temps neuf */
    p->debut = p->tout = p->h.heure(p->h.ctx);
    if (p->h.memoire) {                                  /* des scripts au bord de leur limite : de quoi écrire quand même la page */
        ranger(p, 1);
        JS_SetMemoryLimit(p->rt, p->h.memoire + (8UL << 20));
    }
    r = appeler(p, "__montrer", 0, 0);
    memset(&e, 0, sizeof(e));
    if (JS_IsObject(r) && (e.t = (char *)js_malloc(c, MORCEAU)) != 0) {
        e.c = c;
        e.montrer = 1;
        e.flot = recevoir;
        e.flot_ctx = ctx;
        e.place = MORCEAU;
        for (k = 0; k < 6; k++) v[k] = JS_GetPropertyUint32(c, r, (uint32_t)k);
        e.rendre = v[2];
        e.numeroter = v[3];
        e.cliquable = v[4];
        e.delegue = JS_ToBool(c, v[5]) > 0;
        for (k = 0; k < A_NB; k++) e.a[k] = JS_NewAtom(c, champs_dom[k]);
        ecrire_js(&e, v[0], 0);
        ecrire_noeuds(&e, v[1], 0, 0);
        bon = !e.manque && (!e.n || recevoir(ctx, e.t, (unsigned long)e.n));
        if (e.manque) dire_exception(p, "écrire la page : ");
        js_free(c, e.t);
        for (k = 0; k < A_NB; k++) JS_FreeAtom(c, e.a[k]);
        for (k = 0; k < 6; k++) JS_FreeValue(c, v[k]);
    }
    JS_FreeValue(c, r);
    if (p->h.memoire) JS_SetMemoryLimit(p->rt, p->h.memoire);
    p->arrete = a;
    return bon;
}

struct Entier { char *t; unsigned long n, place; };
static int d_un_tenant(void *ctx, const char *t, unsigned long n)
{
    struct Entier *e = (struct Entier *)ctx;
    if (e->n + n + 1 > e->place) {
        char *q = (char *)realloc(e->t, e->place = 2 * (e->n + n) + 1);
        if (!q) return 0;
        e->t = q;
    }
    memcpy(e->t + e->n, t, n);
    e->t[e->n += n] = 0;
    return 1;
}
char *js_html(struct PageJs *p, unsigned long *n)
{
    struct Entier e = {0, 0, 0};
    if (!js_html_morceaux(p, d_un_tenant, &e) && e.t) free(e.t), e.t = 0;
    if (n) *n = e.t ? e.n : 0;
    return e.t;
}

/* Le texte que rend cette fonction de dom.js ; à rendre par js_liberer. */
static char *texte_de(struct PageJs *p, const char *nom)
{
    int a = p->arrete;
    JSValue r;
    char *t = 0;
    p->arrete = 0, refuses = 0;
    p->debut = p->tout = p->h.heure(p->h.ctx);
    r = appeler(p, nom, 0, 0);
    if (JS_IsString(r) && (t = (char *)malloc(JS_StringToUTF8(r, 0) + 1)) != 0) t[JS_StringToUTF8(r, t)] = 0;
    JS_FreeValue(p->c, r);
    p->arrete = a;
    return t;
}
char *js_aller(struct PageJs *p) { return texte_de(p, "__aller"); }
void js_liberer(struct PageJs *p, char *t) { (void)p; free(t); }

unsigned long js_compile(const struct PageJs *p) { return p->compile; }

static int fuseau, ete;
void js_fuseau_dire(int f, int e) { fuseau = f, ete = e; }
int js_fuseau(long long s)                               /* l'été va du dernier dimanche de mars à celui d'octobre, à 1 h UTC */
{
    long j = (long)(s >= 0 ? s / 86400 : -((86399 - s) / 86400)), a, d, mars, octobre, k;
    if (!ete) return fuseau;
    a = 1970 + (long)((double)j / 365.2425);
    for (;; a--) {                                       /* le 1er janvier de l'année a, en jours depuis 1970 */
        d = 365L * (a - 1970) + (a - 1969) / 4 - (a - 1901) / 100 + (a - 1601) / 400;
        if (d <= j) break;
    }
    if (j - d >= 365 + ((a % 4 == 0 && a % 100) || a % 400 == 0)) d += 365 + ((a % 4 == 0 && a % 100) || a % 400 == 0), a++;
    k = (a % 4 == 0 && a % 100) || a % 400 == 0;
    mars = d + 89 + k;                                   /* le 31 mars, le 31 octobre ; le 1er janvier 1970 était un jeudi */
    octobre = d + 303 + k;
    mars -= ((mars + 4) % 7 + 7) % 7;
    octobre -= ((octobre + 4) % 7 + 7) % 7;
    return fuseau + (s >= mars * 86400LL + 3600 && s < octobre * 86400LL + 3600 ? 60 : 0);
}

void js_oublier_scripts(struct PageJs *p)
{
    const int a = p->arrete;
    p->arrete = 0, refuses = 0;
    p->debut = p->tout = p->h.heure(p->h.ctx);
    JS_FreeValue(p->c, appeler(p, "__alleger", 0, 0));
    JS_ForgetScripts(p->rt);
    JS_Trim(p->rt);
    p->arrete = a;
}

void js_presser(struct PageJs *p) { if (p) p->presse = 1; }
unsigned long js_memoire(const struct PageJs *p)
{
    return (unsigned long)JS_MallocSize(p->rt);
}

void js_fermer(struct PageJs *p)
{
    if (!p) return;
    while (p->attentes) {
        struct Attente *q = p->attentes;
        p->attentes = q->suivant;
        if (p->h.rendre) p->h.rendre(p->h.ctx, &q->r);
        free(q);
    }
    if (p->c) tenues_finir(p, 0);
    while (p->nb_cadres) JS_FreeContext(p->cadres[--p->nb_cadres]);
    if (p->c) {
        int k;
        for (k = 0; k < NOEUD; k++) JS_FreeAtom(p->c, p->noeud[k]);
        JS_FreeContext(p->c);
    }
    JS_FreeRuntime(p->rt);
    free(p);
}
