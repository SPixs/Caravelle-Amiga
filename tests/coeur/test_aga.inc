/* test_aga.inc : S200 : la mise en page au pixel avec des polices en points, sur un écran dont les pixels sont deux fois plus hauts que larges (Rivage Classic), et ce que cet écran
   a appris du CSS. Toutes les lettres font 6 pixels ; une ligne de texte, 12 rangées ; un pixel de hauteur du CSS, une demi-rangée. */
static void page_aga(const char *html, int menus)
{
    static struct Gabarit g;
    static const int tailles[MEP_TAILLES] = {12, 15, 20, 12, 20, 20, 20};
    int s, c;
    g = gabarit(75);
    g.largeur = 600;
    g.hauteur_ligne = 12;
    g.hauteur_pixel = 2;
    g.interligne_css = g.au_pixel = 1;
    for (s = 0; s < MEP_TABLES; s++) for (c = 0; c < 256; c++) g.chasse[s][c] = 6;
    for (s = 0; s < MEP_TAILLES; s++) g.ligne_taille[s] = tailles[s];
    page_ouvrir(&page, &g, allouer, liberer, NULL, 4000000);
    if (menus) page_menus(&page, 1);
    page_lire(&page, (const unsigned char *)html, strlen(html));
    page_terminer(&page);
}

/* La couleur du mot t, en 0xRRGGBB ; -1 s'il n'est pas là, -2 sans couleur à lui. */
static long encre_du_mot(const char *t)
{
    unsigned long i;
    int k, q, n = (int)strlen(t);
    for (i = 0; i < page_nb_lignes(&page); i++) {
        const struct Ligne *l = page_ligne(&page, i);
        for (k = 0; k < l->nb; k++) {
            const struct Morceau *m = &l->morceaux[k];
            if (m->style & (STYLE_FOND | STYLE_IMAGE)) continue;
            for (q = 0; q + n <= m->n; q++) if (!memcmp(m->texte + q, t, (size_t)n)) return MORCEAU_COULEUR(m) ? page_couleur(&page, MORCEAU_COULEUR(m)) : -2;
        }
    }
    return -1;
}

static int a_la_couleur(long rvb)
{
    int i;
    for (i = 1; i <= page_nb_couleurs(&page); i++) if (page_couleur(&page, i) == rvb) return 1;
    return 0;
}

/* La réduction d'une image (echelle.c) : ses quotients sans division, puis des tailles au hasard contre la moyenne écrite simplement. */
static unsigned char vue_echelle[64][64 * 3];
static void garder_echelle(void *ctx, int y, const unsigned char *rvb) { if (y < 64) memcpy(vue_echelle[y], rvb, (size_t)*(int *)ctx * 3); }
static void essais_quotients(void)
{
    static unsigned char depart[200][200 * 3];
    static long sommes[64 * 3];
    static unsigned char ligne_[64 * 3];
    static short bornes[64];
    unsigned long g = 12345;
    int n, x, y, i, k, j, faux = 0;
    for (n = 1; n <= 63; n++) for (x = 0; x <= 255 * n; x++) faux += echelle_quotient(x, n) != (x + n / 2) / n;
    VERIFIER(!faux);
#define HASARD(m) (int)((g = (g * 1103515245UL + 12345UL) & 0x7FFFFFFFUL) >> 8) % (m)
    for (k = 0; k < 400; k++) {
        struct Echelle e;
        const int sl = 1 + HASARD(k & 1 ? 200 : 70), sh = 1 + HASARD(k & 2 ? 200 : 70), dl = k & 4 && sl <= 64 ? sl : 1 + HASARD(64), dh = 1 + HASARD(64);
        int large = dl;
        for (y = 0; y < sh; y++) for (x = 0; x < sl * 3; x++) depart[y][x] = (unsigned char)(k & 8 ? 255 : HASARD(256));
        memset(sommes, 90, sizeof(sommes)), memset(ligne_, 90, sizeof(ligne_)), memset(bornes, 90, sizeof(bornes));
        echelle_ouvrir(&e, sl, sh, dl, dh, sommes, ligne_, bornes, garder_echelle, &large);
        for (y = 0; y < sh; y++) echelle_ligne(&e, depart[y]);
        VERIFIER(e.y_arr == dh);
        for (y = 0; y < dh; y++)
            for (x = 0; x < dl; x++) {
                const int x0 = x * sl / dl, x1 = (x + 1) * sl / dl > x0 ? (x + 1) * sl / dl : x0 + 1, y0 = y * sh / dh, y1 = (y + 1) * sh / dh > y0 ? (y + 1) * sh / dh : y0 + 1;
                for (j = 0; j < 3; j++) {
                    long s = 0, d = (long)(x1 - x0) * (y1 - y0);
                    int a, b;
                    for (b = y0; b < y1; b++) for (a = x0; a < x1; a++) s += depart[b][3 * a + j];
                    i = (int)((s + d / 2) / d);
                    faux += vue_echelle[y][3 * x + j] != i;
                }
            }
        if (faux) break;
    }
    if (faux) fprintf(stderr, "réduction, essai %d : %d faux\n", k, faux);
    VERIFIER(!faux);
}

