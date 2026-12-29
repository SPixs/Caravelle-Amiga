/* tableau.c : les tableaux en colonnes (tableau.h).
 *
 * Le tampon contient des commandes d'un octet suivies de leurs données :
 *   'R' fond                   une rangée commence (fond : indice de couleur de la page, 0 sans, S26)
 *   'C' colspan fond           une case commence (colspan 0 : toute la largeur)
 *   'T' style couleur lien(2) n(2) interligne police …   du texte, n octets Latin-1 (couleur : S26)
 *   'B' lignes marge(2)        un bloc, marge relative au bord gauche du tableau (signée)
 *   'S'                        un saut de ligne
 *   'H'                        une règle horizontale
 *   'I' image(2) lien(2) largeur(2) lignes   une image (S24)
 *   'P' hauteur(2) haut bas   au pixel (RF90) : la hauteur demandée d'une rangée ou d'une case, ses remplissages
 *   'O' fond coins haut gauche(2) droite   au pixel (S200) : un bloc à fond ou à remplissages s'ouvre dans la case, à gauche du bord du tableau (signé), à droite de celui de la case
 *   'F' bas                    il se ferme
 * Les nombres de deux octets sont rangés poids fort en tête, pour un résultat identique sur l'Amiga et le PC. */
#include "html.h"
#include "tableau.h"

/* L'octet du fond de CMD_CASE : la couleur (les couleurs de la page tiennent dans 5 bits), l'alignement (S41) et
   nowrap (S39). */
#define CASE_FOND 0x1F
#define CASE_ALIGNE(o) (((o) >> 5) & 3)
#define CASE_SANS_COUPURE 0x80

enum { CMD_RANGEE = 'R', CMD_CASE = 'C', CMD_TEXTE = 'T', CMD_BLOC = 'B', CMD_SAUT = 'S', CMD_REGLE = 'H',
       CMD_IMAGE = 'I', CMD_PIXELS = 'P', CMD_BOITE = 'O', CMD_FIN_BOITE = 'F', CMD_INSECABLE = 'N', CMD_ALIGNE = 'A' };

static unsigned lire2(const unsigned char *p) { return ((unsigned)p[0] << 8) | p[1]; }

static void ecrire2(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)(v >> 8);
    p[1] = (unsigned char)v;
}

/* Longueur de la commande qui commence en p. CMD_CASE : colspan, fond et alignement, alignement vertical (S54), largeur demandée et remplissages de côté (S200) ; CMD_TEXTE : 9 et son texte (RF11 : l'octet de l'interligne ;
   RF85 : celui de la police). */
static const unsigned char tailles[128] = {[CMD_RANGEE] = 2, [CMD_CASE] = TABLEAU_CASE, [CMD_TEXTE] = 9, [CMD_BLOC] = 4, [CMD_SAUT] = 1, [CMD_REGLE] = 1, [CMD_IMAGE] = 8, [CMD_PIXELS] = 5,
                                           [CMD_BOITE] = 7, [CMD_FIN_BOITE] = 2, [CMD_INSECABLE] = 2, [CMD_ALIGNE] = 2};
static inline unsigned long taille(const unsigned char *p)
{
    const unsigned c = p[0], n = c < 128 && tailles[c] ? tailles[c] : 1;
    return c == CMD_TEXTE ? n + lire2(p + 5) : n;
}

static int espace(const struct Tableau *t, int style)
{
    static const char blanc = ' ';
    const unsigned char *ch = mep_chasses(t->page->g, style);
    int w = ch ? ch[' '] : (int)((mep_largeur64(t->page->g, style, &blanc, 1) + 32) >> 6);
    return w ? w : 8;
}

void tableau_ouvrir(struct Tableau *t, struct MiseEnPage *page, struct Reserve *reserve)
{
    t->page = page;
    t->reserve = reserve;
    t->tampon = 0;
    t->morceaux = 0;
    t->actif = 0;
    t->n = t->debut = 0;
    t->dernier = TABLEAU_AUCUN;
    t->nb_retenues = 0;
    t->differences = 0;
    t->connues = 0;
    t->nb_connues = 0;
    t->sures = 0;
    t->droite_max = 0;
}

void tableau_connues(struct Tableau *t, const struct MesureTableau *m, int nb, int sures)
{
    t->connues = m;
    t->nb_connues = nb;
    t->sures = sures;
}

int tableau_actif(const struct Tableau *t)
{
    return t->actif;
}

int tableau_debut(struct Tableau *t, int base, int fond, int place)
{
    if (!t->tampon) {
        t->tampon = (unsigned char *)reserve_prendre(t->reserve, TABLEAU_TAMPON);
        t->morceaux = (struct Morceau *)reserve_prendre(t->reserve, TABLEAU_MORCEAUX * sizeof(struct Morceau));
        if (!t->tampon || !t->morceaux) {
            t->tampon = 0;
            return 0;
        }
    }
    t->actif = 1;
    t->n = t->debut = 0;
    t->dernier = TABLEAU_AUCUN;
    t->en_rangee = t->en_case = 0;
    t->rangees = 0;
    t->fixe = 0;
    t->base = base;
    t->fond = fond;
    t->nb_colonnes = 0;
    t->place = place;
    t->bord = 0;
    t->cible_px = t->cible_pc = 0;
    t->numero = 0;
    t->connu = 0;
    t->nb_tout = 0;
    t->ecart_rangs = t->commence = t->nb_boites = 0;
    for (int j = 0; j < TABLEAU_COLONNES; j++) t->mini_tout[j] = t->maxi_tout[j] = t->voulu_tout[j] = t->bords_tout[j] = t->prises[j] = t->prises_mesure[j] = 0;
    t->nb_travees = 0;
    return 1;
}

static void fixer(struct Tableau *t);

void tableau_cible(struct Tableau *t, int px, int pc, unsigned numero)
{
    int j, k;
    if (!t->actif) return;
    t->cible_px = px > 0 ? px : 0;
    t->cible_pc = pc > 0 ? (pc > 100 ? 100 : pc) : 0;
    t->numero = numero;
    for (j = 0; j < t->nb_connues; j++)                  /* mesuré en entier à la lecture précédente (S56) */
        if (t->connues[j].numero == numero && t->connues[j].nb >= 1 && t->connues[j].nb <= TABLEAU_COLONNES) {
            for (k = 0; k < t->connues[j].nb; k++) {
                t->mini_tout[k] = t->connues[j].mini[k];
                t->maxi_tout[k] = t->connues[j].maxi[k];
                t->voulu_tout[k] = t->connues[j].voulu[k];
                t->bords_tout[k] = t->connues[j].bords[k];
            }
            t->nb_tout = t->connues[j].nb;
            for (k = 0; k < TABLEAU_COLONNES; k++) {     /* celle qui sert, pour comparer à la fin (S60) */
                t->mini_ech[k] = k < t->nb_tout ? t->connues[j].mini[k] : 0;
                t->maxi_ech[k] = k < t->nb_tout ? t->connues[j].maxi[k] : 0;
                t->voulu_ech[k] = k < t->nb_tout ? t->connues[j].voulu[k] : 0;
            }
            t->nb_ech = t->nb_tout;
            t->connu = 1;
            fixer(t);                                    /* d'emblée, sans attendre l'échantillon */
            break;
        }
}

/* ---- rejouer des commandes dans une mise en page ---- */

/* S200 : un bloc à fond ou à remplissages dans une case : son rectangle, ses vides, le bord droit de son contenu. */
static void boite_ouvrir(struct Tableau *t, struct MiseEnPage *m, const unsigned char *c, int x0)
{
    const int k = t->nb_boites++;
    if (k >= TABLEAU_BOITES) return;
    t->boites[k].droite = (short)m->droite;
    t->boites[k].fond = 0;
    if (c[1]) t->boites[k].fond = mep_bande_ouvrir(m, c[1], x0 + (short)lire2(c + 4), m->droite, 0, c[2]);
    if (c[3]) mep_ligne_cale(m, c[3]);
    if (c[6]) mep_largeur(m, m->droite - c[6]);
}

