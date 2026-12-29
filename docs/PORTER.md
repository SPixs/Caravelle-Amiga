# Porter Caravelle sur une autre machine

Vous voulez un navigateur pour un vieux Macintosh, un Atari, une console, autre chose ? Prenez `core/`. Il fait le plus long : lire le HTML et le CSS, placer le texte, décoder les
images, dessiner les lettres. Il ne connaît aucune machine : ses 54 fichiers C n'appellent rien du système, et de la bibliothèque C seulement `memcpy`, `memmove` et `memset`.

Cette page dit ce qu'il vous reste à écrire, et dans quel ordre. Vous avez déjà un portage ? Allez droit à [Passer d'une version à l'autre](#passer-dune-version-à-lautre).

## Voir tourner le cœur en une minute

[`outils/porter.c`](../outils/porter.c) est un navigateur muet, en un seul fichier. Les fonctions qui changent d'une machine à l'autre sont en tête, sous le titre « À remplacer ».

```bash
make porter
build/hote/porter                          # le moteur en flux : une liste d'ordres de dessin
```

```
TITRE  Un autre navigateur
FOND      0     0  500 x 329 #ffffff
FOND      8   113  484 x 36 #ffe8a0
CADRE     8   113  484 x 36, trait 1 #c09040
TEXTE     8    23  27 pixels gras #a03020 : Bonjour
TEXTE     8    80  12 pixels #000000 : Une
TEXTE    32    80  12 pixels gras #000000 : page
TEXTE   114    80  12 pixels souligne #0000ee lien 1 : lien
IMAGE     8   217  64 x 48 : photo.gif
```

Chaque ligne (en voici une partie) est un appel que votre machine sait déjà faire : écrire un texte à un endroit, remplir ou encadrer un rectangle, copier une image.

```bash
make polices
build/hote/porter --arbre build/polices/lisses page.ppm ma-page.html     # le moteur en arbre : la page peinte
```

## Choisir un moteur

| | En flux | En arbre |
|---|---|---|
| Rend | des lignes de texte et d'images placées ; **vous dessinez** avec les polices de la machine | des pixels RVB, lettres comprises ; **vous les copiez** à l'écran |
| Ressemblance avec Chrome | les couleurs, les marges, les cadres, les tableaux et les colonnes ; les lettres sont celles de la machine, en sept tailles au plus | au pixel près sur la plupart des pages sans JavaScript |
| Mémoire pour une page | 1 Mio au plus, le plus souvent de 20 à 250 Kio ; 1 Mio au plus aussi pour les styles | environ 4 Mio pour l'article « Amiga » de Wikipédia |
| Pile | 32 Kio | 512 Kio (la mise en page est récursive) |
| Affichage | dès les premiers octets | une fois les feuilles de styles arrivées |
| Processeur | essayé jusqu'au 68020 | une machine rapide, ou de la patience |

**Commencez par le flux**, même si vous visez l'arbre : la fenêtre, le réseau et les images sont les mêmes, et vous aurez une page à l'écran bien plus tôt.

À part la page, comptez 240 Kio pour `struct Page`, 8 Kio pour `struct Gabarit`, 43 Kio pour `struct Lisse` et 34 Kio pour `struct Moteur` : ce sont des variables globales ou des blocs
alloués, jamais des variables locales. Le code fait environ 770 Kio sur 68030, les deux moteurs et tous les décodeurs compris.

## Ce que vous écrivez

| À faire | Le cœur attend | Voir |
|---|---|---|
| Mémoire | deux fonctions, allouer et libérer | `allouer`, `liberer` dans `porter.c` |
| Taille des lettres (flux) | un tableau rempli une fois, à refaire si la fenêtre ou la police change | `mesurer` |
| Dessin (flux) | rien : vous parcourez les blocs, puis les lignes | `dessiner` |
| Dessin (arbre) | une bande de pixels RVB de la hauteur que vous voulez | `en_arbre` |
| Réseau | les octets de la page, dans des morceaux de n'importe quelle taille | `donner` ; `https/https.c` ; `src/chargeur.c` pour l'Amiga |
| Fenêtre, clavier, souris | rien | `src/vue.c`, `src/main.c` |

## Dans quel ordre

