/* mise_en_page.c : du texte stylé aux lignes à dessiner (mise_en_page.h).
 *
 * Les caractères s'accumulent en mots ; un mot est placé sur la ligne en cours s'il y tient, sinon il ouvre une
 * nouvelle ligne. Un mot plus large que la ligne est coupé où il déborde. Les morceaux d'une ligne regroupent les
 * caractères consécutifs de même style et de même lien. */
#include "mise_en_page.h"
#include "symboles.h"

/* RF57 : une ligne vient d'être posée : les lignes vides qui suivront sont au fond en cours, tant qu'aucun fond moins
   profond ne vient. */
static void fond_pose(struct MiseEnPage *m)
{
    m->vides.fond = m->fond;
    m->vides.x = m->fond_x;
    m->vides.d = m->fond_d;
    m->vides.niveau = m->fond_niveau;
    m->vides.bord = m->fond_bord;
}

static void initialiser(struct MiseEnPage *m, const struct Gabarit *g, struct Reserve *reserve)
{
    m->g = g;
    m->reserve = reserve;
    m->nb_lignes = 0;
    m->y = 0;
    m->espace_avant = 0;
    m->marge = 0;
    m->pleine = 0;
    m->n_texte = 0;
    m->nb_morceaux = 0;
    m->x = 0;
    m->marge_ligne = 0;
    m->cote = m->cote_x = 0;
    m->n_mot = 0;
    m->nb_segments = 0;
    m->largeur_mot = 0;
    m->reste = 0;
    m->espace = 0;
    m->gauche = 0;
    m->droite = g->largeur;
    m->sortie = 0;
    m->en_zone = 0;
    m->ctx_sortie = 0;
    m->nb_bande = 0;
    m->bande_x = 0;
    m->trop_large = 0;
    m->hauteur_image = 0;
    m->largeur_image = 0;
    m->ctx_image = 0;
    m->alignement = 0;
    m->finies = 0;                                   /* RF20 */
    m->couper = 0;
    m->pousse_x = m->pousse_fin = -1;
    m->nb_flottants = 0;                             /* RF32 */
    m->apres_bouton = 0;                             /* RF46 */
    m->flot_ligne = m->apres_image = ~0UL;           /* RF58 */
    m->flot_fin = 0;
    m->en_flottants = 0;
    m->elastique = 0;                                /* RF59 */
    m->champ_ligne = ~0UL;
    m->fond = m->fond_x = m->fond_d = m->fond_bord = 0;
    m->fond_niveau = -1;
    fond_pose(m);
    m->fond_page = 0;
    m->posees = 0;
    m->mise_de_cote = 0;
    m->limite = 0;
    m->nb_mises = 0;
    m->mises_y = 0;
    m->bande_cote = m->bande_colonne = m->bande_suite = 0;
    m->nb_colonne = m->colonne_suivante = 0;
    m->colonne_rang = 0;
    m->nb_droite = m->droite_suivante = m->droite_x = 0;
    m->droite_y = m->droite_rang = 0;
    m->colonne_y = 0;
    m->haut_de_case = 0;
    m->colonne_px = m->droite_px = 0;                /* RF38 */
    m->colonne_fin = m->droite_fin = 0;
    m->pixels = 0;                                   /* RF90 */
    m->sortie_px = 0;
    m->flot[0] = m->flot[1] = 0;
    m->nb_flot[0] = m->nb_flot[1] = m->suite_flot[0] = m->suite_flot[1] = 0;
    m->bas_flot[0] = m->bas_flot[1] = 0;
    m->flot_absolu = 0;
    m->bandes = m->derniere_bande = m->bande_attente = 0;
    m->haut_texte = g->hauteur_ligne;
    m->haut_max = 0;
    m->dernier_y = -1;
    m->ouvertes = m->inserees = 0;
    m->etend_g = 32767;
    m->etend_d = -1;
    m->coupures = 0;
}

void gabarit_symboles(struct Gabarit *g)
{
    int s, c;
    for (s = 0; s < MEP_TABLES; s++)
        for (c = SYMBOLE_PREMIER; c <= SYMBOLE_DERNIER; c++) g->chasse[s][c] = g->chasse[s]['0'];
}

void mep_ouvrir(struct MiseEnPage *m, const struct Gabarit *g, struct Reserve *reserve)
{
    unsigned long i;
    initialiser(m, g, reserve);
    m->pixels = g->lisse != 0 || g->au_pixel;        /* RF90, S200 */
    for (i = 0; i < MEP_PAQUETS; i++) m->paquets[i] = 0;
}

void mep_hauteurs_images(struct MiseEnPage *m, int (*hauteur)(void *ctx, unsigned numero),
                         int (*largeur)(void *ctx, unsigned numero), void *ctx)
{
    m->hauteur_image = hauteur;
    m->largeur_image = largeur;
    m->ctx_image = ctx;
}

void mep_aligner(struct MiseEnPage *m, int alignement)
{
    m->alignement = alignement;
}

void mep_largeur(struct MiseEnPage *m, int droite)
{
    m->droite = droite;
}

static inline int chasse(const struct MiseEnPage *m, unsigned char c, int style);

/* Le bord droit des morceaux, images comprises (leur largeur vient de la page), sans les bandes de fond. */
static int bord_droit_images(const struct MiseEnPage *m, const struct Morceau *morceaux, int nb)
{
    int i, droit = 0;
    for (i = 0; i < nb; i++) {
        const struct Morceau *d = &morceaux[i];
        int x = d->x;
        if (d->style & STYLE_FOND) continue;
        if (d->style & STYLE_IMAGE) x += m->largeur_image ? m->largeur_image(m->ctx_image, d->n) : 0;
        else x += mep_largeur_morceau(m->g, d);
        if (x > droit) droit = x;
    }
    return droit;
}

/* Le décalage qui pose au centre ou à droite de sa zone (de sa marge à m->droite) une ligne de la page dont le bord
   droit est droit (S52) : la moitié ou toute la place libre à droite. Pas dans une case mise en page à part (sortie),
   ni pendant une mise de côté (la largeur de la colonne n'est pas encore connue, S28). */
static int droite_utile(const struct MiseEnPage *m);

static int decalage(const struct MiseEnPage *m, int droit)
{
    int libre = droite_utile(m) - droit;
    if ((m->alignement != MEP_CENTRE && m->alignement != MEP_DROITE) || (m->sortie && !m->en_zone) || m->mise_de_cote ||
        libre <= 0)
        return 0;
    return m->alignement == MEP_CENTRE ? libre / 2 : libre;
}

void mep_ouvrir_zone(struct MiseEnPage *m, const struct Gabarit *g, int gauche, int droite,
                     void (*sortie)(void *ctx, int vides, const struct Morceau *morceaux, int nb), void *ctx)
{
    initialiser(m, g, 0);
    m->gauche = m->marge = gauche;
    m->droite = droite;
    m->sortie = sortie;
    m->ctx_sortie = ctx;
}

/* RF85 : l'avance du caractère c, en 64es de pixel ; avant : celui d'avant dans le même mot, pour le crénage (0 sans). */
static inline long chasse64(const struct Gabarit *g, unsigned char avant, unsigned char c, int style)
{
    if (c == 0xA0) c = ' ';
    if (g->lisse && MEP_POLICE_DE(style)) return lisse_avance_vite(g->lisse, MEP_POLICE_DE(style), style, avant, c);
    return (long)g->chasse[MEP_TABLE_T(style, MEP_TAILLE_DE(style))][c] * 64;
}

static inline int chasse(const struct MiseEnPage *m, unsigned char c, int style)
{
    return (int)((chasse64(m->g, 0, c, style) + 32) >> 6);
}

const unsigned char *mep_chasses(const struct Gabarit *g, int style)
{
    return g->lisse && MEP_POLICE_DE(style) ? 0 : g->chasse[MEP_TABLE_T(style, MEP_TAILLE_DE(style))];
}

long mep_largeur64(const struct Gabarit *g, int style, const char *t, int n)
{
    const unsigned char *ch;
    long w = 0;
    int i;
    if (g->lisse && MEP_POLICE_DE(style)) return lisse_largeur(g->lisse, MEP_POLICE_DE(style), style, 0, t, n);
    ch = g->chasse[MEP_TABLE_T(style, MEP_TAILLE_DE(style))];
    for (i = 0; i < n; i++) w += ch[(unsigned char)t[i] == 0xA0 ? ' ' : (unsigned char)t[i]];
    return w << 6;
}

int mep_largeur_morceau(const struct Gabarit *g, const struct Morceau *d)
{
    return (int)((mep_largeur64(g, MORCEAU_STYLE(d), d->texte, d->n) + 32) >> 6);
}

int mep_hauteur_lisse(const struct Gabarit *g, const struct Morceau *d, int nb, int *base)
{
    int i, haut = 0, bas = 0, vu = 0;
    for (i = 0; i < nb; i++) {
        const struct LisseSorte *s;
        int l, a;
        if ((d[i].style & (STYLE_FOND | STYLE_IMAGE)) || !d[i].police || !g->lisse) continue;
        s = &g->lisse->sortes[d[i].police];
        l = d[i].interligne ? d[i].interligne : s->normale;
        a = l - s->montee - s->descente;
        a = s->montee + (a >= 0 ? a / 2 : -((1 - a) / 2));   /* la moitié du blanc, vers le haut */
        if (!vu || a > haut) haut = a;
        if (!vu || l - a > bas) bas = l - a;
        vu = 1;
    }
    *base = haut;
    return vu && haut + bas > 0 ? haut + bas : vu;
}

/* La place de la prochaine lettre sur la ligne, en 64es de pixel (RF85), et l'avance jusqu'à la suivante. */
#define PLACE64(m) ((long)(m)->x * 64 + (m)->reste)
static inline void avancer(struct MiseEnPage *m, long w)
{
    long x = PLACE64(m) + w;
    m->x = (int)(x >> 6);
    m->reste = (int)(x & 63);
}

/* La place de la ligne numéro nb_lignes dans l'index, à l'ordonnée courante. */
static struct Ligne *place_ligne(struct MiseEnPage *m)
{
    unsigned long p = m->nb_lignes / MEP_PAQUET;
    if (p >= MEP_PAQUETS) {
        m->pleine = 1;
        return 0;
    }
    if (!m->paquets[p]) {
        m->paquets[p] = (struct Ligne *)reserve_prendre(m->reserve, MEP_PAQUET * sizeof(struct Ligne));
        if (!m->paquets[p]) {
            m->pleine = 1;
            return 0;
        }
    }
    struct Ligne *l = &m->paquets[p][m->nb_lignes % MEP_PAQUET];
    l->y = m->y;
    l->nb = 0;
    l->type = LIGNE_TEXTE;
    l->reserve_ = 0;
    l->morceaux = 0;
    return l;
}

static void bande_de_fond(const struct MiseEnPage *m, struct Morceau *d)
{
    int droite = m->fond_d > m->fond_x ? m->fond_d : m->droite;   /* RF57 : la boîte, pas la zone d'un enfant étroit */
    d->x = (short)m->fond_x;
    d->n = (unsigned short)(droite > m->fond_x ? droite - m->fond_x : 0);
    d->style = STYLE_FOND;
    d->police = 0;
    d->reserve_ = (unsigned char)m->fond;
    d->interligne = 0;
    d->lien = (unsigned short)m->fond_bord;              /* RF57 : 1, jusqu'aux bords de la vue */
    d->texte = 0;
}

/* Un rang de hauteur h vient d'être posé ; c, cd : la ligne qu'y portaient la colonne et le flottant à droite. Leurs
   rangs avancent (S44) ; RF38 : un flottant qui est une image finit quand les rangs posés à côté de lui depuis son
   premier couvrent sa hauteur. */
static void rang_pose(struct MiseEnPage *m, long h, const struct Ligne *c, const struct Ligne *cd)
{
    if (m->nb_colonne || c) {
        if (m->colonne_fin && m->colonne_rang >= 0) m->colonne_px += h;
        m->colonne_rang++;
        if (m->colonne_fin && m->colonne_px >= m->colonne_fin) {
            m->nb_colonne = 0;
            m->cote = 0;
            m->colonne_fin = 0;
        }
    }
    if (m->nb_droite || cd) {
        if (m->droite_fin && m->droite_rang >= 0) m->droite_px += h;
        m->droite_rang++;
        if (m->droite_fin && m->droite_px >= m->droite_fin) {
            m->nb_droite = 0;
            m->droite_fin = 0;
        }
    }
}

/* Le fond en cours prolonge-t-il celui de la dernière ligne ? */
static int fond_continu(const struct MiseEnPage *m)
{
    return m->fond && !m->sortie && m->posees && m->fond_niveau == m->vides.niveau && m->fond_x == m->vides.x;
}

/* RF57 : échange le fond en cours et celui des lignes vides, le temps de les poser ; un second appel les remet. */
static void fond_echanger(struct MiseEnPage *m)
{
    struct FondVides v = m->vides;
    fond_pose(m);
    m->fond = v.fond;
    m->fond_x = v.x;
    m->fond_d = v.d;
    m->fond_niveau = v.niveau;
    m->fond_bord = v.bord;
}

/* La ligne de la colonne (S28) au rang de l'ordonnée courante, ou NULL (pas de colonne, ou un vide de la colonne à
   ce rang) ; prendre : elle est consommée. La colonne finit quand sa dernière ligne est passée. */
static const struct Ligne *ligne_de_colonne(struct MiseEnPage *m, int prendre)
{
    long hl = m->g->hauteur_ligne, rang;
    if (!m->nb_colonne) return 0;
    rang = m->colonne_rang;                              /* les rangs posés, pas l'ordonnée (S44) */
    while (m->colonne_suivante < m->nb_colonne && (m->colonne[m->colonne_suivante].y - m->colonne_y) / hl < rang)
        m->colonne_suivante++;
    if (m->colonne_suivante >= m->nb_colonne) {
        m->nb_colonne = 0;
        m->cote = 0;
        return 0;
    }
    const struct Ligne *l = &m->colonne[m->colonne_suivante];
    if ((l->y - m->colonne_y) / hl != rang) return 0;
    if (prendre) m->colonne_suivante++;
    return l;
}

