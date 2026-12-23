/* journal.c : les jetons d'une lecture, gardés pour être rejoués (S64). Voir journal.h. */
#include "journal.h"

struct BlocJournal {
    struct BlocJournal *suivant;
    unsigned long n;             /* octets écrits dans donnees */
    unsigned char donnees[JOURNAL_BLOC - 2 * sizeof(unsigned long)];
};

/* Les champs d'un jeton, dans l'ordre de leurs bits dans le masque : ceux de html.h (JC_*, S66). */
enum {
    F_AUTO = JC_AUTO, F_TEXTE = JC_TEXTE, F_HREF = JC_HREF, F_ALT = JC_ALT, F_HREF_TRONQUE = JC_HREF_TRONQUE,
    F_MASQUE = JC_MASQUE, F_COLSPAN = JC_COLSPAN, F_LANGUE = JC_LANGUE, F_HREFLANG = JC_HREFLANG, F_SRC = JC_SRC,
    F_LARGEUR = JC_LARGEUR, F_HAUTEUR = JC_HAUTEUR, F_FOND = JC_FOND, F_COULEUR = JC_COULEUR,
    F_COULEUR_LIEN = JC_COULEUR_LIEN, F_TYPE_CHAMP = JC_TYPE_CHAMP, F_NOM = JC_NOM, F_VALEUR = JC_VALEUR,
    F_TAILLE = JC_TAILLE, F_LONGUEUR_MAX = JC_LONGUEUR_MAX, F_ACTION = JC_ACTION, F_POST = JC_POST,
    F_SANS_COUPURE = JC_SANS_COUPURE, F_ALIGNEMENT = JC_ALIGNEMENT, F_TAILLE_POLICE = JC_TAILLE_POLICE,
    F_VALIGN = JC_VALIGN, F_LARGEUR_PC = JC_LARGEUR_PC, F_CSS_TEXTE = JC_CSS_TEXTE, F_CSS_COULEUR = JC_CSS_COULEUR,
    F_CSS_FOND = JC_CSS_FOND, F_CSS_BOITE = JC_CSS_BOITE, F_INDICATION = JC_INDICATION
};

void journal_ouvrir(struct Journal *j, Allouer allouer, Liberer liberer, void *ctx, unsigned long budget)
{
    j->premier = j->dernier = 0;
    j->octets = j->pris = j->jetons = 0;
    j->budget = budget;
    j->perdu = 0;
    j->allouer = allouer;
    j->liberer = liberer;
    j->ctx = ctx;
}

void journal_vider(struct Journal *j)
{
    while (j->premier) {
        struct BlocJournal *b = j->premier->suivant;
        j->liberer(j->premier, JOURNAL_BLOC, j->ctx);
        j->premier = b;
    }
    j->dernier = 0;
    j->octets = j->pris = j->jetons = 0;
}

int journal_perdu(const struct Journal *j)
{
    return j->perdu;
}

/* ---- l'écriture ---- */

/* Au pire : type, balise, masque, 53 nombres, un texte et 8 chaînes. */
#define JETON_MAX (8 + 5 * 53 + HTML_TEXTE_MAX + 8 * (HTML_VALEUR_MAX + 1))
#define BIT(f) (1UL << (f))

static unsigned long entier(unsigned char *o, unsigned long n, long v)
{
    unsigned long z = v < 0 ? ((unsigned long)(-(v + 1)) << 1) | 1 : (unsigned long)v << 1;   /* zigzag */
    while (z >= 0x80) {
        o[n++] = (unsigned char)(z | 0x80);
        z >>= 7;
    }
    o[n++] = (unsigned char)z;
    return n;
}

static unsigned long chaine(unsigned char *o, unsigned long n, const char *s)
{
    unsigned long k = 0;
    while (s[k] && k < HTML_VALEUR_MAX) o[n++] = (unsigned char)s[k++];
    o[n++] = 0;
    return n;
}