/* Celle d'un écran à palette (reduire.c) : la même taille passe telle quelle ; une moitié est la moyenne exacte ; à toute autre, chaque pixel reste entre les plus petites et les plus grandes valeurs de
   ce qu'il couvre, et une couleur unie le reste. En RVB, en voies ou en indices, les mêmes pixels, dans des tampons à leur juste taille. */
static unsigned vues_voies[3][130][130];
static int vues_nb, vues_quoi;
static void garder_voies(void *ctx, int y, const unsigned *v)
{
    if (y < 130) memcpy(vues_voies[vues_quoi][y], v, (size_t)*(int *)ctx * sizeof(*v));
    vues_nb++;
}
static void essais_reduire(void)
{
    static unsigned char depart[200][200 * 3], indices[200][200];
    static unsigned voies[200], couleurs[256];
    unsigned long g = 4242;
    int k, x, y, i, j, faux = 0;
    for (k = 0; k < 600 && !faux; k++) {
        const int sl = 1 + HASARD(k & 1 ? 200 : 60), sh = 1 + HASARD(k & 2 ? 200 : 60), meme = k % 5 == 0, moitie = k % 5 == 1;
        int dl = meme ? sl : moitie ? (sl + 1) / 2 : 1 + HASARD(130), dh = meme ? sh : moitie ? (sh + 1) / 2 : 1 + HASARD(130);
        const int uni = k % 7 == 0;
        if (dl > 130) dl = 130;
        if (dh > 130) dh = 130;
        for (i = 0; i < 256; i++) couleurs[i] = (unsigned)HASARD(256) << 20, couleurs[i] |= (unsigned)HASARD(256) << 10, couleurs[i] |= (unsigned)HASARD(256);
        for (y = 0; y < sh; y++)
            for (x = 0; x < sl; x++) {
                const unsigned c = couleurs[indices[y][x] = (unsigned char)(uni ? 7 : HASARD(256))];
                depart[y][3 * x] = (unsigned char)(c >> 20), depart[y][3 * x + 1] = (unsigned char)(c >> 10), depart[y][3 * x + 2] = (unsigned char)c;
            }
        for (vues_quoi = 0; vues_quoi < 3; vues_quoi++) {
            struct Reduire e;
            void *z = malloc(reduire_travail(sl, sh, 1, 1, sl, dl, dh, vues_quoi > 0));
            vues_nb = 0;
            reduire_ouvrir(&e, sl, sh, 1, 1, sl, sh, dl, dh, vues_quoi > 0, z, garder_voies, &dl);
            for (y = 0; y < sh; y++) {
                for (x = 0; x < sl; x++) voies[x] = couleurs[indices[y][x]];
                if (!vues_quoi) reduire_voies(&e, voies);
                else if (vues_quoi == 1) reduire_rvb(&e, depart[y]);
                else reduire_indices(&e, indices[y], couleurs);
            }
            faux += vues_nb != dh || e.y_arr != dh;
            free(z);
        }
        for (y = 0; y < dh; y++)
            for (x = 0; x < dl; x++) {
                const unsigned v = vues_voies[0][y][x];
                const int x0 = x * sl / dl - (sl > dl ? 2 * sl / dl : 1), x1 = (x + 1) * sl / dl + 2 + (sl > dl ? 2 * sl / dl : 0), y0 = y * sh / dh - (sh > dh ? 2 * sh / dh : 1), y1 = (y + 1) * sh / dh + 2 + (sh > dh ? 2 * sh / dh : 0);
                faux += v != vues_voies[1][y][x] || v != vues_voies[2][y][x] || (v & ~PARTOUT(255)) != 0;
                if (uni) faux += v != couleurs[7];
                if (meme && dl == sl && dh == sh) faux += v != couleurs[indices[y][x]];
                for (j = 0; j < 3; j++) {
                    const int c = (int)(v >> (20 - 10 * j) & 255);
                    int a, b, bas = 255, haut = 0;
                    if (moitie && dl == (sl + 1) / 2 && dh == (sh + 1) / 2 && sl > 1 && sh > 1) {
                        const int xa = 2 * x, xb = 2 * x + 1 < sl ? 2 * x + 1 : xa, ya = 2 * y, yb = 2 * y + 1 < sh ? 2 * y + 1 : ya;
                        const int s = depart[ya][3 * xa + j] + depart[ya][3 * xb + j] + depart[yb][3 * xa + j] + depart[yb][3 * xb + j];
                        faux += c != (s + 2) / 4;
                    }
                    for (b = y0 < 0 ? 0 : y0; b < y1 && b < sh; b++)
                        for (a = x0 < 0 ? 0 : x0; a < x1 && a < sl; a++) {
                            const int p = depart[b][3 * a + j];
                            if (p < bas) bas = p;
                            if (p > haut) haut = p;
                        }
                    faux += c < bas || c > haut;
                }
            }
        if (faux) fprintf(stderr, "réduction d'écran, essai %d : %d x %d en %d x %d, %d faux\n", k, sl, sh, dl, dh, faux);
    }
    VERIFIER(!faux);
}

