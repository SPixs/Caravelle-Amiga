/* symboles.h : les traits de cadre, les flèches, les pavés et « … » que Caravelle dessine lui-même (RF2, sonde S91).
 *
 * Les polices Amiga n'ont que le Latin-1 ; ses codes 0x80 à 0x9F n'y sont jamais écrits (caracteres.c). Dans le texte
 * de la page, vingt-neuf d'entre eux sont des symboles, dessinés dans leur case par le cœur (peinture.c, Horizon) et
 * par graphics.library (src/vue.c, Classic et Studio) d'après les mêmes traits, décrits ici :
 *   0x81 à 0x8F : un trait de cadre (U+2500 à U+257F) par ses bras, bits SYMBOLE_HAUT à SYMBOLE_DROITE (le double,
 *                 le gras, les arrondis et les pointillés ramenés au trait simple) ;
 *   0x90 à 0x97 : les flèches ← ↑ → ↓ ↖ ↗ ↘ ↙ ;
 *   0x98 à 0x9C : les pavés █ ▀ ▄ ▌ ▐ ;
 *   0x9E, 0x9F : les deux moitiés de ☰, le bouton d'un menu (RF83, page.c) ;
 *   0x9D : les points de suspension « … », dans le préformaté seulement (où « ... » décalerait les colonnes ;
 *          ailleurs, « ... » comme avant ; html.c).
 * Un symbole a la chasse du chiffre « 0 » de sa police (gabarit_symboles) ; sa case va du haut au bas de la ligne,
 * pour que les traits de deux lignes se raccordent. */
#ifndef SYMBOLES_H
#define SYMBOLES_H

#define SYMBOLE_PREMIER 0x81
#define SYMBOLE_DERNIER 0x9F
#define SYMBOLE_POINTS 0x9D
#define SYMBOLE_MENU 0x9E
#define SYMBOLE_HAUT 1
#define SYMBOLE_BAS 2
#define SYMBOLE_GAUCHE 4
#define SYMBOLE_DROITE 8
#define SYMBOLE_FLECHES 0x90
#define SYMBOLE_PAVES 0x98

#define EST_SYMBOLE(c) ((unsigned char)(c) >= SYMBOLE_PREMIER && (unsigned char)(c) <= SYMBOLE_DERNIER)

/* Le code du symbole de ce point de code, ou 0 (« … » : voir SYMBOLE_POINTS). */
int symbole_de(unsigned long point);

/* Le texte ASCII qui le remplace là où il ne peut pas être dessiné (titre de la fenêtre), 1 à 3 caractères écrits
   dans sortie, rendus en nombre ; c lui-même s'il n'est pas un symbole. */
int symbole_ascii(char c, char sortie[3]);

/* Un trait : un rectangle plein (x0 <= x1, y0 <= y1, bords compris) ou un segment de (x0, y0) à (x1, y1). */
struct SymboleTrait {
    short x0, y0, x1, y1;
    unsigned char segment;
};
#define SYMBOLE_TRAITS_MAX 4

/* Les traits du symbole c dans une case de w × h pixels (origine en haut à gauche) ; rend leur nombre. */
int symbole_traits(unsigned char c, int w, int h, struct SymboleTrait t[SYMBOLE_TRAITS_MAX]);
#endif