/* RF4 : la ligne du flottant à droite au rang de la ligne en cours, ou 0 ; prendre : elle est posée. */
static const struct Ligne *ligne_de_droite(struct MiseEnPage *m, int prendre)
{
    long hl = m->g->hauteur_ligne;
    const struct Ligne *l;
    if (!m->nb_droite) return 0;
    while (m->droite_suivante < m->nb_droite && (m->droite_l[m->droite_suivante].y - m->droite_y) / hl < m->droite_rang)
        m->droite_suivante++;
    if (m->droite_suivante >= m->nb_droite) {
        m->nb_droite = 0;
        return 0;
    }
    l = &m->droite_l[m->droite_suivante];
    if ((l->y - m->droite_y) / hl != m->droite_rang) return 0;
    if (prendre) m->droite_suivante++;
    return l;
}

/* RF4 : un flottant (mep_flottant) a-t-il encore une ligne au rang de la ligne en cours ? Ses limites : le bord droit
   et la marge des lignes à côté de lui. */
static int flottant_actif(const struct MiseEnPage *m)
{
    if (m->pixels) return m->cote == 1 && m->bas_flot[0] > m->y + m->espace_avant;   /* RF90 */
    if (!m->cote || !m->nb_colonne) return 0;
    return (m->colonne[m->nb_colonne - 1].y - m->colonne_y) / m->g->hauteur_ligne >= m->colonne_rang;
}

static int flottant_droite_actif(const struct MiseEnPage *m)
{
    if (m->pixels) return m->bas_flot[1] > m->y + m->espace_avant;
    if (!m->nb_droite) return 0;
    return (m->droite_l[m->nb_droite - 1].y - m->droite_y) / m->g->hauteur_ligne >= m->droite_rang;
}

static int droite_utile(const struct MiseEnPage *m)
{
    return m->droite_x < m->droite && flottant_droite_actif(m) ? m->droite_x : m->droite;
}

static int marge_utile(const struct MiseEnPage *m)
{
    return m->cote == 1 && m->cote_x > m->marge && flottant_actif(m) ? m->cote_x : m->marge;
}

static int bord_droit_images(const struct MiseEnPage *m, const struct Morceau *morceaux, int nb);

/* Pose les lignes mises de côté, telles quelles et dans l'ordre, et arrête la mise de côté (S28). Une ligne d'une
   case centrée ou à droite prend alors son alignement (S52 : pendant la mise de côté, la largeur de la colonne
   n'était pas connue) ; sa bande de fond ne bouge pas. */
static void poser_mises(struct MiseEnPage *m)
{
    int i, k;
    m->mise_de_cote = 0;
    for (i = 0; i < m->nb_mises && !m->pleine; i++) {
        struct Ligne *l = place_ligne(m);
        if (!l) return;
        *l = m->mises[i];
        m->nb_lignes++;
        if (m->mises_alignement[i] == MEP_CENTRE || m->mises_alignement[i] == MEP_DROITE) {
            int libre = m->droite - bord_droit_images(m, l->morceaux, l->nb);
            if (m->mises_alignement[i] == MEP_CENTRE) libre /= 2;
            if (libre > 0)
                for (k = 0; k < l->nb; k++)
                    if (!(l->morceaux[k].style & STYLE_FOND)) l->morceaux[k].x = (short)(l->morceaux[k].x + libre);
        }
    }
    m->nb_mises = 0;
}

/* Le bord droit du texte des morceaux (S28 : une mise de côté qui le dépasse s'arrête ; les images ne sont pas
   comptées ici). */
static int bord_droit(const struct MiseEnPage *m, const struct Morceau *morceaux, int nb)
{
    int i, droit = 0;
    for (i = 0; i < nb; i++) {
        const struct Morceau *d = &morceaux[i];
        int x = d->x;
        if (d->style & (STYLE_IMAGE | STYLE_FOND)) continue;
        x += mep_largeur_morceau(m->g, d);
        if (x > droit) droit = x;
    }
    return droit;
}

int mep_bord_images(const struct MiseEnPage *m, const struct Morceau *morceaux, int nb)
{
    return bord_droit_images(m, morceaux, nb);
}

int mep_bord_droit(const struct MiseEnPage *m, const struct Morceau *morceaux, int nb)
{
    return bord_droit(m, morceaux, nb);
}

static struct Ligne *ranger(struct MiseEnPage *m, int type, const struct Morceau *morceaux, int nb, int bande);
static void placer_mot(struct MiseEnPage *m);
static void vider_bande(struct MiseEnPage *m);
static void finir_ligne(struct MiseEnPage *m);
static void fond_pose(struct MiseEnPage *m);

/* La hauteur de la plus grande taille que porte une ligne de ces nb morceaux (S42, S44). Une ligne faite seulement de
   tranches d'images (ni texte ni espace) prend celle de sa plus haute tranche (S46) : la tranche k d'une image de H
   pixels en a min(hl, H - k × hl). RF37 : sortie de ranger(), pour les rangées. */
static int sans_accent(const struct Morceau *d)
{
    int k;
    for (k = 0; k < d->n; k++)
        if ((unsigned char)d->texte[k] >= 0xC0) return 0;
    return 1;
}

static int hauteur_de(const struct MiseEnPage *m, const struct Morceau *d, int nb)
{
    int i, haut = 0, texte = 0, tranche = 0, hl = m->g->hauteur_ligne, h, boite = 0, cale = 0, lisse = 0, entiere = 0;
    for (i = 0; i < nb; i++) {
        if (d[i].style & STYLE_FOND) {                   /* RF50 : une boîte de couleur plus haute que la ligne */
            if (d[i].police & FOND_TRAIT && !(d[i].police & FOND_BOITE)) continue;   /* RF87 : dessous, sans place */
            if (!d[i].n) cale = d[i].interligne;         /* RF51 : une cale, la hauteur d'un filet */
            else if (d[i].interligne > boite && !(d[i].interligne & 0x80)) boite = d[i].interligne;   /* RF60 */
            continue;
        }
        if (d[i].style & STYLE_IMAGE) {
            int r = m->hauteur_image ? m->hauteur_image(m->ctx_image, d[i].n) - d[i].reserve_ * hl : hl;
            if (r > tranche) tranche = r > hl && !d[i].interligne ? hl : r;   /* RF90 : une image entière */
            entiere |= d[i].interligne;
            continue;
        }
        texte = 1;
        if (d[i].police && m->g->lisse) {                /* RF85 : ensemble, plus bas */
            lisse = 1;
            continue;
        }
        {                                                /* la hauteur de sa taille (RF7 : la petite est plus basse) */
            int t = MORCEAU_TAILLE(&d[i]), propre = t || (m->g->interligne_css && !(d[i].style & STYLE_PRE));
            int hh = propre && m->g->ligne_taille[t] > 0 ? m->g->ligne_taille[t] : hl;   /* RF12 : le normal aussi */
            if (m->g->interligne_css && d[i].interligne > hh) hh = d[i].interligne;   /* RF11 : celui de Chrome */
            else if (m->g->interligne_css && d[i].interligne && d[i].interligne < hh && sans_accent(&d[i])) {   /* RF63 */
                int min = hh - MEP_HAUT_LIBRE(hh);
                hh = d[i].interligne > min ? d[i].interligne : min;
            }
            if (hh > haut) haut = hh;
        }
    }
    if (lisse) {
        int base, hh = mep_hauteur_lisse(m->g, d, nb, &base);
        if (hh > haut) haut = hh > 255 ? 255 : hh;
        if (tranche > haut) haut = tranche;
    }
    if (entiere && tranche > haut && haut) haut = tranche;   /* S200 : une image dans le texte, plus haute que lui */
    h = texte && haut ? haut : hl;
    if (!texte && tranche > 0 && (tranche < hl || entiere)) h = tranche;
    if (boite > h) h = boite;                            /* RF50 (un trait, 7 pixels au plus, n'y change rien) */
    if (cale && !texte && !tranche) h = cale > boite ? cale : boite;   /* RF51 : la ligne d'un filet */
    else if (cale > h) h = cale;                         /* RF59 : celle d'un champ haut */
    return h;
}

int mep_hauteur_ligne(const struct MiseEnPage *m, const struct Morceau *d, int nb)
{
    return hauteur_de(m, d, nb);
}

#define MEP_ENVOI 256                                /* RF25 : morceaux d'une ligne envoyée avec ses flottants */

/* RF25 : envoie (sortie) vides lignes vides puis la ligne de nb morceaux. Une zone qui a des flottants (une vignette
   dans la colonne du contenu de hackaday.com) met dans chaque ligne, vide ou non, celle de ses flottants à son rang,
   comme ranger() pour la page ; sans flottant, rien ne change. Une ligne trop longue pour MEP_ENVOI part sans eux. */
static void envoyer(struct MiseEnPage *m, int vides, const struct Morceau *morceaux, int nb)
{
    static struct Morceau envoi[MEP_ENVOI];
    const struct Ligne *c, *cd;
    int k, i, n, nc, nd;
    if (!m->nb_colonne && !m->nb_droite) {
        m->sortie(m->ctx_sortie, vides, morceaux, nb);
        return;
    }
    for (k = 0; k <= vides; k++) {
        int t = k < vides ? 0 : nb;                  /* les vides d'abord, une à une */
        c = ligne_de_colonne(m, 1);
        cd = ligne_de_droite(m, 1);
        nc = c ? c->nb : 0;
        nd = cd ? cd->nb : 0;
        if (nc + nd == 0 || nc + t + nd > MEP_ENVOI) {
            m->sortie(m->ctx_sortie, 0, t ? morceaux : 0, t);
            rang_pose(m, t ? hauteur_de(m, morceaux, t) : m->g->hauteur_ligne, c, cd);
        } else {
            n = 0;
            for (i = 0; i < nc; i++) envoi[n++] = c->morceaux[i];
            for (i = 0; i < t; i++) envoi[n++] = morceaux[i];
            for (i = 0; i < nd; i++) envoi[n++] = cd->morceaux[i];
            m->sortie(m->ctx_sortie, 0, envoi, n);
            rang_pose(m, hauteur_de(m, envoi, n), c, cd);   /* RF38 */
        }
    }
}

/* ---- RF90 : au pixel ---- */
void mep_suspendre(struct MiseEnPage *m, int px)
{
    placer_mot(m);
    if (!m->nb_morceaux && !m->nb_bande && px < m->marge) m->x = -px;
}

void mep_sans_blanc(struct MiseEnPage *m)
{
    placer_mot(m);
    m->espace = 0;
}

void mep_marquer(struct MiseEnPage *m, struct Marque *q)
{
    placer_mot(m);
    if (m->espace && m->nb_morceaux) avancer(m, chasse64(m->g, 0, ' ', m->espace_style));
    m->espace = 0;
    m->couper = 1;
    q->m = m;
    q->ligne = m->finies;
    q->x = (short)m->x;
    q->i = (short)m->nb_morceaux;
}

static struct Morceau *morceau_de_fond(struct MiseEnPage *m, int x, int n, int couleur, int police, int lien)
{
    struct Morceau *d = &m->morceaux[m->nb_morceaux++];
    d->x = (short)x;
    d->n = (unsigned short)n;
    d->style = STYLE_FOND;
    d->reserve_ = (unsigned char)couleur;
    d->interligne = 0;
    d->police = (unsigned char)police;
    d->lien = (unsigned short)lien;
    d->texte = 0;
    return d;
}

void mep_bouton(struct MiseEnPage *m, const struct Marque *q, int couleur, int gauche, int droite, int hauteur, int rayon, int coins)
{
    int x0, x1, i, vide = 1;
    placer_mot(m);
    if (m->pleine || m->nb_morceaux + 2 >= MEP_MORCEAUX) return;
    x0 = q->x;
    i = q->i;
    if (q->ligne != m->finies) {                         /* il a passé à la ligne : sa marge gauche l'y suit */
        x0 = i = 0;
        for (x1 = 0; x1 < m->nb_morceaux; x1++) m->morceaux[x1].x = (short)(m->morceaux[x1].x + gauche);
        m->x += gauche;
    }
    for (; i < m->nb_morceaux && vide; i++) vide = (m->morceaux[i].style & STYLE_FOND) != 0;
    if (vide) {
        if (q->ligne == m->finies) m->x = q->x, m->reste = 0;
        return;
    }
    x1 = m->x + (m->reste > 0) + droite;
    morceau_de_fond(m, x0, x1 - x0, couleur, FOND_BOITE | (rayon > 31 ? 31 : rayon) | coins << 5, hauteur);
    if (hauteur) morceau_de_fond(m, x0, 0, 0, 0, 0)->interligne = (unsigned char)(hauteur > 255 ? 255 : hauteur);   /* une cale */
    m->x = x1;
    m->reste = 0;
    m->couper = 1;
    m->apres_bouton = 1;
}

void mep_largeur_min(struct MiseEnPage *m, const struct Marque *q, int largeur, int centre)
{
    int i, libre;
    placer_mot(m);
    if (m->pleine || q->ligne != m->finies) return;
    libre = q->x + largeur - m->x;
    if (libre <= 0 || q->x + largeur > droite_utile(m) - marge_utile(m)) return;
    for (i = q->i; centre && i < m->nb_morceaux; i++) m->morceaux[i].x = (short)(m->morceaux[i].x + libre / 2);
    m->x += libre;
    m->couper = 1;
}

void mep_filet(struct MiseEnPage *m, int couleur, int largeur, int hauteur)
{
    struct Marque q;
    mep_marquer(m, &q);
    if (m->pleine || !m->nb_morceaux || m->nb_morceaux >= MEP_MORCEAUX) return;
    morceau_de_fond(m, q.x, largeur, couleur, FOND_BOITE, hauteur);
    m->x += largeur;
}