/* Un JPEG décodé pour un écran à palette (JPEG_ECRAN) : le même à quelques unités près qu'à l'échelle ordinaire, quand c'est la même dans les deux sens ; et chaque dimension peut avoir la sienne. */
static unsigned char juste_jpeg[64][64 * 3];
static int ecart_jpeg, lignes_ecran;
static int garder_jpeg(void *ctx, int y, const unsigned char *rvb, int largeur)
{
    (void)ctx;
    memcpy(juste_jpeg[y], rvb, (size_t)largeur * 3);
    return 0;
}
static int comparer_jpeg(void *ctx, int y, const unsigned char *octets, int largeur)
{
    const unsigned *v = (const unsigned *)(const void *)octets;
    int x, j;
    if (y < 0) return 0;                                 /* faut-il s'arrêter ? */
    lignes_ecran++;
    if (!ctx) return 0;
    for (x = 0; x < largeur; x++)
        for (j = 0; j < 3; j++) {
            const int d = abs((int)(v[x] >> (20 - 10 * j) & 1023) - juste_jpeg[y][3 * x + j]);
            if (d > ecart_jpeg) ecart_jpeg = d;
        }
    return 0;
}
static void essais_jpeg_ecran(void)
{
    static const struct { const unsigned char *o; unsigned long n; } images[] = {{essai_420, sizeof(essai_420)}, {essai_gris, sizeof(essai_gris)}, {essai_progressif, sizeof(essai_progressif)}};
    unsigned i;
    int x, y, juste = 1;
    for (i = 0; i < sizeof(images) / sizeof(*images); i++)
        for (y = 1; y <= 8; y *= 2)
            for (x = 1; x <= 8; x *= 2) {
                struct JpegInfo info, carre;
                void *travail;
                VERIFIER(jpeg_info(images[i].o, images[i].n, x < y ? x : y, &carre) == JPEG_OK && jpeg_info(images[i].o, images[i].n, JPEG_ECRAN(x, y), &info) == JPEG_OK);
                VERIFIER(info.travail <= carre.travail);   /* image_travail ne compte que la carrée */
                travail = malloc(info.travail);
                if (x == y) VERIFIER(jpeg_decoder(images[i].o, images[i].n, x, travail, info.travail, garder_jpeg, 0) == JPEG_OK);
                ecart_jpeg = lignes_ecran = 0;
                VERIFIER(jpeg_decoder(images[i].o, images[i].n, JPEG_ECRAN(x, y), travail, info.travail, comparer_jpeg, x == y ? &juste : 0) == JPEG_OK);
                VERIFIER(lignes_ecran == (info.hauteur + y - 1) / y && ecart_jpeg <= 4);
                free(travail);
            }
    VERIFIER(jpeg_info(essai_420, sizeof(essai_420), JPEG_ECRAN(1, 3), &(struct JpegInfo){0}) == JPEG_NON_PRIS);
}

