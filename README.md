# Caravelle

**Un navigateur web pour l'Amiga** : 68020, AmigaOS 3.0, sans coprocesseur. Il ouvre les sites d'aujourd'hui en HTTPS, lit leur CSS et montre leurs
images. Sur une machine rapide à carte graphique, il exécute aussi leur JavaScript.

*[English version](README.en.md)*

**Vous avez une autre vieille machine ?** Le cœur de Caravelle est du C portable qui ne dépend de rien : voir [Porter Caravelle sur une autre machine](docs/PORTER.md), avec un exemple
complet et le cas du Macintosh 68k.

![OpenStreetMap dans Caravelle, sur un Workbench à carte graphique](docs/images/openstreetmap.png)

## Ce qu'il fait

- **HTTPS** (TLS 1.2) et HTTP, redirections, cookies, connexions gardées ouvertes.
- **Usage de tous les jours** : onglets, signets, historique, recherche dans la page, téléchargements, copier et coller.
- **Comptes** : formulaires envoyés en POST, mot de passe masqué, cookies gardés d'une séance à l'autre si le site le permet.
- **HTML et CSS** : feuilles externes, sélecteurs, variables, colonnes, tableaux, grilles, formulaires.
- **Images** JPEG, PNG, GIF, WebP et SVG simples, tramées vers les couleurs de l'écran.
- **Polices des sites** : TTF, WOFF et WOFF 2, variables comprises, sur l'écran d'une carte graphique.
- **JavaScript**, sur une machine rapide à carte graphique : menus, onglets, carrousels, contenus chargés après coup.
- **Fichiers gardés** en mémoire et sur le disque : une page déjà vue se rouvre plus vite.
- **Recherche** : des mots tapés dans la barre d'adresse partent vers DuckDuckGo.
- **Pages du disque**, sans réseau : HTML avec styles et images, textes, contenu d'un tiroir (Ctrl-O, ou `Work:Docs/page.html`).
- **Mémoire bornée** : une page trop grosse est coupée et le dit ; elle n'emporte pas la machine.
- En français et en anglais.

Ce qu'il ne fait pas : les vidéos ; l'envoi de fichiers ; les sites qui demandent une épreuve contre les robots. Sans carte graphique ou sur une machine lente, pas de
JavaScript non plus.

## Deux moteurs, à savoir avant d'essayer

Caravelle a deux façons de mettre une page en forme :

1. **Le moteur en arbre** sert sur les écrans d'une carte graphique (Picasso96 ou CyberGraphX) en 16 bits ou plus : PiStorm, THEA1200, carte RTG. Il suit Chrome, au pixel
   près sur la plupart des pages. Il lui faut environ 7 Mio de mémoire Fast libre en 1280 × 720, et un processeur rapide. Avec 16 Mio libres, il exécute aussi les scripts ;
   64 Mio en tout suffisent à presque tous les sites essayés, et avec 128 les plus lourds vont plus vite.
2. **Le moteur en flux** sert partout ailleurs : écrans AGA ou ECS, 256 couleurs ou moins, peu de mémoire. Il affiche la page pendant qu'elle arrive, et il simplifie : quatre
   tailles de texte au plus, ni ombres ni positions absolues. Il est fait pour un 68020 à 28 MHz.
   Sur un vrai A1200 (carte Blizzard 1220/4, 28 MHz, 4 Mio), lire l'article « Amiga » de Wikipédia depuis le disque demande 10 secondes, et la page d'accueil d'AmigaFrance 3.

Le premier, sur un Workbench de 1024 × 720 à carte graphique :

![La page Amiga de Wikipédia par le moteur en arbre](docs/images/wikipedia.png)

Le second, sur un Workbench de 16 couleurs, sans carte graphique :

![Aminet par le moteur en flux](docs/images/aminet-workbench.png)

## L'essayer sur un Amiga

Il faut un 68020 ou mieux, AmigaOS 3.0, 4 Mio de mémoire Fast, une pile TCP/IP (`bsdsocket.library` 4) et une horloge à l'heure.

1. Prenez l'archive dans les [publications](https://github.com/SPixs/Caravelle-Amiga/releases) et décompressez-la.
2. Copiez le tiroir `Caravelle` où vous voulez, avec tout son contenu, au besoin par-dessus une version plus ancienne : signets et réglages restent.
3. Ouvrez-le et cliquez deux fois sur l'icône. Rien n'est à copier dans `LIBS:` : `rivagehttp.library`, qui parle au réseau, est dans le tiroir.