**1. Une page à l'écran.** Remplacez `largeur_lettre`, `montant`, `hauteur_police`, `dessiner_texte`, `remplir` et `encadrer` ; gardez la petite page comprise dans `porter.c`. Le cœur écrit en Latin-1 : si votre
machine a un autre jeu de lettres, passez par une table de 256 octets, pour mesurer comme pour dessiner.

**2. Défiler.** `dessiner(page, haut, bas)` refait n'importe quelle tranche de la page : redessinez seulement celle que le défilement découvre, le dessin coupé à cette tranche. L'ordre compte : le fond de
la page, les blocs (`page_bandes`), ce que les lignes ont de peint sous leur texte, puis leur texte. Une ligne peut commencer plus haut qu'une autre et finir plus bas : deux colonnes voisines ont chacune les leurs.

**3. Les liens.** Chaque morceau porte un numéro de lien. Au clic, retrouvez le morceau sous le pointeur, puis `page_lien(page, numéro)` et `url_resoudre` pour l'adresse complète.

**4. Le réseau, en HTTP d'abord.** Demandez la page, donnez `Content-Type` à `page_type`, puis chaque bloc reçu à `page_lire`. Dessinez les lignes nouvelles sans attendre la fin.
`page_lire` s'arrête quand la page appelle une feuille de styles : `donner` montre comment la chercher et reprendre. `core/cookies.c` s'occupe des cookies, `core/url.c` des adresses.
Beaucoup de sites renvoient aussitôt vers HTTPS ; un petit serveur sur votre PC, ou `http://frogfind.com/`, suffit pour cette étape.

**5. Les images.** `image_dimensions` lit la taille au début du fichier ; `image_travail` dit combien de mémoire il faut ; `image_preparer` décode à la taille affichée. Avec une palette
(`core/trame.h`), il rend un octet par pixel, tramé vers les couleurs de votre écran, noir et blanc compris ; sans palette, du RVB. Quand la page ne donne pas la taille de ses images,
`page_sans_taille` les nomme : une fois les tailles connues, relisez la page, en les donnant par `page_tailles`.

**La seconde lecture.** La largeur d'une colonne de tableau ne se sait qu'à la dernière rangée. Si `page_a_relire` le demande, `en_flux` relit la page avec les mesures de la première
lecture, sans redemander les feuilles de styles : leurs règles sont gardées à part (`page_css`). Sans elle, la liste d'Aminet serait deux fois plus haute. Gardez donc le texte de la page, ou ses jetons
(`page_journal`, `page_rejouer`), qui se relisent plus vite.

**6. Les formulaires.** `page_champ` donne les champs, `page_formulaire_adresse` l'adresse à ouvrir. La recherche sur le web en découle : `url_a_chercher` et `url_recherche`.