/* Une image suivie : ses rangées annoncées de haut en bas, sans en sauter, et finies : la suite ne les change plus ; un décodage s'arrête à la demande, quel que soit le moment. */
static struct { unsigned char *stylos, *vues; int largeur, prochaine, appels, stop, apres, faux; } suivie;
static int suivre_essai(void *ctx, int y)
{
    (void)ctx;
    suivie.faux += suivie.apres++ > 0;
    suivie.apres = 0;
    if (y >= 0) {
        suivie.faux += y != suivie.prochaine++;
        memcpy(suivie.vues + y * suivie.largeur, suivie.stylos + y * suivie.largeur, (size_t)suivie.largeur);
    }
    return ++suivie.appels == suivie.stop ? suivie.apres = 1 : 0;
}
static void essai_suivie(const unsigned char *o, unsigned long n, int l, int h)
{
    static const unsigned char fond[3] = {250, 250, 250};
    unsigned long t = image_travail(o, n, l, h, 0);
    void *travail = malloc(t);
    int tous, r;
    suivie.stylos = malloc((size_t)(l * h)), suivie.vues = malloc((size_t)(l * h));
    suivie.largeur = l;
    suivie.prochaine = suivie.appels = suivie.stop = suivie.apres = suivie.faux = 0;
    r = image_preparer_suivie(o, n, l, h, &pal_essai, travail, t, suivie.stylos, 0, fond, suivre_essai, 0);
    VERIFIER(r == JPEG_OK && suivie.prochaine == h && !suivie.faux && !memcmp(suivie.stylos, suivie.vues, (size_t)(l * h)));
    tous = suivie.appels;
    for (suivie.stop = 1; suivie.stop <= tous; suivie.stop++) {
        suivie.prochaine = suivie.appels = suivie.apres = suivie.faux = 0;
        r = image_preparer_suivie(o, n, l, h, &pal_essai, travail, t, suivie.stylos, 0, fond, suivre_essai, 0);
        VERIFIER(r == JPEG_ARRETE && suivie.appels == suivie.stop && !suivie.faux);
    }
    free(suivie.stylos), free(suivie.vues), free(travail);
}
static void essais_suivie(void)
{
    unsigned k;
    int i;
    palette_ouvrir(&pal_essai);
    for (i = 0; i < 64; i++) palette_ajouter(&pal_essai, i, (i >> 4) * 85, (i >> 2 & 3) * 85, (i & 3) * 85);
    essai_suivie(essai_420, sizeof(essai_420), 40, 13);
    essai_suivie(essai_420, sizeof(essai_420), 23, 31);
    essai_suivie(essai_progressif, sizeof(essai_progressif), 20, 9);
    for (k = 0; k < sizeof(essais_webp) / sizeof(essais_webp[0]); k++) {
        unsigned long n;
        unsigned char *w = lire_fichier(essais_webp[k].webp, &n);
        if (w) essai_suivie(w, n, essais_webp[k].largeur, (essais_webp[k].hauteur + 1) / 2);
        free(w);
    }
}

