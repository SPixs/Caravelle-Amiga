/* Produit par outils/essais_webp_sans_perte.py (RC4) : les WebP sans perte de tests/pages/webp/ (sp*) et la
   somme de contrôle des pixels R, V, B, A décodés par Pillow ; les canaux alpha compressés (alph*) : place
   et longueur du flux VP8L dans le fichier, filtre, somme des valeurs alpha décodées par Pillow. */
struct EssaiSansPerte {
    const char *nom, *fichier;
    int largeur, hauteur;
    unsigned long somme;
};

static const struct EssaiSansPerte essais_sans_perte[] = {
    {"uni", "tests/pages/webp/sp01-uni.webp", 16, 16, 0x04D84700UL},
    {"degrade", "tests/pages/webp/sp02-degrade.webp", 61, 43, 0xA810E5BCUL},
    {"2-couleurs", "tests/pages/webp/sp03-2-couleurs.webp", 37, 29, 0x7E993577UL},
    {"4-couleurs", "tests/pages/webp/sp04-4-couleurs.webp", 41, 23, 0x28B0579BUL},
    {"16-couleurs", "tests/pages/webp/sp05-16-couleurs.webp", 53, 31, 0x194E9975UL},
    {"200-couleurs", "tests/pages/webp/sp06-200-couleurs.webp", 47, 35, 0x29B97487UL},
    {"bruit", "tests/pages/webp/sp07-bruit.webp", 64, 48, 0x4CDB2963UL},
    {"alpha", "tests/pages/webp/sp08-alpha.webp", 59, 41, 0xF9058B2AUL},
    {"alpha-nul-exact", "tests/pages/webp/sp09-alpha-nul-exact.webp", 45, 33, 0xC8F176DCUL},
    {"grand", "tests/pages/webp/sp10-grand.webp", 211, 157, 0xBDDACD6DUL},
    {"impair", "tests/pages/webp/sp11-impair.webp", 3, 97, 0x826A4764UL},
    {"pixel", "tests/pages/webp/sp12-pixel.webp", 1, 1, 0x00140A87UL},
    {"motif", "tests/pages/webp/sp13-motif.webp", 128, 64, 0x79D3BC99UL},
};

struct EssaiAlpha {
    const char *nom, *fichier;
    int largeur, hauteur;
    unsigned long debut, longueur;   /* le flux VP8L sans en-tête, après l'octet d'en-tête de l'ALPH */
    int filtre;
    unsigned long somme;
};

static const struct EssaiAlpha essais_alpha[] = {
    {"alph-degrade", "tests/pages/webp/alph01-alph-degrade.webp", 57, 39, 39UL, 34UL, 0, 0xDCEED700UL},
    {"alph-zones", "tests/pages/webp/alph02-alph-zones.webp", 64, 40, 39UL, 1144UL, 0, 0xA843B3C6UL},
};