static void boite_fermer(struct Tableau *t, struct MiseEnPage *m, int bas)
{
    const int k = --t->nb_boites;
    if (k < 0) t->nb_boites = 0;
    if (k < 0 || k >= TABLEAU_BOITES) return;
    if (bas) mep_ligne_cale(m, bas);
    if (t->boites[k].fond) mep_bande_fermer(m, t->boites[k].fond);
    mep_largeur(m, t->boites[k].droite);
}

/* Les commandes [a, b) ; deroule : un tableau déroulé (rangées et cases deviennent des blocs), sinon une case
   placée à partir de x0 (une case de trop, fondue dans la précédente, en est séparée par une espace). */
static void rejouer(struct Tableau *t, struct MiseEnPage *m, unsigned long a, unsigned long b, int x0, int deroule)
{
    int fond_rangee = 0, alignement = m->alignement;   /* celui de la case ouverte dans la page (S52) */
    while (a < b && !m->pleine) {
        const unsigned char *c = t->tampon + a;
        switch (c[0]) {
        case CMD_RANGEE:
            fond_rangee = c[1];
            if (deroule) {                           /* déroulé : le fond de la rangée sur toute la largeur (S26) */
                mep_bloc(m, 0, t->base);
                mep_fond(m, fond_rangee ? fond_rangee : t->fond, t->base, 0, MEP_NIVEAU_TABLEAU, 0);
            }
            break;
        case CMD_CASE:
            if (deroule) {
                mep_bloc(m, 0, t->base);
                mep_fond(m, (c[2] & CASE_FOND) ? (c[2] & CASE_FOND) : fond_rangee ? fond_rangee : t->fond, t->base, 0,
                         MEP_NIVEAU_TABLEAU, 0);
                mep_aligner(m, CASE_ALIGNE(c[2]) == ALIGNE_CENTRE ? MEP_CENTRE   /* son alignement (S52) */
                               : CASE_ALIGNE(c[2]) == ALIGNE_DROITE ? MEP_DROITE : 0);
            } else {
                mep_texte(m, " ", 1, 0, 0);
            }
            break;
        case CMD_TEXTE:
            mep_texte(m, (const char *)c + 9, (int)lire2(c + 5), c[1] | MEP_COULEUR(c[2]) | MEP_INTERLIGNE(c[7]) | MEP_POLICE(c[8]),
                      lire2(c + 3));
            break;
        case CMD_BLOC:
            mep_bloc(m, c[1], x0 + (short)lire2(c + 2));
            break;
        case CMD_SAUT:
            mep_saut(m);
            break;
        case CMD_REGLE:
            if (deroule) mep_regle(m);
            else mep_saut(m);
            break;
        case CMD_IMAGE:
            mep_image(m, lire2(c + 1), lire2(c + 3), (int)lire2(c + 5), c[7]);
            break;
        case CMD_BOITE:
            boite_ouvrir(t, m, c, x0);
            break;
        case CMD_FIN_BOITE:
            boite_fermer(t, m, c[1]);
            break;
        case CMD_ALIGNE:
            mep_aligner(m, c[1]);
            break;
        default:
            break;
        }
        a += taille(c);
    }
    if (deroule) mep_aligner(m, alignement);
}

void tableau_lineariser(struct Tableau *t)
{
    if (!t->actif) return;
    rejouer(t, t->page, 0, t->n, t->base, 1);
    tableau_fin_deroule(t);
}

int tableau_deux_cases(const struct Tableau *t, unsigned long *c1, unsigned long *c2)
{
    unsigned long a = t->debut;
    int nb = 0;
    if (!t->actif || !t->en_rangee || !t->en_case) return 0;
    while (a < t->n) {
        const unsigned char *c = t->tampon + a;
        if (c[0] == CMD_CASE) {
            if (nb == 0 && c[1] != 1) return 0;          /* une première case avec colspan : pas de colonne (S28) */
            if (nb == 0) *c1 = a;
            if (nb == 1) *c2 = a;
            nb++;
        }
        a += taille(t->tampon + a);
    }
    return nb == 2;
}

int tableau_une_case(const struct Tableau *t, unsigned long *c1)
{
    unsigned long a = t->debut;
    int nb = 0;
    if (!t->actif || !t->en_rangee || !t->en_case) return 0;
    for (; a < t->n; a += taille(t->tampon + a))
        if (t->tampon[a] == CMD_CASE && !nb++) *c1 = a;
    return nb == 1;
}

int tableau_voulu_case(const struct Tableau *t, unsigned long c) { return (int)lire2(t->tampon + c + 4); }

int tableau_fond_case(const struct Tableau *t, unsigned long c)
{
    const int f = t->tampon[c + 2] & CASE_FOND;
    return f ? f : t->tampon[t->debut + 1] ? t->tampon[t->debut + 1] : t->fond;
}

void tableau_derouler(struct Tableau *t, unsigned long a, unsigned long b)
{
    if (t->actif) rejouer(t, t->page, a, b < t->n ? b : t->n, t->base, 1);
}

unsigned long tableau_garde(const struct Tableau *t)
{
    return t->n;
}

void tableau_fin_deroule(struct Tableau *t)
{
    t->actif = 0;
    t->n = t->debut = 0;
    t->dernier = TABLEAU_AUCUN;
}

/* ---- largeurs des colonnes ---- */

/* La largeur du plus long mot (mini) et de la plus longue ligne sans coupure (maxi) des commandes [a, b). Un mot
   entier, même si la mise en page sait le couper après - ou / : sur Aminet, compter les morceaux donnait des
   colonnes plus étroites et 16 % de lignes en plus. Les blancs comptent comme dans la mise en page : une suite de
   blancs vaut une espace, et rien en début ou en fin de ligne (S25 ; chaque blanc du source gonflait maxi). Le
   texte préformaté garde chacun de ses blancs. Des images collées sans blanc forment un seul mot : rien ne peut
   les séparer (S25). */
#define PX(v) ((int)(((v) + 63) >> 6))              /* RF85 : des 64es de pixel, arrondis au-dessus */
static void mesurer(const struct Tableau *t, unsigned long a, unsigned long b, int *mini, int *maxi)
{
    /* RF85 : en 64es de pixel ; blanc : la largeur d'une espace en attente avant la suite */
    long mot = 0, ligne = 0, blanc = 0;
    int collees = 0;                                /* largeur des images qui se suivent sans blanc */
    int insecable = 0;                              /* S200 : white-space: nowrap : la ligne entière est un mot */
    while (a < b) {
        const unsigned char *c = t->tampon + a;
        if (c[0] == CMD_TEXTE) {
            int n = (int)lire2(c + 5), i, style = c[1] | MEP_COULEUR(c[2]) | MEP_POLICE(c[8]);   /* la taille avec la couleur (S44) */
            static const char espace_seule = ' ';
            const unsigned char *ch = mep_chasses(t->page->g, style);   /* S200 : lettre par lettre, sans appel */
            long sp = ch ? (long)ch[' '] << 6 : mep_largeur64(t->page->g, style, &espace_seule, 1);
            if (n) collees = 0;                      /* un blanc ou du texte sépare les images */
            for (i = 0; i < n; i++) {
                unsigned char x = c[9 + i];              /* RF11, RF85 : après l'interligne et la police */
                if (x == '\n' && (style & STYLE_PRE)) {
                    if (PX(ligne) > *maxi) *maxi = PX(ligne);
                    if (PX(mot) > *mini) *mini = PX(mot);
                    ligne = mot = blanc = 0;
                } else if ((x == ' ' || x == '\t') && (style & STYLE_PRE)) {
                    if (PX(mot) > *mini) *mini = PX(mot);
                    mot = 0;
                    ligne += blanc + sp;
                    blanc = 0;
                } else if (x == ' ' || x == '\n' || x == '\t') {
                    if (ligne) blanc = sp;
                    if (insecable > 0) continue;
                    if (PX(mot) > *mini) *mini = PX(mot);
                    mot = 0;
                } else {
                    long w;
                    if (ch) {
                        w = (long)ch[x == 0xA0 ? ' ' : x] << 6;
                    } else {
                        w = mep_largeur64(t->page->g, style, (const char *)c + 9 + i - (i && mot), 1 + (i && mot));
                        if (i && mot) w -= mep_largeur64(t->page->g, style, (const char *)c + 8 + i, 1);   /* avec son crénage */
                    }
                    ligne += blanc;
                    if (mot) mot += blanc;               /* un blanc qui ne coupe pas */
                    blanc = 0;
                    mot += w;
                    ligne += w;
                }
            }
            if (style & STYLE_PRE) {            /* le texte préformaté ne se coupe pas */
                if (PX(mot) > *mini) *mini = PX(mot);
            }
        } else if (c[0] == CMD_BLOC || c[0] == CMD_SAUT || c[0] == CMD_REGLE) {
            if (PX(mot) > *mini) *mini = PX(mot);
            if (PX(ligne) > *maxi) *maxi = PX(ligne);
            mot = ligne = blanc = collees = 0;
        } else if (c[0] == CMD_IMAGE) {              /* une image : un mot, avec les images collées avant elle */
            int w = (int)lire2(c + 5);
            if (PX(mot) > *mini) *mini = PX(mot);
            mot = 0;
            collees += w;
            if (collees > *mini) *mini = collees;
            ligne += blanc + (long)w * 64;
            blanc = 0;
        } else if (c[0] == CMD_INSECABLE) {
            insecable += c[1] ? 1 : -1;
            if (insecable <= 0 && blanc) {
                if (PX(mot) > *mini) *mini = PX(mot);
                mot = 0;
            }
        }
        a += taille(c);
    }
    if (PX(mot) > *mini) *mini = PX(mot);
    if (PX(ligne) > *maxi) *maxi = PX(ligne);
}