#define STYLE(css, corps) "<!doctype html><html><head><style>" css "</style></head><body>" corps "</body></html>"
static void essais_aga(void)
{
    const struct BandeFond *b;
    int x, h, x2, h2;
    long y, y2;
    essais_quotients();
    essais_reduire();
    essais_jpeg_ecran();
    essais_suivie();
    /* Les hauteurs : une marge de 20 pixels fait dix rangées, une ligne n'est jamais plus basse que ses lettres. */
    page_aga(STYLE("p { margin: 0 } #b { margin-top: 20px; line-height: 40px } #c { line-height: 8px }", "<p>aa</p><p id=b>bb</p><p id=c>cc</p>"), 0);
    VERIFIER(ou("aa", &x, &y, &h) && x == 8 && y == 4 && h == 12);
    VERIFIER(ou("bb", &x2, &y2, &h2) && y2 == y + h + 10 && h2 == 20);
    VERIFIER(ou("cc", &x, &y, &h) && y == y2 + h2 && h == 12);
    page_fermer(&page);
    /* Un bloc en « display: inline » n'enferme rien : ses blocs commencent leur ligne (CSS 2.1, 9.2.1.1). */
    page_aga(STYLE("#d { display: inline }", "<div id=d><h2>Titre</h2><p>texte</p></div>"), 0);
    VERIFIER(ou("Titre", &x, &y, &h) && ou("texte", &x2, &y2, &h2) && x == 8 && x2 == 8 && y2 >= y + h);
    page_fermer(&page);
    /* Une hauteur maximale coupe ce qui déborde ; ce qui suit vient juste après. */
    page_aga(STYLE("p { margin: 0; line-height: 24px } #m { max-height: 60px; overflow: hidden }",
                   "<div id=m><p>un</p><p>deux</p><p>trois</p><p>quatre</p><p>cinq</p></div><p>apres</p>"), 0);
    VERIFIER(ou("deux", &x, &y, &h) && !ou("cinq", &x2, &y2, &h2) && ou("apres", &x2, &y2, &h2) && y2 - y >= 12 && y2 - y <= 24);
    page_fermer(&page);
    /* calc() dans @media, à 600 pixels de large. */
    page_aga(STYLE("@media (max-width: calc(700px - 1px)) { #a { color: #ff0000 } } @media (min-width: calc(500px + 101px)) { #a { color: #00ff00 } }", "<p id=a>mot</p>"), 0);
    VERIFIER(encre_du_mot("mot") == 0xFF0000L);
    page_fermer(&page);
    /* Le rang d'un élément parmi ceux de sa balise. */
    page_aga(STYLE("p:first-of-type { color: #ff0000 } p:nth-of-type(2) { color: #00aa00 }", "<div><h2>tete</h2><p>un</p><div>rien</div><p>deux</p><p>trois</p></div>"), 0);
    VERIFIER(encre_du_mot("un") == 0xFF0000L && encre_du_mot("deux") == 0x00AA00L && encre_du_mot("trois") <= 0);
    page_fermer(&page);
    page_aga(STYLE("p:first-of-type { color: #ff0000 }", "<div><a href=x>lien</a><h2>tete</h2><div>rien</div><p>un</p><p>deux</p></div><div><p>autre</p></div>"), 0);   /* derrière trois autres balises */
    VERIFIER(encre_du_mot("un") == 0xFF0000L && encre_du_mot("deux") <= 0 && encre_du_mot("autre") == 0xFF0000L);
    page_fermer(&page);
    /* Une grille de plus de quatre pistes égales, et une qui en met autant qu'il en tient (600 pixels de large). */
    page_aga(STYLE("body { margin: 0 } #g { display: grid; grid-template-columns: repeat(6, minmax(0, 1fr)) } #g div { grid-column: span 3 }", "<div id=g><div>un</div><div>deux</div><div>trois</div></div>"), 0);
    VERIFIER(ou("un", &x, &y, &h) && ou("deux", &x2, &y2, &h2) && y2 == y && x2 - x == 300 && ou("trois", &x2, &y2, &h2) && y2 > y && x2 == x);
    page_fermer(&page);
    page_aga(STYLE("body { margin: 0 } #g { display: grid; gap: 20px; grid-template-columns: repeat(auto-fill, minmax(min(100%, 180px), 1fr)) }", "<div id=g><div>un</div><div>deux</div><div>trois</div><div>quatre</div></div>"), 0);
    VERIFIER(ou("un", &x, &y, &h) && ou("trois", &x2, &y2, &h2) && y2 == y && x2 > x + 400 && ou("quatre", &x2, &y2, &h2) && y2 > y && x2 == x);
    page_fermer(&page);
    page_aga(STYLE("body { margin: 0 } #g { display: grid; grid-template-columns: repeat(12, 1fr) }", "<div id=g><div>une place que la grille n'a pas su lire</div></div>"), 0);   /* pas une colonne de 50 pixels */
    VERIFIER(ou("une place que la grille n'a pas su lire", &x, &y, &h));
    page_fermer(&page);
    /* La dernière colonne d'une grille garde ses retraits. */
    page_aga(STYLE("body { margin: 0 } #g { display: grid; grid-template-columns: 1fr 1fr } #g div div { padding-left: 16px }", "<div id=g><div><div><p>un</p></div></div><div><div><p>deux</p></div></div></div>"), 0);
    VERIFIER(ou("un", &x, &y, &h) && ou("deux", &x2, &y2, &h2) && x == 16 && x2 == 316);
    page_fermer(&page);
    /* Les enfants d'une rangée flex : un lien à base se pose à côté du précédent, avec l'écart ; ceux qui grandissent se partagent la rangée. */
    page_aga(STYLE("body { margin: 0 } #f { display: flex; gap: 20px } #f a { display: inline-block; flex: 1 0 106px }",
                   "<div id=f><a href=1><p>un</p></a><a href=2><p>deux</p></a><a href=3><p>trois</p></a><a href=4><p>quatre</p></a><a href=5><p>cinq</p></a></div>"), 0);
    VERIFIER(ou("un", &x, &y, &h) && ou("deux", &x2, &y2, &h2) && y2 == y && x2 - x == 155 && ou("cinq", &x2, &y2, &h2) && y2 > y && x2 == x);
    page_fermer(&page);
    page_aga(STYLE("body { margin: 0 } #f { display: flex; gap: 20px } #f div { width: 50% }", "<div id=f><div><p>un</p></div><div><p>deux</p></div></div>"), 0);   /* l'écart ne fait pas passer à la ligne */
    VERIFIER(ou("un", &x, &y, &h) && ou("deux", &x2, &y2, &h2) && y2 == y && x2 >= x + 280);
    page_fermer(&page);
    /* Des cases en CSS, à largeur : côte à côte, leurs remplissages compris. */
    page_aga(STYLE("body { margin: 0 } #t { display: table; width: 100% } .c { display: table-cell; padding: 0 2%; width: 25% } #m { width: 50% }",
                   "<div id=t><div class=c><p>un</p></div><div class=c id=m><p>deux</p></div><div class=c><p>trois</p></div></div><p>apres</p>"), 0);
    VERIFIER(ou("un", &x, &y, &h) && ou("deux", &x2, &y2, &h2) && y2 == y && x2 == 162 && ou("trois", &x2, &y2, &h2) && y2 == y && x2 == 462 && ou("apres", &x2, &y2, &h2) && y2 > y);
    page_fermer(&page);
    /* Relue par son journal, une page garde son contenu généré. */
    {
        static struct Journal j;
        struct LectureJournal lue;
        struct Gabarit g;
        page_aga("", 0);
        g = *page.g;
        page_fermer(&page);
        journal_ouvrir(&j, allouer, liberer, NULL, 200000);
        page_ouvrir(&page, &g, allouer, liberer, NULL, 4000000);
        page_journal(&page, &j);
        {
            static const char h[] = "<style>b:before { content: '-> ' } b:after { content: '!' }</style><p><b>mot</b></p>";
            page_lire(&page, (const unsigned char *)h, sizeof(h) - 1);
        }
        page_terminer(&page);
        VERIFIER(ou("-> mot!", &x, &y, &h));
        page_fermer(&page);
        page_ouvrir(&page, &g, allouer, liberer, NULL, 4000000);
        journal_lire_debut(&j, &lue);
        while (page_rejouer(&page, &lue, 4096)) {}
        page_terminer(&page);
        VERIFIER(ou("-> mot!", &x, &y, &h));
        page_fermer(&page);
        journal_vider(&j);
    }
    /* Un texte sous sa boîte, à cause de son interligne : caché. */
    page_aga(STYLE("span { display: inline-block; width: 16px; height: 16px; overflow: hidden; line-height: 100px }", "<p><span>icone</span> texte</p>"), 0);
    VERIFIER(!ou("icone", &x, &y, &h) && ou("texte", &x2, &y2, &h2) && h2 == 12);
    page_fermer(&page);
    /* Une couleur qui ne se lit pas sur le fond de la page sert dans le bloc dont le fond le permet, et là seulement. */
    page_aga(STYLE("body { background: #666666; color: #444444 } #b { background: #ffffff }", "<p>dehors</p><div id=b><p>dedans</p></div><p>apres</p>"), 0);
    VERIFIER(encre_du_mot("dehors") != 0x444444L && encre_du_mot("dedans") == 0x444444L && encre_du_mot("apres") != 0x444444L);
    page_fermer(&page);
    /* <q> : ses guillemets, sauf si le CSS les ôte. */
    page_aga("<p><q>cite</q></p>", 0);
    VERIFIER(ou("\"cite\"", &x, &y, &h));
    page_fermer(&page);
    page_aga(STYLE("q:before, q:after { content: '' }", "<p><q>cite</q></p>"), 0);
    VERIFIER(ou("cite", &x, &y, &h));
    page_fermer(&page);
    /* Un dégradé a sa couleur moyenne ; un trait dessiné en dégradé n'est pas un fond. */
    page_aga(STYLE("#a { background: linear-gradient(#000000, #404040) } #b { background: linear-gradient(#ff0000, #ff0000) no-repeat 0 100% / 100% 2px }", "<p id=a>aa</p><p id=b>bb</p>"), 0);
    VERIFIER(fond_de(0x202020L) != NULL && fond_de(0xFF0000L) == NULL);
    page_fermer(&page);
    /* Le contenu généré : son texte, pas les lettres d'une police d'icônes ; un pseudo-élément qui couvre le sien lui donne son fond. */
    page_aga(STYLE("@font-face { font-family: Icones; src: url(i.ttf) } .i::before { font-family: Icones; content: \"\\f00c\" } .g::before { content: \"\\2192 vers \" }"
                   " .f { position: relative } .f::before { content: \"\"; position: absolute; inset: 0; background: #ffcc00 }",
                   "<p class=i>icone</p><p class=g>ici</p><p class=f>dessus</p>"), 0);
    VERIFIER(ou("icone", &x, &y, &h) && x == 8 && ou("vers ici", &x, &y, &h) && ou("dessus", &x, &y, &h) && fond_de(0xFFCC00L) != NULL);
    page_fermer(&page);
    /* Les marges des enfants restent dans l'enfant d'une boîte flex : son fond les couvre. */
    page_aga(STYLE("#f { display: flex } #e { width: 300px; background: #ff8800 } p { margin: 40px 0; line-height: 24px }", "<div id=f><div id=e><p>x</p></div></div>"), 0);
    VERIFIER((b = fond_de(0xFF8800L)) != NULL && b->h == 20 + 12 + 20);
    page_fermer(&page);
    /* Un bloc dans une case garde son fond et ses remplissages. */
    page_aga(STYLE("#d { background: #ff8800; padding: 8px 0 } td { padding: 0 }", "<table><tr><td><div id=d>case</div></td><td>autre</td></tr></table>"), 0);
    VERIFIER(ou("case", &x, &y, &h) && a_la_couleur(0xFF8800L) && ou("autre", &x2, &y2, &h2) && x2 > x);
    page_fermer(&page);
    /* La première case d'un tableau déroulé, à largeur donnée : une colonne à gauche du reste. */
    page_aga("<table width=590><tr><td width=120>menu</td><td><table><tr><td>contenu</td></tr><tr><td>suite</td></tr></table></td></tr></table>", 0);
    VERIFIER(ou("menu", &x, &y, &h) && ou("contenu", &x2, &y2, &h2) && x2 >= x + 110 && y2 - y < 12);
    page_fermer(&page);
    /* Un tableau en colonnes : la largeur demandée, le reste aux autres ; les remplissages et les écarts ; rowspan ; l'alignement du CSS ; nowrap. */
    page_aga("<table width=584 cellpadding=5 cellspacing=2><tr><td width=100>gauche</td><td>centre</td></tr></table>", 0);
    VERIFIER(ou("gauche", &x, &y, &h) && ou("centre", &x2, &y2, &h2) && x == 8 + 2 + 5 && x2 == 8 + 2 + 110 + 2 + 5);
    page_fermer(&page);
    page_aga("<table cellpadding=0 cellspacing=0 bgcolor=\"#cccccc\"><tr><td rowspan=2 bgcolor=\"#ff0000\" valign=top>aa</td><td>bb</td></tr><tr><td>cc</td></tr><tr><td>dd</td><td>ee</td></tr></table><p>fin</p>", 0);
    VERIFIER(ou("bb", &x, &y, &h) && ou("cc", &x2, &y2, &h2) && x2 == x && y2 == y + 12 && ou("aa", &x2, &y2, &h2) && x2 == 8 && y2 == y);
    VERIFIER((b = fond_de(0xFF0000L)) != NULL && b->h == 24 && ou("dd", &x2, &y2, &h2) && x2 == 8 && y2 == y + 24 && ou("fin", &x2, &y2, &h2) && y2 > y + 36);
    page_fermer(&page);
    page_aga(STYLE("table { width: 584px } .d { text-align: right } th { width: 100px } tbody { text-align: center }", "<table><tbody><tr><th>t</th><td class=d>12</td></tr><tr><td><p class=d>a</p></td><td>m</td></tr></table>"), 0);
    VERIFIER(ou("12", &x, &y, &h) && x + 12 >= 586 && ou("a", &x, &y, &h) && x > 95 && x < 112 && ou("m", &x, &y, &h) && x > 320 && x < 370);
    page_fermer(&page);
    page_aga(STYLE(".n { white-space: nowrap }", "<table><tr><td>un texte bien plus long que la place, qui se coupe donc sans que la date a cote y perde rien du tout de sa ligne</td><td><span class=n>29 decembre 2026</span></td></tr></table>"), 0);
    VERIFIER(ou("29 decembre 2026", &x, &y, &h));
    page_fermer(&page);
    /* Les bordures d'un bloc : son cadre, à la couleur que donne la cascade ; ni celui dont le bas est ôté, ni celui d'une couleur transparente. */
#define BORDS(css) STYLE("div { width: 200px } " css, "<div class=b>x</div>")
#define CADRE_EST(css, rvb, ep) do { page_aga(BORDS(css), 0); b = page_bandes(&page); \
        VERIFIER(b && b->cadre && page_couleur(&page, b->cadre) == (rvb) && b->trait == (ep) && b->l == 200 + 2 * (ep) && b->h == 12 + 2 * (((ep) + 1) / 2)); page_fermer(&page); } while (0)