/* Les champs du masque, dans l'ordre de leurs bits. */
static unsigned long champs(unsigned char *o, unsigned long n, const struct Jeton *t, unsigned long m)
{
    int f;
    for (f = 0; m; f++, m >>= 1) {
        if (!(m & 1)) continue;
        switch (f) {
        case F_AUTO: n = entier(o, n, t->auto_fermante); break;
        case F_TEXTE: {
            int i;
            n = entier(o, n, t->longueur);
            for (i = 0; i < t->longueur; i++) o[n++] = (unsigned char)t->texte[i];
            break;
        }
        case F_HREF: n = chaine(o, n, t->href); break;
        case F_ALT: n = chaine(o, n, t->alt); break;
        case F_HREF_TRONQUE: n = entier(o, n, t->href_tronque); break;
        case F_MASQUE: n = entier(o, n, t->masque); break;
        case F_COLSPAN: n = entier(o, n, t->colspan); break;
        case F_LANGUE: n = chaine(o, n, t->langue); break;
        case F_HREFLANG: n = chaine(o, n, t->hreflang); break;
        case F_SRC: n = chaine(o, n, t->src); break;
        case F_LARGEUR: n = entier(o, n, t->largeur); break;
        case F_HAUTEUR: n = entier(o, n, t->hauteur); break;
        case F_FOND: n = entier(o, n, t->fond); break;
        case F_COULEUR: n = entier(o, n, t->couleur); break;
        case F_COULEUR_LIEN: n = entier(o, n, t->couleur_lien); break;
        case F_TYPE_CHAMP: n = entier(o, n, t->type_champ); break;
        case F_NOM: n = chaine(o, n, t->nom); break;
        case F_INDICATION: n = chaine(o, n, t->indication); break;   /* RF46 */
        case F_VALEUR: n = chaine(o, n, t->valeur); break;
        case F_TAILLE: n = entier(o, n, t->taille); break;
        case F_LONGUEUR_MAX: n = entier(o, n, t->longueur_max); break;
        case F_ACTION: n = chaine(o, n, t->action); break;
        case F_POST: n = entier(o, n, t->post); break;
        case F_SANS_COUPURE: n = entier(o, n, t->sans_coupure); break;
        case F_ALIGNEMENT: n = entier(o, n, t->alignement); break;
        case F_TAILLE_POLICE: n = entier(o, n, t->taille_police); break;
        case F_VALIGN: n = entier(o, n, t->valign); break;
        case F_LARGEUR_PC: n = entier(o, n, t->largeur_pc); break;
        case F_CSS_TEXTE: n = entier(o, n, t->css_texte); break;
        case F_CSS_COULEUR: n = entier(o, n, t->css_couleur); break;
        case F_CSS_FOND: n = entier(o, n, t->css_fond); break;
        case F_CSS_BOITE: {                              /* RF4 : display, float, puis les longueurs données */
            int k;
            n = entier(o, n, t->css_display);
            n = entier(o, n, t->css_flotte);
            n = entier(o, n, t->css_boite_pose);
            for (k = 0; k < JB_NB; k++)
                if (t->css_boite_pose & (1 << k)) n = entier(o, n, t->css_boite[k]);
            break;
        }
        }
    }
    return n;
}

/* Un bloc neuf à la suite ; 0 si le budget ou la mémoire manquent (le journal est alors perdu). */
static struct BlocJournal *bloc_neuf(struct Journal *j)
{
    struct BlocJournal *b;
    if (j->pris + JOURNAL_BLOC > j->budget || !(b = (struct BlocJournal *)j->allouer(JOURNAL_BLOC, j->ctx))) {
        journal_vider(j);
        j->perdu = 1;
        return 0;
    }
    j->pris += JOURNAL_BLOC;
    b->suivant = 0;
    b->n = 0;
    if (j->dernier) j->dernier->suivant = b;
    else j->premier = b;
    j->dernier = b;
    return b;
}

/* Parmi les champs du masque, ceux qui diffèrent vraiment de leur valeur par défaut (S66). Le masque de l'auteur
   d'un jeton est un sur-ensemble (<a name> annonce un nom que seul <input> garde) : seuls quelques champs sont
   regardés, et le journal reste celui qu'écriraient les 30 tests. */
