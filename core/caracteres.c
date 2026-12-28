/* caracteres.c : des octets d'une page aux caractères Latin-1 (caracteres.h). */
#include "caracteres.h"
#include "translitteration.h"

/* Windows-1252, octets 0x80 à 0x9F (0 : non défini). Les pages « iso-8859-1 » sont lues ainsi, comme le veut HTML. */
static const unsigned short win1252[32] = {
    0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178
};

void decodeur_ouvrir(struct Decodeur *d, int codage)
{
    d->codage = codage;
    d->point = 0;
    d->restants = 0;
}

long decodeur_octet(struct Decodeur *d, unsigned char o)
{
    if (d->codage == CODAGE_WIN1252) {
        if (o >= 0x80 && o < 0xA0) return win1252[o - 0x80] ? (long)win1252[o - 0x80] : (long)CARACTERE_REMPLACEMENT;
        return o;
    }
    if (d->codage == CODAGE_LATIN9) {
        switch (o) {
        case 0xA4: return 0x20AC;
        case 0xA6: return 0x0160;
        case 0xA8: return 0x0161;
        case 0xB4: return 0x017D;
        case 0xB8: return 0x017E;
        case 0xBC: return 0x0152;
        case 0xBD: return 0x0153;
        case 0xBE: return 0x0178;
        default: return o;
        }
    }
    /* UTF-8 */
    if (d->restants) {
        if ((o & 0xC0) == 0x80) {
            d->point = (d->point << 6) | (o & 0x3F);
            if (--d->restants) return CARACTERE_INCOMPLET;
            return d->point > 0x10FFFF ? (long)CARACTERE_REMPLACEMENT : (long)d->point;
        }
        d->restants = 0;                       /* suite interrompue : le caractère cassé est perdu */
        if (o < 0x80) return o;
        /* o commence peut-être une nouvelle suite : on continue ci-dessous */
    }
    if (o < 0x80) return o;
    if (o >= 0xC2 && o <= 0xDF) { d->point = o & 0x1F; d->restants = 1; return CARACTERE_INCOMPLET; }
    if (o >= 0xE0 && o <= 0xEF) { d->point = o & 0x0F; d->restants = 2; return CARACTERE_INCOMPLET; }
    if (o >= 0xF0 && o <= 0xF4) { d->point = o & 0x07; d->restants = 3; return CARACTERE_INCOMPLET; }
    return CARACTERE_REMPLACEMENT;
}

static int egal_sans_casse(const char *a, int n, const char *b)
{
    int i;
    for (i = 0; i < n; i++) {
        char c = a[i];
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (c != b[i] || !b[i]) return 0;
    }
    return b[n] == 0;
}

int codage_nomme(const char *nom, int n)
{
    /* Les étiquettes de la norme Encoding les plus courantes ; le reste n'est pas reconnu. */
    static const char *const utf8[] = {"utf-8", "utf8", "unicode-1-1-utf-8", 0};
    static const char *const w1252[] = {"iso-8859-1", "latin1", "l1", "windows-1252", "cp1252", "us-ascii", "ascii",
                                        "iso8859-1", "iso_8859-1", "x-cp1252", 0};
    static const char *const latin9[] = {"iso-8859-15", "latin9", "iso8859-15", "iso_8859-15", "l9", 0};
    int i;
    while (n > 0 && (nom[0] == ' ' || nom[0] == '"' || nom[0] == '\'')) { nom++; n--; }
    while (n > 0 && (nom[n - 1] == ' ' || nom[n - 1] == '"' || nom[n - 1] == '\'' || nom[n - 1] == ';')) n--;
    for (i = 0; utf8[i]; i++) if (egal_sans_casse(nom, n, utf8[i])) return CODAGE_UTF8;
    for (i = 0; w1252[i]; i++) if (egal_sans_casse(nom, n, w1252[i])) return CODAGE_WIN1252;
    for (i = 0; latin9[i]; i++) if (egal_sans_casse(nom, n, latin9[i])) return CODAGE_LATIN9;
    return -1;
}

/* Latin étendu A (U+0100 à U+017F) : la lettre de base, sans accent. Œ, œ, Ĳ et ĳ sont traités à part. */
static const char latin_etendu[128 + 1] =
    "AaAaAaCc" "CcCcCcDd" "DdEeEeEe" "EeEeGgGg" "GgGgHhHh" "IiIiIiIi" "IiJjJjKk" "kLlLlLlL"
    "lLlNnNnN" "nnNnOoOo" "OoOoRrRr" "RrSsSsSs" "SsTtTtTt" "UuUuUuUu" "UuUuWwYy" "YZzZzZzs";