**7. HTTPS.** C'est le plus gros morceau après la fenêtre. `rivagehttp.library` ne tourne que sur l'Amiga, mais ce qui la rend rapide est ici, dans [`https/`](../https/LISEZMOI.md), pour
aller avec [BearSSL](https://bearssl.org) (licence MIT, en C, sans allocation de mémoire). [`https/https.c`](../https/https.c) ouvre une page en HTTPS et la donne à `porter` :

```bash
make https BEARSSL=../bearssl-0.6
build/hote/https https://aminet.net/ > page.html && build/hote/porter page.html
```

Sur un processeur de 25 à 30 MHz, tout se joue à l'ouverture de la connexion. Avec BearSSL seul, elle peut demander plus d'une minute de calcul, et beaucoup de serveurs raccrochent bien
avant. L'exemple fait ce qu'il faut pour l'éviter :

- proposer d'abord les courbes X25519 et P-256 seulement : un échange P-384 coûte près de vingt fois plus, et certains serveurs le choisissent si on le leur offre. `https/x25519_d_abord.py` corrige BearSSL, qui met P-256 devant ;
- faire l'échange X25519 avec `fast25519.c`, vérifier les signatures avec `ecfast.c` et `fastrsa.c`, et retenir avec `sigmemo.c` celles des certificats déjà vues ;
- reprendre la session quand on revient sur un serveur : il ne reste presque rien à calculer. Garder aussi la connexion ouverte entre deux demandes.

Deux choses ne se négligent pas : une horloge juste, sans quoi tous les certificats semblent périmés, et 32 octets vraiment imprévisibles pour le générateur.

**8. Le moteur en arbre**, si la machine le permet. Il lui faut les polices de `make polices`, une vraie pile et des écrans d'au moins 256 couleurs. `peindre_page` peint la bande que vous lui
donnez : 32 rangées suffisent, la page entière n'a jamais à tenir en mémoire.

## Sur un Macintosh 68k

Le cœur se compile tel quel, sans avertissement, avec [Retro68](https://github.com/autc04/Retro68), et `porter.c` donne une application Macintosh. **Cette application a été construite, pas
encore lancée sur un Macintosh** : dites-nous ce qui se passe.

```bash
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/caravelle" -w /caravelle --entrypoint /bin/bash ghcr.io/autc04/retro68 -c '
  mkdir -p build/mac && cd build/mac &&
  for f in ../../core/*.c ../../outils/porter.c; do m68k-apple-macos-gcc -m68030 -std=gnu99 -O2 -I../../core -c $f || exit 1; done &&
  m68k-apple-macos-g++ -o porter.bin *.o -lRetroConsole'
```

| Le cœur demande | Sur Macintosh |
|---|---|
| allouer, libérer | `NewPtr`, `DisposePtr` ; donnez 4 Mio ou plus à l'application |
| la largeur d'une lettre, sa hauteur | `TextFont`, `TextSize`, `TextFace`, `CharWidth`, `GetFontInfo` |
| écrire, remplir, encadrer | `MoveTo` et `DrawText`, `PaintRect`, `PenSize` et `FrameRect` ; `RGBForeColor` avec Color QuickDraw |
| copier une image | un `GWorld` ou un `PixMap`, puis `CopyBits` |
| les accents | une table de Latin-1 vers MacRoman : « é » est 0xE9 ici, 0x8E là-bas |
| le réseau | MacTCP, ou Open Transport sur les systèmes plus récents |

BearSSL et `https/`, assembleur compris, se compilent et se lient aussi avec Retro68 pour 68030.

Deux précautions : agrandissez la pile au démarrage (`SetApplLimit`, avant `MaxApplZone`), et appelez `WaitNextEvent` pendant les longs calculs. Donnez la page au cœur par petits blocs :
entre deux, votre boucle d'événements reprend la main.

## Ce qui surprend

- **Un octet entre 0x81 et 0x9F** dans un texte du moteur en flux n'est pas une lettre : c'est un trait de cadre, une flèche ou un pavé. `core/symboles.h` dit comment le tracer.
- **Deux réglages du gabarit, `au_pixel` et `interligne_css`**, donnent à la page ses marges, ses hauteurs, ses cadres et son interligne. L'exemple les met à 1, comme Caravelle depuis la version 0.7. Un portage
  écrit avant, avec eux à 0, marche toujours : la page y est faite de lignes d'une hauteur fixe, et `page_bandes` ne donne rien. Pour passer à 1, reprenez `dessiner` et ce qu'il appelle dans `outils/porter.c`.
- **Des pixels non carrés** : `hauteur_pixel` vaut 2 si un pixel est deux fois plus haut que large. Les images et les hauteurs suivent.
- **La page peut être coupée** : `page_tronquee` le dit quand son budget de mémoire est atteint. Montrez-le à l'utilisateur.
- **La même page donne les mêmes lignes partout**, à largeurs de lettres égales. `core/description.c` l'écrit en texte : comparez votre machine au PC, et le premier écart vous montre
  le défaut.
- **`int` doit avoir 32 bits.** Avec un compilateur où il en a 16, rien ne marchera. L'ordre des octets, lui, est indifférent.

## Passer d'une version à l'autre

Pour chaque version : ce qu'un portage doit changer, ce qu'il peut reprendre, ce qu'il gagne sans rien faire. Le reste du dépôt (`src/`, `include/`, `js/`) est propre à l'Amiga ou aux scripts :
s'il ne vous sert pas, ses changements ne vous regardent pas.

Chaque version est une étiquette git. Pour voir par vous-même tout ce qui peut toucher un portage :

```bash
git diff --name-status v0.6.1 main -- core https | grep ^A      # les fichiers nouveaux
git diff v0.6.1 main -- 'core/*.h' outils/porter.c              # les fonctions, les structures, l'exemple
```

Après une mise à jour, recompilez tout `core/` : des structures changent de taille. L'exemple livré avec la 0.6.1, le même depuis la 0.1, se compile encore sans avertissement avec le cœur de la 0.7 et lit
les 65 pages de nos essais.

### De la 0.6.1 à la 0.7

**À changer**
- Compilez aussi `core/reduire.c`.
- Si vous appelez la trame vous-même : `trame_ouvrir` reçoit un tableau de `largeur` entiers `unsigned` (avant, 6 × (`largeur` + 2) entiers courts), et `trame_ligne` des pixels en `unsigned`, faits chacun par
  `VOIES(rouge, vert, bleu)` (avant, trois octets par pixel). `outils/image.c` montre comment. **Attention** : bien des compilateurs C n'en font qu'un avertissement, et les couleurs sont alors fausses.
  Si vous passez par `image_preparer`, rien ne change.
- Si vous lisiez les champs de `struct Palette` : ils ont changé. `palette_ajouter`, `palette_proche` et les autres fonctions s'emploient comme avant.

**À reprendre, si vous le voulez**
- La nouvelle mise en page du moteur en flux : marges, hauteurs, fonds et cadres des blocs, au pixel. Mettez `au_pixel` et `interligne_css` à 1 dans le gabarit, puis reprenez `dessiner` et ce qu'il appelle dans
  `outils/porter.c` : les fonds et les cadres sont maintenant à part, dans `page_bandes`. Sans ces réglages, les lignes gardent une hauteur fixe, comme avant.
- La seconde lecture d'une page qui a des tableaux, et les styles gardés à part de la page (`page_a_relire`, `page_css`) : `en_flux`, dans le même fichier. Cela existait, l'exemple ne le montrait pas.
- Dans `https/`, trois fichiers nouveaux : `fast25519.c` pour ouvrir une connexion plus vite, `fastrsa.c` pour vérifier les signatures RSA, `gcmfast.c` pour déchiffrer.

**Ce que vous gagnez sans rien faire**
- Lire une page demande 29 à 45 % de temps en moins, et ses images se chargent environ deux fois et demie plus vite : mesuré sur un Amiga 1200 à 28 MHz (68EC020), écran à palette, avec la nouvelle mise en page.
- Des rayures et de fausses couleurs ont disparu de certaines photos JPEG très réduites (défaut des versions 0.6 et 0.6.1).
- Des pages plus justes : avec l'ancien exemple tel quel, 93 % des mots que montre Chrome, contre 85 % (moyenne de 63 pages) ; 95 % avec le nouveau.

### De la 0.6 à la 0.6.1

Rien à changer. Des feuilles de styles mal lues le sont bien : première règle perdue après une marque UTF-8, valeurs collées comme `margin: var(--a)0`.

### De la 0.5 à la 0.6

- Compilez aussi `core/bouts.c` et `core/masque.c`.
- Moteur en arbre : `struct Moteur` a deux fonctions de plus, `relire` et `relire_morceaux`, pour reprendre du disque une feuille de styles dont la mémoire a été rendue. Laissées à zéro, elles ne servent pas.
- Un JPEG progressif demande sept fois moins de mémoire.

### De la 0.4 à la 0.5

- Compilez aussi `core/chercher.c`, `core/listes.c` et `core/telecharge.c`.
- Moteur en arbre : `image_travail_fin` et `image_preparer_fin` ont un paramètre de plus (NULL pour chacun : comme avant) ; `lisse_web` aussi, la taille où figer une police variable.

### De la 0.3 à la 0.4

Rien à changer.

### De la 0.1 à la 0.3

- Compilez aussi `core/brotli.c`, `core/fraicheur.c`, `core/geometrie.c`, `core/scripts.c`, `core/variable.c` et `core/woff2.c`.
- Moteur en arbre : `lisse_web` prend la graisse de la police.

## Et la licence ?

Caravelle est sous GPL version 3. Vous pouvez en faire votre navigateur, le modifier et le distribuer ; il restera alors sous cette licence, avec son code source. Si vous corrigez un
défaut du cœur, proposez-le ici : toutes les versions en profiteront. Et si vous portez Caravelle, dites-le, nous mettrons un lien.
