# Le code de Caravelle

Ce document dit comment Caravelle est fait et où chercher. Pour l'usage, voir le [guide](fr/Caravelle.md) ; pour une autre machine que l'Amiga, voir [Porter Caravelle](PORTER.md).

## Trois idées

1. **Un cœur portable.** `core/` transforme des octets en page prête à dessiner. C'est du C99 qui ne connaît ni l'Amiga, ni le réseau, ni `malloc` : on lui donne la mémoire, la
   largeur de la fenêtre et celle de chaque lettre. Le même code tourne sur le PC, où il est essayé avec les outils modernes (ASan, UBSan), et sur l'Amiga.
2. **Tout est borné.** Chaque page a un budget de mémoire. Quand il est atteint, la page s'arrête proprement et le dit. Rien n'est demandé au système sans vérifier la réponse.
3. **Le réseau n'arrête jamais la fenêtre.** Les chargements vivent dans des processus à part, qui échangent des messages Exec avec le programme.

## Le trajet d'une page

```
adresse ─▶ chargeur (processus) ─▶ octets ─▶ cœur : HTML ─▶ styles ─▶ mise en page ─▶ src/vue.c : dessin
                  ▲                                 │
                  └──── feuilles de styles, images ◀┘
```

1. `src/main.c` reçoit une adresse et la confie à un **chargeur** (`src/chargeur.c`), qui parle au réseau par `rivagehttp.library`.
2. Les octets arrivent par blocs de 4 Kio. Un bloc n'est envoyé qu'une fois le précédent rendu : un réseau rapide ne peut pas remplir la mémoire.
3. `page_lire` (`core/page.c`) les donne au moteur, qui en tire des lignes ou des opérations à dessiner.
4. Les images sont demandées aux chargeurs, qui les décodent à leur taille d'affichage.

## Les deux moteurs

`core/page.c` est la porte d'entrée des deux ; il choisit d'après ce que l'appelant lui donne.

### En flux : le Workbench, Rivage Classic et Studio

La page n'est jamais gardée en entier : seulement les éléments ouverts, et le résultat. C'est ce qui permet d'afficher dès les premiers octets et de tenir dans 1 Mio.

| Fichier | Rôle |
|---|---|
| `html.c`, `caracteres.c` | des octets aux jetons (balises, attributs utiles, texte), quel que soit le découpage ; UTF-8, Windows-1252, ISO-8859-15 |
| `css.c` | les feuilles et la cascade, sur les éléments ouverts |
| `page.c` | des jetons aux appels de mise en page : marges, listes, colonnes, formulaires |
| `mise_en_page.c`, `rangee.c`, `tableau.c` | les lignes, les blocs côte à côte, les tableaux |
| `journal.c` | les jetons gardés, pour refaire la mise en page sans relire la page quand une taille d'image arrive |

Un pixel du CSS y vaut une rangée de l'écran, ou une demie quand ses points sont deux fois plus hauts que larges (`Gabarit.hauteur_pixel`, `au_pixel`). Ce qu'une page cache ne coûte presque rien : ni style, ni jeton
(`tait`, `core/css.h`), sauf un `<nav>`, que le menu sait montrer.

### En arbre : les écrans en couleurs vraies

Il garde le document entier et refait les calculs d'un navigateur moderne. Les places sont en 64es de pixel, comme dans Chrome.

| Fichier | Rôle |
|---|---|
| `arbre.c` | le HTML devient un arbre, avec les règles de fermeture de HTML5 |
| `cascade.c`, `css_valeurs.inc`, `proprietes.inc` | sélecteurs, cascade, style calculé ; deux éléments de même style le partagent. `outils/proprietes.py` écrit la table des propriétés |
| `boites.c`, `disposer.c`, `lignes.c` | les boîtes ; blocs, flottants, positions ; les lignes de texte |
| `flex.c`, `grille.c`, `table.c` | rangées flexibles, grilles, tableaux |
| `truetype.c`, `contour.c`, `lisse.c` | les polices TrueType et WOFF, et leurs lettres lissées |
| `affiche.c`, `peintre.c` | ce que la page peint, dans l'ordre de Chrome ; puis la peinture d'un rectangle, en RVB 24 bits |
| `moteur.c` | l'ensemble |

