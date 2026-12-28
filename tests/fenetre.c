/* fenetre.c : un script lu par une petite fenêtre (JS_EvalSource) se compile comme s'il était entier en mémoire, octet pour octet, ses erreurs et leurs lignes comprises.
 *
 * fenetre [N [GRAINE]] : N scripts tirés au hasard, où tout ce qui peut tomber sur un bord y tombe : commentaires et textes énormes, modèles imbriqués, accents, expressions
 * régulières, classes, scripts coupés. Chacun est lu par des fenêtres au hasard, en morceaux au hasard.   fenetre FICHIER... : ces scripts-là. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../js/quickjs/quickjs.h"

int js_fuseau(long long s) { (void)s; return 0; }
static unsigned g;
static unsigned hasard(unsigned n) { g = g * 1103515245u + 12345u; return (g >> 8) % n; }

/* --- la source : elle rend peu à la fois, et vérifie que ce qu'elle a donné est resté devant --- */
struct Texte { const char *t; size_t n; int behind, petits, ouvertures; };
struct Lecture { const struct Texte *t; size_t p; };
static void *ouvrir(void *v)
{
    struct Lecture *l = calloc(1, sizeof(*l));
    l->t = v;
    ((struct Texte *)v)->ouvertures++;
    return l;
}
static int lire(void *v, uint8_t *o, int n, int max)
{
    struct Lecture *l = v;
    size_t k = (size_t)(max - n), garde = l->p < (size_t)l->t->behind ? l->p : (size_t)l->t->behind;
    if (max - n < 512 || (size_t)n < garde || memcmp(o + n - garde, l->t->t + l->p - garde, garde)) {
        printf("la fenêtre ne tient pas ce qu'elle promet\n");
        exit(2);
    }
    if (l->t->petits) k = 1 + hasard(k < 700 ? (unsigned)k : 700);
    if (k > l->t->n - l->p) k = l->t->n - l->p;
    memcpy(o + n, l->t->t + l->p, k);
    l->p += k;
    return (int)k;
}

/* --- le résultat : le code, ou l'erreur et sa pile --- */
struct Resultat { char *o; size_t n; int erreur, coupe; };
static struct Resultat compiler(struct Texte *t, int genre, const JSSource *s)
{
    JSRuntime *rt = JS_NewRuntime();
    JSContext *c = JS_NewContext(rt);
    struct Resultat r = {0, 0, 0, 0};
    JSSource source;
    JSValue v;
    JS_SetMaxStackSize(rt, 0);
    JS_SetStripInfo(rt, JS_SHORT_SOURCE | JS_STRIP_LINES);
    if (s) {
        source = *s;
        source.open = ouvrir, source.read = lire, source.close = free, source.opaque = t;
        v = JS_EvalSource(c, &source, "essai", genre | JS_EVAL_FLAG_COMPILE_ONLY);
        r.coupe = source.error == JS_SOURCE_NOT_UTF8;
    } else {
        v = JS_Eval(c, t->t, t->n, "essai", genre | JS_EVAL_FLAG_COMPILE_ONLY);
    }
    if (JS_IsException(v)) {
        JSValue e = JS_GetException(c), pile = JS_GetPropertyStr(c, e, "stack");
        const char *a = JS_ToCString(c, e), *b = JS_ToCString(c, pile);
        r.erreur = 1;
        r.n = strlen(a) + strlen(b) + 1;
        r.o = malloc(r.n + 1);
        sprintf(r.o, "%s\n%s", a, b);
        JS_FreeCString(c, a);
        JS_FreeCString(c, b);
        JS_FreeValue(c, pile);
        JS_FreeValue(c, e);
    } else {
        uint8_t *o = JS_WriteObject(c, &r.n, v, JS_WRITE_OBJ_BYTECODE);
        r.o = malloc(r.n + 1);
        memcpy(r.o, o, r.n);
        js_free(c, o);
        JS_FreeValue(c, v);
    }
    JS_FreeContext(c);
    JS_FreeRuntime(rt);
    return r;
}

