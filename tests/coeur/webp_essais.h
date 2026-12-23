/* Produit par outils/essais_webp.py (RC4) : les WebP avec perte de tests/pages/webp/ et les pixels RVBA
   que Pillow (libwebp) en décode. */
struct EssaiWebp {
    const char *nom, *webp, *rvba;
    int largeur, hauteur;
};

static const struct EssaiWebp essais_webp[] = {
    {"q75", "tests/pages/webp/01-q75.webp", "tests/pages/webp/01-q75.rvba", 61, 43},
    {"q20", "tests/pages/webp/02-q20.webp", "tests/pages/webp/02-q20.rvba", 61, 43},
    {"q95", "tests/pages/webp/03-q95.webp", "tests/pages/webp/03-q95.rvba", 61, 43},
    {"q50-m0", "tests/pages/webp/04-q50-m0.webp", "tests/pages/webp/04-q50-m0.rvba", 61, 43},
    {"petit", "tests/pages/webp/05-petit.webp", "tests/pages/webp/05-petit.rvba", 7, 5},
    {"pair", "tests/pages/webp/06-pair.webp", "tests/pages/webp/06-pair.rvba", 64, 48},
    {"grand", "tests/pages/webp/07-grand.webp", "tests/pages/webp/07-grand.rvba", 203, 141},
    {"uni", "tests/pages/webp/08-uni.webp", "tests/pages/webp/08-uni.rvba", 33, 17},
    {"exif", "tests/pages/webp/09-exif.webp", "tests/pages/webp/09-exif.rvba", 61, 43},
    {"alpha", "tests/pages/webp/10-alpha.webp", "tests/pages/webp/10-alpha.rvba", 61, 43},
    {"alpha-q50", "tests/pages/webp/11-alpha-q50.webp", "tests/pages/webp/11-alpha-q50.rvba", 61, 43},
    {"alpha-grand", "tests/pages/webp/12-alpha-grand.webp", "tests/pages/webp/12-alpha-grand.rvba", 203, 141},
    {"sans-perte", "tests/pages/webp/13-sans-perte.webp", "tests/pages/webp/13-sans-perte.rvba", 61, 43},
    {"sans-perte-alpha", "tests/pages/webp/14-sans-perte-alpha.webp", "tests/pages/webp/14-sans-perte-alpha.rvba", 61, 43},
};