### Commun aux deux

| Fichier | Rôle |
|---|---|
| `image.c`, `jpeg.c`, `png.c`, `gif.c`, `webp.c`, `vp8l.c`, `svg.c`, `inflate.c` | les images, décodées directement à la taille voulue |
| `jpeg_ecran.inc`, `jpeg_voies.inc`, `couleur.h` | le JPEG et le WebP pour un écran à palette (voir « Une photo sur un écran à palette ») |
| `brotli.c`, `woff2.c` | les polices WOFF 2 des pages, dépliées en TrueType (dictionnaire : `ressources/Brotli.mots`) |
| `variable.c` | une police variable figée à la graisse demandée : un même fichier les donne toutes |
| `echelle.c`, `reduire.c`, `trame.c` | réduction, en couleurs vraies puis pour un écran à palette ; passage aux couleurs de cet écran |
| `cache.c` | les images décodées, gardées sous un budget |
| `url.c`, `cookies.c`, `fraicheur.c`, `sha256.c` | adresses et recherche, cookies (et leur texte pour le disque), combien de temps une réponse peut resservir, imprévisible pour HTTPS |
| `chercher.c` | trouver un mot dans la page montrée, sans tenir compte des accents ni des majuscules |
| `listes.c` | les signets et l'historique : une ligne par page, « adresse, tabulation, titre » |
| `telecharge.c` | une réponse se montre ou se garde ; un nom de fichier que le serveur ne peut pas détourner |
| `reserve.c` | la mémoire : une réserve grandit par blocs et se rend d'un coup |
| `description.c` | la mise en page écrite en texte, pour comparer deux machines |

### Une photo sur un écran à palette

Le processeur visé fait 28 MHz, et une photo a cent mille pixels : chacun a droit à quelques centaines de cycles, du fichier à l'écran. Quatre idées :

1. **Trois composantes dans un mot de 32 bits** (`VOIES`, `core/trame.h`), dix bits chacune, du décodeur à la trame. Une addition, une moitié, un quart, une borne valent pour les trois à la fois.
2. **Ne décoder que ce qui se verra.** Un JPEG se lit à la moitié, au quart ou au huitième, dans chaque sens à part (`JPEG_ECRAN`) : sur Rivage Classic, 8 × 4 échantillons par bloc. Sa transformée
   (`jpeg_ecran.inc`) fait cinq produits de 16 bits au lieu de douze de 32, et n'est pas moins juste.
3. **La trame cache l'arrondi**, pas les défauts de place : la table des couleurs n'a que 8 192 cases, mais la réduction (`core/reduire.c`) mêle les pixels au quart près.
4. **Demander le bon format** : le WebP coûte quatre à dix fois plus. `src/chargeur.c` ne l'annonce que pour un écran en couleurs vraies.

Chaque rangée finie est aussitôt rangée en plans de bits (`src/plans.c`, `image_avance` dans `src/chargeur.c`), décalée comme elle le sera à l'écran, et montrée : `src/raster.c` la pose par mots
longs entiers dans la mémoire Chip. Un fond n'écrit que les plans qui changent, et toujours par bandes de seize rangées : un plan après l'autre sur toute la hauteur, l'œil verrait de fausses couleurs. Rien n'est peint dessous (`images_couvrir`, `src/vue.c`).

## La mémoire

Une page vit dans une **réserve** (`core/reserve.h`) : on y prend, on n'y rend rien, et tout part en quittant la page. Pas de fuite possible, pas de mémoire morcelée. Les budgets : 1 Mio
par page en flux, 768 Kio d'images décodées ; davantage pour le moteur en arbre, réservé aux grosses machines.

### Quand la place manque