static unsigned long hors_defaut_parmi(const struct Jeton *t, unsigned long m)
{
    unsigned long r = m, k = m;
    int f;
    for (f = 0; k; f++, k >>= 1) {
        int garde;
        if (!(k & 1)) continue;
        switch (f) {
        case F_AUTO: garde = t->auto_fermante != 0; break;
        case F_TEXTE: garde = t->longueur > 0; break;
        case F_HREF: garde = t->href != 0; break;
        case F_ALT: garde = t->alt != 0; break;
        case F_HREF_TRONQUE: garde = t->href_tronque != 0; break;
        case F_MASQUE: garde = t->masque != 0; break;
        case F_COLSPAN: garde = t->colspan != 1; break;
        case F_LANGUE: garde = t->langue != 0; break;
        case F_HREFLANG: garde = t->hreflang != 0; break;
        case F_SRC: garde = t->src != 0; break;
        case F_LARGEUR: garde = t->largeur != 0; break;
        case F_HAUTEUR: garde = t->hauteur != 0; break;
        case F_FOND: garde = t->fond != -1; break;
        case F_COULEUR: garde = t->couleur != -1; break;
        case F_COULEUR_LIEN: garde = t->couleur_lien != -1; break;
        case F_TYPE_CHAMP: garde = t->type_champ != TYPE_ABSENT; break;
        case F_NOM: garde = t->nom != 0; break;
        case F_INDICATION: garde = t->indication != 0; break;
        case F_VALEUR: garde = t->valeur != 0; break;
        case F_TAILLE: garde = t->taille != 0; break;
        case F_LONGUEUR_MAX: garde = t->longueur_max != 0; break;
        case F_ACTION: garde = t->action != 0; break;
        case F_POST: garde = t->post != 0; break;
        case F_SANS_COUPURE: garde = t->sans_coupure != 0; break;
        case F_ALIGNEMENT: garde = t->alignement != ALIGNE_ABSENT; break;
        case F_TAILLE_POLICE: garde = t->taille_police != 0; break;
        case F_VALIGN: garde = t->valign != VALIGNE_ABSENT; break;
        case F_LARGEUR_PC: garde = t->largeur_pc != 0; break;
        case F_CSS_TEXTE: garde = t->css_texte != 0; break;
        case F_CSS_COULEUR: garde = t->css_couleur != -1; break;
        case F_CSS_FOND: garde = t->css_fond != -1; break;
        case F_CSS_BOITE: garde = t->css_display || t->css_flotte || t->css_boite_pose; break;
        default: garde = 0; break;
        }
        if (!garde) r &= ~BIT(f);
    }
    return r;
}

/* Le cas général : un jeton à attributs, un long texte, ou la fin d'un bloc. Écrit d'un seul tenant, directement dans
   le bloc s'il y a la place du pire cas, sinon dans un tampon recopié ensuite. À part (S66) : le chemin court de
   journal_ecrire reste petit dans le cache d'instructions du 68020 (256 octets). */
static void __attribute__((noinline)) ecrire_general(struct Journal *j, const struct Jeton *t, unsigned long m)
{
    static unsigned char tampon[JETON_MAX];
    struct BlocJournal *b = j->dernier;
    unsigned long n = 0, pire, i;
    unsigned char *o;
    pire = m & ~BIT(F_TEXTE) ? JETON_MAX : 8 + (unsigned long)t->longueur;
    o = b && sizeof(b->donnees) - b->n >= pire ? b->donnees + b->n : tampon;
    o[n++] = (unsigned char)t->type;
    o[n++] = (unsigned char)t->balise;
    n = entier(o, n, (long)m);
    n = champs(o, n, t, m);
    if (o == tampon) {
        if (!b || sizeof(b->donnees) - b->n < n) {
            if (!(b = bloc_neuf(j))) return;
        }
        for (i = 0; i < n; i++) b->donnees[b->n + i] = tampon[i];
    }
    b->n += n;
    j->octets += n;
    j->jetons++;
}

