/* panneau.h : une liste posée par-dessus la page, dont on prend une ligne à la souris ou au clavier : les options d'un menu
 * déroulant, les commandes de Caravelle. Dessinée par le cadre (écrans en vraies couleurs) ou par graphics.library, sans
 * fenêtre de plus. Un seul panneau à la fois. */
#ifndef CARAVELLE_PANNEAU_H
#define CARAVELLE_PANNEAU_H
struct Vue;
/* La ligne de ce rang, écrite dans t (taille octets) : 0 s'il n'y en a pas. */
typedef int (*PanneauLigne)(void *ctx, int rang, char *t, int taille);
/* Ouvre la liste sous le rectangle (x, y, l, h) de la fenêtre, ou au-dessus s'il manque de place ; choix : la ligne prise au départ. 0 si elle est vide. */
int panneau_ouvrir(struct Vue *v, int x, int y, int l, int h, PanneauLigne ligne, void *ctx, int choix);
int panneau_ouvert(void);
void panneau_dessiner(struct Vue *v);           /* de nouveau, quand la page a été peinte dessous */
void panneau_fermer(void);                      /* la page reste à redessiner */
enum { PANNEAU_GARDE = -1, PANNEAU_LAISSE = -2, PANNEAU_AILLEURS = -3 };
/* Un message de la fenêtre pendant qu'il est ouvert : le rang pris, PANNEAU_GARDE (le message est pour lui), PANNEAU_LAISSE (fermé sans choix),
   PANNEAU_AILLEURS (ce message ne le concerne pas). Il reste à fermer après un choix. */
int panneau_message(struct Vue *v, ULONG classe, UWORD code, int x, int y);
#endif
