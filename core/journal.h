/* journal.h : les jetons d'une lecture, gardés pour être rejoués (S64).

La première lecture d'une page garde ses jetons (balises, attributs utiles, textes déjà décodés en Latin-1) au lieu
d'une copie des octets ; la relecture les rejoue sans relire le HTML. Chaque jeton n'écrit que les champs qui
diffèrent d'un jeton par défaut : une balise fermante tient en trois octets. Un jeton ne chevauche jamais deux
blocs : ses chaînes rejouées pointent dans le bloc, terminées par zéro comme celles du lecteur.

Les blocs (JOURNAL_BLOC octets) viennent des fonctions de l'appelant ; au-delà du budget, ou sans mémoire, le
journal est « perdu » (journal_perdu) et vidé : l'appelant se replie sur la copie des octets. */
#ifndef JOURNAL_H
#define JOURNAL_H

#include "html.h"
#include "reserve.h"

#define JOURNAL_BLOC 16384UL

struct BlocJournal;

struct Journal {
    struct BlocJournal *premier, *dernier;
    unsigned long octets;        /* écrits, en-têtes des blocs non compris */
    unsigned long budget;        /* en octets de blocs */
    unsigned long pris;
    unsigned long jetons;
    int perdu;
    Allouer allouer;
    Liberer liberer;
    void *ctx;
};

/* Où en est la lecture d'un journal. */
struct LectureJournal {
    const struct BlocJournal *bloc;
    unsigned long pos;
    unsigned long precedent;     /* le masque du jeton rendu avant ; ~0 : jeton à remettre en entier */
};

void journal_ouvrir(struct Journal *j, Allouer allouer, Liberer liberer, void *ctx, unsigned long budget);
void journal_vider(struct Journal *j);           /* rend les blocs ; le journal reste ouvert et vide */
void journal_ecrire(struct Journal *j, const struct Jeton *jeton);
int journal_perdu(const struct Journal *j);

void journal_lire_debut(const struct Journal *j, struct LectureJournal *l);
/* Le jeton suivant dans *jeton (ses chaînes dans le journal) ; rend le nombre d'octets lus, 0 à la fin. Pour aller
   vite, seuls les champs posés par le jeton précédent sont remis à leur valeur par défaut : il faut redonner le même
   *jeton à chaque appel, ou appeler journal_jeton_inconnu avant d'en donner un autre. */
unsigned long journal_lire(struct LectureJournal *l, struct Jeton *jeton);
void journal_jeton_inconnu(struct LectureJournal *l);
/* Rejoue des jetons, les uns après les autres, jusqu'à max octets ou la fin : rend le nombre d'octets rejoués. */
unsigned long journal_rejouer(struct LectureJournal *l, RecepteurJeton recepteur, void *ctx, unsigned long max);

#endif