/* Un jeton. Le masque vient de son auteur (S66) ou, s'il ne le connaît pas, des 30 tests. Les jetons sans attribut et
   les textes de moins de 64 octets (presque tous) sont écrits ici même, à la suite dans le bloc. */
void journal_ecrire(struct Journal *j, const struct Jeton *t)
{
    struct BlocJournal *b = j->dernier;
    unsigned long m = t->champs;
    unsigned char *o;
    if (j->perdu) return;
    if (m == JETON_TOUS) m = jeton_champs_hors_defaut(t);
    else if (m & ~BIT(F_TEXTE)) m = hors_defaut_parmi(t, m);
    else if (m && t->longueur <= 0) m = 0;
    if (!m && b && b->n + 3 <= sizeof(b->donnees)) {
        o = b->donnees + b->n;
        o[0] = (unsigned char)t->type;
        o[1] = (unsigned char)t->balise;
        o[2] = 0;
        b->n += 3;
        j->octets += 3;
    } else if (m == BIT(F_TEXTE) && t->longueur < 64 && b && b->n + 4 + (unsigned long)t->longueur <= sizeof(b->donnees)) {
        const char *x = t->texte;
        int k = t->longueur;
        o = b->donnees + b->n;
        o[0] = (unsigned char)t->type;
        o[1] = (unsigned char)t->balise;
        o[2] = (unsigned char)(BIT(F_TEXTE) << 1);       /* le masque en zigzag, sur un octet */
        o[3] = (unsigned char)(k << 1);                  /* la longueur, de même */
        o += 4;
        while (k--) *o++ = (unsigned char)*x++;
        b->n += 4 + (unsigned long)t->longueur;
        j->octets += 4 + (unsigned long)t->longueur;
    } else {
        ecrire_general(j, t, m);
        return;
    }
    j->jetons++;
}

/* ---- la lecture : seuls les champs du jeton précédent sont remis à leur valeur par défaut ---- */

void journal_lire_debut(const struct Journal *j, struct LectureJournal *l)
{
    l->bloc = j->perdu ? 0 : j->premier;
    l->pos = 0;
    l->precedent = ~0UL;
}

void journal_jeton_inconnu(struct LectureJournal *l)
{
    l->precedent = ~0UL;
}

static long lire_entier(const unsigned char *o, unsigned long *n)
{
    unsigned long z = 0;
    int decalage = 0;
    unsigned char c;
    do {
        c = o[(*n)++];
        z |= (unsigned long)(c & 0x7F) << decalage;
        decalage += 7;
    } while (c & 0x80);
    return z & 1 ? -(long)(z >> 1) - 1 : (long)(z >> 1);
}

static const char *lire_chaine(const unsigned char *o, unsigned long *n)
{
    const char *s = (const char *)o + *n;
    while (o[*n]) (*n)++;
    (*n)++;
    return s;
}