static int refuses, codes;
static int comparer(const char *texte, size_t n, int genre, const char *nom, int vraies)
{
    struct Texte t = {texte, n, 0, 0, 0};
    const struct Resultat a = compiler(&t, genre, NULL);
    int k, mauvais = 0;
    if (a.erreur) refuses++;
    else codes++;
    for (k = 0; k < 3; k++) {
        JSSource s;
        struct Resultat b;
        memset(&s, 0, sizeof(s));
        if (vraies && !k) s.behind = s.window = 32768, s.length = (uint32_t)n;   /* comme dans Caravelle */
        else s.behind = hasard(900), s.window = hasard(1200), s.ahead = 33 + hasard(300), s.length = hasard(2) ? (uint32_t)n : 0;
        t.behind = s.behind < 400 ? 400 : (int)s.behind;
        t.petits = (int)hasard(2);
        b = compiler(&t, genre, &s);
        if (!b.coupe && (a.erreur != b.erreur || a.n != b.n || memcmp(a.o, b.o, a.n))) {
            printf("%s, fenêtre %u + %u, %u d'avance : %s\n  au lieu de : %s\n", nom, s.behind, s.window, s.ahead, b.erreur ? b.o : "un autre code", a.erreur ? a.o : "du code");
            mauvais = 1;
        }
        free(b.o);
    }
    free(a.o);
    return mauvais;
}

