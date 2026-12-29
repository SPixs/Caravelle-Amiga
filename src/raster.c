/* raster.c : des rectangles remplis et déplacés par le processeur (raster.h). La couche est verrouillée et le blitter au repos : la façon permise d'écrire soi-même dans le
   plan de bits d'une fenêtre. */
#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/clip.h>
#include <graphics/gfx.h>
#include <graphics/layers.h>
#include <hardware/blit.h>
#include <hardware/custom.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/layers.h>
#include "plans.h"
#include "raster.h"

struct Place {
    struct BitMap *bm;
    LONG dx, dy;                                         /* de la fenêtre à l'écran */
    LONG octets;                                         /* d'une rangée à la suivante */
    LONG debut;                                          /* du premier plan à son premier mot long */
    LONG mots;                                           /* mots longs touchés par rangée */
    ULONG gauche, droite;                                /* ce que le rectangle prend du premier et du dernier (un seul mot : dans gauche) */
};

/* [x0, x1] à partir de la rangée y0, en mots longs de l'écran. */
static void placer(struct Place *p, LONG x0, LONG y0, LONG x1)
{
    x0 += p->dx;
    x1 += p->dx;
    p->debut = (y0 + p->dy) * p->octets + (x0 >> 5 << 2);
    p->mots = (x1 >> 5) - (x0 >> 5) + 1;
    p->gauche = 0xFFFFFFFFUL >> (x0 & 31);
    p->droite = 0xFFFFFFFFUL << (31 - (x1 & 31));
    if (p->mots == 1) p->gauche &= p->droite;
}

/* La couche verrouillée et le blitter au repos, si le rectangle est tout entier à découvert ; à rendre par UnlockLayerRom. */
static int prendre(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1, struct Place *p)
{
    struct Layer *c = rp->Layer;
    const struct ClipRect *r;
    if (!c || x0 > x1 || y0 > y1) return 0;
    LockLayerRom(c);
    p->dx = c->bounds.MinX - c->Scroll_X;
    p->dy = c->bounds.MinY - c->Scroll_Y;
    for (r = c->ClipRect; r; r = r->Next)
        if (!r->obscured && r->bounds.MinX <= x0 + p->dx && r->bounds.MaxX >= x1 + p->dx && r->bounds.MinY <= y0 + p->dy && r->bounds.MaxY >= y1 + p->dy) break;
    if (!r || x0 + p->dx < 0 || y0 + p->dy < 0) {
        UnlockLayerRom(c);
        return 0;
    }
    p->bm = rp->BitMap;
    p->octets = p->bm->BytesPerRow;
    WaitBlit();
    return 1;
}

/* Tous les plans d'une bande de rangées avant la suivante : un plan après l'autre sur toute la hauteur, l'œil verrait passer de fausses couleurs. */
#define BANDE 16

int raster_remplir(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1, UBYTE stylo, UBYTE plans)
{
    struct Place p;
    LONG bas;
    if (!prendre(rp, x0, y0, x1, y1, &p)) return 0;
    placer(&p, x0, y0, x1);
    for (; y0 <= y1; y0 = bas + 1, p.debut += BANDE * p.octets) {
        int k;
        bas = y0 + BANDE - 1 < y1 ? y0 + BANDE - 1 : y1;
        for (k = 0; k < p.bm->Depth; k++) {
            const ULONG v = stylo >> k & 1 ? 0xFFFFFFFFUL : 0;
            ULONG *rangee = (ULONG *)(p.bm->Planes[k] + p.debut);
            LONG y;
            if (!(plans >> k & 1)) continue;
            for (y = y0; y <= bas; y++, rangee = (ULONG *)((UBYTE *)rangee + p.octets)) {
                ULONG *d = rangee;
                LONG n = p.mots - 2;
                if (p.gauche == 0xFFFFFFFFUL) *d++ = v;
                else *d = (*d & ~p.gauche) | (v & p.gauche), d++;
                for (; n >= 4; n -= 4) *d++ = v, *d++ = v, *d++ = v, *d++ = v;
                for (; n > 0; n--) *d++ = v;
                if (p.mots > 1) *d = p.droite == 0xFFFFFFFFUL ? v : (*d & ~p.droite) | (v & p.droite);
            }
        }
    }
    UnlockLayerRom(rp->Layer);
    return 1;
}

int raster_pixels(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1, const UBYTE *pixels, ULONG rangee)
{
    struct Place p;
    LONG y;
    if (rp->BitMap->Depth < 4 || !prendre(rp, x0, y0, x1, y1, &p)) return 0;
    placer(&p, x0, y0, x1);
    for (y = y0; y <= y1; y++, pixels += rangee, p.debut += p.octets)
        plans_rangee(pixels, x1 - x0 + 1, p.bm->Planes, p.debut, (int)((x0 + p.dx) & 31), p.bm->Depth);
    UnlockLayerRom(rp->Layer);
    return 1;
}

