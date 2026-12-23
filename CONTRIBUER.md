# Participer à Caravelle

## Signaler une page mal rendue

Donnez l'adresse, ce que vous attendiez et ce que vous voyez, avec une capture. Précisez la machine : processeur, mémoire, carte graphique, version du système et
nombre de couleurs de l'écran. Sur un PC, `python3 outils/voir.py ADRESSE image.png --garder dossier` garde la page reçue : joignez `dossier` si la page change souvent.

## Proposer du code

- Partez de `main`, une branche par sujet.
- `make test` doit passer. Pour un défaut du cœur, ajoutez un cas à `tests/coeur/test_coeur.c`. Pour la mise en page du moteur en arbre, ajoutez une petite page à
  `tests/coeur/horizon/` : `chrome.mjs` y écrit les places que donne Chrome, et l'essai les compare.
- Le cœur (`core/`) reste en C99, sans `malloc` et sans rien de l'Amiga. La mémoire vient des réserves (`core/reserve.h`), avec un budget. Le moteur en arbre calcule en
  entiers : pas de virgule flottante.
- Le programme doit tourner sur un 68020 sans coprocesseur, avec AmigaOS 3.0. Vérifiez dans les Autodocs du NDK la version qui a introduit une fonction.
- Les noms et les commentaires sont en français ; les textes affichés sont dans `textes.json`, en anglais et en français, et un numéro déjà attribué ne change jamais.
- Caravelle ne contourne pas les contrôles contre les robots : un site qui refuse est laissé tranquille.

En proposant une modification, vous acceptez qu'elle soit diffusée sous la licence du projet, la GPL 3 avec la permission décrite dans le README. Votre nom reste sur votre commit.

## Comment ce dépôt vit

Le travail quotidien se fait dans un autre dépôt, avec ses journaux de mesures. Ce dépôt-ci reçoit le code par lots : un commit y rassemble souvent plusieurs semaines. Une contribution
est relue ici, reprise là-bas à votre nom, puis comprise dans les lots suivants.

Dans les commentaires, des repères comme « RF35 », « S159 » ou « G3 » renvoient à ces journaux. Ils ne sont pas nécessaires pour lire le code : le commentaire dit ce qu'il faut savoir.