/* --- des scripts au hasard --- */
static char *o;
static size_t place, plein;
static int module;
static void mettre(const char *t)
{
    const size_t n = strlen(t);
    if (plein + n + 1 > place) o = realloc(o, place = (plein + n + 1) * 2);
    memcpy(o + plein, t, n + 1);
    plein += n;
}
static void numero(const char *forme, unsigned n)
{
    char b[60];
    sprintf(b, forme, hasard(n));
    mettre(b);
}
#define UN_DE(...) do { static const char *const l_[] = {__VA_ARGS__}; mettre(l_[hasard(sizeof(l_) / sizeof(l_[0]))]); } while (0)
static void bloc(int prof);
static void expression(int prof);
static void blancs(void)
{
    unsigned k = hasard(3), n;
    while (k--) UN_DE(" ", "", "\n", "  ", "\t", "\r\n", "/* x */", "// fin\n", "\xC2\xA0", "\xE2\x80\xA8", "/* d\xC3\xA9 \n */");
    if (!hasard(400)) for (mettre("/*"), n = hasard(6000); ; n--) { if (!n) { mettre("*/"); break; } UN_DE("*", "*", "*", "\xE2\x82\xAC"); }
    if (!hasard(400)) for (mettre("//"), n = hasard(5000); ; n--) { if (!n) { mettre("\n"); break; } mettre("a b"); }
}
static void texte(void)
{
    unsigned n = hasard(12) ? hasard(12) : hasard(3000);
    const char *q = hasard(2) ? "\"" : "'";
    mettre(q);
    while (n--) UN_DE("a", "bc", "\xC3\xA9", "\xE2\x82\xAC", "\xF0\x9F\x98\x80", "\\n", "\\x41", "\\u0042", "\\u{1F600}", "\\\n", " ", "$", "{", "\\\\", "/", "\\\r\n");
    mettre(q);
}
static void modele(int prof)
{
    unsigned k = hasard(4), n;
    mettre("`");
    for (;;) {
        for (n = hasard(15) ? hasard(10) : hasard(2500); n; n--) UN_DE("a", "b ", "\xC3\xA9", "\n", "$ ", "\\`", "{", "}", "\\${", "\\u0041", "\r\n");
        if (!k--) break;
        mettre("${");
        expression(prof + 1);
        blancs();
        mettre("}");
    }
    mettre("`");
}
static void reguliere(void)
{
    unsigned n = 1 + hasard(12);
    mettre("(/x");
    while (n--) UN_DE("a", "[/b]", "\\/", "\\d+", "(c|d)", "\xC3\xA9", ".", "[^\\]x]");
    UN_DE("/)", "/gi)", "/u)", "/s)");
}
static void parametres(void)
{
    unsigned k = hasard(4), i;
    char b[40];
    for (i = 0; i < k; i++) {
        if (i) mettre(",");
        blancs();
        if (hasard(6)) sprintf(b, "p%u", i);
        else sprintf(b, "{q%u,r%u=1}={}", i, i);
        mettre(b);
    }
}
static void corps(int prof)
{
    unsigned k = hasard(prof > 4 ? 2 : 5);
    mettre("{");
    blancs();
    while (k--) bloc(prof + 1);
    if (!hasard(4)) UN_DE("this._super();", "this.base ( );", "this.callSuper();", "var w=require('m');");
    if (!hasard(30)) for (k = hasard(400); k; k--) mettre("a=a+1;");
    if (!hasard(5)) mettre("this.callSuper()");
    mettre("}");
}
static void liste(int prof, const char *a, const char *z)
{
    unsigned n = hasard(6);
    mettre(a);
    for (; n; n--) {
        expression(prof + 1);
        mettre(",");
        blancs();
    }
    mettre(z);
}
static void objet(int prof)
{
    unsigned n = hasard(6);
    mettre("({");
    for (; n; n--) {
        switch (hasard(6)) {
        case 0: texte(), mettre(":"), expression(prof + 1); break;
        case 1: mettre("get m(){return 1}"); break;
        case 2: mettre("async*g("), parametres(), mettre(")"), corps(prof); break;
        case 3: mettre("["), expression(prof + 1), mettre("](x)"), corps(prof); break;
        case 4: mettre("...a"); break;
        default: mettre("k:"), blancs(), expression(prof + 1);
        }
        mettre(",");
        blancs();
    }
    mettre("})");
}
static void classe(int prof)
{
    unsigned n = hasard(5);
    mettre(hasard(2) ? "(class extends b{" : "(class{");
    for (; n; n--) {
        switch (hasard(4)) {
        case 0: mettre("static s=1;"); break;
        case 1: mettre("['c'+1](){}"); break;
        case 2: mettre("static{a=1;}"); break;
        default: numero("n%u(", 999), parametres(), mettre(")"), corps(prof);
        }
        blancs();
    }
    if (hasard(2)) mettre("#p=2;m(){return this.#p}");
    mettre("})");
}
static void expression(int prof)
{
    switch (hasard(prof > 5 ? 6 : 24)) {
    case 0: UN_DE("12", "0x1F", "1.5e3", "1_000", "0b101", ".5", "0o17", "7n"); break;
    case 1: UN_DE("a", "b", "cde", "fghij", "\xC3\xA9t\xC3\xA9", "$", "_x1", "longNomDeVariable", "\\u0061b", "z\\u{62}", "of", "async", "get", "set", "functionnel", "let1"); break;
    case 2: texte(); break;
    case 3: mettre("this.x"); break;
    case 4: reguliere(); break;
    case 5: mettre("null"); break;
    case 6: mettre("("), expression(prof + 1), blancs(), mettre("+"), blancs(), expression(prof + 1), mettre(")"); break;
    case 7: modele(prof); break;
    case 8: mettre("function"), blancs(), mettre("("), parametres(), mettre(")"), corps(prof); break;
    case 9: mettre("(("), parametres(), mettre(")=>"), corps(prof), mettre(")"); break;
    case 10: mettre("(("), parametres(), mettre(")=>("), expression(prof + 1), mettre("))"); break;
    case 11: liste(prof, "[", "]"); break;
    case 12: case 13: objet(prof); break;
    case 14: mettre("a?.b?.["), expression(prof + 1), mettre("]"); break;
    case 15: mettre("(a?"), expression(prof + 1), mettre(":"), expression(prof + 1), mettre(")"); break;
    case 16: UN_DE("(a>>>=b)", "([a,b]=[b,a])", "({a,b:cde}=f)", "(async x=>{await x})", "(-(x=>x))"); break;
    case 17: liste(prof, "new f(", "a)"); break;
    case 18: liste(prof, "f(", "a)"); break;
    case 19: mettre("a"), modele(prof); break;
    case 20: classe(prof); break;
    case 21: mettre("(function(require,exports,module)"), corps(prof), mettre(")"); break;
    default: mettre("(-"), expression(prof + 1), mettre(")");
    }
}
static void bloc(int prof)
{
    if (!hasard(4)) blancs();
    switch (hasard(prof > 4 ? 4 : 13)) {
    case 0: mettre("a="), expression(prof), mettre(";"); break;
    case 1: numero("var v%u=", 99), expression(prof), mettre("\n;"); break;
    case 2: mettre("f("), expression(prof), mettre(");"); break;
    case 3: mettre("if(a)"), blancs(), mettre("b=1;else b=2;"); break;
    case 4: numero("function h%u(", 9999), parametres(), mettre(")"), corps(prof); break;
    case 5: mettre("for(var i=0;i<9;i++)"), corps(prof); break;
    case 6: mettre("try"), corps(prof), mettre("catch"), blancs(), mettre("(e)"), corps(prof); break;
    case 7: numero("{let v%u=1;}", 99); break;
    case 8: numero("lab%u", 9999), blancs(), mettre(":a=1;"); break;
    case 9: mettre("switch(a){case 1:"), bloc(prof + 1), mettre("default:}"); break;
    case 10: mettre("for(var k of "), expression(prof + 1), mettre(")a=k;"); break;
    case 11: if (!module) mettre("\n<!-- html \n"); break;
    default: mettre("("), expression(prof), mettre(")\n;");
    }
}