static int chaine(const char *texte, char s[4])
{
    int n = 0;
    while (texte[n] && n < 4) { s[n] = texte[n]; n++; }
    return n ? n : LATIN1_INCONNU;
}

int latin1_ecrire(unsigned long p, char s[4])
{
    const char *texte = 0;
    if (p < 0x20) {
        if (p == '\t' || p == '\n') { s[0] = (char)p; return 1; }
        return 0;                              /* \r et les commandes : rien */
    }
    if (p < 0x7F) { s[0] = (char)p; return 1; }
    if (p < 0xA0) return 0;
    if (p == 0xAD) return 0;                   /* trait d'union conditionnel */
    if (p <= 0xFF) { s[0] = (char)p; return 1; }
    if (p >= 0x300 && p <= 0x36F) return 0;   /* accent combinant : la lettre de base est déjà écrite */
    if (p >= 0x180 && p <= 0x2AF) {
        s[0] = (char)LATIN_B[p - 0x180];
        return s[0] ? 1 : LATIN1_INCONNU;
    }
    if (p >= 0x1E00 && p <= 0x1EFF) {
        s[0] = (char)LATIN_ADD[p - 0x1E00];
        return s[0] ? 1 : LATIN1_INCONNU;
    }
    if (p >= 0x370 && p <= 0x3FF) return chaine(GREC[p - 0x370], s);
    if (p >= 0x400 && p <= 0x45F) return chaine(CYRILLIQUE[p - 0x400], s);
    if (p >= 0x100 && p <= 0x17F) {
        switch (p) {
        case 0x132: texte = "IJ"; break;
        case 0x133: texte = "ij"; break;
        case 0x152: texte = "OE"; break;
        case 0x153: texte = "oe"; break;
        default: s[0] = latin_etendu[p - 0x100]; return 1;
        }
    } else {
        switch (p) {
        case 0x192: texte = "f"; break;
        case 0x2C6: texte = "^"; break;
        case 0x2DC: texte = "~"; break;
        case 0x2002: case 0x2003: case 0x2004: case 0x2005: case 0x2006: case 0x2007: case 0x2008: case 0x2009:
        case 0x200A: case 0x2028: case 0x2029: texte = " "; break;
        case 0x202F: s[0] = (char)0xA0; return 1;
        case 0x200B: case 0x200C: case 0x200D: case 0x200E: case 0x200F: case 0x2060: case 0xFEFF: return 0;
        case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015: case 0x2212: texte = "-"; break;
        case 0x2018: case 0x2019: case 0x201A: case 0x201B: case 0x2032: texte = "'"; break;
        case 0x201C: case 0x201D: case 0x201E: case 0x201F: case 0x2033: texte = "\""; break;
        case 0x2020: case 0x2021: texte = "+"; break;
        case 0x2022: case 0x2023: case 0x2043: case 0x25CF: case 0x25E6: s[0] = (char)0xB7; return 1;
        case 0x2026: texte = "..."; break;
        case 0x2030: texte = "%"; break;
        case 0x2039: texte = "<"; break;
        case 0x203A: texte = ">"; break;
        case 0x2044: texte = "/"; break;
        case 0x20AC: texte = "EUR"; break;
        case 0x2122: texte = "TM"; break;
        case 0x2190: texte = "<-"; break;
        case 0x2192: texte = "->"; break;
        case 0x2191: texte = "^"; break;
        case 0x2193: texte = "v"; break;
        case 0x2260: texte = "!="; break;
        case 0x2264: texte = "<="; break;
        case 0x2265: texte = ">="; break;
        case 0x2248: texte = "~"; break;
        default: return LATIN1_INCONNU;
        }
    }
    return chaine(texte, s);
}

/* Les entités de U+00A0 à U+00FF, dans l'ordre. */
static const char *const entites_latin1[96] = {
    "nbsp", "iexcl", "cent", "pound", "curren", "yen", "brvbar", "sect", "uml", "copy", "ordf", "laquo", "not",
    "shy", "reg", "macr", "deg", "plusmn", "sup2", "sup3", "acute", "micro", "para", "middot", "cedil", "sup1",
    "ordm", "raquo", "frac14", "frac12", "frac34", "iquest", "Agrave", "Aacute", "Acirc", "Atilde", "Auml", "Aring",
    "AElig", "Ccedil", "Egrave", "Eacute", "Ecirc", "Euml", "Igrave", "Iacute", "Icirc", "Iuml", "ETH", "Ntilde",
    "Ograve", "Oacute", "Ocirc", "Otilde", "Ouml", "times", "Oslash", "Ugrave", "Uacute", "Ucirc", "Uuml", "Yacute",
    "THORN", "szlig", "agrave", "aacute", "acirc", "atilde", "auml", "aring", "aelig", "ccedil", "egrave", "eacute",
    "ecirc", "euml", "igrave", "iacute", "icirc", "iuml", "eth", "ntilde", "ograve", "oacute", "ocirc", "otilde",
    "ouml", "divide", "oslash", "ugrave", "uacute", "ucirc", "uuml", "yacute", "thorn", "yuml"
};

