/* horizon.c : le cadre de Caravelle par le contrat de Rivage UI 0.99 (horizon.h, G5, sonde S78) : celui de la fenêtre de Rivage Horizon, ou celui que
   cadre.c remplit dans une fenêtre d'Intuition en vraies couleurs (S166). La vue (src/vue.c) garde la logique (outils, champ, barres, page) et choisit son
   dessin. Sur Horizon, la disposition suit l'exemple Compass de Rivage : titre de 48 pixels, rangée d'outils de 64, bande d'état de 40, deux rails de 24 ;
   sur un Workbench, dont l'écran est souvent plus petit, elle est plus ramassée. Coordonnées : celles de la fenêtre, qui sont aussi celles de la surface. */
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#define SCALE 1
#define DEPTH 8
#include "rivage_ui.h"
#include "horizon.h"
#include "cadre.h"
#include "rvb.h"
#if !RIVAGE_UI_HAS_HORIZON || !RIVAGE_UI_HAS_HORIZON_TOOL
#error "Caravelle demande Rivage UI 0.99 (rivage_ui_horizon.h avec ui_horizon_content et ui_horizon_tool)"
#endif

/* Les mesures du cadre : le bord gauche, le haut de la rangée d'outils, sa hauteur, celle de la bande d'état, la largeur d'une barre ; le premier outil, son
   côté et l'écart d'un outil au suivant ; le globe et le champ d'adresse, et sa hauteur. */
struct Mesures { short x, titre, rangee, bande, rail, outil_x, outil, pas, globe, champ, champ_h, droite; };
static const struct Mesures sur_horizon = {0, UI_H_TITLE, 64, 40, UI_H_RAIL, 14, 42, 48, 219, 254, 44, 66};
static const struct Mesures sur_workbench = {0, 0, 46, 28, 18, 8, 36, 40, 174, 206, 34, 48};
static struct Mesures m;
static short onglets;                                    /* la hauteur de la rangée d'onglets, sous les outils ; 0 sans */
static char bande_texte[160];                            /* ce que la bande d'état montre, une fois peinte dans une fenêtre d'Intuition */
static int bande_peinte, bande_https;

static UiHorizon client;
static UiHorizonSurface surface;

static int longueur(const char *t)
{
    int n = 0;
    while (t[n]) n++;
    return n;
}

struct Window *horizon_ouvrir(ULONG idcmp, int largeur, int hauteur)
{
    client = (UiHorizon){0};
    surface = (UiHorizonSurface){0};
    if (!ui_horizon_open(&client, UI_H_CARAVELLE, largeur, hauteur, 704, 424, idcmp)) return NULL;
    client.api->surface(client.handle, &surface);
    m = sur_horizon;
    onglets = 0;
    return client.win;
}

int horizon_dans(struct Window *f)
{
    if (!rvb_ouvrir(f->WScreen, f->Width, f->Height)) return 0;
    client = (UiHorizon){0};
    client.api = cadre_ouvrir(f, &client.handle);
    client.win = f;
    client.api->surface(client.handle, &surface);
    m = sur_workbench;
    onglets = 0;
    bande_peinte = 0;
    m.x = f->BorderLeft;
    m.titre = f->BorderTop;
    m.outil_x = (short)(m.outil_x + m.x);
    m.globe = (short)(m.globe + m.x);
    m.champ = (short)(m.champ + m.x);
    return 1;
}

void horizon_lettres(const struct Gabarit *g, const struct TextFont *f)
{
    cadre_lettres(g, f);
}

void horizon_fermer(void)
{
    ui_horizon_close(&client);
    rvb_fermer();
    surface = (UiHorizonSurface){0};
}

int horizon_actif(void)
{
    return client.handle != NULL;
}

struct IntuiMessage *horizon_message(int *suite)
{
    struct IntuiMessage *m = client.api->next(client.handle);
    if (!m) return NULL;
    LONG action = client.api->event(client.handle, m);
    *suite = action == UI_H_HANDLED ? 1 : action == UI_H_REDRAW ? 2 : action == UI_H_CLOSE || action == UI_H_ERROR ? 3 : 0;
    return m;
}

int horizon_surface(void)
{
    return client.api->surface(client.handle, &surface) != 0;
}

const UiHorizonSurface *horizon_pixels(void)
{
    return &surface;
}

