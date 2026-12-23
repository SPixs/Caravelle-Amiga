/* source.h : les images dont l'adresse porte les octets (sonde S160) : « data:…;base64,… », « data:image/svg+xml,… », et le <svg>
 * de la page que le moteur d'Horizon note « svg:#rrvvbb;<svg… » (la couleur : celle du texte, pour currentColor). */
#ifndef SOURCE_H
#define SOURCE_H
unsigned long source_taille(const char *src);            /* octets au plus, 0 pour une adresse ordinaire */
unsigned long source_ecrire(const char *src, unsigned char *o);   /* rend les octets écrits */
#endif