/* Les cases d'une rangée [a, b) : début et fin de leurs commandes, colspan, fond. */
struct Case {
    unsigned long debut, fin;
    int span, fond, sans_coupure, alignement, valign, voulu, rg, rd, rangees, col;
};

static int cases_de(const struct Tableau *t, unsigned long a, unsigned long b, struct Case *cases)
{
    int nb = 0;
    while (a < b) {
        const unsigned char *c = t->tampon + a;
        if (c[0] == CMD_CASE && nb < TABLEAU_CASES) {
            if (nb) cases[nb - 1].fin = a;
            cases[nb].debut = a + TABLEAU_CASE;
            cases[nb].voulu = (int)lire2(c + 4);
            cases[nb].rg = c[6];
            cases[nb].rd = c[7];
            cases[nb].rangees = c[8];
            cases[nb].span = c[1];
            cases[nb].fond = c[2] & CASE_FOND;
            cases[nb].sans_coupure = (c[2] & CASE_SANS_COUPURE) != 0;
            cases[nb].alignement = CASE_ALIGNE(c[2]);
            cases[nb].valign = c[3];
            cases[nb].fin = b;
            nb++;
        }
        a += taille(c);
    }
    return nb;
}

/* La colonne de chaque case d'une rangée : celles qu'une case d'au-dessus prend encore (rowspan) se sautent (S200). Rend le nombre de colonnes vues. */
static int placer_colonnes(struct Case *cases, int nc, unsigned char *prises)
{
    unsigned char neuves[TABLEAU_COLONNES] = {0};
    int k, j, col = 0, fin = 0;
    for (k = 0; k < nc; k++) {
        const int span = cases[k].span ? cases[k].span : 1;
        while (col < TABLEAU_COLONNES && prises[col]) col++;
        cases[k].col = col;
        for (j = col; cases[k].rangees > 1 && j < col + span && j < TABLEAU_COLONNES; j++) neuves[j] = (unsigned char)(cases[k].rangees - 1);
        col += span;
    }
    for (j = 0; j < TABLEAU_COLONNES; j++) {
        if (prises[j]) fin = j + 1, prises[j]--;
        if (neuves[j]) prises[j] = neuves[j];
    }
    return col > fin ? col : fin;
}

/* Ajoute à mini et maxi la mesure des rangées complètes [a, fin) du tampon : par colonne, le plus long mot et la
   ligne entière. Rend le nombre de colonnes vues. */
static int mesurer_rangees(struct Tableau *t, unsigned long a, unsigned long fin, int *mini, int *maxi, int *voulu, int *bords)
{
    int nb = 0;
    struct Case cases[TABLEAU_CASES];
    while (a < fin) {                                    /* une rangée à la fois */
        unsigned long b = a + 1;
        while (b < fin && t->tampon[b] != CMD_RANGEE) b += taille(t->tampon + b);
        int nc = cases_de(t, a, b, cases), k, col, colonnes = placer_colonnes(cases, nc, t->prises_mesure);
        for (k = 0; k < nc; k++) {
            col = cases[k].col;
            if (cases[k].span == 1 && col < TABLEAU_COLONNES) {
                int mot = 0, ligne = 0;
                mesurer(t, cases[k].debut, cases[k].fin, &mot, &ligne);
                if (cases[k].sans_coupure) mot = ligne;  /* <td nowrap> : la ligne entière (S39) */
                if (cases[k].rg + cases[k].rd > bords[col]) bords[col] = cases[k].rg + cases[k].rd;   /* S200 */
                if (mot > mini[col]) mini[col] = mot;
                if (ligne > maxi[col]) maxi[col] = ligne;
                if (cases[k].voulu > voulu[col]) voulu[col] = cases[k].voulu;
            }
        }
        if (colonnes > nb) nb = colonnes;
        a = b;
    }
    return nb;
}

/* Fixe les largeurs d'après la mesure (l'échantillon, ou toutes les rangées à la relecture), comme l'algorithme
   automatique de Chrome (S56, référence S55). La cible est la largeur demandée (width), sinon la place disponible :
   - toutes les lignes entières tiennent : chaque colonne à sa ligne entière ; un tableau avec width s'étire jusqu'à
     sa cible, au prorata des lignes entières ;
   - les plus longs mots tiennent : chaque colonne reçoit son plus long mot, puis le reste au prorata de ce qui lui
     manque pour tenir sur une ligne ;
   - sinon chaque colonne à son plus long mot, et le tableau déborde de sa place (Chrome ne coupe pas les mots).
   Une colonne vide partout a une largeur nulle.
   S200 : une colonne dont une case demande une largeur (width) la prend à la place de sa ligne entière, sans descendre sous son plus long mot ; quand tout ne tient pas, elle passe
   avant les autres ; et la place qui reste va à celles qui n'ont rien demandé, s'il y en a. */