void mep_haut_ligne(struct MiseEnPage *m, int hauteur)
{
    placer_mot(m);
    if (m->pleine || !m->nb_morceaux || m->nb_morceaux >= MEP_MORCEAUX || hauteur < 1) return;
    morceau_de_fond(m, m->x, 0, 0, 0, 0)->interligne = (unsigned char)(hauteur > 255 ? 255 : hauteur);
    m->couper = 1;
}

void mep_trait_sous(struct MiseEnPage *m, const struct Marque *q, int couleur, int x, int largeur, int h, int dy)
{
    int fin;
    placer_mot(m);
    fin = m->x + (m->reste > 0);
    if (m->pleine || q->ligne != m->finies || m->nb_morceaux >= MEP_MORCEAUX || fin <= q->x || h < 1 || dy < -1000 || dy > 1000) return;
    morceau_de_fond(m, q->x + x, largeur ? largeur : fin - q->x - x, couleur, FOND_TRAIT | (h > 31 ? 31 : h), dy + 1024);
    m->couper = 1;
}


/* Une ligne finie, dans la page ou vers la colonne d'une rangée. */
static struct Ligne *emettre(struct MiseEnPage *m, long y, int h, int type, struct Morceau *d, int nb)
{
    static struct Ligne ailleurs;
    struct Ligne *l;
    if (m->sortie_px) {
        m->sortie_px(m->ctx_sortie, y, h, type, d, nb);
        m->nb_lignes++;
        return &ailleurs;
    }
    l = place_ligne(m);
    if (!l) return 0;
    m->nb_lignes++;
    l->y = y;
    l->type = (unsigned char)type;
    l->nb = (unsigned short)nb;
    l->hauteur = (unsigned short)h;
    l->morceaux = d;
    if (h > m->haut_max) m->haut_max = h;
    {                                                    /* une ligne plus haut que la dernière (mep_joindre_dessus) : à son rang */
        unsigned long i = m->nb_lignes - 1;
        while (i > 0) {
            struct Ligne *a = &m->paquets[(i - 1) / MEP_PAQUET][(i - 1) % MEP_PAQUET], q;
            if (a->y <= l->y) break;
            q = *a;
            *a = *l;
            *l = q;
            l = a;
            i--;
        }
        if (i + 1 < m->nb_lignes) m->inserees++;
    }
    return l;
}

/* Les lignes des flottants jusqu'à l'ordonnée y, avant une ligne qui y commence. */
#define flottants_poser(m, y) do { if ((m)->suite_flot[0] < (m)->nb_flot[0] || (m)->suite_flot[1] < (m)->nb_flot[1]) flottants_poser_vrai(m, y); } while (0)   /* presque jamais : pas un appel */
static void flottants_poser_vrai(struct MiseEnPage *m, long y)
{
    for (;;) {
        int c = -1, k;
        const struct Ligne *l;
        for (k = 0; k < 2; k++)
            if (m->suite_flot[k] < m->nb_flot[k] && m->flot[k][m->suite_flot[k]].y <= y &&
                (c < 0 || m->flot[k][m->suite_flot[k]].y < m->flot[c][m->suite_flot[c]].y))
                c = k;
        if (c < 0 || m->pleine) return;
        l = &m->flot[c][m->suite_flot[c]++];
        emettre(m, l->y, l->hauteur, l->type, l->morceaux, l->nb);
    }
}

static inline void bandes_dater(struct MiseEnPage *m)
{
    for (; m->bande_attente; m->bande_attente = m->bande_attente->suivante)
        if (m->bande_attente->y < 0) m->bande_attente->y = m->y;
}

/* Les vides demandés : des pixels, portés par le fond d'un tableau s'il y en a un. */
static void vides_px(struct MiseEnPage *m)
{
    int k = m->espace_avant;
    m->espace_avant = 0;
    if (m->haut_de_case) {                              /* en haut de la case, à côté de la colonne (S28) */
        m->haut_de_case = 0;
        k = 0;
    }
    if (k > 0 && m->vides.fond && m->posees && m->reserve) {
        struct Morceau *b = (struct Morceau *)reserve_prendre(m->reserve, sizeof(struct Morceau));
        if (b) {
            fond_echanger(m);
            bande_de_fond(m, b);
            fond_echanger(m);
            if (m->mise_de_cote) poser_mises(m);
            flottants_poser(m, m->y);
            emettre(m, m->y, k, LIGNE_TEXTE, b, 1);
        }
    }
    if (k > 0) m->y += k;
    bandes_dater(m);
}

long mep_ordonnee(struct MiseEnPage *m)
{
    placer_mot(m);
    vider_bande(m);
    finir_ligne(m);
    m->espace = 0;
    vides_px(m);
    return m->y;
}

static struct Ligne *ranger_px(struct MiseEnPage *m, int type, const struct Morceau *morceaux, int nb, int bande)
{
    struct Morceau *d;
    struct Ligne *l;
    int f, i, h;
    vides_px(m);
    if (m->pleine) return 0;
    f = bande && m->fond ? 1 : 0;
    d = f + nb ? (struct Morceau *)reserve_prendre(m->reserve, (unsigned long)(f + nb) * sizeof(struct Morceau)) : 0;
    if (f + nb && !d) {
        m->pleine = 1;
        return 0;
    }
    if (f) bande_de_fond(m, d);
    for (i = 0; i < nb; i++) d[f + i] = morceaux[i];
    h = nb ? hauteur_de(m, d, f + nb) : m->haut_texte;
    if (nb && m->g->lisse && mep_hauteur_lisse(m->g, morceaux, nb, &i)) m->haut_texte = h;
    if (m->mise_de_cote && (m->nb_mises == MEP_COLONNE_CASE || bord_droit(m, morceaux, nb) > m->limite)) poser_mises(m);
    if (m->mise_de_cote) {
        m->mises_alignement[m->nb_mises] = (unsigned char)m->alignement;   /* S52 */
        l = &m->mises[m->nb_mises++];
        l->y = m->y;
        l->reserve_ = 0;
        l->type = (unsigned char)type;
        l->nb = (unsigned short)(f + nb);
        l->hauteur = (unsigned short)h;
        l->morceaux = d;
    } else {
        flottants_poser(m, m->y);
        l = emettre(m, m->y, h, type, d, f + nb);
        if (!l) return 0;
    }
    for (i = 0; i < nb && (morceaux[i].style & STYLE_FOND); i++) {}
    if (i < nb) m->dernier_y = m->y, m->dernier_h = h;   /* pas un filet : le trait sous un titre */
    m->posees++;
    m->y += h;
    fond_pose(m);
    return l;
}

void mep_poser_ligne(struct MiseEnPage *m, long y, int h, int type, struct Morceau *morceaux, int nb)
{
    if (m->pleine) return;
    if (m->mise_de_cote && (m->nb_mises == MEP_COLONNE_CASE || bord_droit(m, morceaux, nb) > m->limite)) poser_mises(m);
    if (m->mise_de_cote) {                               /* la rangée d'un tableau dans la colonne à gauche (S28) */
        struct Ligne *l = &m->mises[m->nb_mises];
        m->mises_alignement[m->nb_mises++] = 0;
        l->y = y;
        l->reserve_ = 0;
        l->type = (unsigned char)type;
        l->nb = (unsigned short)nb;
        l->hauteur = (unsigned short)h;
        l->morceaux = morceaux;
    } else {
        flottants_poser(m, y);
        emettre(m, y, h, type, morceaux, nb);
    }
    m->posees++;
}

void mep_poser_bandes(struct MiseEnPage *m, struct BandeFond *b, long y)
{
    struct BandeFond *f = b;
    if (!b) return;
    for (;; f = f->suivante) {
        f->y = f->y < 0 ? y : f->y + y;
        if (!f->suivante) break;
    }
    if (m->derniere_bande) m->derniere_bande->suivante = b;
    else m->bandes = b;
    m->derniere_bande = f;
}

void mep_decaler_depuis(struct MiseEnPage *m, unsigned long ligne0, const struct BandeFond *b0, long dy)
{
    struct BandeFond *b;
    unsigned long i;
    for (i = ligne0; !m->sortie_px && i < m->nb_lignes; i++) m->paquets[i / MEP_PAQUET][i % MEP_PAQUET].y += dy;
    for (b = b0 ? b0->suivante : m->bandes; b; b = b->suivante) if (b->y >= 0) b->y += dy;
    m->y += dy;
    m->dernier_y = -1;
}

int mep_inserer(struct MiseEnPage *m, const struct Ligne *lignes, int nb)
{
    unsigned long i = m->nb_lignes, k;
    int j;
    m->inserees += nb;
#define LIGNE(n) (m->paquets[(n) / MEP_PAQUET][(n) % MEP_PAQUET])
    for (j = 0; j < nb; j++) {
        if (!place_ligne(m)) return 0;
        m->nb_lignes++;
        if (lignes[j].hauteur > m->haut_max) m->haut_max = lignes[j].hauteur;
    }
    for (k = m->nb_lignes, j = nb; j > 0;) {             /* depuis la fin ; à ordonnée égale, après celles de la page */
        k--;
        if (i > 0 && LIGNE(i - 1).y > lignes[j - 1].y) i--, LIGNE(k) = LIGNE(i);
        else LIGNE(k) = lignes[--j];
    }
#undef LIGNE
    return 1;
}

int mep_occupe(const struct MiseEnPage *m, long y, long h, int g, int d)
{
    unsigned long i;
    int k;
    for (i = 0; i < m->nb_lignes; i++) {
        const struct Ligne *l = mep_ligne(m, i);
        if (l->y >= y + h) break;
        if (l->y + l->hauteur <= y) continue;
        for (k = 0; k < l->nb; k++) {
            const struct Morceau *q = &l->morceaux[k];
            if (!(q->style & STYLE_FOND) && q->x < d && mep_bord_images(m, q, 1) > g) return 1;
        }
    }
    return 0;
}

void mep_descendre(struct MiseEnPage *m, long h)
{
    m->y += h;
    m->dernier_y = -1;
    fond_pose(m);
}

struct BandeFond *mep_bande_ouvrir(struct MiseEnPage *m, int couleur, int x, int d, int bord, int rayon)
{
    struct BandeFond *b;
    placer_mot(m);
    vider_bande(m);
    finir_ligne(m);
    m->espace = 0;
    if (!m->reserve || !(b = (struct BandeFond *)reserve_prendre(m->reserve, sizeof(struct BandeFond)))) return 0;
    b->suivante = 0;
    b->y = -1;
    b->h = -1;                                           /* encore ouvert */
    b->x = (short)x;
    b->l = (short)(d > x ? d - x : 0);
    b->couleur = (unsigned char)couleur;
    b->bord = (unsigned char)bord;
    b->rayon = (unsigned char)rayon;
    b->cadre = b->trait = 0;
    if (m->derniere_bande) m->derniere_bande->suivante = b;
    else m->bandes = b;
    m->derniere_bande = b;
    if (!m->bande_attente) m->bande_attente = b;
    m->ouvertes++;
    return b;
}

void mep_bande_fermer(struct MiseEnPage *m, struct BandeFond *b)
{
    placer_mot(m);
    vider_bande(m);
    finir_ligne(m);
    m->espace = 0;
    m->ouvertes--;
    b->h = 0;
    if (b->y >= 0) b->h = m->y - b->y;                   /* la marge basse du dernier enfant en sort */
    else if (m->bande_attente == b) m->bande_attente = b->suivante;   /* un bloc vide */
}

void mep_bande_poser(struct MiseEnPage *m, int couleur, int x, int d, long y, long h)
{
    struct BandeFond *attente = m->bande_attente, *b = mep_bande_ouvrir(m, couleur, x, d, 0, 0);
    if (!b) return;
    b->y = y;
    b->h = h;
    m->bande_attente = attente;                          /* une bande datée n'attend pas */
    m->ouvertes--;
}

int mep_flottant_px(struct MiseEnPage *m, struct Ligne *lignes, int nb, int cote, int x, long h)
{
    int c = cote == 1 ? 0 : 1, i;
    long y;
    if (m->mise_de_cote || m->nb_mises || m->pleine || (c ? flottant_droite_actif(m) : flottant_actif(m))) return 0;
    placer_mot(m);
    vider_bande(m);
    finir_ligne(m);
    m->espace = 0;
    y = m->y + m->espace_avant;
    for (; m->bande_attente; m->bande_attente = m->bande_attente->suivante)   /* le fond du bloc qui commence par lui */
        if (m->bande_attente->y < 0) m->bande_attente->y = y;
    flottants_poser(m, y);
    if (m->suite_flot[c] < m->nb_flot[c]) return 0;
    for (i = 0; i < nb; i++) lignes[i].y += y;
    m->flot[c] = lignes;
    m->nb_flot[c] = nb;
    m->suite_flot[c] = 0;
    m->bas_flot[c] = y + h;
    if (c) m->droite_x = x;
    else {
        m->cote = 1;
        m->cote_x = x;
    }
    m->nb_flottants++;
    return 1;
}

/* Une ligne vide de hauteur normale, sans rien à ranger ; un rang de plus à côté de la colonne (S44). */
static void vide(struct MiseEnPage *m)
{
    if (m->pixels) {                                     /* RF90 */
        bandes_dater(m);
        m->y += m->haut_texte;
        return;
    }
    m->y += m->g->hauteur_ligne;
    rang_pose(m, m->g->hauteur_ligne, 0, 0);
}

/* Les lignes vides demandées avant la prochaine ligne (aucune en haut de la page). Une ligne vide porte la bande
   d'un fond continu (S26), et la ligne de la colonne de son rang (S28). */
