/* listes.c : les signets et l'historique (listes.h). */
#include "listes.h"

static int longueur(const char *t)
{
    int n = 0;
    while (t[n]) n++;
    return n;
}

static void deplacer(char *vers, const char *de, int n)
{
    int i;
    if (vers < de) for (i = 0; i < n; i++) vers[i] = de[i];
    else for (i = n; i > 0; i--) vers[i - 1] = de[i - 1];
}

static int fin_ligne(const struct Liste *l, int i)       /* après son saut de ligne */
{
    while (i < l->n && l->t[i] != '\n') i++;
    return i < l->n ? i + 1 : i;
}

static int debut(const struct Liste *l, int rang)
{
    int i = 0;
    if (rang < 0 || rang >= l->nb) return -1;
    while (rang--) i = fin_ligne(l, i);
    return i;
}

void liste_ouvrir(struct Liste *l, char *tampon, int taille)
{
    l->t = tampon;
    l->taille = taille;
    l->n = l->nb = l->change = 0;
}

int liste_relire(struct Liste *l, int n)
{
    int i = 0, sortie = 0;
    if (n > 0 && n < l->taille && l->t[n - 1] != '\n') l->t[n++] = '\n';   /* un éditeur qui n'en met pas au bout */
    l->nb = l->change = 0;
    l->n = n < 0 ? 0 : n > l->taille ? l->taille : n;
    while (i < l->n) {
        int f = fin_ligne(l, i), k, a = 0, mauvais = f <= i || l->t[f - 1] != '\n';   /* la dernière, coupée */
        for (k = i; k < f - 1; k++) {
            if (!a && l->t[k] == '\t') a = k - i;
            if (l->t[k] == '\r') l->t[k] = ' ';
            if (!l->t[k]) mauvais = 1;
            if (!a && l->t[k] == ' ') mauvais = 1;
        }
        if (!a || a >= LISTE_ADRESSE) mauvais = 1;
        if (!mauvais) {
            deplacer(l->t + sortie, l->t + i, f - i);
            sortie += f - i;
            l->nb++;
        }
        i = f;
    }
    l->n = sortie;
    return l->nb;
}

int liste_retirer(struct Liste *l, int rang)
{
    int d = debut(l, rang), f;
    if (d < 0) return 0;
    f = fin_ligne(l, d);
    deplacer(l->t + d, l->t + f, l->n - f);
    l->n -= f - d;
    l->nb--;
    l->change = 1;
    return 1;
}

void liste_vider(struct Liste *l)
{
    l->n = l->nb = 0;
    l->change = 1;
}

int liste_trouver(const struct Liste *l, const char *adresse)
{
    int i = 0, rang;
    for (rang = 0; rang < l->nb; rang++, i = fin_ligne(l, i)) {
        int k = 0;
        while (adresse[k] && i + k < l->n && l->t[i + k] == adresse[k]) k++;
        if (!adresse[k] && i + k < l->n && l->t[i + k] == '\t') return rang;
    }
    return -1;
}

int liste_ajouter(struct Liste *l, const char *adresse, const char *titre, int au_debut, int max)
{
    int a = longueur(adresse), t, n, k, ancien, ou;
    if (!a || a >= LISTE_ADRESSE) return 0;
    for (k = 0; k < a; k++) if ((unsigned char)adresse[k] <= ' ') return 0;
    while (*titre == ' ' || *titre == '\n' || *titre == '\t') titre++;
    for (t = 0; titre[t] && t < LISTE_TITRE; t++) {}
    n = a + t + 2;
    if (n > l->taille) return 0;
    ancien = liste_trouver(l, adresse);
    if (!au_debut) {
        int libre = l->taille - l->n;
        if (ancien >= 0) {
            int d = debut(l, ancien);
            libre += fin_ligne(l, d) - d;
        }
        if (n > libre || (ancien < 0 && l->nb >= max)) return 0;
    }
    if (ancien >= 0) {                                   /* un signet garde sa place, avec son nouveau titre */
        ou = debut(l, ancien);
        liste_retirer(l, ancien);
    } else ou = l->n;
    if (au_debut) {
        ou = 0;
        while (l->nb && (l->nb >= max || l->n + n > l->taille)) liste_retirer(l, l->nb - 1);
    }
    deplacer(l->t + ou + n, l->t + ou, l->n - ou);
    for (k = 0; k < a; k++) l->t[ou + k] = adresse[k];
    l->t[ou + a] = '\t';
    for (k = 0; k < t; k++) l->t[ou + a + 1 + k] = (unsigned char)titre[k] < ' ' ? ' ' : titre[k];
    l->t[ou + n - 1] = '\n';
    l->n += n;
    l->nb++;
    l->change = 1;
    return 1;
}

int liste_suivante(const struct Liste *l, int *ou, char *adresse, int ta, char *titre, int tt)
{
    int i = *ou, k = 0;
    if (i < 0 || i >= l->n) return 0;
    for (; i < l->n && l->t[i] != '\t'; i++) if (k < ta - 1) adresse[k++] = l->t[i];
    adresse[k] = 0;
    for (k = 0, i++; i < l->n && l->t[i] != '\n'; i++) if (k < tt - 1) titre[k++] = l->t[i];
    titre[k] = 0;
    *ou = i + 1;
    return 1;
}