static void fixer(struct Tableau *t)
{
    int mini[TABLEAU_COLONNES], maxi[TABLEAU_COLONNES], j, nb = t->nb_tout, pleines = 0;
    long smin, smax, sdit, slibre;       /* sdit : les colonnes à largeur demandée à cette largeur, les autres à leur plus long mot ; slibre : ces autres, entières */
    if (nb > TABLEAU_COLONNES) nb = TABLEAU_COLONNES;
    if (nb < 1) nb = 1;
    int place = t->page->droite - t->base, largeur = place;
    if (t->cible_pc) largeur = (int)((long)place * t->cible_pc / 100);
    else if (t->cible_px) largeur = t->cible_px;
    if (largeur < 1) largeur = 1;
    t->serre = 0;
    long dispo;
    for (;;) {
        smin = smax = sdit = slibre = 0;
        pleines = 0;
        for (j = 0; j < nb; j++) {
            const int bords = t->serre && t->bords_tout[j] > 2 ? 2 : t->bords_tout[j], voulu = t->voulu_tout[j];   /* S200 : ses remplissages de côté */
            mini[j] = t->mini_tout[j];
            maxi[j] = t->maxi_tout[j];
            if (maxi[j] < mini[j]) maxi[j] = mini[j];
            if (maxi[j]) mini[j] += bords, maxi[j] += bords;
            if (voulu) maxi[j] = voulu > mini[j] ? voulu : mini[j];
            else slibre += maxi[j];
            sdit += voulu ? maxi[j] : mini[j];
            if (maxi[j]) pleines++;
            smin += mini[j];
            smax += maxi[j];
        }
        if (t->page->pixels) {                           /* S200 : cellspacing, autour des colonnes aussi */
            t->ecart = t->serre && t->ecart_colonnes > 1 ? 1 : t->ecart_colonnes;
            dispo = largeur - (long)(pleines + 1) * t->ecart;
            if (smin <= dispo || t->serre) break;
            t->serre = 1;                                /* les plus longs mots ne tiennent pas : ce qui les sépare d'abord */
            continue;
        }
        /* Deux espaces entre les colonnes, sauf dans un tableau serré : une espace quand les plus longs mots ne tiennent
           pas, ou quand la place laissée aux colonnes qui se coupent est plus petite que ce que libérerait une espace
           par écart (S25, Aminet). */
        long ecarts = pleines > 1 ? pleines - 1 : 0;
        t->ecart = 2 * espace(t, 0);
        dispo = largeur - ecarts * t->ecart;
        if (smin > dispo || (smax > dispo && dispo - smin < ecarts * espace(t, 0))) {
            t->ecart = espace(t, 0);
            dispo = largeur - ecarts * t->ecart;
        }
        break;
    }
    if (dispo < pleines) dispo = pleines;
    int etire = (t->cible_px || t->cible_pc) && smax > 0 && smax < dispo;
    for (j = 0; j < nb; j++) {
        long l;
        if (!maxi[j]) l = 0;
        else if (smax <= dispo && slibre && slibre < smax) l = etire && !t->voulu_tout[j] ? maxi[j] + (long)maxi[j] * (dispo - smax) / slibre : maxi[j];
        else if (sdit > smin && smax > dispo)
            l = sdit <= dispo ? t->voulu_tout[j] ? maxi[j] : mini[j] + (long)(maxi[j] - mini[j]) * (dispo - sdit) / (smax - sdit)
                : smin <= dispo && t->voulu_tout[j] ? mini[j] + (long)(maxi[j] - mini[j]) * (dispo - smin) / (sdit - smin) : mini[j];
        else if (smax <= dispo) l = etire ? maxi[j] + (long)maxi[j] * (dispo - smax) / smax : maxi[j];
        else if (smin <= dispo) l = mini[j] + (long)(maxi[j] - mini[j]) * (dispo - smin) / (smax - smin);
        else l = mini[j];                                /* le tableau déborde (S56) */
        if (maxi[j] && l < 1) l = 1;
        t->largeur[j] = (short)l;
    }
    int x = t->base + (t->page->pixels ? t->ecart : 0);
    for (j = 0; j < nb; j++) {
        t->x[j] = (short)x;
        x += t->largeur[j] + (t->largeur[j] ? t->ecart : 0);
    }
    t->nb_colonnes = nb;
    t->fixe = 1;
    /* Au centre ou à droite de la page (S53) : toutes les colonnes d'un même décalage ; pas pendant une mise de
       côté (S28), ni dans une case mise en page à part. */
    t->bord = 0;
    int droit = t->x[nb - 1] + t->largeur[nb - 1] + (t->page->pixels ? t->ecart : 0), libre = t->page->droite - droit;
    if ((t->place == MEP_CENTRE || t->place == MEP_DROITE) && !t->page->mise_de_cote && !t->page->sortie && libre > 0) {
        int d = t->place == MEP_CENTRE ? libre / 2 : libre;
        for (j = 0; j < nb; j++) t->x[j] = (short)(t->x[j] + d);
        t->bord = droit + d;
    } else if (libre < 0) {
        t->bord = droit;                                 /* il déborde : sa dernière case s'arrête à son bord (S56) */
    }
    if (!t->page->sortie && droit > t->droite_max) t->droite_max = droit;
}

/* À la fin du tableau : la mesure de toutes ses rangées est retenue (S56 ; S60 : pour tous les tableaux, pour s'en
   souvenir). Si elle diffère de celle qui a servi (l'échantillon, ou une mesure connue plus petite que le contenu),
   la page doit être relue, et le bord droit du tableau avec elle peut élargir la page. */
static void retenir(struct Tableau *t, const int *mini0, const int *maxi0, const int *voulu0, int nb0)
{
    int j, autre = nb0 != t->nb_tout;
    if (!t->numero || t->nb_tout < 1) return;
    for (j = 0; j < TABLEAU_COLONNES && !autre; j++) autre = mini0[j] != t->mini_tout[j] || maxi0[j] != t->maxi_tout[j] || voulu0[j] != t->voulu_tout[j];
    if (autre) t->differences++;
    if (autre) {                                                    /* son bord droit avec la mesure complète : la page */
        short l[TABLEAU_COLONNES], x[TABLEAU_COLONNES];  /* s'élargit s'il déborde alors */
        int e = t->ecart, nc = t->nb_colonnes, bord = t->bord;
        for (j = 0; j < TABLEAU_COLONNES; j++) {
            l[j] = t->largeur[j];
            x[j] = t->x[j];
        }
        fixer(t);
        for (j = 0; j < TABLEAU_COLONNES; j++) {
            t->largeur[j] = l[j];
            t->x[j] = x[j];
        }
        t->ecart = e;
        t->nb_colonnes = nc;
        t->bord = bord;
    }
    if (t->nb_retenues >= TABLEAU_CONNUS - TABLEAU_RANGEES) return;   /* RF21 : des places pour les rangées */
    struct MesureTableau *r = &t->retenues[t->nb_retenues++];
    r->numero = (unsigned short)t->numero;
    r->nb = (unsigned short)(t->nb_tout > TABLEAU_COLONNES ? TABLEAU_COLONNES : t->nb_tout);
    for (j = 0; j < TABLEAU_COLONNES; j++) {
        r->mini[j] = (short)t->mini_tout[j];
        r->maxi[j] = (short)t->maxi_tout[j];
        r->voulu[j] = (short)t->voulu_tout[j];
        r->bords[j] = (short)t->bords_tout[j];
    }
}

/* ---- une rangée mise en page ---- */

/* Reçoit chaque ligne de la case en cours : son texte va dans la réserve (sa place définitive), ses morceaux
   attendent dans morceaux[] d'être posés à côté de ceux des autres cases. */
static void recevoir_ligne(void *ctx, int vides, const struct Morceau *m, int nb)
{
    struct Tableau *t = (struct Tableau *)ctx;
    int i;
    t->fente += vides;
    if (nb && (t->nb_lignes >= TABLEAU_LIGNES || t->nb_morceaux + nb > TABLEAU_MORCEAUX)) t->deborde = 1;
    if (nb && !t->deborde) {
        unsigned long total = 0;
        for (i = 0; i < nb; i++) if (!(m[i].style & STYLE_IMAGE)) total += m[i].n;
        char *texte = total ? (char *)reserve_prendre(t->reserve, total) : 0;
        if (total && !texte) {
            t->page->pleine = 1;
        } else {
            struct Morceau *d = t->morceaux + t->nb_morceaux;
            for (i = 0; i < nb; i++) {
                int k;
                d[i] = m[i];
                if (m[i].style & STYLE_IMAGE) continue;   /* une tranche d'image n'a pas de texte */
                d[i].texte = texte;
                for (k = 0; k < m[i].n; k++) texte[k] = m[i].texte[k];
                texte += m[i].n;
            }
            struct LigneCase *l = &t->lignes[t->nb_lignes++];
            l->fente = (short)t->fente;
            l->debut = (short)t->nb_morceaux;
            l->nb = (short)nb;
            t->nb_morceaux += nb;
        }
    }
    t->fente++;
}