static void sauter_vides(struct MiseEnPage *m)
{
    int k = m->espace_avant;
    if (m->pixels) {                                     /* RF90 */
        vides_px(m);
        return;
    }
    m->espace_avant = 0;
    if (m->haut_de_case) {                              /* en haut de la case, à côté de la colonne (S28) */
        m->haut_de_case = 0;
        return;
    }
    if (!m->posees || k <= 0) return;
    if (m->vides.fond) {                                 /* RF57 : dans un fond, elles en portent la bande */
        struct FondVides v = m->vides, c;
        fond_echanger(m);
        c = m->vides;                                    /* le fond en cours, à remettre */
        while (k-- > 0 && !m->pleine) ranger(m, LIGNE_TEXTE, 0, 0, 1);
        m->vides = c;
        fond_echanger(m);
        m->vides = v;
        return;
    }
    while (k-- > 0 && !m->pleine) {
        if (ligne_de_colonne(m, 0) || ligne_de_droite(m, 0)) ranger(m, LIGNE_TEXTE, 0, 0, 0);
        else vide(m);
    }
}

/* Range une ligne de la page de type donné : la ligne de la colonne de son rang (S28), la bande du fond en cours
   (S26, si bande), puis ses nb morceaux. Pendant une mise de côté, elle est mise de côté. */
static struct Ligne *ranger(struct MiseEnPage *m, int type, const struct Morceau *morceaux, int nb, int bande)
{
    int f, nc, nd, i;
    const struct Ligne *c, *cd;
    if (m->pixels) return ranger_px(m, type, morceaux, nb, bande);   /* RF90 */
    sauter_vides(m);
    if (m->pleine) return 0;
    c = ligne_de_colonne(m, 1);
    nc = c ? c->nb : 0;
    cd = ligne_de_droite(m, 1);                          /* RF4 : la ligne du flottant à droite */
    nd = cd ? cd->nb : 0;
    f = bande && m->fond ? 1 : 0;
    struct Morceau *d = nc + f + nb + nd ? (struct Morceau *)reserve_prendre(m->reserve,
                                          (unsigned long)(nc + f + nb + nd) * sizeof(struct Morceau)) : 0;
    if (nc + f + nb + nd && !d) {
        m->pleine = 1;
        return 0;
    }
    if (m->mise_de_cote && (m->nb_mises == MEP_COLONNE_CASE || bord_droit(m, morceaux, nb) > m->limite)) poser_mises(m);
    struct Ligne *l;
    if (m->mise_de_cote) {
        m->mises_alignement[m->nb_mises] = (unsigned char)m->alignement;   /* S52 */
        l = &m->mises[m->nb_mises++];
        l->y = m->y;
        l->reserve_ = 0;
    } else {
        l = place_ligne(m);
        if (!l) return 0;
        m->nb_lignes++;
    }
    for (i = 0; i < nc; i++) d[i] = c->morceaux[i];
    if (f) bande_de_fond(m, d + nc);
    for (i = 0; i < nb; i++) d[nc + f + i] = morceaux[i];
    for (i = 0; i < nd; i++) d[nc + f + nb + i] = cd->morceaux[i];
    l->type = (unsigned char)type;
    l->nb = (unsigned short)(nc + f + nb + nd);
    l->morceaux = d;
    l->hauteur = (unsigned short)hauteur_de(m, d, l->nb);   /* S42, S44, S46 (RF37 : hors de ranger) */
    m->posees++;
    m->y += l->hauteur;
    rang_pose(m, l->hauteur, c, cd);                     /* RF38 */
    fond_pose(m);
    return l;
}

/* RF57 : les lignes vides demandées par une zone qui envoie ses lignes : dans un fond, chacune part avec sa bande (rend
   0) ; sinon leur nombre. La ligne qui suit porte le fond en cours. */
static int vides_a_envoyer(struct MiseEnPage *m)
{
    int k = m->nb_lignes ? m->espace_avant : 0;
    m->espace_avant = 0;
    if (k > 0 && m->vides.fond) {
        struct Morceau b;
        fond_echanger(m);
        bande_de_fond(m, &b);
        fond_echanger(m);
        for (; k > 0; k--) {
            envoyer(m, 0, &b, 1);
            m->nb_lignes++;
        }
    }
    fond_pose(m);
    return k;
}

/* La bande d'images en attente devient ses lignes : la ligne k porte la tranche k de chaque image assez haute (S24).
   Elle n'est jamais en attente avec du texte sur la ligne en cours : poser du texte la vide d'abord. */
static void vider_bande(struct MiseEnPage *m)
{
    int n = m->nb_bande, hauteur = 0, i, k, droit = 0, d;
    m->nb_bande = 0;
    if (!n || m->pleine) return;
    m->apres_image = m->finies;                      /* RF58 */
    for (i = 0; i < n; i++) {
        if (m->bande[i].lignes > hauteur) hauteur = m->bande[i].lignes;
        if (m->bande[i].x + m->bande[i].largeur > droit) droit = m->bande[i].x + m->bande[i].largeur;
    }
    d = decalage(m, droit);                          /* toute la bande d'un même décalage (S52) */
    if (m->pixels) hauteur = 1;                      /* RF90 : une seule ligne, ses images entières */
    for (k = 0; k < hauteur && !m->pleine; k++) {
        struct Morceau t[MEP_BANDE + 1];
        int nb = 0, vides = 0;
        if (m->sortie) {
            vides = vides_a_envoyer(m);
            if (m->fond) bande_de_fond(m, &t[nb++]);     /* RF57 : l'image sur la bande de son fond */
        }
        for (i = 0; i < n; i++) {
            if (m->bande[i].lignes <= k) continue;
            struct Morceau *d0 = &t[nb++];
            d0->x = (short)(m->bande[i].x + d);
            d0->n = m->bande[i].numero;
            d0->style = STYLE_IMAGE;
            d0->police = 0;
            d0->reserve_ = (unsigned char)k;
            d0->interligne = (unsigned char)m->pixels;   /* RF90 : entière, dans une seule ligne */
            d0->lien = m->bande[i].lien;
            d0->texte = 0;
        }
        if (m->sortie) {
            envoyer(m, vides, t, nb);                /* RF25 */
            m->nb_lignes++;
            continue;
        }
        if (m->mise_de_cote)                        /* une image trop large pour une colonne (S28) */
            for (i = 0; i < n; i++)
                if (m->bande[i].x + m->bande[i].largeur > m->limite) poser_mises(m);
        struct Ligne *l = ranger(m, LIGNE_IMAGE, t, nb, 1);
        if (!l) return;
        if (!m->pixels) l->reserve_ = (unsigned char)k;
    }
}

/* Range la ligne en cours (si elle a du texte) et en commence une autre. */
/* RF20 : les morceaux de la ligne finie (en position définitive) depuis le repère vont au bord droit de la zone. */
static void pousser(struct MiseEnPage *m, int droite)
{
    int pousses = 0;
    int i, d, x = m->marge_ligne + m->pousse_x;
    if (m->pousse_fin >= 0) {                        /* RF30 : la plage seule au bord, la suite à sa place */
        int x1 = m->marge_ligne + m->pousse_fin, w = x1 - x;
        m->pousse_x = m->pousse_fin = -1;
        d = droite - x1;
        if (w <= 0 || d <= 0) return;
        for (i = 0; i < m->nb_morceaux; i++) {
            if ((m->morceaux[i].style & STYLE_FOND) && !(m->morceaux[i].police & (FOND_BOITE | FOND_TRAIT))) continue;
            if (m->morceaux[i].x >= x1) m->morceaux[i].x = (short)(m->morceaux[i].x - w);
            else if (m->morceaux[i].x >= x) m->morceaux[i].x = (short)(m->morceaux[i].x + d);
        }
        return;
    }
    m->pousse_x = -1;
    d = bord_droit_images(m, m->morceaux, m->nb_morceaux);
    if (m->pixels && m->marge_ligne + m->x + (m->reste > 0) > d) d = m->marge_ligne + m->x + (m->reste > 0);   /* RF90 */
    d = droite - d;
    if (d <= 0) return;
    for (i = 0; i < m->nb_morceaux; i++)
        if (m->morceaux[i].x >= x) {
            m->morceaux[i].x = (short)(m->morceaux[i].x + d);
            pousses++;
        }
    if (m->pixels && pousses) m->x += d;                 /* sinon un enfant vide : rien au bout de la ligne */
}

/* RF59 : à la fin de sa ligne, le champ à remplir prend la place libre ; ce qui le suit glisse d'autant. */
static void etirer(struct MiseEnPage *m)
{
    short *l = m->elastique;
    int i, fin = 0, textes = 0, libre;
    m->elastique = 0;
    if (m->elastique_ligne != m->finies || m->elastique_rang >= m->nb_morceaux) return;
    fin = m->morceaux[m->elastique_rang].x + *l;
    for (i = m->elastique_rang + 1; i < m->nb_morceaux; i++) {
        const struct Morceau *d = &m->morceaux[i];
        int k, x = d->x, plein = 0;
        if (d->style & STYLE_FOND) {
            if (!d->n) continue;
            x += d->n;
            plein = 1;
        } else if (d->style & STYLE_IMAGE) {
            return;
        } else {
            for (k = 0; k < d->n; k++) plein |= d->texte[k] != ' ';
            x += mep_largeur_morceau(m->g, d);
            textes += plein;
        }
        if (plein && x > fin) fin = x;
    }
    libre = droite_utile(m) - m->marge_ligne - fin;
    if (libre <= 0) return;
    if ((!m->elastique_plein || textes > 1) && libre > 72) libre = 72;   /* un autre texte que son bouton : pas tout */
    *l = (short)(*l + libre);
    for (i = m->elastique_rang + 1; i < m->nb_morceaux; i++) m->morceaux[i].x = (short)(m->morceaux[i].x + libre);
    m->x += libre;
}

static void finir_ligne(struct MiseEnPage *m)
{
    if (m->elastique) etirer(m);                     /* RF59 */
    if (m->nb_morceaux) m->en_flottants = m->flot_ligne == m->finies && m->flot_fin >= m->x;   /* RF58 */
    m->finies++;                                     /* RF20 */
    m->apres_bouton = 0;                             /* RF46 */
    if (!m->nb_morceaux || m->pleine) {               /* une ligne peut ne porter qu'une image (S45) */
        m->pousse_x = m->pousse_fin = -1;
        m->n_texte = 0;
        m->nb_morceaux = 0;
        m->x = 0;
        return;
    }
    if (m->sortie) {
        int i, vides = vides_a_envoyer(m);           /* RF57 */
        for (i = 0; i < m->nb_morceaux; i++) m->morceaux[i].x = (short)(m->morceaux[i].x + m->marge_ligne);
        if (m->pousse_x >= 0) pousser(m, m->droite);    /* RF20 */
        if (m->en_zone) {                                /* RF74 */
            int d = decalage(m, bord_droit_images(m, m->morceaux, m->nb_morceaux));
            if (d) for (i = 0; i < m->nb_morceaux; i++) m->morceaux[i].x = (short)(m->morceaux[i].x + d);
        }
        if (m->fond && m->nb_morceaux < MEP_MORCEAUX) {  /* RF14 : la bande de son fond, comme ranger la pose */
            for (i = m->nb_morceaux; i > 0; i--) m->morceaux[i] = m->morceaux[i - 1];
            bande_de_fond(m, &m->morceaux[0]);
            m->nb_morceaux++;
        }
        envoyer(m, vides, m->morceaux, m->nb_morceaux);   /* RF25 */
        m->nb_lignes++;
        m->n_texte = 0;
        m->nb_morceaux = 0;
        m->x = 0;
        return;
    }
    char *texte = m->n_texte ? (char *)reserve_prendre(m->reserve, (unsigned long)m->n_texte) : 0;
    if (m->n_texte && !texte) {
        m->pleine = 1;
        return;
    }
    int i;
    for (i = 0; i < m->n_texte; i += 4) __builtin_memcpy(texte + i, m->texte + i, 4);   /* S200 : la réserve arrondit à quatre octets au moins */
    for (i = 0; i < m->nb_morceaux; i++) {           /* en position définitive, le texte dans la réserve */
        m->morceaux[i].x = (short)(m->morceaux[i].x + m->marge_ligne);
        if (!(m->morceaux[i].style & (STYLE_IMAGE | STYLE_FOND)))   /* RF46 : une bande n'a pas de texte */
            m->morceaux[i].texte = texte + (m->morceaux[i].texte - m->texte);
    }
    int tete = m->morceaux[0].x - m->marge_ligne;       /* RF90 : le remplissage avant le premier morceau */
    if (tete < 0) tete = 0;
    int pousse = m->pousse_x >= 0;
    if (pousse) pousser(m, m->mise_de_cote ? m->droite : droite_utile(m));   /* RF20 */
    tete = m->morceaux[0].x - tete;                      /* où commence la ligne */
    if (m->pixels || m->alignement == MEP_CENTRE || m->alignement == MEP_DROITE) {   /* au centre ou à droite (S52) ; à gauche, sa largeur ne sert à rien (S200) */
        int droit, d, fin = m->marge_ligne + m->x + (m->reste > 0), simple = m->pixels && !pousse;
        for (i = 0; simple && i < m->nb_morceaux; i++) simple = !(m->morceaux[i].style & STYLE_IMAGE);
        droit = simple ? fin : bord_droit_images(m, m->morceaux, m->nb_morceaux);   /* du texte seul, à la file : il finit en fin */
        if (m->pixels && fin > droit) droit = fin;       /* RF90 : les remplissages de la fin comptent */
        d = decalage(m, droit);
        if (d) for (i = 0; i < m->nb_morceaux; i++) m->morceaux[i].x = (short)(m->morceaux[i].x + d);
        if (tete + d < m->etend_g) m->etend_g = tete + d;
        if (droit + d > m->etend_d) m->etend_d = droit + d;
    }
    if (!ranger(m, LIGNE_TEXTE, m->morceaux, m->nb_morceaux, 1)) return;
    m->n_texte = 0;
    m->nb_morceaux = 0;
    m->x = 0;
}