int raster_image(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1, const UBYTE *rangees, ULONG rangee, LONG x, int profondeur)
{
    struct Place p;
    LONG y, r, q, n;
    int k;
    if (rp->BitMap->Depth > profondeur || !prendre(rp, x0, y0, x1, y1, &p)) return 0;
    placer(&p, x0, y0, x1);
    x -= (x0 + p.dx) & 31;                               /* le pixel de l'image qui va au premier bit du premier mot long */
    r = x & 31;
    q = (x - r) / 32;
    n = (LONG)(rangee / 4) / profondeur;                 /* ses groupes */
    for (y = y0; y <= y1; y++, rangees += rangee, p.debut += p.octets)
        for (k = 0; k < p.bm->Depth; k++) {
            const ULONG *s = (const ULONG *)rangees + q * profondeur + k;
            ULONG *d = (ULONG *)(p.bm->Planes[k] + p.debut), v;
            LONG i = p.mots - 1;
            if (!r) {                                    /* rangée pour cette place : des mots longs tels quels */
                v = *s;
                if (p.gauche == 0xFFFFFFFFUL) *d++ = v;
                else *d = (*d & ~p.gauche) | (v & p.gauche), d++;
                if (!i) continue;
                for (; i > 4; i -= 4) {
                    s += profondeur, *d++ = *s;
                    s += profondeur, *d++ = *s;
                    s += profondeur, *d++ = *s;
                    s += profondeur, *d++ = *s;
                }
                for (; i > 1; i--) s += profondeur, *d++ = *s;
                v = s[profondeur];
            } else {
                LONG g = q;
                ULONG avant = g >= 0 ? *s : 0, apres;
#define SUIVANT(v) (s += profondeur, apres = ++g < n ? *s : 0, (v) = avant << r | apres >> (32 - r), avant = apres)
                SUIVANT(v);
                if (p.gauche == 0xFFFFFFFFUL) *d++ = v;
                else *d = (*d & ~p.gauche) | (v & p.gauche), d++;
                if (!i) continue;
                for (; i > 1; i--) SUIVANT(v), *d++ = v;
                SUIVANT(v);
#undef SUIVANT
            }
            *d = p.droite == 0xFFFFFFFFUL ? v : (*d & ~p.droite) | (v & p.droite);
        }
    UnlockLayerRom(rp->Layer);
    return 1;
}

/* Un morceau, les rangées d'arrivée y0 à y1. */
static void deplacer(struct Place *p, LONG x0, LONG y0, LONG x1, LONG y1, LONG d, UBYTE plans)
{
    const LONG h = y1 - y0 + 1, pas = d > 0 ? p->octets : -p->octets;
    int k;
    placer(p, x0, d > 0 ? y0 : y1, x1);
    for (k = 0; k < p->bm->Depth; k++) {
        UBYTE *vers = p->bm->Planes[k] + p->debut;
        const UBYTE *de = vers + d * p->octets;
        LONG y;
        if (!(plans >> k & 1)) continue;
        for (y = h; y > 0; y--, vers += pas, de += pas) {
            const ULONG *s = (const ULONG *)de;
            ULONG *t = (ULONG *)vers;
            LONG n = p->mots - 2;
            if (p->gauche == 0xFFFFFFFFUL) *t++ = *s++;
            else *t = (*t & ~p->gauche) | (*s++ & p->gauche), t++;
            for (; n >= 4; n -= 4) *t++ = *s++, *t++ = *s++, *t++ = *s++, *t++ = *s++;
            for (; n > 0; n--) *t++ = *s++;
            if (p->mots > 1) *t = p->droite == 0xFFFFFFFFUL ? *s : (*t & ~p->droite) | (*s & p->droite);
        }
    }
}

/* Ce qui change dans la rangée r quand la rangée r + d y vient. */
static struct RasterRang union_de(const struct RasterRang *rangs, LONG r, LONG d)
{
    struct RasterRang a = rangs[r];
    const struct RasterRang *b = &rangs[r + d];
    if (b->g <= b->d) {
        if (a.g > a.d) a.g = b->g, a.d = b->d;
        if (b->g < a.g) a.g = b->g;
        if (b->d > a.d) a.d = b->d;
        a.plans |= b->plans;
    }
    if (b->ig <= b->id) {
        if (a.ig > a.id) a.ig = b->ig, a.id = b->id;
        if (b->ig < a.ig) a.ig = b->ig;
        if (b->id > a.id) a.id = b->id;
    }
    return a;
}