/* Les lignes [premiere, nb_lignes) d'une case seule dans sa zone, alignées au centre ou à droite de cette zone
   (S41) ; une ligne qui porte une image n'est pas décalée (sa largeur n'est pas dans ses morceaux). */
/* ---- RF90 : au pixel ---- */
static void recevoir_px(void *ctx, long y, int h, int type, struct Morceau *morceaux, int nb)
{
    struct Tableau *t = (struct Tableau *)ctx;
    struct LigneCasePx *l = (struct LigneCasePx *)reserve_prendre(t->reserve, sizeof(struct LigneCasePx));
    if (!l) {
        t->page->pleine = 1;
        return;
    }
    l->suivante = 0;
    l->y = y;
    l->h = (unsigned short)h;
    l->type = (unsigned char)type;
    l->morceaux = morceaux;
    l->nb = (unsigned short)nb;
    if (t->derniere_px) t->derniere_px->suivante = l;
    else t->premiere_px = l;
    t->derniere_px = l;
}

/* La commande CMD_PIXELS en tête de [a, b), s'il y en a une. */
static void lire_pixels(const struct Tableau *t, unsigned long a, unsigned long b, int *hauteur, int *haut, int *bas)
{
    const unsigned char *c = t->tampon + a;
    *hauteur = *haut = *bas = 0;
    if (a >= b || c[0] != CMD_PIXELS) return;
    *hauteur = (int)lire2(c + 1);
    *haut = c[3];
    *bas = c[4];
}

void tableau_ecart(struct Tableau *t, int px, int colonnes)
{
    if (!t->actif) return;
    t->ecart_rangs = px;
    t->ecart_colonnes = colonnes;
}

static int place(struct Tableau *t, unsigned long k);
void tableau_pixels(struct Tableau *t, int hauteur, int haut, int bas)
{
    unsigned char *d;
    if (!t->actif || !t->page->pixels || !t->en_rangee || !(hauteur | haut | bas) || !place(t, 5)) return;
    d = t->tampon + t->n;
    d[0] = CMD_PIXELS;
    ecrire2(d + 1, (unsigned)(hauteur < 0 ? 0 : hauteur));
    d[3] = (unsigned char)haut;
    d[4] = (unsigned char)bas;
    t->n += 5;
    t->dernier = TABLEAU_AUCUN;
}

void tableau_boite(struct Tableau *t, int fond, int coins, int haut, int gauche, int droite)
{
    unsigned char d[7];
    int i;
    if (t->actif && !t->en_case) tableau_case(t, 1, 0, 0, 0, 0);
    d[0] = CMD_BOITE;
    d[1] = (unsigned char)fond;
    d[2] = (unsigned char)coins;
    d[3] = (unsigned char)haut;
    ecrire2(d + 4, (unsigned)(gauche - t->base) & 0xFFFFu);
    d[6] = (unsigned char)(droite > 255 ? 255 : droite);
    if (!t->actif || !place(t, 7)) {                     /* place le déroule quand il est plein */
        boite_ouvrir(t, t->page, d, t->base);
        return;
    }
    for (i = 0; i < 7; i++) t->tampon[t->n++] = d[i];
    t->dernier = TABLEAU_AUCUN;
}

void tableau_fin_boite(struct Tableau *t, int bas)
{
    if (!t->actif || !place(t, 2)) {
        boite_fermer(t, t->page, bas);
        return;
    }
    t->tampon[t->n++] = CMD_FIN_BOITE;
    t->tampon[t->n++] = (unsigned char)bas;
    t->dernier = TABLEAU_AUCUN;
}

/* La rangée [a, b), ses zones placées : chaque case dans sa colonne, chaque ligne à son ordonnée. Rend 0 si une image est plus
   large que sa case. */
struct Case;
static int rangee_px(struct Tableau *t, unsigned long a, unsigned long b, const struct Case *cases, int nc, const int *x0,
                     const int *x1, const int *zone);

static void aligner(struct Tableau *t, const struct MiseEnPage *m, int premiere, int alignement, int droite)
{
    int i, q;
    if (alignement != ALIGNE_CENTRE && alignement != ALIGNE_DROITE) return;
    for (i = premiere; i < t->nb_lignes; i++) {
        struct Morceau *d = t->morceaux + t->lignes[i].debut;
        int nb = t->lignes[i].nb, libre, image = 0;
        for (q = 0; q < nb; q++) image |= (d[q].style & STYLE_IMAGE) != 0;
        libre = droite - mep_bord_droit(m, d, nb);
        if (image || libre <= 0) continue;
        if (alignement == ALIGNE_CENTRE) libre /= 2;
        for (q = 0; q < nb; q++) d[q].x = (short)(d[q].x + libre);
    }
}

#define FOND_VU(c) ((c) && ((c) != t->page->fond_page || t->page->ouvertes))
/* Une case sur plusieurs rangées finit à l'ordonnée bas : son fond, ceux de ses blocs, et ses lignes à leur place, à poser. */
static struct LigneCasePx *travee_poser(struct Tableau *t, const struct Travee *v, long bas)
{
    const long total = bas - v->y, d = v->valign == VALIGNE_BAS ? total - v->haut : v->valign == VALIGNE_HAUT ? 0 : (total - v->haut) / 2;
    struct LigneCasePx *l;
    if (v->fond != t->fond && FOND_VU(v->fond)) mep_bande_poser(t->page, v->fond, v->x0, v->x1, v->y, total);
    for (l = v->lignes; l; l = l->suivante) l->y += v->y + (d > 0 ? d : 0);
    mep_poser_bandes(t->page, v->fonds, v->y + (d > 0 ? d : 0));
    return v->lignes;
}