#define SANS_CADRE(css) do { page_aga(BORDS(css), 0); for (b = page_bandes(&page); b && !b->cadre; b = b->suivante) {} VERIFIER(!b); page_fermer(&page); } while (0)
    CADRE_EST(".b { border: 2px solid #ff0000 }", 0xFF0000L, 2);
    CADRE_EST(".b { border: 1px solid; border-color: #00aa00 }", 0x00AA00L, 1);
    CADRE_EST("div.b { border: 3px solid transparent } .b { border-color: blue } div.b.b { border-color: #123456 }", 0x123456L, 3);
    CADRE_EST(".b { border-width: 1px; border-style: solid; border-top-color: #aabbcc }", 0xAABBCCL, 1);
    CADRE_EST(".b { border: 1px solid rgba(0, 0, 0, .125) }", 0xDFDFDFL, 1);
    CADRE_EST(".b { border: 1px solid; color: #0000aa }", 0x0000AAL, 1);
    SANS_CADRE(".b { border: 1px solid transparent }");
    SANS_CADRE(".b { border: 1px solid red; border-bottom: none }");
    SANS_CADRE("* { border-width: 0; border-style: solid; border-color: #e5e7eb }");
    SANS_CADRE(".b { border-color: red }");
#undef BORDS
#undef CADRE_EST
#undef SANS_CADRE
    /* L'enfant qui grandit repousse les suivants au bord droit. */
    page_aga(STYLE("#f { display: flex } #g { flex: 1 }", "<div id=f><div id=g>gauche</div><div>droite</div></div>"), 0);
    VERIFIER(ou("gauche", &x, &y, &h) && ou("droite", &x2, &y2, &h2) && x == 8 && y == y2 && x2 + 6 * 6 >= 588 && x2 + 6 * 6 <= 592);
    page_fermer(&page);
    /* Un lien sans couleur, sur un fond sombre : le bleu clair de Chrome. */
    page_aga(STYLE("#n { background: #000022 }", "<div id=n><a href=\"u\">lien</a></div><p><a href=\"v\">autre</a></p>"), 0);
    VERIFIER(encre_du_mot("lien") == 0x9E9EFFL && encre_du_mot("autre") == 0x0000EEL);
    page_fermer(&page);
    /* Ce qui est caché : ni texte, ni couleur, ni titre ; les fins implicites ferment là où elles doivent. */
    page_aga("<html><head><title>Page</title></head><body><svg style=\"display: none\"><title>dessin</title><text>tracé</text></svg><div style=\"display: none\"><p style=\"color:"
             " #654321\">cache <b>dedans</b><ul><li>a<li>b</ul></div><p>vu</p><ul><li style=\"display: none\">un<li>deux</ul></body></html>", 0);
    VERIFIER(!strcmp(page_titre(&page), "Page") && !a_la_couleur(0x654321L));
    VERIFIER(!ou("cache", &x, &y, &h) && !ou("dedans", &x, &y, &h) && ou("vu", &x, &y, &h) && !ou("un", &x, &y, &h) && ou("deux", &x, &y, &h));
    page_fermer(&page);
    /* Un menu dans un bloc caché : la touche des menus le montre, et lui seul. */
