/* dom_compile.c (PC) : js/dom.js compilé une fois pour toutes, plutôt qu'à chaque page. Lit dom_texte.inc (dom_inclus.py), écrit dom.inc.
 * Le format de QuickJS est le même pour toutes les machines (js/quickjs/MODIFICATIONS) : ce que le PC écrit, l'Amiga le lit. */
#include <stdio.h>
#include "quickjs.h"
#include "dom_texte.inc"

static void tableau(const char *type, const char *nom, const unsigned char *t, size_t n)
{
    size_t i;
    printf("static const %s %s[] = {", type, nom);
    for (i = 0; i < n; i++) printf("%s%d,", i % 32 ? "" : "\n", type[0] == 'c' ? (int)(signed char)t[i] : t[i]);
    printf("\n};\n");
}

int main(void)
{
    JSRuntime *rt = JS_NewRuntime();
    JSContext *c = JS_NewContext(rt);
    JSValue r;
    unsigned char *t;
    size_t n;
    JS_SetStripInfo(rt, JS_SHORT_SOURCE | JS_STRIP_LINES);
    r = JS_Eval(c, dom_js, sizeof(dom_js) - 1, "dom.js", JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
    if (JS_IsException(r)) {
        const char *s = JS_ToCString(c, JS_GetException(c));
        fprintf(stderr, "dom.js : %s\n", s ? s : "?");
        return 1;
    }
    if (!(t = JS_WriteObject(c, &n, r, JS_WRITE_OBJ_BYTECODE))) return 1;
    printf("/* fait par outils/dom_compile.c : js/dom.js compilé (%lu octets) et les entités */\n", (unsigned long)n);
    tableau("unsigned char", "dom_js", t, n);
    tableau("char", "entites_js", (const unsigned char *)entites_js, sizeof(entites_js));
    js_free(c, t);
    JS_FreeValue(c, r);
    JS_FreeContext(c);
    JS_FreeRuntime(rt);
    return 0;
}