static int rangee_px(struct Tableau *t, unsigned long a, unsigned long b, const struct Case *cases, int nc, const int *x0,
                     const int *x1, const int *zone)
{
    struct LigneCasePx *lignes[TABLEAU_CASES + TABLEAU_TRAVEES];
    long haut[TABLEAU_CASES], h = 0, y;
    struct BandeFond *fonds[TABLEAU_CASES];              /* S200 : ceux des blocs de chaque case */
    unsigned char seule[TABLEAU_CASES] = {0};            /* S200 : une case sur plusieurs rangées : 1 */
    int valign[TABLEAU_CASES], nz = 0, k, q, hr, r0, r1, fond_rangee = t->tampon[a + 1];
    const int travees = t->nb_travees;
    int tg, td;                                          /* la place du texte d'une case, entre ses remplissages */
    lire_pixels(t, a + 2, b, &hr, &r0, &r1);
    h = hr;
    for (k = 0; k < nc;) {
        int z = zone[k], fin = k, hc = 0, rh = 0, rb = 0;
        struct MiseEnPage *m = &t->cellule;
        while (fin < nc && zone[fin] == z) fin++;
        for (q = k; q < fin; q++) {
            lire_pixels(t, cases[q].debut, cases[q].fin, &hr, &r0, &r1);
            if (hr > hc) hc = hr;
            if (r0 > rh) rh = r0;
            if (r1 > rb) rb = r1;
        }
        tg = x0[z] + (t->serre && cases[z].rg > 1 ? 1 : cases[z].rg);
        td = x1[z] - (t->serre && cases[fin - 1].rd > 1 ? 1 : cases[fin - 1].rd);
        if (td - tg < espace(t, 0)) tg = x0[z], td = x1[z];
        mep_ouvrir_zone(m, t->page->g, tg, td, 0, t);
        m->pixels = 1;
        m->sortie_px = recevoir_px;
        m->reserve = t->reserve;
        m->haut_texte = t->page->haut_texte;
        m->hauteur_image = t->page->hauteur_image;
        m->ctx_image = t->page->ctx_image;
        m->y = rh;
        m->fond_page = t->page->fond_page;
        t->premiere_px = t->derniere_px = 0;
        t->nb_boites = 0;
        if (fin == k + 1) mep_aligner(m, cases[z].alignement == ALIGNE_CENTRE ? MEP_CENTRE : cases[z].alignement == ALIGNE_DROITE ? MEP_DROITE : 0);   /* une case fondue dans une autre reste à gauche */
        for (; k < fin; k++) {
            if (k > z) mep_texte(m, " ", 1, 0, 0);
            rejouer(t, m, cases[k].debut, cases[k].fin, tg, 0);
        }
        mep_terminer(m);
        if (m->pleine) t->page->pleine = 1;
        if (m->trop_large) {                             /* une image plus large que sa case (S24) */
            t->nb_travees = travees;
            return 0;
        }
        while (t->nb_boites > 0) boite_fermer(t, m, 0);  /* la case finit avant ses blocs */
        fonds[nz] = m->bandes;
        lignes[nz] = t->premiere_px;
        haut[nz] = m->y + (m->posees ? m->espace_avant : 0) + rb;
        valign[nz] = cases[z].valign;
        if (cases[z].rangees > 1 && fin == z + 1 && t->nb_travees < TABLEAU_TRAVEES) {   /* elle attend sa dernière rangée */
            struct Travee *v = &t->travees[t->nb_travees++];
            v->lignes = lignes[nz];
            v->fonds = fonds[nz];
            v->y = 0;
            v->haut = haut[nz] > hc ? haut[nz] : hc;
            v->x0 = (short)x0[z];
            v->x1 = (short)x1[z];
            v->reste = (unsigned char)(cases[z].rangees - 1);
            v->fond = (unsigned char)(cases[z].fond ? cases[z].fond : fond_rangee);
            v->valign = (unsigned char)cases[z].valign;
            seule[z] = 1;
            continue;
        }
        if (haut[nz] > h) h = haut[nz];
        if (hc > h) h = hc;
        nz++;
    }
    y = mep_ordonnee(t->page) + (t->commence ? 0 : t->ecart_rangs);
    t->commence = 1;
    for (k = 0; k < t->nb_travees; k++) {                /* celles qui finissent ici : la rangée va jusqu'à leur bas */
        struct Travee *v = &t->travees[k];
        if (k >= travees) v->y = y;
        else if (!--v->reste && v->y + v->haut - y > h) h = v->y + v->haut - y;
    }
    /* Les fonds (S26) : celui du tableau sous toute la rangée et entre elles, puis la couleur de chaque case (la sienne, sinon celle de la rangée), de son bord à l'autre : l'écart des
       colonnes laisse voir celui du tableau, comme chez Chrome (S200). Des cases de même couleur qui se touchent font un seul rectangle. */
    if (FOND_VU(t->fond)) mep_bande_poser(t->page, t->fond, t->base, t->x[t->nb_colonnes - 1] + t->largeur[t->nb_colonnes - 1] + t->ecart, y - t->ecart_rangs, h + 2 * t->ecart_rangs);
    for (k = 0; k < nc;) {
        const int c = cases[k].fond ? cases[k].fond : fond_rangee, g = x0[k];
        int d = x1[k];
        if (seule[k++]) continue;
        for (; k < nc && !seule[k] && x0[k] <= d && (cases[k].fond ? cases[k].fond : fond_rangee) == c; k++) if (x1[k] > d) d = x1[k];
        if (d > g && c != t->fond && FOND_VU(c)) mep_bande_poser(t->page, c, g, d, y, h);
    }
    for (k = 0; k < nz; k++) {                           /* l'alignement vertical (S54) */
        long d = valign[k] == VALIGNE_BAS ? h - haut[k] : valign[k] == VALIGNE_HAUT ? 0 : (h - haut[k]) / 2;
        struct LigneCasePx *l;
        for (l = lignes[k]; l; l = l->suivante) l->y += y + d;
        mep_poser_bandes(t->page, fonds[k], y + d);
    }
    for (q = k = 0; k < t->nb_travees; k++) {
        struct Travee *v = &t->travees[k];
        if (v->reste) t->travees[q++] = *v;
        else lignes[nz++] = travee_poser(t, v, y + h);
    }
    t->nb_travees = q;
    for (;;) {                                           /* les lignes des cases, par ordonnée */
        int c = -1;
        struct LigneCasePx *l;
        for (k = 0; k < nz; k++)
            if (lignes[k] && (c < 0 || lignes[k]->y < lignes[c]->y)) c = k;
        if (c < 0) break;
        l = lignes[c];
        lignes[c] = l->suivante;
        mep_poser_ligne(t->page, l->y, l->h, l->type, l->morceaux, l->nb);
    }
    mep_descendre(t->page, y - t->page->y + h + t->ecart_rangs);
    return 1;
}

