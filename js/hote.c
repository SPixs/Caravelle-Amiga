/* hote.c : QuickJS et le DOM de dom.js, au service d'une page (hote.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hote.h"
#include "scripts.h"
#include "quickjs/quickjs.h"
#include "dom.inc"                                       /* fait par outils/dom_inclus.py : dom_js, entites_js */

struct Precompile { struct Precompile *suivant; struct ReponseJs r; char adresse[1]; };
struct PageJs {
    struct HoteJs h;
    JSRuntime *rt;
    JSContext *c;
    unsigned long debut, tout;                           /* de ce qui s'exécute ; de l'ordre */
    JSContext *cadres[8];                                /* les pages de ses cadres : un contexte chacune */
    int nb_cadres;
    unsigned long total;                                 /* h.total avant les cadres */
    unsigned long compile;                               /* ms passées à compiler */
    struct Precompile *precompiles;                      /* rendus par lire, pas encore exécutés */
    int arrete;                                          /* le temps est écoulé : plus rien ne s'exécute */
};

static struct PageJs *page_de(JSContext *c) { return (struct PageJs *)JS_GetContextOpaque(c); }

static int interrompre(JSRuntime *rt, void *v)
{
    struct PageJs *p = (struct PageJs *)v;
    (void)rt;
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
    const char *s = JS_ToCString(p->c, e);
    char b[400];
    unsigned long n = 0;
    while (*ou && n < 100) b[n++] = *ou++;
    while (s && *s && n < sizeof(b) - 1) b[n++] = *s++;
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

/* __lire(adresse, méthode, corps, genre) : [état, type, texte], ou null. */
static JSValue f_lire(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    struct PageJs *p = page_de(c);
    const char *s[4] = {0, 0, 0, 0};
    struct ReponseJs r;
    JSValue a = JS_NULL;
    int k;
    (void)t;
    if (n < 4) return JS_NULL;
    for (k = 0; k < 4; k++) if (!(s[k] = JS_ToCString(c, v[k]))) return JS_EXCEPTION;
    memset(&r, 0, sizeof(r));
    if (p->h.lire && !scripts_traceur(s[0], (int)strlen(s[0])) && p->h.lire(p->h.ctx, s[0], s[1], s[2], s[3], &r)) {
        a = JS_NewArray(c);
        JS_SetPropertyUint32(c, a, 0, JS_NewInt32(c, r.etat));
        JS_SetPropertyUint32(c, a, 1, JS_NewString(c, r.type ? r.type : ""));
        if (r.compile && !strcmp(s[3], "script")) {      /* S178 : son texte reste vide ; f_evaluer reconnaît l'adresse */
            struct Precompile *q = (struct Precompile *)malloc(sizeof(*q) + strlen(s[0]));
            JS_SetPropertyUint32(c, a, 2, JS_NewString(c, ""));
            if (q) {
                strcpy(q->adresse, s[0]);
                q->r = r;
                q->suivant = p->precompiles;
                p->precompiles = q;
                r.texte = 0;
            }
        } else {
            JS_SetPropertyUint32(c, a, 2, JS_NewStringLen(c, r.texte ? r.texte : "", r.texte ? r.n : 0));
        }
        if (p->h.rendre) p->h.rendre(p->h.ctx, &r);
    }
    for (k = 0; k < 4; k++) JS_FreeCString(c, s[k]);
    return a;
}

/* __coder(texte, attribut) : &, <, > (ou &, \") et l'espace insécable en entités ; le même texte s'il n'y en a pas. */
static JSValue f_coder(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    size_t l, i, k = 0;
    int attribut = n > 1 && JS_ToBool(c, v[1]) > 0;
    const char *s = n ? JS_ToCStringLen(c, &l, v[0]) : 0;
    char *d;
    JSValue r;
    (void)t;
    if (!s) return JS_EXCEPTION;
    for (i = 0; i < l; i++) k += s[i] == '&' || (attribut ? s[i] == '"' : s[i] == '<' || s[i] == '>') || (s[i] == '\xC2' && s[i + 1] == '\xA0');
    if (!k) {
        JS_FreeCString(c, s);
        return JS_IsString(v[0]) ? JS_DupValue(c, v[0]) : JS_ToString(c, v[0]);
    }
    if (!(d = (char *)js_malloc(c, l + 5 * k + 1))) {
        JS_FreeCString(c, s);
        return JS_EXCEPTION;
    }
    for (i = k = 0; i < l; i++) {
        const char *e = s[i] == '&' ? "&amp;" : attribut && s[i] == '"' ? "&quot;" : !attribut && s[i] == '<' ? "&lt;" : !attribut && s[i] == '>' ? "&gt;" : 0;
        if (s[i] == '\xC2' && s[i + 1] == '\xA0') e = "&nbsp;", i++;
        if (!e) d[k++] = s[i];
        else while (*e) d[k++] = *e++;
    }
    JS_FreeCString(c, s);
    r = JS_NewStringLen(c, d, k);
    js_free(c, d);
    return r;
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

/* --- la page à mesurer, écrite d'après le DOM de dom.js : ce que ferait sa fonction rendre, dix fois plus vite (S177) --- */

enum { A_NOM, A_T, A_V, A_A, A_C, A_N, A_P, A_I, A_VAL, A_COCHE, A_CHOISI, A_F, A_SH, A_NB };
static const char *const champs_dom[A_NB] = {"_nom", "_t", "_v", "_a", "_c", "_n", "_p", "_i", "_val", "_coche", "selected", "_f", "_sh"};
struct Ecrit {
    JSContext *c;
    JSAtom a[A_NB];
    JSValueConst rendre, numeroter;                      /* dom.js : ce qui est rare ; le numéro d'un élément qui n'en a pas */
    char *t;
    size_t n, place;
    int manque;
};

static void ecrire(struct Ecrit *e, const char *t, size_t n)
{
    if (e->manque) return;
    if (e->n + n + 1 > e->place) {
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

static void ecrire_code(struct Ecrit *e, const char *s, size_t n, int attribut)   /* comme f_coder */
{
    size_t i, d = 0;
    for (i = 0; i < n; i++) {
        const char *x = s[i] == '&' ? "&amp;" : attribut && s[i] == '"' ? "&quot;" : !attribut && s[i] == '<' ? "&lt;" : !attribut && s[i] == '>' ? "&gt;" : 0;
        size_t long_de = 1;
        if (s[i] == '\xC2' && s[i + 1] == '\xA0') x = "&nbsp;", long_de = 2;
        if (!x) continue;
        ecrire(e, s + d, i - d);
        ecrire(e, x, strlen(x));
        i += long_de - 1;
        d = i + 1;
    }
    ecrire(e, s + d, n - d);
}

static void ecrire_js(struct Ecrit *e, JSValueConst v, int code)   /* 0 : tel quel ; 1 : un texte ; 2 : un attribut */
{
    size_t n;
    const char *s = JS_ToCStringLen(e->c, &n, v);
    if (!s) {
        e->manque = 1;
        return;
    }
    if (code) ecrire_code(e, s, n, code == 2);
    else ecrire(e, s, n);
    JS_FreeCString(e->c, s);
}

static JSValue champ(struct Ecrit *e, JSValueConst n, int k) { return JS_GetProperty(e->c, n, e->a[k]); }
static int un_de(const char *t, const char *liste)       /* « |a|b|c| » */
{
    size_t n = strlen(t);
    const char *p = liste;
    while ((p = strstr(p, t)) != 0) {
        if (p[-1] == '|' && p[n] == '|') return 1;
        p++;
    }
    return 0;
}

static void ecrire_noeuds(struct Ecrit *e, JSValueConst premier, int brut, int prof);

static void ecrire_element(struct Ecrit *e, JSValueConst n, const char *b, int prof)
{
    JSContext *c = e->c;
    JSValue a, v, w;
    JSPropertyEnum *tab = 0;
    uint32_t nb = 0, k;
    char num[24];
    if (un_de(b, "|script|noscript|template|")) return;
    v = champ(e, n, A_SH);
    w = champ(e, n, A_F);
    k = !JS_IsUndefined(v) || !JS_IsUndefined(w) || un_de(b, "|slot|textarea|head|") || prof > 200;
    JS_FreeValue(c, v);
    JS_FreeValue(c, w);
    if (k) {
        JSValue z[2] = {JS_DupValue(c, n), JS_TRUE};
        v = JS_Call(c, e->rendre, JS_UNDEFINED, 2, z);
        JS_FreeValue(c, z[0]);
        if (JS_IsException(v)) e->manque = 1;
        else ecrire_js(e, v, 0);
        JS_FreeValue(c, v);
        return;
    }
    ecrire(e, "<", 1);
    ecrire(e, b, strlen(b));
    a = champ(e, n, A_A);
    v = champ(e, n, A_VAL);
    w = champ(e, n, A_COCHE);
    if (JS_GetOwnPropertyNames(c, &tab, &nb, a, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) e->manque = 1, nb = 0;
    for (k = 0; k < nb && !e->manque; k++) {
        const char *q = JS_AtomToCString(c, tab[k].atom);
        JSValue x;
        if (!q) {
            e->manque = 1;
            break;
        }
        if (!(q[0] == 'o' && q[1] == 'n') && strcmp(q, "data-cvl") && strcmp(q, "srcdoc") && !(!strcmp(q, "value") && !JS_IsUndefined(v)) &&
            !(!strcmp(q, "checked") && !JS_IsUndefined(w)) && !(!strcmp(q, "selected") && !strcmp(b, "option"))) {
            ecrire(e, " ", 1);
            ecrire(e, q, strlen(q));
            ecrire(e, "=\"", 2);
            x = JS_GetProperty(c, a, tab[k].atom);
            ecrire_js(e, x, 2);
            JS_FreeValue(c, x);
            ecrire(e, "\"", 1);
        }
        JS_FreeCString(c, q);
    }
    if (tab) JS_FreePropertyEnum(c, tab, nb);
    JS_FreeValue(c, a);
    if (!strcmp(b, "input")) {
        if (!JS_IsUndefined(v)) {
            ecrire(e, " value=\"", 8);
            ecrire_js(e, v, 2);
            ecrire(e, "\"", 1);
        }
        if (JS_ToBool(c, w) > 0) ecrire(e, " checked", 8);
    } else if (!strcmp(b, "option")) {
        JSValue x = champ(e, n, A_CHOISI);
        if (JS_ToBool(c, x) > 0) ecrire(e, " selected", 9);
        JS_FreeValue(c, x);
    }
    JS_FreeValue(c, v);
    JS_FreeValue(c, w);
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
        snprintf(num, sizeof(num), " data-cvl=\"%d\">", (int)i);
        ecrire(e, num, strlen(num));
    }
    JS_FreeValue(c, v);
    if (un_de(b, "|area|base|br|col|embed|hr|img|input|link|meta|param|source|track|wbr|")) return;
    v = champ(e, n, A_C);
    ecrire_noeuds(e, v, un_de(b, "|style|xmp|iframe|noembed|noframes|"), prof + 1);
    JS_FreeValue(c, v);
    ecrire(e, "</", 2);
    ecrire(e, b, strlen(b));
    ecrire(e, ">", 1);
}

static void ecrire_noeuds(struct Ecrit *e, JSValueConst premier, int brut, int prof)   /* et ses frères */
{
    JSContext *c = e->c;
    JSValue n = JS_DupValue(c, premier), s, v;
    while (JS_IsObject(n) && !e->manque) {
        v = champ(e, n, A_NOM);
        if (JS_IsString(v)) {
            const char *b = JS_ToCString(c, v);
            if (b) ecrire_element(e, n, b, prof);
            else e->manque = 1;
            JS_FreeCString(c, b);
        } else {
            int32_t t = 0;
            JSValue x = champ(e, n, A_T);
            JS_ToInt32(c, &t, x);
            JS_FreeValue(c, x);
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

/* __mesurer(doctype, <html>, largeur, hauteur, adresse, rendre, numéroter) : [la géométrie, la place de chaque numéro dans ce texte, plus un] */
static JSValue f_mesurer(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    struct PageJs *p = page_de(c);
    struct Ecrit e;
    int32_t larg = 0, haut = 0, *places, max = 0, i, no;
    const char *u, *g = 0;
    unsigned long m = 0, q;
    JSValue r = JS_NULL, x[3];
    int k;
    (void)t;
    if (n < 7 || !(u = JS_ToCString(c, v[4]))) return JS_NULL;
    JS_ToInt32(c, &larg, v[2]), JS_ToInt32(c, &haut, v[3]);
    memset(&e, 0, sizeof(e));
    e.c = c;
    e.rendre = v[5];
    e.numeroter = v[6];
    for (k = 0; k < A_NB; k++) e.a[k] = JS_NewAtom(c, champs_dom[k]);
    ecrire_js(&e, v[0], 0);
    ecrire_noeuds(&e, v[1], 0, 0);
    ecrire(&e, "", 1);
    for (k = 0; k < A_NB; k++) JS_FreeAtom(c, e.a[k]);
    if (!e.manque) g = p->h.mesurer(p->h.ctx, e.t, (unsigned long)e.n - 1, u, larg, haut, &m);
    js_free(c, e.t);
    JS_FreeCString(c, u);
    if (g) {                                             /* « numéro champs… » par ligne */
        for (q = 0; q < m; q++) {
            for (no = 0; q < m && g[q] >= '0' && g[q] <= '9'; q++) no = no * 10 + g[q] - '0';
            if (no > max) max = no;
            while (q < m && g[q] != '\n') q++;
        }
        if ((places = (int32_t *)js_mallocz(c, ((size_t)max + 1) * sizeof(*places))) != 0) {
            for (q = 0; q < m; q++) {
                i = (int32_t)q;
                for (no = 0; q < m && g[q] >= '0' && g[q] <= '9'; q++) no = no * 10 + g[q] - '0';
                if (q > (unsigned long)i) places[no] = i + 1;
                while (q < m && g[q] != '\n') q++;
            }
            x[1] = x[2] = JS_UNDEFINED;
            x[0] = JS_NewArrayBufferCopy(c, (const uint8_t *)places, ((size_t)max + 1) * sizeof(*places));
            js_free(c, places);
            r = JS_NewArray(c);
            JS_SetPropertyUint32(c, r, 0, JS_NewStringLen(c, g, m));
            JS_SetPropertyUint32(c, r, 1, JS_NewTypedArray(c, 3, x, JS_TYPED_ARRAY_INT32));
            JS_FreeValue(c, x[0]);
        }
    }
    p->debut = p->h.heure(p->h.ctx);                     /* il avance : pas une boucle sans fin (les mesures sont comptées) */
    return r;
}

/* __evaluer(texte, adresse, module) : l'exception revient à dom.js. */
/* Le script de cette adresse, s'il est venu compilé. JS_UNDEFINED : non ; une exception : il ne vaut rien. */
static JSValue precompile(JSContext *c, struct PageJs *p, const char *adresse)
{
    struct Precompile **q = &p->precompiles, *x;
    JSValue r;
    while (*q && strcmp((*q)->adresse, adresse)) q = &(*q)->suivant;
    if (!(x = *q)) return JS_UNDEFINED;
    *q = x->suivant;
    r = JS_ReadObject(c, (const uint8_t *)x->r.texte, x->r.n, JS_READ_OBJ_BYTECODE);
    if (p->h.rendre) p->h.rendre(p->h.ctx, &x->r);
    free(x);
    return r;
}

/* __evaluer(texte, adresse, module, extérieur) : le quatrième dit que le texte vient de cette adresse, qui le garde compilé. */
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
    if (module) {
        r = JS_Eval(c, s, l, u, JS_EVAL_TYPE_MODULE);
    } else {
        if (dehors && !l) {
            r = precompile(c, p, u);
            if (JS_IsException(r)) {                     /* d'une autre version : son texte, comme la première fois */
                JS_FreeValue(c, JS_GetException(c));
                r = JS_UNDEFINED;
                if (p->h.compile) p->h.compile(p->h.ctx, u, 0, 0);
                if (!p->h.lire || !p->h.lire(p->h.ctx, u, "GET", "", "module", &neuf)) neuf.texte = 0;
            }
        }
        if (JS_IsUndefined(r)) {
            r = JS_Eval(c, neuf.texte ? neuf.texte : s, neuf.texte ? neuf.n : l, u, JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
            if (dehors && l + neuf.n > 2000 && p->h.compile && !JS_IsException(r) && (o = JS_WriteObject(c, &k, r, JS_WRITE_OBJ_BYTECODE)) != 0) {
                p->h.compile(p->h.ctx, u, o, (unsigned long)k);
                js_free(c, o);
            }
        }
        p->compile += p->h.heure(p->h.ctx) - avant;
        if (!JS_IsException(r)) r = JS_EvalFunction(c, r);
    }
    if (neuf.texte && p->h.rendre) p->h.rendre(p->h.ctx, &neuf);
    JS_FreeCString(c, s);
    JS_FreeCString(c, u);
    if (JS_IsException(r)) return r;
    if (module) return r;                                /* une promesse */
    JS_FreeValue(c, r);
    return JS_UNDEFINED;
}

static JSValue f_microtaches(JSContext *c, JSValueConst t, int n, JSValueConst *v)
{
    struct PageJs *p = page_de(c);
    JSContext *q;
    int k, r;
    (void)t, (void)n, (void)v;
    p->debut = p->h.heure(p->h.ctx);
    for (k = 0; k < 100000 && !p->arrete && (r = JS_ExecutePendingJob(p->rt, &q)) != 0; k++) if (r < 0) dire_exception(p, "promesse : ");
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

static JSModuleDef *module_lire(JSContext *c, const char *nom, void *v)
{
    struct PageJs *p = page_de(c);
    struct ReponseJs r;
    JSValue f, meta;
    JSModuleDef *m;
    char *t;
    (void)v;
    memset(&r, 0, sizeof(r));
    if (!p->h.lire || !p->h.lire(p->h.ctx, nom, "GET", "", "module", &r) || r.etat >= 400 || !r.texte) {
        if (r.texte && p->h.rendre) p->h.rendre(p->h.ctx, &r);
        JS_ThrowTypeError(c, "Failed to fetch dynamically imported module: %s", nom);
        return 0;
    }
    if (!(t = (char *)js_malloc(c, r.n + 1))) return 0;
    memcpy(t, r.texte, r.n);
    t[r.n] = 0;
    f = JS_Eval(c, t, r.n, nom, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    js_free(c, t);
    if (p->h.rendre) p->h.rendre(p->h.ctx, &r);
    if (JS_IsException(f)) return 0;
    m = (JSModuleDef *)JS_VALUE_GET_PTR(f);
    meta = JS_GetImportMeta(c, m);
    if (!JS_IsException(meta)) {
        JS_DefinePropertyValueStr(c, meta, "url", JS_NewString(c, nom), JS_PROP_C_W_E);
        JS_FreeValue(c, meta);
    }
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
    poser_f(c, g, "__lire", f_lire, 4);
    poser_f(c, g, "__coder", f_coder, 2);
    poser_f(c, g, "__evaluer", f_evaluer, 4);
    poser_f(c, g, "__microtaches", f_microtaches, 0);
    if (h->prevoir) poser_f(c, g, "__prevoir", f_prevoir, 1);
    if (h->mesurer) poser_f(c, g, "__mesurer", f_mesurer, 7);
    if (h->mesurer && h->nomme) poser_f(c, g, "__nomme", f_nomme, 2);
    if (!cadre) poser_f(c, g, "__cadre", f_cadre, 5);
    o = JS_NewObject(c);
    JS_SetPropertyStr(c, o, "url", JS_NewString(c, adresse));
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
    r = JS_Eval(c, dom_js, sizeof(dom_js) - 1, "dom.js", JS_EVAL_TYPE_GLOBAL);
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
static void *t_malloc(JSMallocState *s, size_t n)
{
    void *p = n && s->malloc_size + n <= s->malloc_limit - 1 ? tas_prendre((struct Tas *)s->opaque, n) : 0;
    if (p) s->malloc_count++, s->malloc_size += tas_taille(p) + 8;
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
    if (!p) return t_malloc(s, n);
    if (!n) {
        t_free(s, p);
        return 0;
    }
    avant = tas_taille(p);
    if (s->malloc_size + n - avant > s->malloc_limit - 1 || !(p = tas_changer((struct Tas *)s->opaque, p, n))) return 0;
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
    p->h = *h;
    p->total = h->total;
    p->debut = p->tout = h->heure(h->ctx);
    if (!(p->rt = nouveau_runtime(p))) {
        free(p);
        return 0;
    }
    if (h->memoire) JS_SetMemoryLimit(p->rt, h->memoire);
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
    JSValue a = JS_NewStringLen(p->c, html, n), r;
    p->debut = p->tout = p->h.heure(p->h.ctx);
    r = appeler(p, "__charger", 1, &a);
    JS_FreeValue(p->c, r);
    return !p->arrete && !JS_IsException(r);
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
    p->arrete = 0;
    p->debut = p->tout = p->h.heure(p->h.ctx);
    a[0] = JS_NewString(p->c, genre);
    a[1] = JS_NewInt32(p->c, numero);
    a[2] = JS_NewString(p->c, valeur ? valeur : "");
    r = appeler(p, "__evenement", 3, a);
    v = JS_ToBool(p->c, r) > 0;
    JS_FreeValue(p->c, r);
    return p->arrete ? -1 : v;
}

static char *texte_de(struct PageJs *p, const char *nom, unsigned long *n)
{
    JSValue r;
    size_t l = 0;
    const char *s;
    char *t = 0;
    int a = p->arrete;
    p->arrete = 0;                                       /* un script arrêté laisse une page : la rendre quand même, à temps neuf */
    p->debut = p->tout = p->h.heure(p->h.ctx);
    r = appeler(p, nom, 0, 0);
    if (JS_IsString(r) && (s = JS_ToCStringLen(p->c, &l, r)) != 0) {
        if ((t = (char *)malloc(l + 1)) != 0) memcpy(t, s, l + 1);
        JS_FreeCString(p->c, s);
    }
    JS_FreeValue(p->c, r);
    p->arrete = a;
    if (n) *n = t ? (unsigned long)l : 0;
    return t;
}

char *js_html(struct PageJs *p, unsigned long *n) { return texte_de(p, "__html", n); }
char *js_aller(struct PageJs *p) { return texte_de(p, "__aller", 0); }
void js_liberer(struct PageJs *p, char *t) { (void)p; free(t); }

unsigned long js_compile(const struct PageJs *p) { return p->compile; }

unsigned long js_memoire(const struct PageJs *p)
{
    JSMemoryUsage u;
    JS_ComputeMemoryUsage(p->rt, &u);
    return (unsigned long)u.malloc_size;
}

void js_fermer(struct PageJs *p)
{
    if (!p) return;
    while (p->precompiles) {
        struct Precompile *q = p->precompiles;
        p->precompiles = q->suivant;
        if (p->h.rendre) p->h.rendre(p->h.ctx, &q->r);
        free(q);
    }
    while (p->nb_cadres) JS_FreeContext(p->cadres[--p->nb_cadres]);
    if (p->c) JS_FreeContext(p->c);
    JS_FreeRuntime(p->rt);
    free(p);
}