static int marge_courante(const struct MiseEnPage *m)
{
    return m->nb_morceaux ? m->marge_ligne : m->marge;
}

/* Ajoute un caractère à la ligne en cours, sans contrôle de largeur. */
static void ajouter(struct MiseEnPage *m, unsigned char c, int style, unsigned lien, long w)
{                                                        /* w : en 64es de pixel (RF85) */
    struct Morceau *d = m->nb_morceaux ? &m->morceaux[m->nb_morceaux - 1] : 0;
    int nouveau = !d || d->style != (style & 0xFF) || d->reserve_ != (unsigned char)(style >> 8) ||
                  d->interligne != (unsigned char)(style >> 16) || d->police != MEP_POLICE_DE(style) || d->lien != lien ||
                  m->couper;                             /* RF20 */
    m->couper = 0;
    if (m->n_texte >= MEP_LIGNE || (nouveau && m->nb_morceaux >= MEP_MORCEAUX)) {
        finir_ligne(m);
        if (m->pleine) return;
        d = 0;
        nouveau = 1;
    }
    if (!m->nb_morceaux) {
        m->marge_ligne = marge_utile(m);
        m->reste = 0;
    }
    if (nouveau) {
        d = &m->morceaux[m->nb_morceaux++];
        d->x = (short)m->x;
        d->n = 0;
        d->style = (unsigned char)style;
        d->reserve_ = (unsigned char)(style >> 8);   /* la couleur de la page (S26) */
        d->interligne = (unsigned char)(style >> 16);   /* RF11 */
        d->police = (unsigned char)MEP_POLICE_DE(style);
        d->lien = (unsigned short)lien;
        d->texte = m->texte + m->n_texte;
    }
    m->texte[m->n_texte++] = (char)(c == 0xA0 ? ' ' : c);
    d->n++;
    avancer(m, w);
}

/* Ajoute d'un bloc n caractères de même style et même lien, de largeur totale w, dont on sait qu'ils tiennent
   sur la ligne et dans son tampon. Même résultat que n appels à ajouter. */
static void ajouter_segment(struct MiseEnPage *m, const char *t, int n, int style, unsigned lien, long w)
{
    struct Morceau *d = m->nb_morceaux ? &m->morceaux[m->nb_morceaux - 1] : 0;
    int couper = m->couper;                          /* RF20 : un morceau commence au repère */
    m->couper = 0;
    if (!d || d->style != (style & 0xFF) || d->reserve_ != (unsigned char)(style >> 8) ||
        d->interligne != (unsigned char)(style >> 16) || d->police != MEP_POLICE_DE(style) || d->lien != lien || couper) {
        if (m->nb_morceaux >= MEP_MORCEAUX) {
            /* plus de morceau libre : le chemin caractère par caractère sait couper la ligne au bon endroit */
            int i;
            for (i = 0; i < n && !m->pleine; i++)
                ajouter(m, (unsigned char)t[i], style, lien, chasse64(m->g, (unsigned char)(i ? t[i - 1] : 0), (unsigned char)t[i], style));
            return;
        }
        if (!m->nb_morceaux) {
            m->marge_ligne = marge_utile(m);
            m->reste = 0;
        }
        d = &m->morceaux[m->nb_morceaux++];
        d->x = (short)m->x;
        d->n = 0;
        d->style = (unsigned char)style;
        d->reserve_ = (unsigned char)(style >> 8);
        d->interligne = (unsigned char)(style >> 16);
        d->police = (unsigned char)MEP_POLICE_DE(style);
        d->lien = (unsigned short)lien;
        d->texte = m->texte + m->n_texte;
    }
    int i;
    char *dest = m->texte + m->n_texte;
    for (i = 0; i < n; i++) dest[i] = t[i];       /* le mot n'a plus d'espace insécable (ajouter_au_mot) */
    m->n_texte += n;
    d->n = (unsigned short)(d->n + n);
    avancer(m, w);
}

/* Place un caractère en coupant la ligne s'il déborde. */
static void placer_caractere(struct MiseEnPage *m, unsigned char avant, unsigned char c, int style, unsigned lien)
{
    if (m->nb_bande) vider_bande(m);
    long w = chasse64(m->g, avant, c, style);
    if (m->nb_morceaux && PLACE64(m) + w > (long)(droite_utile(m) - marge_courante(m)) * 64) finir_ligne(m);
    if (!m->pleine) ajouter(m, c, style, lien, w);
}

/* Pose les caractères [de, a) du mot en cours, chacun avec le style et le lien de son segment. */
static void placer_plage(struct MiseEnPage *m, int de, int a)
{
    int k, i;
    for (k = 0; k < m->nb_segments && !m->pleine; k++) {
        const struct SegmentMot *g = &m->segments[k];
        int debut = g->debut, fin = k + 1 < m->nb_segments ? m->segments[k + 1].debut : m->n_mot;
        if (debut < de) debut = de;
        if (fin > a) fin = a;
        for (i = debut; i < fin && !m->pleine; i++) 
            placer_caractere(m, (unsigned char)(i > debut ? m->mot[i - 1] : 0), (unsigned char)m->mot[i], g->style, g->lien);
    }
}

static int style_de(const struct MiseEnPage *m, int i)
{
    int k = m->nb_segments - 1;
    while (k > 0 && m->segments[k].debut > i) k--;
    return m->segments[k].style;
}

/* Un mot plus large que la place : coupé ligne après ligne, de préférence après - ou / (comme les navigateurs),
   sinon après . ou _, sinon au dernier caractère qui tient. */
static void couper_mot(struct MiseEnPage *m)
{
    int de = 0;
    while (de < m->n_mot && !m->pleine) {
        int coupe = -1, faible = -1, i;
        long dispo = (long)(droite_utile(m) - marge_courante(m)) * 64 - PLACE64(m), cumul = 0;
        for (i = de; i < m->n_mot; i++) {
            unsigned char c = (unsigned char)m->mot[i];
            long w = chasse64(m->g, (unsigned char)(i > de ? m->mot[i - 1] : 0), c, style_de(m, i));
            if (cumul + w > dispo) break;
            cumul += w;
            if (c == '-' || c == '/') coupe = i + 1;
            else if (c == '.' || c == '_') faible = i + 1;
        }
        if (coupe <= de) coupe = faible;
        if (i == m->n_mot) {
            placer_plage(m, de, i);
            break;
        }
        int fin = coupe > de && coupe < m->n_mot ? coupe : i > de ? i : de + 1;
        placer_plage(m, de, fin);
        if (fin < m->n_mot) finir_ligne(m);
        de = fin;
    }
}

static void vider_mot(struct MiseEnPage *m)
{
    m->n_mot = 0;
    m->nb_segments = 0;
    m->largeur_mot = 0;
}

static void placer_mot(struct MiseEnPage *m)
{
    if (!m->n_mot || m->pleine) {
        vider_mot(m);
        return;
    }
    if (m->nb_bande) vider_bande(m);
    int k;
    long w = m->largeur_mot, dispo;                      /* RF85 : en 64es de pixel */
    long sp = m->espace && m->nb_morceaux ? chasse64(m->g, 0, ' ', m->espace_style) : 0;
    if (m->nb_segments == 1 && m->nb_morceaux && !m->couper && !m->apres_bouton && !m->g->lisse) {
        /* S200 : presque toujours, un mot d'un seul tenant suit un texte de même allure sur sa ligne : l'espace et lui s'y ajoutent d'un coup. */
        const struct SegmentMot *g = &m->segments[0];
        struct Morceau *d = &m->morceaux[m->nb_morceaux - 1];
        const int s = g->style, n = m->n_mot;
        if (d->lien == g->lien && d->style == (s & 0xFF) && d->reserve_ == (unsigned char)(s >> 8) && d->interligne == (unsigned char)(s >> 16) &&
            d->police == MEP_POLICE_DE(s) && (!sp || (m->espace_style == s && m->espace_lien == g->lien)) &&
            m->n_texte + n + 1 <= MEP_LIGNE && m->nb_morceaux < MEP_MORCEAUX && PLACE64(m) + sp + w <= (long)(droite_utile(m) - m->marge_ligne) * 64) {
            char *dest = m->texte + m->n_texte;
            const char *q = m->mot;
            if (sp) *dest++ = ' ', m->n_texte++, d->n++;
            for (k = n; k > 0; k--) *dest++ = *q++;
            m->n_texte += n;
            d->n = (unsigned short)(d->n + n);
            avancer(m, sp + w);
            vider_mot(m);
            m->espace = 0;
            return;
        }
    }
    if (sp && m->g->lisse && MEP_POLICE_DE(m->espace_style)) {   /* RF85 : le crénage de l'espace avec ses deux voisines, chez Chrome */
        const struct Morceau *d = &m->morceaux[m->nb_morceaux - 1];
        int s = m->espace_style, t = m->segments[0].style;
#define MEME_FACE(a, b) (!(((a) ^ (b)) & (STYLE_GRAS | STYLE_ITALIQUE)))
        if (!(d->style & (STYLE_FOND | STYLE_IMAGE)) && d->n && d->police == MEP_POLICE_DE(s) && MEME_FACE(d->style, s) && !m->couper)
            sp = chasse64(m->g, (unsigned char)d->texte[d->n - 1], ' ', s);
        if (MEP_POLICE_DE(t) == MEP_POLICE_DE(s) && MEME_FACE(t, s))
            sp += chasse64(m->g, ' ', (unsigned char)m->mot[0], t) - chasse64(m->g, 0, (unsigned char)m->mot[0], t);
#undef MEME_FACE
        if (sp < 1) sp = 1;
    }
    /* L'espace, les octets et les morceaux du mot sont réservés ensemble (G2, S76) : une ligne qui ne peut pas tous
       les prendre est rangée avant le mot, jamais en son milieu. */
    int octets = (sp ? 1 : 0) + m->n_mot, morceaux = (sp ? 1 : 0) + m->nb_segments;
    if (m->apres_bouton) {                           /* RF46 : des blancs insécables après un bouton, qui ne tiennent */
        int blancs = 1;                              /* plus sur sa ligne : rien (ils n'y seraient qu'un retrait) */
        for (k = 0; k < m->n_mot && blancs; k++) blancs = m->mot[k] == ' ';   /* insécables, rangées en espaces */
        if (!blancs) m->apres_bouton = 0;
        else if (m->nb_morceaux && PLACE64(m) + sp + w > (long)(droite_utile(m) - marge_courante(m)) * 64) {
            vider_mot(m);
            m->espace = 0;
            return;
        }
    }
    if (m->nb_morceaux && (PLACE64(m) + sp + w > (long)(droite_utile(m) - marge_courante(m)) * 64 ||
                           m->n_texte + octets > MEP_LIGNE || m->nb_morceaux + morceaux > MEP_MORCEAUX)) {
        finir_ligne(m);
        m->coupures++;                                   /* RF90 */
        sp = 0;
    }
    if (sp) ajouter(m, ' ', m->espace_style, m->espace_lien, sp);
    dispo = (long)(droite_utile(m) - marge_courante(m)) * 64;
    if (!m->nb_morceaux) m->reste = 0;
    int tient = !m->pleine && PLACE64(m) + w <= dispo && m->n_texte + m->n_mot <= MEP_LIGNE;
    if (tient) {
        /* Le cas courant : le mot tient ; chaque segment est posé d'un bloc. */
        for (k = 0; k < m->nb_segments && !m->pleine; k++) {
            const struct SegmentMot *g = &m->segments[k];
            int fin = k + 1 < m->nb_segments ? m->segments[k + 1].debut : m->n_mot;
            ajouter_segment(m, m->mot + g->debut, fin - g->debut, g->style, g->lien, g->largeur);
        }
    } else if (PLACE64(m) + w <= dispo) {
        placer_plage(m, 0, m->n_mot);                 /* il tient en largeur, pas dans le tampon de la ligne */
    } else {
        couper_mot(m);
    }
    vider_mot(m);
    m->espace = 0;
}

/* Ajoute un caractère au mot en cours (c n'est ni une espace ni une fin de ligne). */
static inline void ajouter_au_mot(struct MiseEnPage *m, unsigned char c, int style, unsigned lien)
{
    if (m->n_mot == MEP_MOT) placer_mot(m);
    struct SegmentMot *g = m->nb_segments ? &m->segments[m->nb_segments - 1] : 0;
    if (!g || g->style != style || g->lien != lien) {
        g = &m->segments[m->nb_segments++];
        g->debut = (unsigned char)m->n_mot;
        g->style = style;
        g->lien = (unsigned short)lien;
        g->largeur = 0;
    }
    if (c == 0xA0) c = ' ';
    long w = chasse64(m->g, (unsigned char)(m->n_mot > g->debut ? m->mot[m->n_mot - 1] : 0), c, style);
    m->mot[m->n_mot++] = (char)c;
    g->largeur += w;
    m->largeur_mot += w;
}

static void ligne_forcee(struct MiseEnPage *m)
{
    if (m->nb_bande) vider_bande(m);
    if (m->nb_morceaux) {
        finir_ligne(m);
    } else if (m->sortie) {
        envoyer(m, m->nb_lignes ? m->espace_avant : 0, 0, 0);   /* RF25 */
        m->espace_avant = 0;
        m->nb_lignes++;
    } else if (!m->pleine) {
        sauter_vides(m);
        if (fond_continu(m)) ranger(m, LIGNE_TEXTE, 0, 0, 1);   /* une ligne vide dans un fond en porte la bande */
        else if (ligne_de_colonne(m, 0)) ranger(m, LIGNE_TEXTE, 0, 0, 0);   /* celle de la colonne (S28) */
        else vide(m);
    }
}