/* Met en page la rangée [a, b) avec les largeurs fixées, puis pose ses lignes dans la page. */
static void mettre_rangee(struct Tableau *t, unsigned long a, unsigned long b)
{
    struct Case cases[TABLEAU_CASES];
    int x0[TABLEAU_CASES], x1[TABLEAU_CASES], zone[TABLEAU_CASES];
    const int px = t->page->pixels;
    int nc = cases_de(t, a, b, cases), k, col = 0, nb = t->nb_colonnes;
    placer_colonnes(cases, nc, t->prises);
    int sp = espace(t, 0), droite = t->bord ? t->bord : t->page->droite;   /* un tableau décalé : son bord (S53) */
    if (!nc || t->page->pleine) return;
    /* La place de chaque case : ses colonnes ; la dernière case va jusqu'au bord de la page. */
    for (k = 0; k < nc; k++) {
        int j = (col = px ? cases[k].col : col) < nb ? col : nb - 1;
        int s = cases[k].span ? cases[k].span : nb - j;
        if (j + s > nb) s = nb - j;
        x0[k] = t->x[j];
        x1[k] = k == nc - 1 && !px ? droite : t->x[j + s - 1] + t->largeur[j + s - 1];
        /* une colonne vide dans l'échantillon (largeur nulle) : la case prend aussi les suivantes */
        while (x1[k] - x0[k] < sp && j + s < nb) {
            s++;
            x1[k] = t->x[j + s - 1] + t->largeur[j + s - 1];
        }
        if (x1[k] - x0[k] < sp) {
            x1[k] = x0[k] + sp;
            if (x1[k] > droite) {
                x1[k] = droite;
                x0[k] = droite - sp < t->base ? t->base : droite - sp;
            }
        }
        col += cases[k].span ? cases[k].span : nb;
    }
    /* Une case plus étroite que son plus long mot (rangée venue après l'échantillon) déborde dans l'écart qui la
       sépare de la suivante, jusqu'à une espace de celle-ci. */
    for (k = 0; k + 1 < nc; k++) {
        int mot = 0, ligne = 0, limite = x0[k + 1] - (px ? 0 : sp);
        /* Mesuré en entier sur les mêmes octets (S62) : une case d'une colonne tient son plus long mot. */
        if (t->connu && t->sures && cases[k].span == 1) continue;
        mesurer(t, cases[k].debut, cases[k].fin, &mot, &ligne);
        mot += t->serre && cases[k].rg + cases[k].rd > 2 ? 2 : cases[k].rg + cases[k].rd;
        if (x1[k] - x0[k] < mot && x1[k] < limite) x1[k] = x0[k] + mot < limite ? x0[k] + mot : limite;
    }
    /* Des cases qui se chevauchent (colonne trop étroite, cases en trop) forment une seule zone. */
    for (k = 0; k < nc; k++) {
        zone[k] = k;
        if (k && x0[k] < x1[zone[k - 1]]) {
            zone[k] = zone[k - 1];
            if (x0[k] < x0[zone[k]]) x0[zone[k]] = x0[k];
            if (x1[k] > x1[zone[k]]) x1[zone[k]] = x1[k];
        }
    }
    t->nb_lignes = t->nb_morceaux = 0;
    t->deborde = 0;
    if (t->page->pixels) {                              /* RF90 */
        int fond = t->page->fond, fond_x = t->page->fond_x, fond_d = t->page->fond_d, niveau = t->page->fond_niveau, bord = t->page->fond_bord;
        if (rangee_px(t, a, b, cases, nc, x0, x1, zone)) return;
        rejouer(t, t->page, a, b, t->base, 1);
        mep_fond(t->page, fond, fond_x, fond_d, niveau, bord);
        return;
    }
    /* Les lignes de chaque zone et sa hauteur, pour l'alignement vertical (S54). */
    int zdebut[TABLEAU_CASES], zfin[TABLEAU_CASES], zhaut[TABLEAU_CASES], zvalign[TABLEAU_CASES], nz = 0, haut = 0;
    for (k = 0; k < nc && !t->deborde;) {
        int z = zone[k], fin = k;
        while (fin < nc && zone[fin] == z) fin++;
        struct MiseEnPage *m = &t->cellule;
        int premiere = t->nb_lignes, seule = fin == z + 1;
        mep_ouvrir_zone(m, t->page->g, x0[z], x1[z], recevoir_ligne, t);
        t->fente = 0;
        for (; k < fin; k++) {
            if (k > z) mep_texte(m, " ", 1, 0, 0);
            rejouer(t, m, cases[k].debut, cases[k].fin, x0[z], 0);
        }
        mep_terminer(m);
        if (seule && !t->deborde) aligner(t, m, premiere, cases[z].alignement, x1[z]);
        if (m->trop_large) t->deborde = 1;               /* une image plus large que sa case (S24) */
        zdebut[nz] = premiere;
        zfin[nz] = t->nb_lignes;
        zhaut[nz] = t->fente;
        zvalign[nz] = cases[z].valign;
        if (t->fente > haut) haut = t->fente;
        nz++;
    }
    /* Une case plus basse que sa rangée descend de la moitié de l'écart, en lignes entières (valign middle, par
       défaut comme chez Chrome), ou de tout l'écart (bottom) (S54). */
    for (k = 0; k < nz && !t->deborde; k++) {
        int v = zvalign[k], d = v == VALIGNE_BAS ? haut - zhaut[k] : v == VALIGNE_HAUT ? 0 : (haut - zhaut[k]) / 2, q;
        if (d > 0)
            for (q = zdebut[k]; q < zfin[k]; q++) t->lignes[q].fente = (short)(t->lignes[q].fente + d);
    }
    /* Les fonds (S26) : la couleur de chaque case (la sienne, sinon celle de la rangée, sinon celle du tableau),
       du début de la case au début de la suivante ; des cases voisines de même couleur forment une seule bande. */
    struct Morceau fonds[TABLEAU_CASES];
    int nf = 0, fond_rangee = t->tampon[a + 1];
    for (k = 0; k < nc; k++) {
        int c = cases[k].fond ? cases[k].fond : fond_rangee ? fond_rangee : t->fond;
        int fin = k + 1 < nc ? x0[k + 1] : x1[k];
        if (fin <= x0[k]) continue;
        if (c && nf && fonds[nf - 1].reserve_ == c && fonds[nf - 1].x + fonds[nf - 1].n == x0[k]) {
            fonds[nf - 1].n = (unsigned short)(fin - fonds[nf - 1].x);
        } else if (c) {
            struct Morceau *d = &fonds[nf++];
            d->x = (short)x0[k];
            d->n = (unsigned short)(fin - x0[k]);
            d->style = STYLE_FOND;
            d->police = 0;
            d->reserve_ = (unsigned char)c;
            d->interligne = 0;
            d->lien = 0;
            d->texte = 0;
        }
    }
    /* Les lignes de même rang, de case en case, forment une ligne de la page. */
    int fentes = 0, f, i;
    for (i = 0; i < t->nb_lignes; i++)
        if (t->lignes[i].fente + 1 > fentes) fentes = t->lignes[i].fente + 1;
    for (f = 0; f < fentes && !t->deborde; f++) {      /* une ligne composée trop riche en morceaux ? */
        int n = nf;
        for (i = 0; i < t->nb_lignes; i++) if (t->lignes[i].fente == f) n += t->lignes[i].nb;
        if (n > TABLEAU_PAR_LIGNE) t->deborde = 1;
    }
    if (t->deborde) {                                   /* trop haute ou trop riche pour être posée côte à côte */
        int fond = t->page->fond, fond_x = t->page->fond_x, fond_d = t->page->fond_d;
        int niveau = t->page->fond_niveau, bord = t->page->fond_bord;
        rejouer(t, t->page, a, b, t->base, 1);
        mep_fond(t->page, fond, fond_x, fond_d, niveau, bord);   /* le fond d'avant la rangée déroulée */
        return;
    }
    for (f = 0; f < fentes && !t->page->pleine; f++) {
        int n = 0;
        for (i = 0; i < nf; i++) t->composee[n++] = fonds[i];
        for (i = 0; i < t->nb_lignes; i++) {
            const struct LigneCase *l = &t->lignes[i];
            int q;
            if (l->fente != f) continue;
            for (q = 0; q < l->nb; q++) t->composee[n++] = t->morceaux[l->debut + q];
        }
        mep_ligne_composee(t->page, t->composee, n);
    }
}

/* Met en page les rangées complètes du tampon et ramène la rangée en cours au début. */
static void vider(struct Tableau *t)
{
    unsigned long a = 0, fin = t->en_rangee ? t->debut : t->n, i;
    int nb = t->connu && t->sures ? 0 : mesurer_rangees(t, 0, fin, t->mini_tout, t->maxi_tout, t->voulu_tout, t->bords_tout), j;   /* S56, S62 */
    if (nb > t->nb_tout) t->nb_tout = nb;
    if (!t->fixe) {                                      /* l'échantillon : sa mesure, gardée pour comparer */
        for (j = 0; j < TABLEAU_COLONNES; j++) {
            t->mini_ech[j] = t->mini_tout[j];
            t->maxi_ech[j] = t->maxi_tout[j];
            t->voulu_ech[j] = t->voulu_tout[j];
        }
        t->nb_ech = t->nb_tout;
        fixer(t);
    }
    while (a < fin) {
        unsigned long b = a + 1;
        while (b < fin && t->tampon[b] != CMD_RANGEE) b += taille(t->tampon + b);
        mettre_rangee(t, a, b);
        a = b;
    }
    for (i = fin; i < t->n; i++) t->tampon[i - fin] = t->tampon[i];
    t->n -= fin;
    t->debut = 0;
    t->dernier = t->dernier != TABLEAU_AUCUN && t->dernier >= fin ? t->dernier - fin : TABLEAU_AUCUN;
    t->rangees = 0;
}

/* De la place pour k octets ; rend 0 si le tableau a dû être déroulé (la rangée en cours seule ne tient pas). */
static int place(struct Tableau *t, unsigned long k)
{
    if (t->n + k <= TABLEAU_TAMPON) return 1;
    if ((t->en_rangee ? t->debut : t->n) > 0) {
        vider(t);
        if (t->n + k <= TABLEAU_TAMPON) return 1;
    }
    tableau_lineariser(t);
    return 0;
}

void tableau_rangee(struct Tableau *t, int fond)
{
    if (!t->actif) return;
    if (t->en_rangee) tableau_fin_rangee(t);
    if (!t->actif || !place(t, 2)) return;
    t->debut = t->n;
    t->tampon[t->n++] = CMD_RANGEE;
    t->tampon[t->n++] = (unsigned char)fond;
    t->en_rangee = 1;
    t->en_case = 0;
    t->dernier = TABLEAU_AUCUN;
}

void tableau_case(struct Tableau *t, int colspan, int fond, int sans_coupure, int alignement, int valign)
{
    if (!t->actif) {
        mep_bloc(t->page, 0, t->base);
        return;
    }
    if (!t->en_rangee) tableau_rangee(t, 0);
    if (!t->actif || !place(t, TABLEAU_CASE)) {
        mep_bloc(t->page, 0, t->base);
        return;
    }
    t->tampon[t->n++] = CMD_CASE;
    t->tampon[t->n++] = (unsigned char)(colspan < 0 ? 1 : colspan > 255 ? 255 : colspan);
    t->tampon[t->n++] = (unsigned char)((fond & CASE_FOND) | ((alignement & 3) << 5) |
                                        (sans_coupure ? CASE_SANS_COUPURE : 0));
    t->tampon[t->n++] = (unsigned char)valign;       /* S54 */
    t->tampon[t->n++] = 0;                           /* la largeur, les remplissages, les rangées : tableau_largeur */
    t->tampon[t->n++] = 0;
    t->tampon[t->n++] = 0;
    t->tampon[t->n++] = 0;
    t->tampon[t->n++] = 0;
    t->en_case = 1;
    t->dernier = TABLEAU_AUCUN;
}