La suite est dans le [guide](docs/fr/Caravelle.md). Caravelle est mis au point dans un émulateur et essayé sur un A1200 à 28 MHz : **vos retours sur d'autres vraies machines comptent beaucoup.**

## L'essayer sur un PC, sans Amiga

Sous Linux, avec un compilateur C, Python 3, Pillow, FreeType et les polices DejaVu et Liberation (sous Debian ou Ubuntu :
`apt install gcc make python3-pil libfreetype6 fonts-dejavu fonts-liberation`) :

```bash
make rendu polices
python3 outils/voir.py https://fr.wikipedia.org/wiki/Amiga amiga.png
```

`amiga.png` montre la page comme le moteur en arbre la met en forme. Pour la lire en texte, comme le moteur en flux la range :
`build/hote/rendu --texte page.html`. `make scripts` donne `build/hote/scripts`, qui exécute les scripts d'une page et l'écrit telle qu'ils la laissent.

## Compiler

Sur le PC, les essais du cœur : `make test` ; ceux des scripts : `make test-scripts`.

Pour l'Amiga, il faut `m68k-amigaos-gcc`, les en-têtes du NDK 3.2, et le compilateur C du PC, qui prépare `js/dom.js`. L'image Docker de la chaîne qui sert à la mise au point contient tout, sauf Pillow, dont
seul `make paquet` a besoin :

```bash
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/caravelle" -w /caravelle stefanreinauer/amiga-gcc:gcc-v16.2 make amiga
```

`make paquet` range ensuite Caravelle, `Caravelle.js` (le programme des scripts), leurs polices, son catalogue et son icône dans `build/paquet/Caravelle/`.

`rivagehttp.library` n'est pas compilée ici : elle est fournie dans l'archive, et son interface est décrite dans [kit/rivagehttp.h](kit/rivagehttp.h).
Le code qui rend ses connexions HTTPS rapides (échange de clés, signatures, AES) est dans [https/](https/LISEZMOI.md), avec un exemple pour d'autres machines.

## Le code

- `core/` : le cœur, en C99 portable. HTML, CSS, mise en page, images, lettres. Il ne connaît pas l'Amiga.
- `js/` : les scripts des pages. QuickJS, retouché pour prendre moins de mémoire et aller plus vite, et la page vue par ses scripts.
- `src/`, `include/` : la couche Amiga. Fenêtre, clavier, processus de chargement.
- `tests/`, `outils/` : les essais et les outils du PC.
- `kit/` : ce qu'il faut pour compiler les textes, l'icône et l'accès au réseau.

La visite guidée est dans [docs/CODE.md](docs/CODE.md), et [docs/PORTER.md](docs/PORTER.md) explique comment en faire un navigateur pour une autre machine. Les noms et les commentaires sont en français.

## Défauts connus

- Des scripts abîment encore quelques pages : `SetEnv CaravelleScripts 0` les éteint.
- Les icônes prises dans un fichier SVG extérieur (`<use href="fichier.svg#nom">`) manquent : c'est le cas de certains forums.
- Un dessin SVG dont les couleurs viennent d'une feuille de styles (`.rouge { fill: red }`) peut manquer ou rester noir.

## Participer

Un défaut, une page mal rendue, une correction : ouvrez une *issue* ou une *pull request*. Lisez d'abord [CONTRIBUER.md](CONTRIBUER.md), une page.

## Licence

Caravelle est un logiciel libre, sous **licence GNU GPL version 3** ([LICENSE](LICENSE)), sans aucune garantie. Une permission est ajoutée au titre de l'article 7 : vous
pouvez l'employer et le distribuer avec `rivagehttp.library`, dont le code source n'est publié qu'en partie, dans `https/`. Les éléments venus d'ailleurs ont leur
propre licence : [LICENCES-TIERCES.md](LICENCES-TIERCES.md).

Les captures montrent des pages d'OpenStreetMap (carte © les [contributeurs d'OpenStreetMap](https://www.openstreetmap.org/copyright)), de Wikipédia (textes sous
[CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/deed.fr), photo de Bill Bertram sous CC BY-SA 2.5) et d'Aminet. Amiga est une marque de son propriétaire ; ce projet
n'a pas de lien avec lui.
