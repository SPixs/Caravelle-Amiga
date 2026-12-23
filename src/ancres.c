/* ancres.c : les autorités de confiance de HTTPS, lues dans un fichier (ancres.h, format dans outils/ancres.py).
   Chaque longueur est vérifiée : un fichier abîmé est refusé, jamais lu au-delà de sa fin. */
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include "ancres.h"

static unsigned lire16(const unsigned char *p)
{
    return ((unsigned)p[0] << 8) | p[1];
}

void ancres_liberer(struct Ancres *a)
{
    if (a->tableau) FreeMem(a->tableau, a->nombre * sizeof(Ancre));
    if (a->donnees) FreeMem(a->donnees, a->taille);
    a->tableau = NULL;
    a->donnees = NULL;
    a->nombre = a->taille = 0;
}

/* Un champ « longueur sur 2 octets, puis les octets » ; NULL s'il dépasse la fin. */
static unsigned char *champ(unsigned char **p, unsigned char *fin, size_t *longueur)
{
    if (fin - *p < 2) return NULL;
    size_t n = lire16(*p);
    if ((size_t)(fin - *p - 2) < n || !n) return NULL;
    unsigned char *d = *p + 2;
    *p += 2 + n;
    *longueur = n;
    return d;
}

int ancres_charger(struct Ancres *a, const char *fichier)
{
    BPTR f = Open((CONST_STRPTR)fichier, MODE_OLDFILE);
    if (!f) return ANCRES_ABSENT;
    Seek(f, 0, OFFSET_END);
    LONG taille = Seek(f, 0, OFFSET_BEGINNING);
    if (taille < 10 || taille > 65536) {
        Close(f);
        return ANCRES_FORMAT;
    }
    a->donnees = AllocMem((ULONG)taille, MEMF_ANY);
    if (!a->donnees) {
        Close(f);
        return ANCRES_MEMOIRE;
    }
    a->taille = (unsigned long)taille;
    LONG lu = Read(f, a->donnees, taille);
    Close(f);
    static const char magie[8] = {'C', 'A', 'R', 'A', 'N', 'C', '1', '\n'};
    int i;
    for (i = 0; i < 8 && lu == taille; i++) if (a->donnees[i] != (unsigned char)magie[i]) lu = -1;
    unsigned long nombre = lu == taille ? lire16(a->donnees + 8) : 0;
    if (!nombre) {
        ancres_liberer(a);
        return ANCRES_FORMAT;
    }
    a->tableau = AllocMem(nombre * sizeof(Ancre), MEMF_ANY | MEMF_CLEAR);
    if (!a->tableau) {
        ancres_liberer(a);
        return ANCRES_MEMOIRE;
    }
    a->nombre = nombre;
    unsigned char *p = a->donnees + 10, *fin = a->donnees + taille;
    unsigned long k;
    for (k = 0; k < nombre; k++) {
        Ancre *t = &a->tableau[k];
        if (fin - p < 2) break;
        unsigned type = p[0], drapeaux = p[1];
        p += 2;
        t->flags = drapeaux & 1;
        t->pkey.key_type = (unsigned char)type;
        if (!(t->dn.data = champ(&p, fin, &t->dn.len))) break;
        if (type == 1) {
            if (!(t->pkey.key.rsa.n = champ(&p, fin, &t->pkey.key.rsa.nlen))) break;
            if (!(t->pkey.key.rsa.e = champ(&p, fin, &t->pkey.key.rsa.elen))) break;
        } else if (type == 2) {
            if (p >= fin) break;
            t->pkey.key.ec.curve = *p++;
            if (!(t->pkey.key.ec.q = champ(&p, fin, &t->pkey.key.ec.qlen))) break;
        } else {
            break;
        }
    }
    if (k != nombre || p != fin) {
        ancres_liberer(a);
        return ANCRES_FORMAT;
    }
    return ANCRES_OK;
}