Sur une machine de 64 Mio, les scripts d'une grande page prennent tout ce qu'il y a. `Caravelle.js` le voit venir (`js/amiga.c`, `serrer`) et demande de la place trois fois, de plus en plus fort ;
Caravelle répond (`src/ressources.c`, `res_serrer`) :

1. ses caches de fichiers et d'images se réduisent ;
2. la page affichée est **figée** (`core/moteur.c`, `moteur_figer`) : ses règles, ses styles et ses boîtes s'en vont, il ne reste que le document et la liste de ce qui se peint. Elle se lit,
   défile et se clique comme avant ; s'il faut la refaire, elle se dégèle. Les chargeurs inoccupés s'arrêtent, les feuilles lues rendent leur texte, et les fonctions JavaScript le leur ;
3. même les images déjà peintes partent.

Les règles CSS ne tiennent pas au texte de leurs feuilles : elles en recopient ce qu'il leur faut (`core/cascade.c`, `tenir`). Une fois les scripts finis, s'il n'y a pas la place pour eux et pour
la page qu'ils laissent, même en empruntant (plus bas), elle se montre sans eux (`scripts_congedier`). Un clic sur un élément qui n'a que son script les fait alors revenir : le programme redemande la page, refait
tourner ses scripts, refait dans l'ordre les clics faits depuis le début (`scripts_geste`), et la page qui en sort remplace l'autre. L'élément est retrouvé par sa place dans le document et
sa classe (`moteur_chemin_script`, `retrouver` dans `js/dom.js`) ; s'il n'y est plus, rien ne change. Enfin, si la mémoire les a arrêtés plusieurs fois, leur page est refusée et celle d'avant reste.

La page finie s'écrit même quand il ne reste presque rien (`js/amiga.c`, `ecrire_seule`) : le code des scripts du site s'en va, puis, s'il le faut, elle s'écrit dans les trous de leur tas.
Ce tas (`js/tas.c`) reçoit du système des terrains de 128 Kio, moins quand la mémoire est en miettes, et les découpe lui-même.

**Le code qui dort va sur le disque.** Dans une grande page, cinq fonctions sur six ne sont jamais appelées. Quand la mémoire des scripts est comptée (moins de 48 Mio) et qu'il en reste peu,
celles que personne n'a appelées depuis un moment s'écrivent dans des fichiers à côté du programme, `Caravelle.echange000` et les suivants (24 Mio au plus, 3 à 7 d'ordinaire), effacés avec
la page. En mémoire, une fonction n'a plus que sa fiche ; son code revient à son premier appel. Celles qu'elle seule connaît partent tout entières (`JS_SleepFunctions`, dans
`js/quickjs/quickjs.c`). Disque plein ou protégé : tout reste en mémoire, comme sans cela ; sur un volume presque plein, le cache des pages laisse 10 Mio à ces fichiers (`depot_ouvrir`). Le
texte de la page y est aussi (`Caravelle.page`), pour qu'un clic fasse revenir ses scripts sur la même page. La moitié de ce code, ce sont des octets nuls (des nombres de 32 bits) : ils n'y
vont pas (`core/masque.c`). Des fichiers de 64 Kio plutôt qu'un grand : pour aller quelque part dans un fichier, le système de fichiers d'AmigaOS en suit la chaîne depuis le début. Chacun
lui apporte deux tampons, rendus à la fin, pour qu'il garde ces chaînes au lieu de les relire (`tampons_regler`). Ils se relisent par pages d'un demi-Kio, les plus récentes gardées. Les
variables qu'une fonction capte restent avec sa fiche : l'exécution d'une fonction fabrique toutes celles qu'elle contient, et chacune relisait son code pour elles seules. Le code qui reste
éveillé se rassemble ensuite (`js_gather_code`) : quelques fonctions, ici et là, retenaient les arènes de toutes celles qui dorment.

**Une mise en page demandée par un script tient dans des miettes.** Il faut près de 3 Mio, au pire moment. Avant, tout ce qui peut dormir dort, les objets rassemblent leurs tables, ceux qui ont
la même forme la partagent (`place_faire` dans `js/hote.c`, `JS_Gather`). Pendant, elle prend des blocs de 4 Kio dans les trous du tas s'il ne reste rien d'autre ; sa réponse reste en morceaux
(`lignes_mesure`). Le texte d'un `<style>` ne l'accompagne pas : un nom suffit, puisque ses règles sont gardées (`tenue_de`, `js_feuille`), ce qui profite à toutes les machines.

**La page finie emprunte les trous de leur tas.** Ses règles, ses styles et ses boîtes demandent 4 à 6 Mio, mais ils ne vivent que le temps de la disposer, et ses scripts dorment alors : ils
se font dans les trous de leur tas (`page_empruntera` et `trous_rendre` dans `src/main.c`, `Trouer` dans `core/reserve.h`), rendus avant que les scripts ne se réveillent. Pendant ce temps,
les feuilles gardées sur le disque se lisent par morceaux, 256 Kio au plus, coupés entre deux règles (`depot_morceaux`, `cascade_coupe`, `moteur_feuille_morceau`), et aucune image ne se décode.
Ainsi les scripts restent, et un clic leur va directement, au lieu de les relancer tous. S'il manque quand même quelque chose à la page (une feuille, une boîte, une image de l'écran), ils
partent, et elle se refait sans eux : ce qui se voit passe avant des scripts endormis. Son texte, écrit lui aussi dans leur tas, en sort alors par leur programme, une fois sa page fermée
(`sortir_du_tas`, `js/amiga.c`) : chaque terrain vidé sert aux morceaux du suivant.

