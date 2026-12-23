/* latin1.c : du texte UTF-8 (entrée) en Latin-1 (sortie), comme Caravelle l'écrit (caracteres.h : lettres latines
 * étendues, grec et cyrillique translittérés, traits de cadre et flèches en symboles (RF2), le reste en « ? »), pour
 * comparer le texte de Chrome au sien (S90).
 *
 *   latin1 < texte-utf8 > texte-latin1 */
#include <stdio.h>
#include "caracteres.h"
#include "symboles.h"

int main(void)
{
    struct Decodeur d;
    int c;
    decodeur_ouvrir(&d, CODAGE_UTF8);
    while ((c = getchar()) != EOF) {
        long p = decodeur_octet(&d, (unsigned char)c);
        char o[4];
        int n, i;
        if (p == CARACTERE_INCOMPLET) continue;
        if (p < 0x80) {
            putchar((int)p);
            continue;
        }
        if ((n = symbole_de((unsigned long)p))) {           /* RF2 : comme le texte de la page */
            putchar(n);
            continue;
        }
        n = latin1_ecrire((unsigned long)p, o);
        if (n == LATIN1_INCONNU) putchar('?');
        else for (i = 0; i < n; i++) putchar((unsigned char)o[i]);
    }
    return 0;
}