void tableau_largeur(struct Tableau *t, long px, int gauche, int droite, int rangees)
{
    unsigned char *c;
    if (!t->actif || !t->page->pixels || !t->en_case || t->n < TABLEAU_CASE || (c = t->tampon + t->n - TABLEAU_CASE)[0] != CMD_CASE) return;
    if (px > 0 && px < 4000) ecrire2(c + 4, (unsigned)px);
    c[6] = (unsigned char)(gauche < 0 ? 0 : gauche > 255 ? 255 : gauche);
    c[7] = (unsigned char)(droite < 0 ? 0 : droite > 255 ? 255 : droite);
    c[8] = (unsigned char)rangees;
}

static void commande_courte(struct Tableau *t, int c, int v)
{
    if (!t->actif || !t->en_case || !place(t, 2)) return;
    t->tampon[t->n++] = (unsigned char)c;
    t->tampon[t->n++] = (unsigned char)v;
    t->dernier = TABLEAU_AUCUN;
}

void tableau_insecable(struct Tableau *t, int oui) { commande_courte(t, CMD_INSECABLE, oui); }
void tableau_aligner(struct Tableau *t, int alignement) { commande_courte(t, CMD_ALIGNE, alignement); }

void tableau_fin_rangee(struct Tableau *t)
{
    if (!t->actif || !t->en_rangee) return;
    t->en_rangee = t->en_case = 0;
    t->dernier = TABLEAU_AUCUN;
    t->rangees++;
    if (t->fixe || t->rangees >= TABLEAU_ECHANTILLON) vider(t);
    t->debut = t->n;
}

void tableau_texte(struct Tableau *t, const char *texte, int n, int style, unsigned lien)
{
    int i;
    if (t->actif && !t->en_case) {
        for (i = 0; i < n && (texte[i] == ' ' || texte[i] == '\n' || texte[i] == '\t'); i++) {}
        if (i == n) return;                              /* les blancs entre les cases */
        tableau_case(t, 1, 0, 0, 0, 0);
    }
    while (n > 0 && t->actif) {
        unsigned char *d;
        if (t->dernier != TABLEAU_AUCUN) {               /* la suite d'un texte de même style et même lien */
            d = t->tampon + t->dernier;
            unsigned deja = lire2(d + 5);
            if (d[1] == (unsigned char)style && d[2] == (unsigned char)(style >> 8) &&
                d[7] == (unsigned char)(style >> 16) && d[8] == MEP_POLICE_DE(style) && lire2(d + 3) == lien &&
                deja + (unsigned)n <= 0xFFFFu && t->n + (unsigned long)n <= TABLEAU_TAMPON) {
                for (i = 0; i < n; i++) t->tampon[t->n++] = (unsigned char)texte[i];
                ecrire2(t->tampon + t->dernier + 5, deja + (unsigned)n);
                return;
            }
        }
        int k = n > 1024 ? 1024 : n;
        if (!place(t, 9 + (unsigned long)k)) break;
        d = t->tampon + t->n;
        d[0] = CMD_TEXTE;
        d[1] = (unsigned char)style;
        d[2] = (unsigned char)(style >> 8);           /* la couleur de la page (S26) */
        ecrire2(d + 3, lien);
        ecrire2(d + 5, (unsigned)k);
        d[7] = (unsigned char)(style >> 16);          /* RF11 : le line-height de Chrome */
        d[8] = (unsigned char)MEP_POLICE_DE(style);      /* RF85 */
        for (i = 0; i < k; i++) d[9 + i] = (unsigned char)texte[i];
        t->dernier = t->n;
        t->n += 9 + (unsigned long)k;
        texte += k;
        n -= k;
    }
    if (n > 0 && !t->actif) mep_texte(t->page, texte, n, style, lien);
}

void tableau_bloc(struct Tableau *t, int lignes_avant, int marge)
{
    int k;
    if (!t->actif) {
        mep_bloc(t->page, lignes_avant, marge);
        return;
    }
    if (!t->en_case) return;
    if (!place(t, 4)) {
        mep_bloc(t->page, lignes_avant, marge);
        return;
    }
    unsigned char *d = t->tampon + t->n;
    d[0] = CMD_BLOC;
    k = t->page->pixels ? 255 : 9;                       /* RF90 : des pixels */
    d[1] = (unsigned char)(lignes_avant < 0 ? 0 : lignes_avant > k ? k : lignes_avant);
    ecrire2(d + 2, (unsigned)(marge - t->base) & 0xFFFFu);
    t->n += 4;
    t->dernier = TABLEAU_AUCUN;
}

static void commande_seule(struct Tableau *t, unsigned char c)
{
    if (!t->actif) {
        if (c == CMD_SAUT) mep_saut(t->page);
        else mep_regle(t->page);
        return;
    }
    if (!t->en_case) return;
    if (!place(t, 1)) {
        commande_seule(t, c);
        return;
    }
    t->tampon[t->n++] = c;
    t->dernier = TABLEAU_AUCUN;
}

void tableau_image(struct Tableau *t, unsigned numero, unsigned lien, int largeur, int lignes)
{
    if (t->actif && !t->en_case) tableau_case(t, 1, 0, 0, 0, 0);   /* une image hors case en ouvre une, comme du texte */
    if (!t->actif || !place(t, 8)) {
        mep_image(t->page, numero, lien, largeur, lignes);
        return;
    }
    unsigned char *d = t->tampon + t->n;
    d[0] = CMD_IMAGE;
    ecrire2(d + 1, numero);
    ecrire2(d + 3, lien);
    ecrire2(d + 5, (unsigned)(largeur < 0 ? 0 : largeur));
    d[7] = (unsigned char)(lignes < 1 ? 1 : lignes > 255 ? 255 : lignes);
    t->n += 8;
    t->dernier = TABLEAU_AUCUN;
}

void tableau_saut(struct Tableau *t) { commande_seule(t, CMD_SAUT); }
void tableau_regle(struct Tableau *t) { commande_seule(t, CMD_REGLE); }

/* Le tableau finit avant elles : jusqu'au bas de leur contenu, ou de la dernière rangée. */
static void travees_finir(struct Tableau *t)
{
    long bas;
    int k;
    if (!t->nb_travees) return;
    bas = mep_ordonnee(t->page) - t->ecart_rangs;
    for (k = 0; k < t->nb_travees; k++) if (t->travees[k].y + t->travees[k].haut > bas) bas = t->travees[k].y + t->travees[k].haut;
    for (k = 0; k < t->nb_travees; k++) {
        struct LigneCasePx *l;
        for (l = travee_poser(t, &t->travees[k], bas); l; l = l->suivante) mep_poser_ligne(t->page, l->y, l->h, l->type, l->morceaux, l->nb);
    }
    t->nb_travees = 0;
    if (bas + t->ecart_rangs > t->page->y) mep_descendre(t->page, bas + t->ecart_rangs - t->page->y);
}

void tableau_fin(struct Tableau *t)
{
    if (!t->actif) return;
    if (t->en_rangee) {
        t->en_rangee = t->en_case = 0;
        t->rangees++;
    }
    if (t->n) vider(t);
    travees_finir(t);
    if (t->fixe) retenir(t, t->mini_ech, t->maxi_ech, t->voulu_ech, t->nb_ech);   /* S56 */
    t->actif = 0;
    t->n = t->debut = 0;
    t->dernier = TABLEAU_AUCUN;
}