void mep_texte(struct MiseEnPage *m, const char *texte, int n, int style, unsigned lien)
{
    int i = 0;
    if (style & STYLE_PRE) {
        for (; i < n && !m->pleine; i++) {
            unsigned char c = (unsigned char)texte[i];
            if (c == '\n') {
                placer_mot(m);
                ligne_forcee(m);
            } else if (c == ' ' || c == '\t') {
                placer_mot(m);
                int k, espaces = 1;
                if (c == '\t') {
                    int cellule = chasse(m, ' ', style);
                    int colonne = cellule ? m->x / cellule : 0;
                    espaces = 8 - colonne % 8;
                }
                for (k = 0; k < espaces; k++) placer_caractere(m, 0, ' ', style, lien);
            } else {
                ajouter_au_mot(m, c, style, lien);
            }
        }
        return;
    }
    /* Le texte courant : les caractères d'un mot sont copiés d'un bloc dans le mot en cours, avec leur largeur ;
       le style et le lien sont les mêmes pour tout l'appel, donc un seul segment par morceau de mot. */
    const unsigned char *ch = m->g->chasse[MEP_TABLE_T(style, MEP_TAILLE_DE(style))];
    while (i < n && !m->pleine) {
        unsigned char c = (unsigned char)texte[i];
        if (c == ' ' || c == '\n' || c == '\t') {
            placer_mot(m);
            m->espace = 1;
            m->espace_style = style;
            m->espace_lien = (unsigned short)lien;
            i++;
            continue;
        }
        if (m->n_mot == MEP_MOT) placer_mot(m);
        struct SegmentMot *g = m->nb_segments ? &m->segments[m->nb_segments - 1] : 0;
        if (!g || g->style != style || g->lien != lien) {
            g = &m->segments[m->nb_segments++];
            g->debut = (unsigned char)m->n_mot;
            g->style = style;
            g->lien = (unsigned short)lien;
            g->largeur = 0;
        }
        long w = 0;
        char *const mot = m->mot + m->n_mot, *d = mot, *const max = m->mot + MEP_MOT;
        const char *q = texte + i, *const fin = texte + n;
        while (q < fin && d < max) {
            c = (unsigned char)*q;
            if (c <= ' ' && (c == ' ' || c == '\n' || c == '\t')) break;
            if (c == 0xA0) c = ' ';
            w += ch[c];
            *d++ = (char)c;
            q++;
        }
        i = (int)(q - texte);
        w = m->g->lisse && MEP_POLICE_DE(style)          /* RF85 : d'un bloc, le crénage avec la lettre d'avant */
            ? lisse_largeur(m->g->lisse, MEP_POLICE_DE(style), style, (unsigned char)(m->n_mot > g->debut ? mot[-1] : 0), mot, (int)(d - mot))
            : w << 6;
        g->largeur += w;
        m->largeur_mot += w;
        m->n_mot = (int)(d - m->mot);
    }
}

void mep_bloc(struct MiseEnPage *m, int lignes_avant, int marge)
{
    placer_mot(m);
    vider_bande(m);
    finir_ligne(m);
    m->espace = 0;
    if (lignes_avant > m->espace_avant) m->espace_avant = lignes_avant;
    /* la marge laisse de quoi écrire ; S200 : au pixel, une centaine de points et pas la moitié de la largeur : la dernière colonne d'une grille y perdait ses retraits */
    int moitie = m->pixels && m->droite - m->gauche > 200 ? m->droite - 100 : m->gauche + (m->droite - m->gauche) / 2;
    if (marge > moitie) marge = moitie;                         /* des listes très imbriquées restent lisibles */
    m->marge = marge < m->gauche ? m->gauche : marge;
}

void mep_saut(struct MiseEnPage *m)
{
    placer_mot(m);
    m->espace = 0;
    ligne_forcee(m);
}

int mep_repere(struct MiseEnPage *m, unsigned long *ligne)
{
    placer_mot(m);                                   /* RF20 : le mot en cours est à ce qui précède */
    m->couper = 1;
    *ligne = m->finies;
    return m->nb_morceaux ? m->x : 0;
}

void mep_pousser(struct MiseEnPage *m, unsigned long ligne, int x, int seul)
{
    placer_mot(m);                                   /* le dernier mot, sur la ligne ou sur la suivante */
    if (m->finies == ligne && m->nb_morceaux && (x > 0 || seul)) m->pousse_x = x;
}

void mep_blanc(struct MiseEnPage *m, int px)
{
    placer_mot(m);
    if (px <= 0 || !m->nb_morceaux || m->pleine) return;
    m->x += px;
    m->espace = 0;
    m->couper = 1;                                   /* ce qui suit : un autre morceau, plus loin */
}

void mep_elargir(struct MiseEnPage *m, int largeur, short *total, int plein)
{
    int w, lim;
    placer_mot(m);
    if (m->pleine || !m->nb_morceaux || (m->morceaux[m->nb_morceaux - 1].style & (STYLE_IMAGE | STYLE_FOND))) return;
    w = m->x - m->morceaux[m->nb_morceaux - 1].x;
    lim = droite_utile(m) - m->marge_ligne - m->x;
    if (largeur > w + lim) largeur = w + lim;
    if (largeur > w) {
        m->x += largeur - w;
        w = largeur;
    }
    *total = (short)w;
    m->champ_fin = m->x;
    m->champ_ligne = m->finies;
    m->couper = 1;
    if (plein) {
        m->elastique = total;
        m->elastique_plein = 1;
        m->elastique_rang = m->nb_morceaux - 1;
        m->elastique_ligne = m->finies;
    }
}

void mep_cale(struct MiseEnPage *m, int hauteur)
{
    struct Morceau *d;
    placer_mot(m);
    if (m->pleine || !m->nb_morceaux || m->nb_morceaux >= MEP_MORCEAUX) return;
    d = &m->morceaux[m->nb_morceaux++];
    d->x = (short)m->x;
    d->n = 0;
    d->style = STYLE_FOND;
    d->police = 0;
    d->reserve_ = 0;
    d->interligne = (unsigned char)(hauteur > 255 ? 255 : hauteur);
    d->lien = 0;
    d->texte = 0;
    m->couper = 1;
}

void mep_ecart(struct MiseEnPage *m, int px)
{
    placer_mot(m);
    if (px <= 0 || m->pleine || m->nb_bande) return;
    if (!m->nb_morceaux) {                               /* en tête de ligne : ce qui suit commence plus loin */
        if (px < droite_utile(m) - marge_utile(m)) m->x = m->pixels ? m->x + px : px;   /* RF87 : une marge, puis un remplissage */
        return;
    }
    if (m->espace) m->x += chasse(m, ' ', m->espace_style);
    m->x += px;
    m->espace = 0;
    m->couper = 1;
}

void mep_pousser_plage(struct MiseEnPage *m, unsigned long ligne, int x)
{
    placer_mot(m);
    if (m->finies == ligne && m->nb_morceaux && m->x > x) {
        m->pousse_x = x;
        m->pousse_fin = m->x;
        m->couper = 1;                               /* ce qui suit : un autre morceau */
    }
}

void mep_regle(struct MiseEnPage *m)
{
    mep_bloc(m, 0, m->marge);
    if (m->pleine) return;
    if (m->pixels) {                                     /* RF90 : un trait fin et ses marges de 8 pixels */
        const int h = m->g->hauteur_pixel == 2 ? 4 : 8;  /* S200 : en rangées */
        mep_bloc(m, h, m->marge);
        mep_separateur(m, 1, 0, h / 4);
        mep_bloc(m, h, m->marge);
        return;
    }
    /* RF4 : dans une zone plus étroite que la page, ou à côté d'un flottant : un trait de sa marge à son bord, fait
       de traits de cadre (symboles.h, qui se raccordent), pour que la ligne garde aussi ce qui est à côté. RF15 : dans
       une zone qui envoie ses lignes (une colonne de rangée, une case de tableau) aussi, au lieu d'une ligne vide. */
    if (m->sortie || m->nb_colonne || m->nb_droite || m->droite < m->g->largeur) {
        static char trait[512];
        int w = m->g->chasse[0][SYMBOLE_PREMIER - 1 + (SYMBOLE_GAUCHE | SYMBOLE_DROITE)], n, k;
        n = w > 0 ? (droite_utile(m) - marge_utile(m)) / w : 0;
        if (n > (int)sizeof(trait)) n = (int)sizeof(trait);
        if (n > 0) {
            for (k = 0; k < n; k++) trait[k] = (char)(0x80 | SYMBOLE_GAUCHE | SYMBOLE_DROITE);
            for (k = 0; k < n; k += MEP_MOT - 1) mep_texte(m, trait + k, n - k < MEP_MOT - 1 ? n - k : MEP_MOT - 1, 0, 0);
            mep_bloc(m, 0, m->marge);
            return;
        }
    }
    if (m->sortie) {                                     /* pas de place pour un trait : une ligne vide */
        ligne_forcee(m);
        return;
    }
    ranger(m, LIGNE_REGLE, 0, 0, 1);
}

/* Un morceau qui ne montre rien : des espaces (les blancs autour d'un bloc en ligne, RF4), ou une bande. */
static int morceau_blanc(const struct Morceau *d)
{
    int k;
    if (d->style & STYLE_IMAGE) return 0;
    if (d->style & STYLE_FOND) return !d->interligne;
    for (k = 0; k < d->n; k++)
        if (d->texte[k] != ' ') return 0;
    return 1;
}

void mep_flottant_en_ligne(struct MiseEnPage *m, int debut)
{
    int i;
    placer_mot(m);
    if (!debut) {
        if (m->flot_ligne == m->finies) m->flot_fin = m->x;
        return;
    }
    if (m->flot_ligne == m->finies) return;
    for (i = 0; i < m->nb_morceaux; i++)
        if (!morceau_blanc(&m->morceaux[i])) return;
    m->flot_ligne = m->finies;
}

/* RF58 : si la ligne en cours n'a que le flottant à droite de la plage poussée : ses morceaux, à leur place définitive,
   dans droite_m (textes dans la réserve d'une page, dans droite_t pour une zone, qui les recopie) ; la ligne en cours
   est vidée. Rend leur nombre, 0 sinon ; *gauche : son bord gauche. */
static int prendre_droite(struct MiseEnPage *m, int *gauche, int tenir)
{
    int i, n = 0, total = 0, x0 = 32767;
    char *t;
    placer_mot(m);
    if (!m->nb_morceaux || m->pousse_fin < 0 || m->nb_droite || m->nb_bande || m->pleine || m->mise_de_cote ||
        m->nb_mises || m->apres_image == m->finies)
        return 0;
    for (i = 0; i < m->nb_morceaux; i++) {
        const struct Morceau *d = &m->morceaux[i];
        if (morceau_blanc(d)) continue;
        if (d->x < m->pousse_x || d->x >= m->pousse_fin || (d->style & (STYLE_IMAGE | STYLE_FOND))) return 0;
        total += d->n;
        n++;
    }
    if (!n || n > MEP_DETACHE || total > MEP_DETACHE_TEXTE) return 0;
    for (i = 0; i < m->nb_morceaux; i++)
        if (!morceau_blanc(&m->morceaux[i])) {
            int x = m->morceaux[i].x + droite_utile(m) - m->pousse_fin;
            if (x < x0) x0 = x;
        }
    if (x0 < tenir) return 0;                            /* pas la place à côté */
    t = m->reserve ? (char *)reserve_prendre(m->reserve, (unsigned long)total) : m->droite_t;
    if (!t) return 0;
    for (i = n = 0; i < m->nb_morceaux; i++) {
        struct Morceau *d = &m->droite_m[n];
        int k;
        if (morceau_blanc(&m->morceaux[i])) continue;
        *d = m->morceaux[i];
        d->x = (short)(d->x + droite_utile(m) - m->pousse_fin);
        d->texte = t;
        for (k = 0; k < d->n; k++) t[k] = m->morceaux[i].texte[k];
        t += d->n;
        n++;
    }
    m->nb_morceaux = m->n_texte = 0;
    m->x = 0;
    m->espace = 0;
    m->pousse_x = m->pousse_fin = -1;
    *gauche = x0;
    return n;
}

int mep_droite_au_bout(struct MiseEnPage *m)
{
    struct Ligne *l;
    struct Morceau *d;
    int i, n, g, bout;
    if (m->sortie || !m->en_flottants || !m->nb_lignes || m->espace_avant || m->nb_colonne) return 0;
    l = &m->paquets[(m->nb_lignes - 1) / MEP_PAQUET][(m->nb_lignes - 1) % MEP_PAQUET];
    if (l->y + l->hauteur != m->y) return 0;
    for (i = l->nb, bout = 0; i-- > 0;)
        if (!morceau_blanc(&l->morceaux[i])) {
            bout = bord_droit(m, l->morceaux, i + 1);
            break;
        }
    if (!(n = prendre_droite(m, &g, bout + 1))) return 0;
    d = (struct Morceau *)reserve_prendre(m->reserve, (unsigned long)(l->nb + n) * sizeof(struct Morceau));
    if (!d) {
        m->pleine = 1;
        return 0;
    }
    for (i = 0; i < l->nb; i++) d[i] = l->morceaux[i];
    for (i = 0; i < n; i++) d[l->nb + i] = m->droite_m[i];
    l->morceaux = d;
    l->nb = (unsigned short)(l->nb + n);
    m->finies++;
    return 1;
}

int mep_detacher_droite(struct MiseEnPage *m)
{
    struct Ligne l;
    int n, g;
    if (m->pixels && flottant_droite_actif(m)) return 0;
    if (!(n = prendre_droite(m, &g, m->marge + (m->droite - m->marge) / 2))) return 0;
    if (m->pixels) {                                     /* RF90 */
        struct Ligne *q = m->reserve ? (struct Ligne *)reserve_prendre(m->reserve, sizeof(struct Ligne) + (unsigned long)n * sizeof(struct Morceau)) : 0;
        if (!q) return 0;
        q->y = 0;
        q->nb = (unsigned short)n;
        q->type = LIGNE_TEXTE;
        q->reserve_ = 0;
        q->morceaux = (struct Morceau *)(q + 1);
        q->hauteur = (unsigned short)hauteur_de(m, m->droite_m, n);
        while (n--) q->morceaux[n] = m->droite_m[n];
        m->finies++;
        return mep_flottant_px(m, q, 1, 2, g, q->hauteur);
    }
    l.y = 0;
    l.nb = (unsigned short)n;
    l.type = LIGNE_TEXTE;
    l.reserve_ = 0;
    l.morceaux = m->droite_m;
    l.hauteur = (unsigned short)hauteur_de(m, m->droite_m, n);
    m->finies++;
    return mep_flottant(m, &l, 1, 2, g);
}

