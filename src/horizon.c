/* horizon.c : la fenêtre de Caravelle sur Rivage Horizon (horizon.h, G5, sonde S78). Tout ce qui touche au contrat
   de Rivage UI 0.99 est ici ; la vue (src/vue.c) garde la logique (outils, champ, barres, page) et choisit son
   dessin. La disposition suit l'exemple Compass de Rivage : titre de 48 pixels, rangée d'outils de 64, bande d'état
   de 40, deux rails de 24. Coordonnées : celles de la fenêtre, qui sont aussi celles de la surface. */
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#define SCALE 1
#define DEPTH 8
#include "rivage_ui.h"
#include "horizon.h"
#if !RIVAGE_UI_HAS_HORIZON || !RIVAGE_UI_HAS_HORIZON_TOOL
#error "Caravelle demande Rivage UI 0.99 (rivage_ui_horizon.h avec ui_horizon_content et ui_horizon_tool)"
#endif

#define TITRE UI_H_TITLE
#define RANGEE 64                                        /* la rangée d'outils, sous le titre */
#define BANDE 40                                         /* la bande d'état, en bas */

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
    return client.win;
}

void horizon_fermer(void)
{
    ui_horizon_close(&client);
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

/* La zone utile de Rivage UI (colonne 1 à l'avant-dernière : le filet de la fenêtre, trouvé en S78), moins les
   deux rails. */
UiScrollLayout horizon_disposition(void)
{
    return ui_horizon_layout(ui_horizon_content(&surface, RANGEE, BANDE));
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
    Rect r = {0, 0, (short)surface.width, TITRE};
    client.api->title(client.handle, titre);
    client.api->present(client.handle, r);
}

Rect horizon_outil(int rang)
{
    Rect r = {(short)(14 + 48 * rang), (short)(TITRE + 11), 42, 42};
    return r;
}

Rect horizon_champ(void)
{
    Rect r = {254, (short)(TITRE + 10), (short)(surface.width - 270), 44};
    return r;
}

void horizon_outils(int presse, int peut_reculer, int peut_avancer, int en_cours)
{
    static const int icones[4] = {UI_H_BACK, UI_H_FORWARD, UI_H_RELOAD, UI_H_HOME};
    Rect rangee = {0, TITRE, 250, RANGEE};
    int k;
    client.api->fill(client.handle, rangee, surface.paper);
    for (k = 0; k < 4; k++) {
        Rect r = horizon_outil(k);
        int actif = k == 0 ? peut_reculer : k == 1 ? peut_avancer : 1;
        int icone = k == 2 && en_cours ? UI_H_STOP : icones[k];
        ui_horizon_tool(&client, &surface, r, icone, presse == k + 1, actif);   /* inactif : à plat (S78) */
    }
    client.api->icon(client.handle, UI_H_GLOBE, 219, TITRE + 20);
    client.api->present(client.handle, rangee);
}

void horizon_champ_dessiner(UiEdit *edition, char *texte, int actif)
{
    Rect fond = {250, TITRE, (short)(surface.width - 250), RANGEE};
    client.api->fill(client.handle, fond, surface.paper);
    client.api->field(client.handle, horizon_champ(), edition, texte, longueur(texte), actif);
    client.api->present(client.handle, fond);
}

void horizon_champ_pointer(UiEdit *edition, const char *texte, int x)
{
    client.api->point(edition, texte, longueur(texte), x - horizon_champ().x - 14);
}

/* La bande d'état : le voilier à gauche, le texte, le cadenas d'une page en HTTPS, la jauge. Sans total connu, un
   rail vide où un segment avance au rythme du minuteur (phase), sans pourcentage inventé. */
void horizon_etat(const char *texte, int https, LONG fait, LONG total, int phase)
{
    int w = surface.width, h = surface.height;
    Rect bande = {0, (short)(h - BANDE), (short)w, BANDE};
    Rect jauge = {(short)(w - 174), (short)(h - 23), 150, 6};
    client.api->fill(client.handle, bande, surface.rail);
    client.api->icon(client.handle, UI_H_SAIL, 15, h - 32);
    client.api->label(client.handle, UI_H_SMALL, texte, 50, h - 20, w - 50 - 240, 0xffffffUL);
    if (https) {
        Rect carte = {(short)(w - 222), (short)(h - 35), 32, 30};
        client.api->card(client.handle, carte, surface.soft);
        client.api->icon(client.handle, UI_H_LOCK, w - 218, h - 32);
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
    client.api->present(client.handle, bande);
}

void horizon_barre(UiScroll *s, int force)
{
    client.api->scroll(client.handle, s, force);
}

void horizon_remplir(Rect r, ULONG rvb)
{
    client.api->fill(client.handle, r, rvb);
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
