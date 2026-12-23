/* Produit par outils/essais_progressifs.py (RC3) : les JPEG progressifs de tests/pages/progressifs/, leur
   jumeau de base (mêmes coefficients), et la somme de contrôle des pixels décodés par Pillow. */
struct EssaiProgressif {
    const char *nom, *progressif, *base;
    int largeur, hauteur;
    unsigned long somme;
};

static const struct EssaiProgressif essais_progressifs[] = {
    {"420", "tests/pages/progressifs/01-420-p.jpg", "tests/pages/progressifs/01-420-b.jpg", 61, 43, 0xF26CD922UL},
    {"422", "tests/pages/progressifs/02-422-p.jpg", "tests/pages/progressifs/02-422-b.jpg", 61, 43, 0xDD55804AUL},
    {"444", "tests/pages/progressifs/03-444-p.jpg", "tests/pages/progressifs/03-444-b.jpg", 61, 43, 0x362603F5UL},
    {"gris", "tests/pages/progressifs/04-gris-p.jpg", "tests/pages/progressifs/04-gris-b.jpg", 61, 43, 0x961AAEB0UL},
    {"420-reprise", "tests/pages/progressifs/05-420-reprise-p.jpg", "tests/pages/progressifs/05-420-reprise-b.jpg", 61, 43, 0x67D2EBECUL},
    {"gris-reprise", "tests/pages/progressifs/06-gris-reprise-p.jpg", "tests/pages/progressifs/06-gris-reprise-b.jpg", 61, 43, 0x9C229B13UL},
    {"420-q95", "tests/pages/progressifs/07-420-q95-p.jpg", "tests/pages/progressifs/07-420-q95-b.jpg", 61, 43, 0x0B48C65EUL},
    {"420-q20", "tests/pages/progressifs/08-420-q20-p.jpg", "tests/pages/progressifs/08-420-q20-b.jpg", 61, 43, 0x62BD2B3BUL},
    {"444-optimise", "tests/pages/progressifs/09-444-optimise-p.jpg", "tests/pages/progressifs/09-444-optimise-b.jpg", 61, 43, 0x4F959F55UL},
    {"petit", "tests/pages/progressifs/10-petit-p.jpg", "tests/pages/progressifs/10-petit-b.jpg", 7, 5, 0xBAEA4DF5UL},
    {"grand", "tests/pages/progressifs/11-grand-p.jpg", "tests/pages/progressifs/11-grand-b.jpg", 203, 141, 0x01744FB3UL},
    {"422-reprise", "tests/pages/progressifs/12-422-reprise-p.jpg", "tests/pages/progressifs/12-422-reprise-b.jpg", 61, 43, 0x9E0365C3UL},
};