void mep_descendre_droite(struct MiseEnPage *m, int px)
{
    int i;
    if (px <= 0 || !m->pixels || m->suite_flot[1]) return;
    for (i = 0; i < m->nb_flot[1]; i++) m->flot[1][i].y += px;
    m->bas_flot[1] += px;
}

int mep_joindre_dessus(struct MiseEnPage *m)
{
    int i;
    placer_mot(m);
    if (m->pixels && m->nb_morceaux && m->pousse_fin >= 0 && m->pousse_x == 0 && m->pousse_fin == m->x && m->dernier_y >= 0 &&
        !m->pleine && !m->nb_bande) {                    /* RF90 : à l'ordonnée de la dernière ligne */
        long y = m->y, d = m->dernier_y;
        int vides = m->espace_avant;
        m->espace_avant = 0;
        i = hauteur_de(m, m->morceaux, m->nb_morceaux);
        m->y = d + (m->dernier_h > i ? m->dernier_h - i : 0);   /* le bas de l'une au bas de l'autre */
        finir_ligne(m);
        m->y = y > m->y ? y : m->y;
        m->espace_avant = vides;
        m->espace = 0;
        return 1;
    }
    if (!m->sortie || !m->nb_morceaux || m->pousse_fin < 0 || m->pousse_x != 0 || m->pousse_fin != m->x ||
        m->nb_colonne || m->nb_droite || m->nb_bande || m->pleine)
        return 0;
    for (i = 0; i < m->nb_morceaux; i++) m->morceaux[i].x = (short)(m->morceaux[i].x + m->marge_ligne);
    pousser(m, m->droite);
    m->sortie(m->ctx_sortie, -1, m->morceaux, m->nb_morceaux);
    m->n_texte = 0;
    m->nb_morceaux = 0;
    m->x = 0;
    m->espace = 0;
    m->finies++;
    return 1;
}

void mep_bande_derriere(struct MiseEnPage *m, int couleur, int marge)
{
    struct Morceau *t, *d;
    int x0, lim;
    placer_mot(m);
    if (m->pleine || !m->nb_morceaux || m->nb_morceaux >= MEP_MORCEAUX) return;
    t = &m->morceaux[m->nb_morceaux - 1];
    if (t->style & (STYLE_FOND | STYLE_IMAGE)) return;
    x0 = t->x > marge ? t->x - marge : 0;
    lim = droite_utile(m) - m->marge_ligne;              /* pas au-delà du bord de la ligne */
    if (m->champ_ligne == m->finies && x0 < m->champ_fin && m->x + m->champ_fin - x0 <= lim) {   /* RF59 : après le champ */
        t->x = (short)(t->x + m->champ_fin - x0);
        m->x += m->champ_fin - x0;
        x0 = m->champ_fin;
    }
    if (m->x + marge > lim) marge = lim > m->x ? lim - m->x : 0;
    d = &m->morceaux[m->nb_morceaux++];
    d->x = (short)x0;
    d->n = (unsigned short)(m->x + marge - x0);
    d->style = STYLE_FOND;
    d->police = 0;
    d->reserve_ = (unsigned char)couleur;
    d->interligne = 0;
    d->lien = 0;
    d->texte = 0;
    m->x += marge;
    m->couper = 1;
    m->apres_bouton = 1;
}

void mep_boite(struct MiseEnPage *m, int largeur, int hauteur, int couleur, int marge)
{
    struct Morceau *d;
    placer_mot(m);
    if (m->pleine) return;
    if (m->nb_morceaux && (m->x + largeur > droite_utile(m) - marge_courante(m) || m->nb_morceaux >= MEP_MORCEAUX))
        finir_ligne(m);
    if (m->pleine || m->nb_morceaux >= MEP_MORCEAUX) return;
    if (!m->nb_morceaux) m->marge_ligne = marge_utile(m);
    d = &m->morceaux[m->nb_morceaux++];
    d->x = (short)m->x;
    d->n = (unsigned short)largeur;
    d->style = STYLE_FOND;
    d->police = 0;
    d->reserve_ = (unsigned char)couleur;
    d->interligne = (unsigned char)hauteur;
    d->lien = 0;
    d->texte = 0;
    m->x += largeur + marge;
    m->espace = 0;
}

void mep_ligne_cale(struct MiseEnPage *m, int hauteur)
{
    struct Morceau c;
    placer_mot(m);
    vider_bande(m);
    finir_ligne(m);
    m->espace = 0;
    if (m->pixels && !m->pleine && !m->fond) {           /* RF90 : dans le fond de son bloc, rien à poser */
        vides_px(m);
        m->y += hauteur;
        m->posees++;
        return;
    }
    if (m->pleine || m->sortie || hauteur <= 0) return;
    c.x = (short)m->marge;
    c.n = 0;
    c.style = STYLE_FOND;
    c.police = 0;
    c.reserve_ = 0;
    c.interligne = (unsigned char)(hauteur > 255 ? 255 : hauteur);
    c.lien = 0;
    c.texte = 0;
    ranger(m, LIGNE_TEXTE, &c, 1, 1);
}

void mep_cadre(struct MiseEnPage *m, int largeur, int epaisseur, int couleur, int hauteur)
{
    struct Morceau *d;
    int i, dx, lim;
    placer_mot(m);
    if (m->pleine || !m->nb_morceaux || m->nb_morceaux + 2 > MEP_MORCEAUX) return;
    lim = droite_utile(m) - m->marge_ligne;
    if (largeur > lim) largeur = lim;
    dx = (largeur - m->x) / 2;                           /* le texte au milieu du cadre */
    if (dx > 0)
        for (i = 0; i < m->nb_morceaux; i++) m->morceaux[i].x = (short)(m->morceaux[i].x + dx);
    d = &m->morceaux[m->nb_morceaux++];
    d->x = 0;
    d->n = (unsigned short)largeur;
    d->style = STYLE_FOND;
    d->police = 0;
    d->reserve_ = (unsigned char)couleur;
    d->interligne = (unsigned char)(0x80 | (epaisseur & 7));
    d->lien = 0;
    d->texte = 0;
    d = &m->morceaux[m->nb_morceaux++];                  /* une cale : sa hauteur */
    d->x = 0;
    d->n = 0;
    d->style = STYLE_FOND;
    d->police = 0;
    d->reserve_ = 0;
    d->interligne = (unsigned char)hauteur;
    d->lien = 0;
    d->texte = 0;
    m->x = largeur;
}

void mep_separateur(struct MiseEnPage *m, int epaisseur, int couleur, int hauteur)
{
    struct Morceau d[2];
    int g, dr;
    mep_bloc(m, 0, m->marge);
    if (m->pleine) return;
    g = marge_utile(m);
    dr = droite_utile(m);
    d[0].x = d[1].x = (short)g;
    d[0].n = (unsigned short)(dr > g ? dr - g : 0);
    d[1].n = 0;
    d[0].style = d[1].style = STYLE_FOND;
    d[0].police = d[1].police = 0;
    d[0].reserve_ = (unsigned char)couleur;
    d[1].reserve_ = 0;
    d[0].interligne = (unsigned char)(epaisseur > 0 ? epaisseur : 1);
    d[1].interligne = (unsigned char)(hauteur > 0 ? hauteur : 1);
    d[0].lien = d[1].lien = 0;
    d[0].texte = d[1].texte = 0;
    mep_ligne_composee(m, d, 2);
}

void mep_trait(struct MiseEnPage *m, int epaisseur, int couleur)
{
    struct Morceau d;
    int g, dr;
    mep_bloc(m, 0, m->marge);
    if (m->pleine) return;
    g = marge_utile(m);
    dr = droite_utile(m);
    d.x = (short)g;
    d.n = (unsigned short)(dr > g ? dr - g : 0);
    d.style = STYLE_FOND;
    d.police = 0;
    d.reserve_ = (unsigned char)couleur;
    d.interligne = (unsigned char)(epaisseur > 0 ? epaisseur : 1);
    d.lien = 0;
    d.texte = 0;
    mep_ligne_composee(m, &d, 1);
}

void mep_fond(struct MiseEnPage *m, int couleur, int x, int d, int niveau, int bord)
{
    if (couleur == m->fond_page) couleur = 0;
    if (!couleur) x = d = bord = 0;
    if (niveau <= m->vides.niveau) {                     /* RF57 : moins profond : les lignes vides demandées sont à lui ;
                                                            deux rangées de tableau différentes : à aucune */
        m->vides.fond = niveau == m->vides.niveau && (couleur != m->vides.fond || x != m->vides.x) ? 0 : couleur;
        m->vides.x = x;
        m->vides.d = d;
        m->vides.niveau = niveau;
        m->vides.bord = bord;
    }
    m->fond_niveau = niveau;
    if (couleur == m->fond && x == m->fond_x && d == m->fond_d && bord == m->fond_bord) return;
    placer_mot(m);
    vider_bande(m);
    finir_ligne(m);
    m->espace = 0;
    m->fond = couleur;
    m->fond_x = x;
    m->fond_d = d;
    m->fond_bord = bord;
}

void mep_bande_du_fond(const struct MiseEnPage *m, struct Morceau *d)
{
    bande_de_fond(m, d);
}

void mep_terminer(struct MiseEnPage *m)
{
    placer_mot(m);
    vider_bande(m);
    finir_ligne(m);
}

/* Une image d'une ligne au plus, posée dans la ligne en cours comme un mot (S45) : l'espace en attente avant elle,
   la ligne finie avant elle si elle n'y tient pas ; le texte qui suit continue à sa droite. */
static void image_en_ligne(struct MiseEnPage *m, unsigned numero, unsigned lien, int largeur)
{
    int sp = m->espace && m->nb_morceaux ? chasse(m, ' ', m->espace_style) : 0;
    if (m->nb_morceaux && (m->x + sp + largeur > droite_utile(m) - marge_courante(m) || m->nb_morceaux + 2 > MEP_MORCEAUX)) {
        finir_ligne(m);
        sp = 0;
    }
    if (sp) ajouter(m, ' ', m->espace_style, m->espace_lien, sp * 64L);
    if (m->pleine) return;
    if (m->nb_morceaux >= MEP_MORCEAUX) finir_ligne(m);
    if (m->pleine) return;
    if (!m->nb_morceaux) m->marge_ligne = marge_utile(m);
    if (largeur > droite_utile(m) - marge_utile(m)) m->trop_large = 1;
    struct Morceau *d = &m->morceaux[m->nb_morceaux++];
    d->x = (short)m->x;
    d->n = (unsigned short)numero;
    d->style = STYLE_IMAGE;
    d->police = 0;
    d->reserve_ = 0;                                 /* sa tranche 0 : toute l'image */
    d->interligne = (unsigned char)m->pixels;
    d->lien = (unsigned short)lien;
    d->texte = 0;
    m->x += largeur;
    m->espace = 0;
}

void mep_image(struct MiseEnPage *m, unsigned numero, unsigned lien, int largeur, int lignes)
{
    placer_mot(m);
    if ((lignes <= 1 || (m->pixels && lignes <= 3)) && !m->nb_bande && !m->pleine) {   /* petite : dans le texte (S45) */
        image_en_ligne(m, numero, lien, largeur);
        return;
    }
    finir_ligne(m);
    if (m->pleine) return;
    if (lignes < 1) lignes = 1;
    if (lignes > 255) lignes = 255;
    int x = m->marge;
    if (m->nb_bande) {                                   /* à droite de la précédente, si elle y tient */
        x = m->bande_x + (m->espace ? chasse(m, ' ', m->espace_style) : 0);
        if (m->nb_bande == MEP_BANDE || x + largeur > m->droite) {
            vider_bande(m);
            x = m->marge;
        }
    }
    if (largeur > m->droite - x) m->trop_large = 1;
    struct ImageBande *b = &m->bande[m->nb_bande++];
    b->numero = (unsigned short)numero;
    b->lien = (unsigned short)lien;
    b->x = (short)x;
    b->lignes = (unsigned char)lignes;
    b->largeur = (short)largeur;
    m->bande_x = x + largeur;
    m->espace = 0;
}

void mep_ligne_composee(struct MiseEnPage *m, const struct Morceau *morceaux, int nb)
{
    placer_mot(m);
    vider_bande(m);
    finir_ligne(m);
    m->espace = 0;
    if (m->pleine) return;
    if (m->sortie) {                                     /* RF4 : un tableau dans une colonne d'une rangée */
        int vides = vides_a_envoyer(m);                  /* RF57 */
        if (m->fond && nb < MEP_MORCEAUX && morceaux != m->morceaux) {   /* RF14 : avec la bande de son fond */
            int i;
            bande_de_fond(m, &m->morceaux[0]);
            for (i = 0; i < nb; i++) m->morceaux[i + 1] = morceaux[i];
            morceaux = m->morceaux;
            nb++;
        }
        envoyer(m, vides, morceaux, nb);                 /* RF25 */
        m->nb_lignes++;
        return;
    }
    if (!nb) {
        ligne_forcee(m);
        return;
    }
    ranger(m, LIGNE_TEXTE, morceaux, nb, 1);
}