Leur programme relit de même ses propres feuilles, directement sur le disque (`relire_morceaux`) : pour mesurer, il oublie leur texte dès qu'il en a les règles, et une grosse feuille ne
trouvait plus de bloc à sa taille. Quand il en manque une malgré tout, la mesure se refait une fois la place faite (`ReglesGardees.manque`).

**Une image n'a pas besoin d'un seul bloc.** Quand il n'y en a pas d'assez grand, elle tient en bandes de 12 Kio, ou de 4 (`struct ImageBandes`, `core/image.h`) ; une rangée négative le dit au
peintre. D'une planche d'icônes, seules les lignes que la page montre sont gardées (`image_lignes`, `core/moteur.c`). Un JPEG progressif garde ses coefficients sans leurs zéros, en une suite que
chaque balayage relit et réécrit (`core/jpeg.c`, `struct Suite`) : sept fois moins de mémoire que 64 valeurs par bloc. Si elle manque en chemin, la photo est moins fine.

**Peu de grandes demandes.** La mémoire est en morceaux bien avant d'être pleine. Un bloc de 512 Kio reste de côté pour elles (`js/amiga.c`, `cote`) ; chercher un mot dans le HTML de toute la
page ne le recolle pas ; la taille d'une image se lit dans son début. Un script qui écrit tout le HTML de la page quand il ne reste rien échoue, lui seul.

**Un script n'est jamais entier en mémoire.** Il voyage et attend son tour comme le serveur l'envoie, compressé, en morceaux de 32 Kio (`core/bouts.h`, `lire_bouts` dans `src/chargeur.c`) :
le quart de sa place, et pas de grand bloc. Il ne s'ouvre qu'en étant lu : QuickJS le parcourt par une fenêtre de 64 Kio, où la décompression écrit directement (`JS_EvalSource`,
`gzip_suite`), et ne revient presque jamais plus loin en arrière. Une fonction analysée tient aussitôt dans un seul bloc, sans ce qui ne sert qu'à l'analyse (`JSFoldedFunction`). Un script
d'un mégaoctet demandait un bloc de sa taille, et cinq fois sa taille en tout au pire moment ; il lui en faut trois. Si même cela manque, le programme fait de la place et recommence une
fois ; puis ce script est tenu pour absent (événement `error`), et la page continue sans lui (`compiler_venu`, `js/hote.c`). Toutes les machines passent par là : c'est aussi moins de copies.