int main(int n, char **v)
{
    const int fichiers = n > 1 && (v[1][0] < '0' || v[1][0] > '9'), tours = fichiers ? n - 1 : n > 1 ? atoi(v[1]) : 2000;
    const unsigned graine = !fichiers && n > 2 ? (unsigned)atoi(v[2]) : 1;
    int i, mauvais = 0;
    for (i = 0; i < tours; i++) {
        char nom[300];
        char *t;
        size_t l;
        g = graine + (unsigned)i * 7919u;
        if (fichiers) {
            FILE *f = fopen(v[i + 1], "rb");
            if (!f) return 2;
            fseek(f, 0, SEEK_END);
            l = (size_t)ftell(f);
            rewind(f);
            t = malloc(l + 1);
            l = fread(t, 1, l, f);
            fclose(f);
            snprintf(nom, sizeof(nom), "%s", v[i + 1]);
            t[l] = 0;
            mauvais += comparer(t, l, JS_EVAL_TYPE_GLOBAL, nom, 1);
            mauvais += comparer(t, l, JS_EVAL_TYPE_MODULE, nom, 1);
        } else {
            unsigned k = 1 + hasard(25);
            plein = 0;
            mettre("");
            module = (int)hasard(2);
            while (k--) bloc(0);
            if (!hasard(5) && plein > 10) plein = hasard((unsigned)plein);   /* coupé net */
            t = malloc(plein + 1);                       /* à sa taille : un octet lu de trop se voit */
            memcpy(t, o, plein);
            t[plein] = 0;
            snprintf(nom, sizeof(nom), "graine %u", graine + (unsigned)i * 7919u);
            mauvais += comparer(t, plein, module ? JS_EVAL_TYPE_MODULE : JS_EVAL_TYPE_GLOBAL, nom, hasard(8) == 0);
        }
        free(t);
    }
    free(o);
    printf("fenêtre : %d scripts, %d compilés, %d refusés comme il se doit, %d différences\n", tours, codes, refuses, mauvais);
    return mauvais != 0;
}