int mep_mettre_de_cote(struct MiseEnPage *m, int limite)
{
    if (m->mise_de_cote || m->nb_mises || m->nb_colonne || m->sortie || m->pleine) return 0;
    placer_mot(m);
    vider_bande(m);
    finir_ligne(m);
    m->espace = 0;
    m->mise_de_cote = 1;
    m->bande_cote = m->derniere_bande;
    m->limite = limite;
    m->nb_mises = 0;
    /* le haut de la rangée : après les vides demandés avant elle, qui restent en attente pour se fondre avec ceux
       du contenu de la case si elle est posée telle quelle (on garde la plus grande demande) */
    m->mises_y = m->y + (m->posees ? (long)m->espace_avant * (m->pixels ? 1 : m->g->hauteur_ligne) : 0);
    return 1;
}

int mep_fin_de_cote(struct MiseEnPage *m)
{
    if (!m->mise_de_cote) return 0;
    placer_mot(m);
    vider_bande(m);
    finir_ligne(m);
    m->espace = 0;
    m->mise_de_cote = 0;
    return m->nb_mises;
}

void mep_poser(struct MiseEnPage *m)
{
    if (m->mise_de_cote) mep_fin_de_cote(m);
    poser_mises(m);
}

void mep_colonne(struct MiseEnPage *m, int largeur, int couleur)
{
    int i, k;
    long decalage, hl = m->g->hauteur_ligne, rang = -1, fin = 0;
    if (m->mise_de_cote) mep_fin_de_cote(m);
    if (m->pixels) {                                     /* RF90 : ses lignes à leur place, la page reprend à côté */
        flottants_poser(m, m->y);
        if (!m->nb_mises || !(m->flot[0] = (struct Ligne *)reserve_prendre(m->reserve, (unsigned long)m->nb_mises *
                                                                                        sizeof(struct Ligne)))) {
            m->nb_mises = 0;
            return;
        }
        decalage = m->mises[0].y - m->mises_y;
        for (i = 0; i < m->nb_mises; i++) {
            struct Ligne *l = &m->flot[0][i];
            *l = m->mises[i];
            l->y -= decalage;
            for (k = 0; k < l->nb; k++) {
                struct Morceau *d = &l->morceaux[k];
                if (d->style & STYLE_FOND)
                    d->n = (unsigned short)(d->x >= largeur ? 0 : d->x + d->n > largeur ? largeur - d->x : d->n);
            }
            if (!i || l->y + l->hauteur > m->bas_flot[0]) m->bas_flot[0] = l->y + l->hauteur;
        }
        {                                                /* S200 : les fonds de ce qu'elle contient s'y arrêtent aussi ; le sien, dessous, va jusqu'à sa fin */
            struct BandeFond *b, *c, *derniere = m->derniere_bande;
            for (b = m->bande_cote ? m->bande_cote->suivante : m->bandes; b; b = b->suivante) {
                if (b->y >= 0) b->y -= decalage;
                if (b->x + b->l > largeur) b->l = (short)(largeur > b->x ? largeur - b->x : 0);
            }
            if (couleur && couleur != m->fond_page) {
                mep_bande_poser(m, couleur, 0, largeur, m->mises_y, -1);
                c = m->derniere_bande;
                if (c != derniere) {
                    m->bande_colonne = c;
                    if (derniere != m->bande_cote) {     /* avant ceux de son contenu */
                        struct BandeFond **debut = m->bande_cote ? &m->bande_cote->suivante : &m->bandes;
                        derniere->suivante = 0;
                        m->derniere_bande = derniere;
                        c->suivante = *debut;
                        *debut = c;
                    }
                }
            }
        }
        m->nb_flot[0] = m->nb_mises;
        m->suite_flot[0] = 0;
        m->cote = 0;
        m->nb_mises = 0;
        m->y = m->mises_y;
        m->espace_avant = 0;
        m->haut_de_case = 1;
        return;
    }
    /* les vides en tête de la colonne (la marge d'un tableau en haut d'une case) ne comptent pas */
    decalage = m->nb_mises ? m->mises[0].y - m->mises_y : 0;
    for (i = 0; i < m->nb_mises; i++) {
        m->mises[i].y -= decalage;
        struct Ligne *l = &m->mises[i];
        /* RF7 : son rang (ligne_de_colonne le lit dans y, en hauteurs de ligne normales) : un de plus que la
           précédente, plus les vides entre elles ; une petite ligne (19 pixels sur 23) n'est plus prise pour le
           rang d'avant, et sautée. */
        {
            long ecart = l->y - m->mises_y - fin;
            fin = l->y - m->mises_y + l->hauteur;
            rang += 1 + (ecart > 0 ? (ecart + hl / 2) / hl : 0);
            l->y = m->mises_y + rang * hl;
        }
        for (k = 0; k < l->nb; k++) {                    /* les bandes de fond s'arrêtent à la colonne */
            struct Morceau *d = &l->morceaux[k];
            if (!(d->style & STYLE_FOND)) continue;
            d->n = (unsigned short)(d->x >= largeur ? 0 : d->x + d->n > largeur ? largeur - d->x : d->n);
        }
        m->colonne[i] = *l;
    }
    m->nb_colonne = m->nb_mises;
    m->colonne_suivante = 0;
    m->colonne_y = m->mises_y;
    m->colonne_rang = 0;
    m->colonne_fin = 0;                                  /* RF38 : pas une image */
    m->nb_mises = 0;
    m->y = m->mises_y;                                   /* la page reprend à côté de la colonne */
    m->espace_avant = 0;
    m->haut_de_case = 1;
    m->vides.fond = m->vides.x = m->vides.d = m->vides.bord = 0;
    m->vides.niveau = -1;
}

void mep_fond_suite(struct MiseEnPage *m, int couleur, int x, int d)
{
    const struct BandeFond *avant = m->derniere_bande;
    if (!m->pixels || !couleur || couleur == m->fond_page) return;
    mep_bande_poser(m, couleur, x, d, m->y, -1);
    if (m->derniere_bande != avant) m->bande_suite = m->derniere_bande;
}

void mep_fin_colonne(struct MiseEnPage *m)
{
    placer_mot(m);
    vider_bande(m);
    finir_ligne(m);
    m->espace = 0;
    if (m->pixels) {                                     /* RF90 */
        flottants_poser(m, 0x7FFFFFFFL);
        if (m->bas_flot[0] > m->y) m->y = m->bas_flot[0];
        if (m->bande_colonne) m->bande_colonne->h = m->y - m->bande_colonne->y;
        if (m->bande_suite) m->bande_suite->h = m->y - m->bande_suite->y;
        m->bande_colonne = m->bande_suite = 0;
        return;
    }
    sauter_vides(m);
    while (m->nb_colonne && !m->pleine) {               /* la colonne plus haute que la page à côté */
        if (ligne_de_colonne(m, 0)) ranger(m, LIGNE_TEXTE, 0, 0, 0);
        else if (m->nb_colonne) vide(m);
    }
}

/* RF38 : la hauteur de l'image dont les nb lignes sont les tranches, une par ligne dans l'ordre depuis la première
   (une vignette flottante), si elle a plus d'une tranche ; 0 sinon. */
static int hauteur_vignette(const struct MiseEnPage *m, const struct Ligne *lignes, int nb)
{
    int i, k, n = -1, h;
    if (nb < 2 || !m->hauteur_image || lignes[0].y != 0) return 0;
    for (i = 0; i < nb; i++) {
        int vue = 0;
        for (k = 0; k < lignes[i].nb; k++) {
            const struct Morceau *d = &lignes[i].morceaux[k];
            if (d->style & STYLE_FOND) continue;
            if (!(d->style & STYLE_IMAGE) || (n >= 0 && d->n != n) || d->reserve_ != i || vue) return 0;
            n = d->n;
            vue = 1;
        }
        if (!vue) return 0;
    }
    h = m->hauteur_image(m->ctx_image, (unsigned)n);
    return h > m->g->hauteur_ligne ? h : 0;
}

int mep_flottant(struct MiseEnPage *m, const struct Ligne *lignes, int nb, int cote, int x)
{
    int i, attente;
    long y;
    if (m->mise_de_cote || m->nb_mises || m->pleine || nb <= 0 || nb > MEP_FLOTTANT) return 0;   /* RF25 : une zone aussi */
    if (cote == 1 ? m->nb_colonne != 0 : m->nb_droite != 0) return 0;
    placer_mot(m);
    vider_bande(m);
    finir_ligne(m);
    m->espace = 0;
    /* Le flottant commence après les vides en attente, qui ne comptent pas dans ses rangs (ils se fondent avec ceux
       que demandera le bloc suivant, comme les marges de deux paragraphes). */
    attente = (m->sortie ? m->nb_lignes : m->posees) ? m->espace_avant : 0;   /* RF25 : une zone compte ses lignes */
    y = m->y + (long)attente * m->g->hauteur_ligne;
    if (cote == 1) {
        for (i = 0; i < nb; i++) {
            m->colonne[i] = lignes[i];
            m->colonne[i].y = y + lignes[i].y;
        }
        m->colonne_y = y;
        m->nb_colonne = nb;
        m->colonne_suivante = 0;
        m->colonne_rang = -attente;
        m->cote = 1;
        m->cote_x = x;
        m->colonne_px = 0;                               /* RF38 */
        m->colonne_fin = hauteur_vignette(m, lignes, nb);
    } else {
        for (i = 0; i < nb; i++) {
            m->droite_l[i] = lignes[i];
            m->droite_l[i].y = y + lignes[i].y;
        }
        m->droite_y = y;
        m->nb_droite = nb;
        m->droite_suivante = 0;
        m->droite_rang = -attente;
        m->droite_x = x;
        m->droite_px = 0;                                /* RF38 */
        m->droite_fin = hauteur_vignette(m, lignes, nb);
    }
    m->nb_flottants++;                               /* RF32 */
    return 1;
}

void mep_marge_vignette(struct MiseEnPage *m, int cote, int px)
{
    if (px <= 0 || px >= 4000) return;
    if (m->pixels) {                                     /* RF90 */
        m->bas_flot[cote == 1 ? 0 : 1] += px;
        return;
    }
    if (cote == 1 && m->colonne_fin) m->colonne_fin += px;
    if (cote == 2 && m->droite_fin) m->droite_fin += px;
}

/* Pose les lignes des flottants qui restent, seules (avec la bande du fond). gauche, droite : lesquels. */
static void finir_flottants(struct MiseEnPage *m, int gauche, int droite)
{
    placer_mot(m);
    vider_bande(m);
    finir_ligne(m);
    m->espace = 0;
    if (m->pixels) {                                     /* RF90 : sous eux */
        long bas = gauche && m->cote ? m->bas_flot[0] : 0;
        if (droite && m->bas_flot[1] > bas) bas = m->bas_flot[1];
        if (bas > m->y + m->espace_avant) {
            bandes_dater(m);
            m->espace_avant = 0;
            m->y = bas;
        }
        flottants_poser(m, m->y);
        if (gauche) m->cote = 0;
        return;
    }
    if (m->sortie) {                                 /* RF25 : une zone, ses vides à côté d'eux comme sur la page */
        int v = m->nb_lignes ? m->espace_avant : 0;
        m->espace_avant = 0;
        while ((v > 0 || (gauche && m->cote && m->nb_colonne) || (droite && m->nb_droite)) && !m->pleine) {
            envoyer(m, 0, 0, 0);
            m->nb_lignes++;
            v--;
        }
        if (gauche) m->cote = m->nb_colonne ? m->cote : 0;
        return;
    }
    sauter_vides(m);
    while (((gauche && m->cote && m->nb_colonne) || (droite && m->nb_droite)) && !m->pleine) {
        if (ligne_de_colonne(m, 0) || ligne_de_droite(m, 0)) ranger(m, LIGNE_TEXTE, 0, 0, 0);
        else vide(m);
    }
    if (gauche) m->cote = m->nb_colonne ? m->cote : 0;
}

void mep_fin_flottant(struct MiseEnPage *m)
{
    if (m->pixels) {
        finir_flottants(m, 1, 1);
        flottants_poser(m, 0x7FFFFFFFL);
        return;
    }
    if ((m->cote && m->nb_colonne) || m->nb_droite) finir_flottants(m, 1, 1);
}

unsigned short mep_nb_flottants(const struct MiseEnPage *m)
{
    return m->nb_flottants;
}

int mep_flottant_gauche(const struct MiseEnPage *m)
{
    return m->cote == 1 && flottant_actif(m) ? m->cote_x : -1;
}

void mep_degager(struct MiseEnPage *m, int gauche, int droite)
{
    if (m->pixels) {                                     /* RF90 */
        int a = m->cote == 1 && flottant_actif(m) && gauche < m->cote_x, b = flottant_droite_actif(m) && droite > m->droite_x;
        if (a || b) finir_flottants(m, a, b);
        return;
    }
    int g = m->cote == 1 && m->nb_colonne && gauche < m->cote_x;
    int d = m->nb_droite && droite > m->droite_x;
    if (g || d) finir_flottants(m, g, d);
}

const struct Ligne *mep_ligne(const struct MiseEnPage *m, unsigned long i)
{
    if (i >= m->nb_lignes) return 0;
    return &m->paquets[i / MEP_PAQUET][i % MEP_PAQUET];
}

unsigned long mep_ligne_a(const struct MiseEnPage *m, long y)
{
    unsigned long bas = 0, haut = m->nb_lignes;
    if (m->pixels) {                                     /* RF90 : la première dont le bas dépasse y ; des lignes se chevauchent */
        while (bas < haut) {
            unsigned long milieu = (bas + haut) / 2;
            if (mep_ligne(m, milieu)->y + m->haut_max <= y) bas = milieu + 1;
            else haut = milieu;
        }
        while (bas < m->nb_lignes && mep_ligne(m, bas)->y + mep_ligne(m, bas)->hauteur <= y) bas++;
        return bas;
    }
    while (bas < haut) {
        unsigned long milieu = (bas + haut) / 2;
        const struct Ligne *l = mep_ligne(m, milieu);
        if (l->y + l->hauteur <= y) bas = milieu + 1;  /* la hauteur de chaque ligne (S42) */
        else haut = milieu;
    }
    return bas;
}

long mep_hauteur(const struct MiseEnPage *m)
{
    return m->y;
}