**Un refus se dit.** Un fichier que la mémoire refuse revient avec les octets qu'il lui fallait d'un seul tenant (`ReponseJs.manque`), pas comme un fichier vide : le programme fait de la place,
et le redemande une fois si un trou assez grand s'est ouvert (`lire`, `js/hote.c`). Et une page finie laisse au moins 3 Mio au système (`systeme_menager`, `src/main.c`) : ce qui ne se voit pas
s'en va, puis elle se fige.

## La couche Amiga

| Fichier | Rôle |
|---|---|
| `src/main.c` | la boucle des événements, la navigation, l'ordre des chargements |
| `src/chargeur.c` | un processus par connexion ; garde la connexion ouverte entre deux demandes ; décode les images |
| `src/vue.c` | la fenêtre, le clavier, le défilement, les couleurs de l'écran, le dessin |
| `src/raster.c`, `src/plans.c` | l'écran à plans de bits, écrit directement par le processeur : rectangles, lettres, images, défilement |
| `src/panneau.c` | la liste posée par-dessus la page : le menu, une liste déroulante |
| `src/presse.c` | le presse-papiers du système |
| `src/telecharge_disque.c` | un fichier du réseau écrit sur le disque sous un nom provisoire, renommé quand il est entier |
| `src/carnet.c` | les petits fichiers gardés d'une séance à l'autre : cookies, signets, historique |
| `src/rvb.c` | la fenêtre en vraies couleurs, donnée à la carte graphique par Picasso96 ou CyberGraphX |
| `src/horizon.c` | le cadre en vraies couleurs autour de la page : où sont les boutons, le champ, la bande d'état ; sur Rivage Horizon, la fenêtre aussi |
| `src/cadre.c` | le dessin de ce cadre hors de Rivage Horizon : boutons, champ, barres, jauge (icônes : `outils/icones_cadre.py`) |
| `src/disque.c` | les adresses `file:` : fichiers, textes, listes des tiroirs et des volumes |
| `src/machine.c` | la page « À propos de cette machine » (`about:`) et `Caravelle INFOS` |
| `src/ressources.c` | les images et les polices du moteur en arbre : dans quel ordre les demander |
| `src/depot.c` | les fichiers des pages gardés sur le disque : leur index, à l'interface ; leur lecture et leur écriture, dans les chargeurs |
| `src/scripts_page.c` | les scripts de la page affichée : lance `Caravelle.js`, lui donne la page, ses fichiers et les clics (`include/scripts_js.h`) |
| `src/ancres.c`, `src/alea.c` | les autorités de confiance ; l'heure et l'imprévisible pour HTTPS |
| `src/langue.c` | les textes, en anglais ou en français |
| `src/piege.c`, `src/garde.c`, `src/profil.c` | mise au point seulement : `make amiga PLUS=-DCARAVELLE_PIEGE`, `PLUS=-DCARAVELLE_MESURES` |

`include/rivage/` contient des en-têtes de Rivage UI, l'interface commune des applications de Rivage : barres de défilement, boutons, champ d'adresse. Ils sont repris tels quels ; ne les
modifiez pas ici.

Trois règles apprises en route :

- **Les couleurs.** Un écran n'affiche que 2 puissance *profondeur* couleurs, mais sa table peut en décrire davantage. Un stylo au-delà sort dans une autre couleur.
- **La pile.** Un Shell en donne 4 Kio ; Caravelle s'en donne une de 96 Kio au démarrage, et une à part au moteur en arbre, à la mesure de la profondeur de la page (`PILE_MOTEUR`) : dans le
  moteur, rien de grand sur la pile d'une fonction récursive.
- **Une session de `rivagehttp.library` appartient à la tâche qui l'a ouverte.** Tout passe par le même processus, jusqu'à la fermeture. Il garde aussi sa base de `bsdsocket.library` d'une
  connexion à l'autre (`rh_tenir`) : la recréer chaque fois faisait oublier à un 68020 émulé tout le code qu'il avait traduit.

