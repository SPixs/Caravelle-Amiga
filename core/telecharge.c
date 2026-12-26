/* telecharge.c : le genre d'une réponse et le nom d'un fichier à garder (telecharge.h). */
#include "telecharge.h"

#define NOM_LU 200

static int bas(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* t commence par mot, sans tenir compte de la casse : la longueur du mot, sinon 0. */
static int debute(const char *t, const char *mot)
{
    int i;
    for (i = 0; mot[i]; i++) if (bas((unsigned char)t[i]) != mot[i]) return 0;
    return i;
}

/* Le type est exactement mot, avant un « ; » ou une espace. */
static int est_type(const char *t, const char *mot)
{
    int i = debute(t, mot);
    return i && (!t[i] || t[i] == ';' || t[i] == ' ' || t[i] == '\t' || t[i] == ',');
}

/* Des octets qu'aucun texte ne contient ; l'UTF-16 annoncé en a, et reste du texte. */
static int binaire(const unsigned char *o, unsigned long n)
{
    unsigned long i;
    if (n >= 2 && ((o[0] == 0xFF && o[1] == 0xFE) || (o[0] == 0xFE && o[1] == 0xFF))) return 0;
    if (n > 1024) n = 1024;
    for (i = 0; i < n; i++) if (o[i] < 9 || (o[i] > 13 && o[i] < 27)) return 1;
    return 0;
}

int contenu_genre(const char *type, const char *disposition, const unsigned char *octets, unsigned long n)
{
    static const char *const pages[] = {"text/html", "application/xhtml+xml", "text/xml", "application/xml"};
    static const char *const textes[] = {"application/json", "application/javascript", "application/x-javascript", "application/x-sh"};
    static const char *const images[] = {"image/png", "image/jpeg", "image/jpg", "image/gif", "image/webp", "image/svg+xml"};
    unsigned i;
    while (*disposition == ' ') disposition++;
    if (debute(disposition, "attachment")) return CONTENU_FICHIER;
    while (*type == ' ') type++;
    if (!*type) return binaire(octets, n) ? CONTENU_FICHIER : CONTENU_PAGE;
    for (i = 0; i < sizeof(pages) / sizeof(pages[0]); i++) if (est_type(type, pages[i])) return CONTENU_PAGE;
    for (i = 0; i < sizeof(images) / sizeof(images[0]); i++) if (est_type(type, images[i])) return CONTENU_IMAGE;
    for (i = 0; i < sizeof(textes) / sizeof(textes[0]); i++) if (est_type(type, textes[i])) return CONTENU_TEXTE;
    if (debute(type, "text/")) return binaire(octets, n) ? CONTENU_FICHIER : CONTENU_TEXTE;   /* une archive servie en text/plain */
    if (debute(type, "multipart/")) return CONTENU_PAGE;
    for (i = 0; type[i] && type[i] != ';'; i++) if (type[i] == '/') return CONTENU_FICHIER;
    return CONTENU_PAGE;                                 /* un type qui n'en est pas un */
}

/* L'extension du chemin est dans la liste ; les adresses ont leur ? et leur # après elle. */
static int finit_comme(const char *chemin, const char *const *fins, int nb)
{
    int fin = 0, point = -1, i;
    for (; chemin[fin] && chemin[fin] != '?' && chemin[fin] != '#'; fin++) {
        if (chemin[fin] == '/') point = -1;
        else if (chemin[fin] == '.') point = fin;
    }
    if (point < 0 || fin - point < 2) return 0;
    for (i = 0; i < nb; i++) if (debute(chemin + point + 1, fins[i]) == fin - point - 1) return 1;
    return 0;
}

int chemin_genre(const char *chemin)
{
    static const char *const textes[] = {"txt", "readme", "doc", "guide", "log", "nfo", "diz"};
    static const char *const images[] = {"png", "jpg", "jpeg", "gif", "webp", "svg"};
    if (finit_comme(chemin, textes, sizeof(textes) / sizeof(textes[0]))) return CONTENU_TEXTE;
    return finit_comme(chemin, images, sizeof(images) / sizeof(images[0])) ? CONTENU_IMAGE : CONTENU_PAGE;
}

int chemin_a_garder(const char *chemin)
{
    static const char *const fins[] = {"lha", "lzh", "lzx", "adf", "adz", "dms", "hdf", "zip", "gz", "tgz", "bz2", "xz", "7z", "rar", "tar", "iso", "exe",
                                       "msi", "dmg", "deb", "rpm", "apk", "pdf", "mod", "med", "xm", "s3m", "it", "mp3", "ogg", "wav", "flac", "mp4", "avi",
                                       "mkv", "mov", "mpg", "webm", "d64", "t64", "tap", "crt", "prg", "sid", "rom", "iff", "ilbm", "lbm", "8svx"};
    return finit_comme(chemin, fins, sizeof(fins) / sizeof(fins[0]));
}

static int hexa(int c) { c = bas(c); return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

/* Copie de t jusqu'à fin (exclu) ou la fin du texte, les %XX décodés si pourcent. */
static void lire_nom(char *d, const char *t, char fin, char fin2, int pourcent)
{
    int n = 0;
    for (; *t && *t != fin && *t != fin2 && n < NOM_LU - 1; t++) {
        if (pourcent && *t == '%' && hexa((unsigned char)t[1]) >= 0 && hexa((unsigned char)t[2]) >= 0) {
            d[n++] = (char)(hexa((unsigned char)t[1]) * 16 + hexa((unsigned char)t[2]));
            t += 2;
        } else {
            if (fin == '"' && *t == '\\' && t[1]) t++;
            d[n++] = *t;
        }
    }
    d[n] = 0;
}

/* La valeur de filename= (ou filename*=, avec etoile) dans l'en-tête ; hors des guillemets des autres paramètres. */
static int nom_annonce(char *d, const char *t, int etoile)
{
    int guillemets = 0, k;
    for (; *t; t++) {
        if (*t == '"') guillemets = !guillemets;
        if (guillemets || (*t != ';' && *t != ' ')) continue;
        if (!(k = debute(t + 1, etoile ? "filename*" : "filename"))) continue;
        k++;
        while (t[k] == ' ') k++;
        if (t[k] != '=') continue;
        k++;
        while (t[k] == ' ') k++;
        if (etoile) {                                    /* UTF-8''nom : après les deux apostrophes */
            int apostrophes = 0;
            while (t[k] && apostrophes < 2) if (t[k++] == '\'') apostrophes++;
            if (apostrophes < 2) return 0;
            lire_nom(d, t + k, ';', ' ', 1);
        } else if (t[k] == '"') {
            lire_nom(d, t + k + 1, '"', '"', 0);
        } else {
            lire_nom(d, t + k, ';', ' ', 0);
        }
        return d[0] != 0;
    }
    return 0;
}

/* L'UTF-8 devient du Latin-1 ; un nom qui n'est pas de l'UTF-8 est déjà du Latin-1. */
static void en_latin1(char *t)
{
    unsigned char *o = (unsigned char *)t;
    int i, n = 0;
    for (i = 0; o[i]; i++) {
        int suite = o[i] >= 0xF0 ? 3 : o[i] >= 0xE0 ? 2 : o[i] >= 0xC2 ? 1 : 0, k;
        if (o[i] < 0x80) continue;
        if (!suite) return;
        for (k = 1; k <= suite; k++) if ((o[i + k] & 0xC0) != 0x80) return;
        i += suite;
    }
    for (i = 0; o[i]; i++) {
        if (o[i] < 0x80) o[n++] = o[i];
        else if (o[i] <= 0xC3) o[n] = (unsigned char)(((o[i] & 3) << 6) | (o[i + 1] & 63)), n++, i++;
        else {
            i += o[i] >= 0xF0 ? 3 : o[i] >= 0xE0 ? 2 : 1;
            o[n++] = '_';
        }
    }
    o[n] = 0;
}

static int taille(const char *t) { int n = 0; while (t[n]) n++; return n; }

/* « tete + milieu + fin », où tete perd des lettres pour que le tout tienne. */
static void assembler(char *d, const char *nom, int tete, const char *milieu, const char *fin)
{
    int n = 0, k, place = FICHIER_NOM - 1 - taille(milieu) - taille(fin);
    if (tete > place) tete = place;
    for (k = 0; k < tete; k++) d[n++] = nom[k];
    for (k = 0; milieu[k]; k++) d[n++] = milieu[k];
    for (k = 0; fin[k]; k++) d[n++] = fin[k];
    d[n] = 0;
}

/* Où commence l'extension, « .tar.gz » compris ; la fin du nom s'il n'y en a pas de courte. */
static int extension(const char *t)
{
    int n = taille(t), p = n, k;
    for (k = n - 1; k > 0 && n - k <= 8; k--) if (t[k] == '.') { p = k; break; }
    if (p > 4 && p < n && debute(t + p - 4, ".tar")) p -= 4;
    return p;
}

void fichier_nom(char *sortie, const char *disposition, const char *chemin, const char *defaut)
{
    char lu[NOM_LU];
    int i, debut = 0, n = 0, p;
    if (!nom_annonce(lu, disposition, 1) && !nom_annonce(lu, disposition, 0)) {
        for (i = 0; chemin[i] && chemin[i] != '?' && chemin[i] != '#'; i++) if (chemin[i] == '/') debut = i + 1;
        lire_nom(lu, chemin + debut, '?', '#', 1);
    }
    en_latin1(lu);
    for (i = 0, debut = 0; lu[i]; i++) if (lu[i] == '/' || lu[i] == '\\' || lu[i] == ':') debut = i + 1;
    while (lu[debut] == ' ' || lu[debut] == '.') debut++;
    for (i = debut; lu[i]; i++) {
        unsigned char c = (unsigned char)lu[i];
        if (c < 32 || (c >= 127 && c < 160) || c == '*' || c == '?' || c == '#' || c == '"' || c == '|' || c == '<' || c == '>' || c == '~') c = '_';
        lu[n++] = (char)c;
    }
    while (n && (lu[n - 1] == ' ' || lu[n - 1] == '.')) n--;
    lu[n] = 0;
    if (!n) {
        while (defaut[n]) lu[n] = defaut[n], n++;
        lu[n] = 0;
    }
    p = extension(lu);
    assembler(sortie, lu, p, "", lu + p);
}

void fichier_numerote(char *sortie, const char *nom, int numero)
{
    char m[8];
    int p = extension(nom), n = 0;
    m[n++] = '_';
    if (numero >= 100) m[n++] = (char)('0' + numero / 100 % 10);
    if (numero >= 10) m[n++] = (char)('0' + numero / 10 % 10);
    m[n++] = (char)('0' + numero % 10);
    m[n] = 0;
    assembler(sortie, nom, p, m, nom + p);
}

void fichier_partiel(char *sortie, const char *nom)
{
    assembler(sortie, nom, taille(nom), "", ".part");
}