int raster_deplacer(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1, LONG d, const struct RasterRang *rangs)
{
    static const UBYTE bits[16] = {0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4};
    const LONG h = y1 - y0 + 1, n = h - (d > 0 ? d : -d), sens = d > 0 ? 1 : -1;
    LONG r, k, fait, travail = 0;
    struct Place p;
    if (n <= 0) return 0;
    for (k = 0, r = d > 0 ? 0 : -d; k < n; k++, r++) {
        const struct RasterRang u = union_de(rangs, r, d);
        const LONG nb = bits[u.plans & 15] + bits[u.plans >> 4];
        LONG a, b;
        raster_etendue(&u, &a, &b);
        if (a <= b) travail += ((b - a) / 32 + 2) * nb;
        if (u.ig <= u.id) travail += ((u.id - u.ig) / 32 + 2) * (rp->BitMap->Depth - nb);
    }
    if (travail * 3 > ((x1 - x0) / 32 + 1) * h * rp->BitMap->Depth * 2 || !prendre(rp, x0, y0, x1, y1, &p)) return 0;   /* mot pour mot, le blitter est moitié plus rapide */
    for (k = 0, r = d > 0 ? 0 : h - 1; k < n; k += fait, r += sens * fait) {   /* dans l'ordre où aucune n'écrase ce qu'une autre doit lire */
        const struct RasterRang u = union_de(rangs, r, d);
        LONG a, b;
        for (fait = 1; k + fait < n && fait < BANDE; fait++) {
            const struct RasterRang s = union_de(rangs, r + sens * fait, d);
            if (!raster_memes(&s, &u)) break;
        }
        raster_etendue(&u, &a, &b);
        if (a <= b && u.plans) deplacer(&p, a < x0 ? x0 : a, y0 + (d > 0 ? r : r - fait + 1), b > x1 ? x1 : b, y0 + (d > 0 ? r + fait - 1 : r), d, u.plans);
        if (u.ig <= u.id) deplacer(&p, u.ig < x0 ? x0 : u.ig, y0 + (d > 0 ? r : r - fait + 1), u.id > x1 ? x1 : u.id, y0 + (d > 0 ? r + fait - 1 : r), d, (UBYTE)~u.plans);
    }
    UnlockLayerRom(rp->Layer);
    return 1;
}

/* Le blitter recopie h rangées de mots entiers (16 bits) d'un plan, octets par rangée, d'une rangée d plus loin (d < 0 : plus haut, et alors en remontant). */
static void blitter_copier(UBYTE *vers, LONG octets, LONG mots, LONG h, LONG d)
{
    volatile struct Custom *const c = (volatile struct Custom *)0xDFF000;
    if (d < 0) vers += (h - 1) * octets + 2 * (mots - 1);
    WaitBlit();
    c->bltcon0 = SRCA | DEST | ABC | ABNC | ANBC | ANBNC;   /* A tel quel */
    c->bltcon1 = d < 0 ? BLITREVERSE : 0;
    c->bltafwm = 0xFFFF;                                 /* un registre à la fois : ils ne se relisent pas */
    c->bltalwm = 0xFFFF;
    c->bltamod = (UWORD)(octets - 2 * mots);
    c->bltdmod = (UWORD)(octets - 2 * mots);
    c->bltapt = (APTR)(vers + d * octets);
    c->bltdpt = (APTR)vers;
    c->bltsize = (UWORD)(h << 6 | mots);
}

/* Les mots longs entiers au blitter, ceux des bords par le processeur. Par BltBitMap, une bande de seize rangées coûterait autant en appels qu'en copie. */
int raster_glisser(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1, LONG d)
{
    const LONG n = y1 - y0 + 1 - (d > 0 ? d : -d);
    LONG k, h, g, f, mots;
    struct Place p;
    int q;
    if (n <= 0 || !prendre(rp, x0, y0, x1, y1, &p)) return 0;
    g = ((x0 + p.dx + 31) & ~31) - p.dx;                 /* le premier mot long entier, et la fin du dernier */
    f = ((x1 + p.dx + 1) & ~31) - 1 - p.dx;
    mots = (f - g + 1) / 16;
    for (q = 0; q < p.bm->Depth && (TypeOfMem(p.bm->Planes[q]) & MEMF_CHIP); q++) {}
    if (mots < 1 || mots > 63 || q < p.bm->Depth) {
        UnlockLayerRom(rp->Layer);
        return 0;
    }
    OwnBlitter();
    for (k = 0; k < n; k += h) {
        LONG y, debut;
        h = n - k < BANDE ? n - k : BANDE;
        y = d > 0 ? y0 + k : y1 - k - h + 1;
        debut = (y + p.dy) * p.octets + ((g + p.dx) >> 5 << 2);
        for (q = 0; q < p.bm->Depth; q++) {              /* pendant qu'il travaille, le processeur fait les bords du même plan : d'autres mots */
            blitter_copier(p.bm->Planes[q] + debut, p.octets, mots, h, d);
            if (x0 < g) deplacer(&p, x0, y, g - 1, y + h - 1, d, (UBYTE)(1 << q));
            if (f < x1) deplacer(&p, f + 1, y, x1, y + h - 1, d, (UBYTE)(1 << q));
        }
    }
    WaitBlit();
    DisownBlitter();
    UnlockLayerRom(rp->Layer);
    return 1;
}