## Les scripts des pages

`js/` contient un second programme, `Caravelle.js`, que Caravelle ne charge que sur un écran en couleurs vraies, quand la page a des scripts. Les deux ne
partagent que des messages : un script fautif ne touche pas au navigateur.

| Fichier | Ce qu'il fait |
|---|---|
| `js/quickjs/` | QuickJS, le moteur JavaScript de Fabrice Bellard et Charlie Gordon (licence MIT) ; nos retouches : `MODIFICATIONS` |
| `js/dom.js` | la page vue par ses scripts : l'arbre, les événements, les sélecteurs, `fetch`, les minuteries à temps virtuel. Compilé à la construction (`outils/dom_compile.c`), pas à chaque page |
| `js/hote.c` | relie les deux : lire une adresse, mesurer, borner le temps et la mémoire ; et ce que toute page demande sans cesse au DOM, en C : chercher par sélecteur, lire une balise, `parentNode`, `getAttribute`, écrire la page rendue |
| `js/places.c` | la mise en page du cœur, pour les scripts qui demandent où sont les choses (voir plus bas) |
| `js/doubles.c` | les nombres à virgule au bit près : la bibliothèque du système tronque ses divisions. En assembleur 68020, somme et produit pour l'interpréteur, là où sont ses deux valeurs, entiers compris (`COURTE`) ; les cas rares au C |
| `js/tas.c`, `js/amiga.c` | la mémoire d'une page, rendue d'un coup ; le programme sur l'Amiga |

Un script qui change la page puis demande une taille ne fait pas tout remettre en forme. `js/dom.js` (`morceau`) ne donne au cœur que le bloc qui contient ce qui a changé ; dans ce bloc,
un élément que rien n'a touché devient une **boîte solide** (`core/disposer.h`) : son style s'applique encore, mais son contenu est remplacé par ses mesures. Les règles arrivées avec un
nouveau `<style>` s'ajoutent aux autres, et seuls les éléments qu'elles visent sont repris. Entre deux mises en page, les règles restent lues, feuille par feuille
(`core/moteur.c`, `regles_ajuster`) : seule une feuille nouvelle est lue. Quand un changement peut toucher n'importe quoi, toute la page est refaite : vingt-quatre fois
au plus.

Quand le lecteur descend, la page l'apprend (`include/scripts_js.h`) : celles qui se complètent au défilement s'allongent sans que l'écran saute.

La page s'affiche d'abord sans ses scripts. Leur version la remplace ensuite, sauf si elle a perdu du texte : plus d'un dixième de lettres en moins à l'écran, ou plus de la moitié si elles sont
seulement cachées. `outils/scripts.c`
fait la même chose sur le PC : `build/hote/scripts --adresse URL page.html`. `ENV:CaravelleScripts` à 0 les éteint ; `ENV:CaravelleJournal` donne le fichier
où écrire leurs erreurs.

## Les essais

- `make test` : le cœur sur le PC. `tests/coeur/test_coeur.c` contient les cas ; `tests/coeur/horizon/` de petites pages dont les places sont comparées à celles que Chrome a données (écrites par
  `chrome.mjs`), à un 32e de pixel.
- `build/hote/rendu page.html` écrit la mise en page en texte ; avec `--morceau 7`, la page arrive 7 octets à la fois, et le résultat doit être le même.
- `make test-scripts` : de petites pages à scripts, comparées à Chrome avant et après des clics, puis rejouées à cinq limites de mémoire (`--borne N`, le tas de l'Amiga sur N Kio) : aucune ne doit
  planter, quoi que la mémoire refuse. Les valeurs de QuickJS prennent sur le PC les mêmes chemins courts que sur l'Amiga (`V_TAG`), pour que ces essais les voient.
- `outils/voir.py` montre une vraie page, par le moteur en arbre, en image.
- Sur l'Amiga, `SORTIE=fichier` écrit la même description que `rendu` : les deux doivent être identiques, octet par octet.