/* Celles de HTML 4, puis les plus courantes de HTML 5 : la ponctuation que les pages protègent, quelques dessins (S197). */
static const struct { const char *nom; unsigned short point; } entites_autres[] = {
    {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}, {"hellip", 0x2026}, {"mdash", 0x2014},
    {"ndash", 0x2013}, {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"sbquo", 0x201A}, {"ldquo", 0x201C}, {"rdquo", 0x201D},
    {"bdquo", 0x201E}, {"bull", 0x2022}, {"euro", 0x20AC}, {"trade", 0x2122}, {"OElig", 0x152}, {"oelig", 0x153},
    {"Scaron", 0x160}, {"scaron", 0x161}, {"Yuml", 0x178}, {"ensp", 0x2002}, {"emsp", 0x2003}, {"thinsp", 0x2009},
    {"zwj", 0x200D}, {"zwnj", 0x200C}, {"lrm", 0x200E}, {"rlm", 0x200F}, {"minus", 0x2212}, {"prime", 0x2032},
    {"Prime", 0x2033}, {"larr", 0x2190}, {"rarr", 0x2192}, {"uarr", 0x2191}, {"darr", 0x2193}, {"dagger", 0x2020},
    {"Dagger", 0x2021}, {"permil", 0x2030}, {"lsaquo", 0x2039}, {"rsaquo", 0x203A}, {"fnof", 0x192}, {"circ", 0x2C6},
    {"tilde", 0x2DC}, {"le", 0x2264}, {"ge", 0x2265}, {"ne", 0x2260}, {"asymp", 0x2248}, {"Alpha", 0x391},
    {"Beta", 0x392}, {"Gamma", 0x393}, {"Delta", 0x394}, {"Epsilon", 0x395}, {"Zeta", 0x396}, {"Eta", 0x397},
    {"Theta", 0x398}, {"Iota", 0x399}, {"Kappa", 0x39A}, {"Lambda", 0x39B}, {"Mu", 0x39C}, {"Nu", 0x39D},
    {"Xi", 0x39E}, {"Omicron", 0x39F}, {"Pi", 0x3A0}, {"Rho", 0x3A1}, {"Sigma", 0x3A3}, {"Tau", 0x3A4},
    {"Upsilon", 0x3A5}, {"Phi", 0x3A6}, {"Chi", 0x3A7}, {"Psi", 0x3A8}, {"Omega", 0x3A9}, {"alpha", 0x3B1},
    {"beta", 0x3B2}, {"gamma", 0x3B3}, {"delta", 0x3B4}, {"epsilon", 0x3B5}, {"zeta", 0x3B6}, {"eta", 0x3B7},
    {"theta", 0x3B8}, {"iota", 0x3B9}, {"kappa", 0x3BA}, {"lambda", 0x3BB}, {"mu", 0x3BC}, {"nu", 0x3BD},
    {"xi", 0x3BE}, {"omicron", 0x3BF}, {"pi", 0x3C0}, {"rho", 0x3C1}, {"sigmaf", 0x3C2}, {"sigma", 0x3C3},
    {"tau", 0x3C4}, {"upsilon", 0x3C5}, {"phi", 0x3C6}, {"chi", 0x3C7}, {"psi", 0x3C8}, {"omega", 0x3C9},
    {"thetasym", 0x3D1}, {"upsih", 0x3D2}, {"piv", 0x3D6}, {"oline", 0x203E}, {"frasl", 0x2044}, {"image", 0x2111},
    {"weierp", 0x2118}, {"real", 0x211C}, {"alefsym", 0x2135}, {"harr", 0x2194}, {"crarr", 0x21B5}, {"lArr", 0x21D0},
    {"uArr", 0x21D1}, {"rArr", 0x21D2}, {"dArr", 0x21D3}, {"hArr", 0x21D4}, {"forall", 0x2200}, {"part", 0x2202},
    {"exist", 0x2203}, {"empty", 0x2205}, {"nabla", 0x2207}, {"isin", 0x2208}, {"notin", 0x2209}, {"ni", 0x220B},
    {"prod", 0x220F}, {"sum", 0x2211}, {"lowast", 0x2217}, {"radic", 0x221A}, {"prop", 0x221D}, {"infin", 0x221E},
    {"ang", 0x2220}, {"and", 0x2227}, {"or", 0x2228}, {"cap", 0x2229}, {"cup", 0x222A}, {"int", 0x222B},
    {"there4", 0x2234}, {"sim", 0x223C}, {"cong", 0x2245}, {"equiv", 0x2261}, {"sub", 0x2282}, {"sup", 0x2283},
    {"nsub", 0x2284}, {"sube", 0x2286}, {"supe", 0x2287}, {"oplus", 0x2295}, {"otimes", 0x2297}, {"perp", 0x22A5},
    {"sdot", 0x22C5}, {"lceil", 0x2308}, {"rceil", 0x2309}, {"lfloor", 0x230A}, {"rfloor", 0x230B}, {"lang", 0x2329},
    {"rang", 0x232A}, {"loz", 0x25CA}, {"spades", 0x2660}, {"clubs", 0x2663}, {"hearts", 0x2665}, {"diams", 0x2666},
    {"check", 0x2713}, {"cross", 0x2717}, {"star", 0x2606}, {"starf", 0x2605}, {"phone", 0x260E}, {"hyphen", 0x2010},
    {"dash", 0x2010}, {"horbar", 0x2015}, {"num", 0x23}, {"excl", 0x21}, {"comma", 0x2C}, {"period", 0x2E},
    {"colon", 0x3A}, {"semi", 0x3B}, {"lpar", 0x28}, {"rpar", 0x29}, {"lsqb", 0x5B}, {"rsqb", 0x5D}, {"lbrack", 0x5B},
    {"rbrack", 0x5D}, {"lcub", 0x7B}, {"rcub", 0x7D}, {"lbrace", 0x7B}, {"rbrace", 0x7D}, {"sol", 0x2F},
    {"bsol", 0x5C}, {"lowbar", 0x5F}, {"verbar", 0x7C}, {"vert", 0x7C}, {"commat", 0x40}, {"percnt", 0x25},
    {"dollar", 0x24}, {"plus", 0x2B}, {"equals", 0x3D}, {"quest", 0x3F}, {"ast", 0x2A}, {"grave", 0x60},
    {"Hat", 0x5E}, {"NewLine", 0xA}, {"Tab", 0x9}, {"ZeroWidthSpace", 0x200B}, {"NonBreakingSpace", 0xA0},
    {"numsp", 0x2007}, {"puncsp", 0x2008}, {"hairsp", 0x200A}, {"caron", 0x2C7}, {"breve", 0x2D8}, {"dot", 0x2D9},
    {"ring", 0x2DA}, {"ogon", 0x2DB}, {"male", 0x2642}, {"female", 0x2640}, {"natural", 0x266E}, {"flat", 0x266D},
    {"sharp", 0x266F}, {"sung", 0x266A}, {"copysr", 0x2117}, {"incare", 0x2105}, {"numero", 0x2116},
    {"telrec", 0x2315}, {"target", 0x2316}, {"boxh", 0x2500}, {"boxv", 0x2502}, {"rarrw", 0x219D}, {"larrhk", 0x21A9},
    {"rarrhk", 0x21AA}, {"map", 0x21A6}, {"nearr", 0x2197}, {"searr", 0x2198}, {"swarr", 0x2199}, {"nwarr", 0x2196},
    {"blacktriangleright", 0x25B8}, {0, 0}
};

static int egal(const char *a, int n, const char *b)
{
    int i;
    for (i = 0; i < n; i++) if (a[i] != b[i] || !b[i]) return 0;
    return b[n] == 0;
}

int entite_ancienne(const char *nom, int n)
{
    int i;
    for (i = 0; i < 96; i++) if (egal(nom, n, entites_latin1[i])) return 1;
    return egal(nom, n, "amp") || egal(nom, n, "lt") || egal(nom, n, "gt") || egal(nom, n, "quot");
}

unsigned long entite_nommee(const char *nom, int n)
{
    int i;
    for (i = 0; i < 96; i++) if (egal(nom, n, entites_latin1[i])) return 0xA0UL + i;
    for (i = 0; entites_autres[i].nom; i++) if (egal(nom, n, entites_autres[i].nom)) return entites_autres[i].point;
    return 0;
}