/* La zone utile de Rivage UI (sur Horizon, colonne 1 à l'avant-dernière : le filet de la fenêtre, trouvé en S78), moins les deux barres. */
UiScrollLayout horizon_disposition(void)
{
    if (m.rail == UI_H_RAIL) return ui_horizon_layout(ui_horizon_content(&surface, m.rangee + onglets, m.bande));
    Rect r = {m.x, (short)(m.titre + m.rangee + onglets), (short)(surface.width - m.x), (short)(surface.height - m.titre - m.rangee - onglets - m.bande)};
    UiScrollLayout l = {.page = r};
    if (r.w <= 4 * m.rail || r.h <= 4 * m.rail) return l;
    l.page.w = (short)(r.w - m.rail);
    l.page.h = (short)(r.h - m.rail);
    l.vertical = (Rect){(short)(r.x + l.page.w), r.y, m.rail, l.page.h};
    l.horizontal = (Rect){r.x, (short)(r.y + l.page.h), l.page.w, m.rail};
    l.corner = (Rect){l.vertical.x, l.horizontal.y, m.rail, m.rail};
    return l;
}

void horizon_onglets(int hauteur) { onglets = (short)hauteur; }

int horizon_bande(void) { return m.bande; }

void horizon_barre_regler(UiScroll *s, Rect r, int horizontale, int position, int visible, int total, int pas)
{
    s->unit = m.rail;
    ui_scroll_set(s, r, horizontale, position, visible, total, pas);
}

void horizon_presenter(Rect r)
{
    client.api->present(client.handle, r);
}

void horizon_tout_presenter(void)
{
    Rect r = {0, 0, (short)surface.width, (short)surface.height};
    client.api->present(client.handle, r);
}

void horizon_titre(const char *titre)
{
    Rect r = {0, 0, (short)surface.width, UI_H_TITLE};
    if (m.rail != UI_H_RAIL) return;                     /* celui d'Intuition */
    client.api->title(client.handle, titre);
    client.api->present(client.handle, r);
}

enum { MENU = 4 };                                       /* son rang ; à droite du champ */
static int menu_presse;

Rect horizon_outil(int rang)
{
    if (rang == MENU) return (Rect){(short)(surface.width - m.droite + 8), (short)(m.titre + (m.rangee - m.outil) / 2), m.outil, m.outil};
    Rect r = {(short)(m.outil_x + m.pas * rang), (short)(m.titre + (m.rangee - m.outil) / 2), m.outil, m.outil};
    return r;
}

Rect horizon_champ(void)
{
    Rect r = {m.champ, (short)(m.titre + (m.rangee - m.champ_h) / 2), (short)(surface.width - m.champ - m.droite), m.champ_h};
    return r;
}

/* Trois traits : Rivage UI n'a pas ce pictogramme. */
static void menu_dessiner(void)
{
    Rect r = horizon_outil(MENU), trait = {(short)(r.x + (r.w - 18) / 2), (short)(r.y + r.h / 2 - 7), 18, 2};
    client.api->card(client.handle, r, menu_presse ? surface.selected : 0xffffffUL);
    for (; trait.y < r.y + r.h / 2 + 6; trait.y = (short)(trait.y + 6)) client.api->fill(client.handle, trait, surface.title);
}

void horizon_outils(int presse, int peut_reculer, int peut_avancer, int en_cours)
{
    static const int icones[4] = {UI_H_BACK, UI_H_FORWARD, UI_H_RELOAD, UI_H_HOME};
    Rect rangee = {0, m.titre, (short)(m.champ - 4), m.rangee};
    int k;
    client.api->fill(client.handle, rangee, surface.paper);
    for (k = 0; k < 4; k++) {
        Rect r = horizon_outil(k);
        int actif = k == 0 ? peut_reculer : k == 1 ? peut_avancer : 1;
        int icone = k == 2 && en_cours ? UI_H_STOP : icones[k];
        ui_horizon_tool(&client, &surface, r, icone, presse == k + 1, actif);   /* inactif : à plat (S78) */
    }
    client.api->icon(client.handle, UI_H_GLOBE, m.globe, m.titre + (m.rangee - 24) / 2);
    client.api->present(client.handle, rangee);
    if (menu_presse != (presse == MENU + 1)) {
        menu_presse = !menu_presse;
        menu_dessiner();
        client.api->present(client.handle, horizon_outil(MENU));
    }
}