#define MENU STYLE("#c { display: none } nav a { color: #ff0000 }", "<div id=c><p>rien</p><nav><a href=\"a\">Accueil</a></nav><p>non plus</p></div><p>corps</p>")
    page_aga(MENU, 0);
    VERIFIER(!ou("Accueil", &x, &y, &h) && ou("corps", &x, &y, &h));
    page_fermer(&page);
    page_aga(MENU, 1);
    VERIFIER(ou("Accueil", &x, &y, &h) && encre_du_mot("Accueil") == 0xFF0000L && !ou("rien", &x, &y, &h) && !ou("non plus", &x, &y, &h) && ou("corps", &x, &y, &h));
    page_fermer(&page);
#undef MENU
    /* Après un élément en ligne, tout est comme avant lui. */
    page_aga(STYLE("em { font-size: 30px; line-height: 60px; color: #ff0000 }", "<p>avant <b>gras <em>grand</em></b> <a href=\"u\">lien <i>pen</i></a> apres</p>"), 0);
    {
        const struct Morceau *a = NULL, *z = NULL, *m;
        unsigned long i;
        int k;
        for (i = 0; i < page_nb_lignes(&page); i++)
            for (k = 0; k < page_ligne(&page, i)->nb; k++) {
                m = &page_ligne(&page, i)->morceaux[k];
                if (!a) a = m;
                z = m;
            }
        VERIFIER(a && z && a != z && a->style == z->style && a->reserve_ == z->reserve_ && a->interligne == z->interligne && !z->lien);
    }
    page_fermer(&page);
    /* S203 : un en-tête de deux cases dont la seconde contient un tableau (Aminet) : chacune a son fond, de son bord au sien, jusqu'au bas de la plus haute ; aucune bande de la seconde
       ne passe sur le logo de la première. */
    page_aga("<html><body style=\"margin: 0\"><table width=\"100%\" cellspacing=0 cellpadding=0><tr bgcolor=\"#cccccc\"><td><img src=\"logo.png\" width=200 height=64></td>"
             "<td align=right><table><tr><td>chercher</td></tr></table><b>paquets</b></td></tr></table><p>suite</p></body></html>", 0);
    {
        const struct BandeFond *g = NULL, *d = NULL;
        unsigned long i;
        int k, dessus = 0;
        for (b = page_bandes(&page); b; b = b->suivante)
            if (b->couleur && page_couleur(&page, b->couleur) == 0xCCCCCCL) { if (!b->x) g = b; else d = b; }
        VERIFIER(g && d && g->l == d->x && g->l > 200 && d->x + d->l == page.g->largeur && g->y == d->y && g->h == 32 && d->h == 32);
        for (i = 0; i < page_nb_lignes(&page); i++)
            for (k = 0; k < page_ligne(&page, i)->nb; k++) {
                const struct Morceau *m = &page_ligne(&page, i)->morceaux[k];
                if (i && (m->style & STYLE_FOND) && m->x < 200) dessus++;
            }
        VERIFIER(!dessus && ou("paquets", &x, &y, &h) && x > 200);
    }
    page_fermer(&page);
}
#undef STYLE
