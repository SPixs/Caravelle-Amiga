/* svg.h : les images SVG simples (RF88, sonde S159) : drapeaux, icônes, logos à formes pleines.
 *
 * Sont dessinés : path (toutes les commandes), rect, circle, ellipse, polygon, polyline et line, dans leurs <g> ou par <use>, avec fill,
 * stroke (traits sans pointillés), fill-rule, les opacités, transform, et les règles d'un <style> à une seule classe ou balise ; les
 * dégradés (linearGradient, radialGradient) et les masques (S170). Le reste (texte, filtres, images, animations) est sauté. Tout est en entiers : le même dessin sur l'Amiga et sur le PC. L'appelant
 * donne la mémoire de travail. */
#ifndef SVG_H
#define SVG_H

int svg_signature(const unsigned char *o, unsigned long n);   /* « <svg », après un prologue XML et des commentaires */
/* La taille que l'image se donne (width et height, sinon viewBox, sinon 300 × 150). Rend 0 sans balise <svg> complète. */
int svg_dimensions(const unsigned char *o, unsigned long n, int *largeur, int *hauteur);
int svg_proportions(const unsigned char *o, unsigned long n, int *largeur, int *hauteur);   /* S171 : de son viewBox, le grand côté mis à 16 000 */
unsigned long svg_travail(int largeur, int hauteur);
/* L'image en largeur × hauteur pixels RVB24, une rangée tous les pas octets, sur la couleur fond ; travail : svg_travail octets,
   alignés. Rend 0 si le fichier est illisible. */
int svg_dessiner(const unsigned char *o, unsigned long n, int largeur, int hauteur, const unsigned char *fond, void *travail,
                 unsigned char *rvb, long pas);
#endif