void horizon_champ_dessiner(UiEdit *edition, char *texte, int actif)
{
    Rect fond = {(short)(m.champ - 4), m.titre, (short)(surface.width - m.champ + 4), m.rangee};
    client.api->fill(client.handle, fond, surface.paper);
    client.api->field(client.handle, horizon_champ(), edition, texte, longueur(texte), actif);
    menu_dessiner();
    client.api->present(client.handle, fond);
}

void horizon_champ_pointer(UiEdit *edition, const char *texte, int x)
{
    client.api->point(edition, texte, longueur(texte), x - m.champ - (m.rail == UI_H_RAIL ? 14 : 12));
}

/* La bande d'état : le voilier à gauche, le texte, le cadenas d'une page en HTTPS, la jauge. Sans total connu, un
   rail vide où un segment avance au rythme du minuteur (phase), sans pourcentage inventé. */
void horizon_etat(const char *texte, int https, LONG fait, LONG total, int phase)
{
    int w = surface.width, h = surface.height, cy = h - m.bande / 2, i = m.x + (m.rail == UI_H_RAIL ? 15 : 8);
    Rect bande = {0, (short)(h - m.bande), (short)w, m.bande};
    Rect jauge = {(short)(w - 174), (short)(cy - 3), 150, 6}, montre = bande;
    int entiere = m.rail == UI_H_RAIL || !bande_peinte || bande_https != https, meme = 1, k;
    for (k = 0; k < (int)sizeof(bande_texte) - 1 && texte[k]; k++) meme &= bande_texte[k] == texte[k], bande_texte[k] = texte[k];
    meme &= !bande_texte[k];
    bande_texte[k] = 0;
    bande_peinte = 1;
    bande_https = https;
    if (entiere) {
        client.api->fill(client.handle, bande, surface.rail);
        client.api->icon(client.handle, UI_H_SAIL, i, cy - 12);
    } else if (meme) {                                   /* S166 : la jauge avance souvent, le reste rarement */
        montre = jauge;
    } else {
        montre.x = (short)(i + 35);
        montre.w = (short)(w - i - 35 - 238);
        client.api->fill(client.handle, montre, surface.rail);
    }
    if (entiere || !meme) client.api->label(client.handle, UI_H_SMALL, texte, i + 35, cy, w - i - 35 - 240, 0xffffffUL);
    if (https && entiere) {
        Rect carte = {(short)(w - 222), (short)(cy - 15), 32, 30};
        if (m.bande < 34) carte.y = (short)(cy - 13), carte.h = 26;
        client.api->card(client.handle, carte, surface.soft);
        client.api->icon(client.handle, UI_H_LOCK, w - 218, cy - 12);
    }
    if (total > 0) {
        client.api->meter(client.handle, jauge, (ULONG)(fait < 0 ? 0 : fait > total ? total : fait), (ULONG)total,
                          surface.light);
    } else {
        client.api->meter(client.handle, jauge, 0, 0, surface.light);
        if (total < 0) {
            Rect segment = {(short)(jauge.x + (phase * 6) % (jauge.w - 30)), jauge.y, 30, jauge.h};
            client.api->fill(client.handle, segment, surface.light);
        }
    }
    client.api->present(client.handle, montre);
    if (!entiere && !meme) client.api->present(client.handle, jauge);
}

void horizon_barre(UiScroll *s, int force)
{
    client.api->scroll(client.handle, s, force);
}

void horizon_remplir(Rect r, ULONG rvb)
{
    client.api->fill(client.handle, r, rvb);
}

void horizon_lettre(const char *t, int x, int milieu, int limite, ULONG rvb)
{
    client.api->label(client.handle, UI_H_SMALL, t, x, milieu, limite, rvb);
}

void horizon_police(struct PoliceDessin *d, const struct TextFont *f)
{
    d->hauteur = f->tf_YSize;
    d->base = f->tf_Baseline;
    d->premier = f->tf_LoChar;
    d->dernier = f->tf_HiChar;
    d->largeur_fixe = f->tf_XSize;
    d->gras = f->tf_BoldSmear;
    d->modulo = f->tf_Modulo;
    d->bande = (const unsigned char *)f->tf_CharData;
    d->position = (const unsigned short *)f->tf_CharLoc;
    d->chasse = (const short *)f->tf_CharSpace;
    d->approche = (const short *)f->tf_CharKern;
    d->suite = NULL;                                     /* RF40 : une police d'un seul fichier */
}