/* Un jeton : les jetons sans attribut et les textes (les plus nombreux) sans passer par le décodage général. */
static inline unsigned long lire(struct LectureJournal *l, struct Jeton *t)
{
    const unsigned char *o;
    unsigned long n, debut, m;
    int f;
    while (l->bloc && l->pos >= l->bloc->n) {
        l->bloc = l->bloc->suivant;
        l->pos = 0;
    }
    if (!l->bloc) return 0;
    if (l->precedent == ~0UL) jeton_par_defaut(t);
    else if (l->precedent == BIT(F_TEXTE)) {
        t->texte = 0;
        t->longueur = 0;
    } else if (l->precedent) jeton_remettre(t, l->precedent);
    o = l->bloc->donnees;
    n = debut = l->pos;
    t->type = (enum TypeJeton)o[n];
    t->balise = (enum Balise)o[n + 1];
    if (o[n + 2] == 0) {                                 /* sans attribut */
        l->precedent = 0;
        l->pos = n + 3;
        return 3;
    }
    if (o[n + 2] == (unsigned char)(BIT(F_TEXTE) << 1) && o[n + 3] < 0x80) {   /* un texte de moins de 64 */
        t->longueur = o[n + 3] >> 1;
        t->texte = (const char *)o + n + 4;
        l->precedent = BIT(F_TEXTE);
        l->pos = n + 4 + (unsigned long)t->longueur;
        return l->pos - debut;
    }
    n += 2;
    m = (unsigned long)lire_entier(o, &n);
    l->precedent = m;
    for (f = 0; m; f++, m >>= 1) {
        if (!(m & 1)) continue;
        switch (f) {
        case F_AUTO: t->auto_fermante = (int)lire_entier(o, &n); break;
        case F_TEXTE:
            t->longueur = (int)lire_entier(o, &n);
            t->texte = (const char *)o + n;
            n += (unsigned long)t->longueur;
            break;
        case F_HREF: t->href = lire_chaine(o, &n); break;
        case F_ALT: t->alt = lire_chaine(o, &n); break;
        case F_HREF_TRONQUE: t->href_tronque = (int)lire_entier(o, &n); break;
        case F_MASQUE: t->masque = (int)lire_entier(o, &n); break;
        case F_COLSPAN: t->colspan = (int)lire_entier(o, &n); break;
        case F_LANGUE: t->langue = lire_chaine(o, &n); break;
        case F_HREFLANG: t->hreflang = lire_chaine(o, &n); break;
        case F_SRC: t->src = lire_chaine(o, &n); break;
        case F_LARGEUR: t->largeur = (int)lire_entier(o, &n); break;
        case F_HAUTEUR: t->hauteur = (int)lire_entier(o, &n); break;
        case F_FOND: t->fond = lire_entier(o, &n); break;
        case F_COULEUR: t->couleur = lire_entier(o, &n); break;
        case F_COULEUR_LIEN: t->couleur_lien = lire_entier(o, &n); break;
        case F_TYPE_CHAMP: t->type_champ = (int)lire_entier(o, &n); break;
        case F_NOM: t->nom = lire_chaine(o, &n); break;
        case F_INDICATION: t->indication = lire_chaine(o, &n); break;
        case F_VALEUR: t->valeur = lire_chaine(o, &n); break;
        case F_TAILLE: t->taille = (int)lire_entier(o, &n); break;
        case F_LONGUEUR_MAX: t->longueur_max = (int)lire_entier(o, &n); break;
        case F_ACTION: t->action = lire_chaine(o, &n); break;
        case F_POST: t->post = (int)lire_entier(o, &n); break;
        case F_SANS_COUPURE: t->sans_coupure = (int)lire_entier(o, &n); break;
        case F_ALIGNEMENT: t->alignement = (int)lire_entier(o, &n); break;
        case F_TAILLE_POLICE: t->taille_police = (int)lire_entier(o, &n); break;
        case F_VALIGN: t->valign = (int)lire_entier(o, &n); break;
        case F_LARGEUR_PC: t->largeur_pc = (int)lire_entier(o, &n); break;
        case F_CSS_TEXTE: t->css_texte = (int)lire_entier(o, &n); break;
        case F_CSS_COULEUR: t->css_couleur = lire_entier(o, &n); break;
        case F_CSS_FOND: t->css_fond = lire_entier(o, &n); break;
        case F_CSS_BOITE: {
            int k;
            t->css_display = (int)lire_entier(o, &n);
            t->css_flotte = (int)lire_entier(o, &n);
            t->css_boite_pose = (int)lire_entier(o, &n);
            for (k = 0; k < JB_NB; k++)
                if (t->css_boite_pose & (1 << k)) t->css_boite[k] = lire_entier(o, &n);
            break;
        }
        }
    }
    l->pos = n;
    return n - debut;
}

unsigned long journal_lire(struct LectureJournal *l, struct Jeton *t)
{
    return lire(l, t);
}

unsigned long journal_rejouer(struct LectureJournal *l, RecepteurJeton recepteur, void *ctx, unsigned long max)
{
    struct Jeton t;
    unsigned long fait = 0, k;
    l->precedent = ~0UL;                                 /* t est neuf */
    while (fait < max && (k = lire(l, &t)) != 0) {
        recepteur(ctx, &t);
        fait += k;
    }
    return fait;
}
