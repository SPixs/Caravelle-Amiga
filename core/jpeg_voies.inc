/* jpeg_voies.inc : des lignes de luminance et de couleur aux pixels en voies, pour un écran à palette (S200, couleur.h). Inclus par jpeg.c. */

/* Les tables, à la place de celles de rendre. */
static void ecran_couleurs(struct Decodeur *d)
{
    unsigned *const gris = (unsigned *)d->r_cr, *const rouge = (unsigned *)d->g_cr, *const bleu = (unsigned *)d->g_cb;
    int i;
    for (i = 0; i < 256; i++) {                          /* x 65536 : 1,402 et 0,714136 ; 0,344136 et 1,772 */
        const long x = i - 128;
        const long r = (91881L * x + 32768) >> 16, vr = (-46802L * x + 32768) >> 16, vb = (-22554L * x + 32768) >> 16, b = (116130L * x + 32768) >> 16;
        gris[i] = PARTOUT(i);
        rouge[i] = PARTOUT(256) + ((unsigned)r << 20) + ((unsigned)vr << 10);
        bleu[i] = ((unsigned)vb << 10) + (unsigned)b;
    }
}

static void ligne_ecran(const struct Decodeur *d, unsigned *o, const unsigned char *const *cur, const unsigned char *const *prec, const unsigned char *const *apres, int k, int y, int ow)
{
    const struct Couleurs t = {(const unsigned *)d->r_cr, (const unsigned *)d->g_cr, (const unsigned *)d->g_cb};
    const struct Composante *const c = &d->c[1];
    const unsigned char *l = ligne_pleine(d, &d->c[0], 0, cur[0], prec[0], apres[0], k, y, ow), *b, *r, *b2, *r2;
    int n;
    if (d->nc == 1) {
        for (n = ow; n > 0; n--) *o++ = t.gris[*l++];
        return;
    }
    if (c->dx != 1 || c->dy > 1 || c->utile < 2 || d->c[2].dx != c->dx || d->c[2].dy != c->dy || d->c[2].utile != c->utile) {   /* autant de couleurs que de pixels, ou une forme rare */
        b = ligne_pleine(d, &d->c[1], 1, cur[1], prec[1], apres[1], k, y, ow);
        r = ligne_pleine(d, &d->c[2], 2, cur[2], prec[2], apres[2], k, y, ow);
        for (n = ow; n > 0; n--) PIXEL_VOIES(o, l, t.gris, t.rouge[*r++] + t.bleu[*b++]);
        return;
    }
    b = ligne_proche(c, cur[1], prec[1], apres[1], k, y, &b2);
    r = ligne_proche(&d->c[2], cur[2], prec[2], apres[2], k, y, &r2);
    if (b2 == b) couleur_double(o, l, &t, b, r, b, r, c->utile, ow, 0);
    else couleur_double(o, l, &t, b, r, b2, r2, c->utile, ow, 1);
}
