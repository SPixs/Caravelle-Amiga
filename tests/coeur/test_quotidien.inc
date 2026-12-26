#include "chercher.h"
#include "moteur.h"

/* Ce que demande un usage de tous les jours : chercher, choisir du texte, cocher et envoyer. */
static struct Moteur moteur_essai;

/* Une page lue par l'un des deux moteurs de mise en page. */
static void lire_par(int arbre, struct Gabarit *g, const char *html)
{
    page_ouvrir(&page, g, allouer, liberer, NULL, 1 << 20);
    if (arbre) {
        moteur_ouvrir(&moteur_essai, &page, g->lisse, g->largeur, 600, allouer, liberer, NULL, 16UL << 20);
        page_moteur(&page, &moteur_essai);
    }
    page_lire(&page, (const unsigned char *)html, strlen(html));
    page_terminer(&page);
    if (arbre) moteur_disposer(&moteur_essai);
}

static void essais_quotidien_par(int arbre)
{
    char mot[MOT_MAX + 1], s[400];
    struct Gabarit g = arbre ? gabarit_essai : gabarit(40);
    struct Trouvaille t;
    struct Ancre a, b;
    struct Part parts[8];
    int k, n, f;
    n = mot_preparer(mot, "  \xC9t\xE9   CHAUD ");
    VERIFIER(n == (int)strlen(mot) && !strcmp(mot, "ete chaud"));
    VERIFIER(mot_preparer(mot, "   ") == 0);
    lire_par(arbre, &g, "<meta charset=iso-8859-1><p>Un \xE9t\xE9 <b>ch</b>aud.</p><p>ETE CHAUD, puis rien.</p>");
    mot_preparer(mot, "ete chaud");
    VERIFIER(page_chercher(&page, &g, mot, 0, 0, &t) == 2 && t.total == 2 && t.rang == 0 && t.nb >= 2);
    VERIFIER(page_chercher(&page, &g, mot, 1, 0, &t) == 2 && t.rang == 1 && t.nb >= 1 && t.parts[0].y > 0);
    VERIFIER(page_chercher(&page, &g, mot, 2, 0, &t) == 2 && t.rang == 0);
    VERIFIER(page_chercher(&page, &g, "absent", 0, 0, &t) == 0 && t.total == 0);
    VERIFIER(page_ancre(&page, &g, 0, 0, &a));
    b = ANCRE_FIN;
    n = (int)page_texte_choisi(&page, &g, &a, &b, s, sizeof(s) - 1);
    VERIFIER(n > 0 && n < (int)sizeof(s));
    s[n] = 0;
    VERIFIER(strstr(s, "Un \xE9t\xE9 chaud.\n") && strstr(s, "ETE CHAUD, puis rien."));
    VERIFIER(page_texte_choisi(&page, &g, &b, &a, s, 4) == n);      /* à l'envers, et sans place : la même longueur */
    VERIFIER(page_choisir(&page, &g, &a, &b, 0, 1000, parts, 8) >= 2);
    VERIFIER(page_choisir(&page, &g, &a, &b, 0, 1000, parts, 1) <= 1);
    b = a;
    page_ancre_mot(&page, &a, &b);
    VERIFIER(page_texte_choisi(&page, &g, &a, &b, s, sizeof(s)) == 2 && !memcmp(s, "Un", 2));
    page_fermer(&page);
    if (!arbre) {                                        /* les boutons du moteur en flux : ceux qui envoient sont des liens */
        lire_par(0, &g, "<button>Seul</button><form action=/f><input name=n value=x><input type=submit name=a value=Va>"
                 "<input type=button value=Rien><input type=reset><button name=ok value=1>Ok</button>"
                 "<button type=button>Non</button><button>Nu</button></form>");
        for (k = 1, n = 0; k <= (int)page.nb_liens; k++) {
            const char *l = page_lien(&page, (unsigned)k);
            if (!l || l[0] != PAGE_ENVOI) continue;
            VERIFIER(l[1] == 1 && !strcmp(l + 2, n == 0 ? "a=Va" : n == 1 ? "ok=1" : ""));
            n++;
        }
        VERIFIER(n == 3);
        page_fermer(&page);
        return;                                          /* les cases et les boutons ronds : le moteur en arbre seulement */
    }

    lire_par(arbre, &g, "<form action=/f method=post><input type=checkbox name=c value=1><input type=radio name=r value=a checked>"
                 "<input type=radio name=r value=b><label>Nom <input name=n value='x y'></label><button name=ok value=1>Ok</button></form>");
    f = page_champ_lu(&page, 0)->formulaire;
    n = page_formulaire_corps(&page, f, "ok=1", s, sizeof(s));
    VERIFIER(n > 0 && n < (int)page_formulaire_taille(&page, f, "ok=1") && !strcmp(s, "r=a&n=x+y&ok=1"));
    for (k = 0; k < page_nb_champs(&page); k++) {
        const struct Champ *c = page_champ_lu(&page, k);
        if (c->genre == CHAMP_CASE || (c->genre == CHAMP_RADIO && !c->coche)) VERIFIER(page_cocher(&page, k));
    }
    VERIFIER(page_formulaire_corps(&page, f, "", s, sizeof(s)) > 0 && !strcmp(s, "c=1&r=b&n=x+y"));
    VERIFIER(page_formulaire_corps(&page, f, "", s, 6) == -1);
    VERIFIER(page_formulaire_envoyer(&page, f, "", s, sizeof(s)) == PAGE_POST && !strncmp(s, "/f?", 3));
    VERIFIER(page_etiquette("http://a/") == -1);
    page_fermer(&page);
}

static void essais_quotidien(void)
{
    gabarit_essai = gabarit(80);
    gabarit_essai.lisse = &lisse_essai;
    VERIFIER(lisse_ouvrir(&lisse_essai, face_essai, allouer, liberer, NULL));
    essais_quotidien_par(0);
    essais_quotidien_par(1);
    lisse_vider(&lisse_essai);
}
