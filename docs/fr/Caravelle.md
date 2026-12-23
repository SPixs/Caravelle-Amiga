# Guide de Caravelle

Caravelle est un navigateur web pour l'Amiga. Il ouvre des pages en HTTP et en HTTPS, lit leur mise en forme (CSS) et montre leurs images. Il n'exécute pas de JavaScript.

## Ce qu'il faut

- Un processeur 68020 ou mieux ; pas besoin de coprocesseur.
- AmigaOS 3.0 ou plus récent.
- 4 Mio de mémoire Fast. Une page peut prendre jusqu'à 1 Mio, ses feuilles de styles et ses images 768 Kio chacune.
- Une pile TCP/IP qui fournit `bsdsocket.library` version 4 : Roadshow, AmiTCP, Miami…
- `rivagehttp.library` version 2 dans `LIBS:`. Elle est livrée avec Caravelle, et déjà installée sur les disques de Rivage.
- **Une horloge à l'heure.** HTTPS vérifie des dates : si l'Amiga se croit en 1978, tous les sites sécurisés sont refusés.

## Installer

1. Copiez `Libs/rivagehttp.library` dans `LIBS:`.
2. Copiez le tiroir `Caravelle` où vous voulez, avec tout son contenu : le programme y cherche ses polices (`Fonts`), ses textes français (`Catalogs`) et la liste des
   autorités de confiance (`Caravelle.ancres`).

Sur Rivage, Caravelle s'installe comme les autres applications et apparaît dans le menu Applications.

## Ouvrir une page

- **Par l'icône** : Caravelle ouvre sa page d'accueil. Tapez Ctrl-L, puis une adresse, puis Entrée.
- **Depuis un Shell** : `Caravelle https://aminet.net/`. Sans `https://`, Caravelle essaie `http://`. Mettez des guillemets autour d'une adresse qui contient un signe « = ».

La page s'affiche pendant qu'elle arrive. La barre d'état, en bas, compte ce qui est reçu, puis donne le code du serveur, la taille et la mémoire prise.

La **première connexion** à un site sécurisé demande du calcul : quelques secondes sur un 68020 à 28 MHz, davantage sur une machine plus lente. Les pages suivantes du même site
s'ouvrent plus vite.

## Chercher sur le web

Tapez des mots dans la barre d'adresse (« amiga 1200 ») ou dans le champ de la page d'accueil : Caravelle les cherche avec DuckDuckGo, qui répond sans JavaScript. Ce qui
ressemble à une adresse (« aminet.net », « localhost:8000 ») s'ouvre ; un « ? » devant (« ?aminet.net ») force la recherche.

Pour un autre moteur, donnez son adresse dans un Shell, avec `%s` à la place des mots. La seconde ligne garde ce choix après un redémarrage :

    SetEnv CaravelleRecherche "http://frogfind.com/?q=%s"
    Copy ENV:CaravelleRecherche ENVARC:

Google ne convient pas : sa page de résultats est vide sans JavaScript. DuckDuckGo demande parfois de prouver qu'on n'est pas un robot ; Caravelle ne sait pas répondre à cette
épreuve : réessayez plus tard, ou prenez un autre moteur.

## Le clavier et la souris

| Action | Effet |
|---|---|
| Ctrl-L | aller dans la barre d'adresse |
| Flèches haut et bas ; Maj + flèches, ou barre d'espace | une ligne ; une page |
| Flèches gauche et droite | sur le côté, quand la page est plus large que la fenêtre |
| Clic sur un lien, ou Tab jusqu'à lui puis Entrée | l'ouvrir |
| Clic dans un champ, ou Tab jusqu'à lui puis Entrée | y écrire ; Entrée envoie le formulaire |
| Alt + flèche gauche, ou touche d'effacement | page précédente |
| Alt + flèche droite | page suivante |
| I | charger les grandes images de la page |
| C | passer des couleurs de la page à celles du bureau, et retour |
| Échap | arrêter le chargement ; sans chargement, quitter |

Sur le bureau Rivage s'ajoute une barre d'outils : précédent, suivant, recharger ou arrêter, accueil.

## Sur le Workbench et sur Rivage Classic ou Studio

Caravelle emploie ici son **moteur en flux** : il affiche la page à mesure qu'elle arrive, et la simplifie.

- **Texte** : une police livrée avec le programme, CaravelleA, en trois tailles. Le petit texte est à la taille normale, car il serait illisible.
- **Couleurs** : celles de la page, tant que l'écran a des couleurs libres ; sinon, la plus proche. Un écran de 256 couleurs change beaucoup le résultat ; sur 16 couleurs, un gris
  clair peut devenir blanc. Un texte qui serait illisible sur son fond garde la couleur du bureau.
- **Images** : celles de moins de 100 pixels de haut se chargent d'office ; la touche I charge les autres. Elles sont réduites à la largeur de la page et tramées.
- **Colonnes** : flottants, grilles et rangées flexibles sont mis côte à côte quand leurs largeurs sont données. Les tableaux gardent leurs colonnes ; un tableau trop large
  déborde, et la page défile sur le côté.
- **Positions absolues, ombres, coins arrondis, polices du site** : non.

## Sur Rivage Horizon

Horizon est le bureau en couleurs vraies de Rivage, sur Picasso96. Caravelle y emploie son **moteur en arbre**, qui suit Chrome au pixel près sur la plupart des pages sans
JavaScript.

- **Mise en page** : blocs, flottants, positions, colonnes, `flex`, grilles, tableaux, listes, contenus ajoutés par les styles, compteurs, variables, `calc()`, `@media`,
  `@supports`, `@layer`.
- **Texte** lissé, aux largeurs de Chrome sous Linux. Le grec et le cyrillique sont dessinés ; le chinois, le japonais, l'arabe et l'hébreu ne le sont pas. Les polices TTF et WOFF
  des sites servent ; WOFF2, non.
- **Images** en couleurs vraies, toutes chargées d'office, celles de l'écran d'abord ; SVG simples, fonds, masques, dégradés, coins arrondis, transparence.
- **Animations** : un élément animé est montré dans son état final.

## Les limites

- **JavaScript** : les menus qui s'ouvrent, les contenus chargés après coup et les carrousels manquent. Un site construit entièrement ainsi reste vide.
- **Formulaires** : envoyés en GET seulement. Un formulaire en POST, une connexion à un forum par exemple, ne part pas, et la barre d'état le dit. Les cases à cocher et les menus
  déroulants sont dessinés, mais ne changent pas.
- **Images** : JPEG, PNG, GIF (la première image d'une animation) et WebP, jusqu'à 1 Mio par fichier, 4 Mio sur Horizon. Pas d'AVIF.
- **Cookies** : gardés en mémoire jusqu'à la fermeture du programme, jamais écrits sur le disque.
- **Redirections** : cinq de suite au plus.
- **Page très grosse** : au-delà de 1 Mio de mémoire, la page est coupée, et la barre d'état l'indique.
- **Contrôles contre les robots** : ceux qui demandent du JavaScript ou une épreuve en images bloquent la page. Caravelle ne cherche pas à les contourner.

## Quand un site sécurisé est refusé

Le message dit que la connexion a été refusée, sans préciser encore pourquoi. Dans l'ordre, vérifiez :

1. **l'horloge** de l'Amiga (commande `Date`) ;
2. que `Caravelle.ancres` est à côté du programme ;
3. que `rivagehttp.library` est bien celle livrée avec Caravelle (`Version rivagehttp.library`).

L'heure de l'Amiga est prise pour l'heure universelle : un certificat émis depuis moins d'une ou deux heures peut être refusé en Europe.

## Langue

Caravelle suit la langue choisie dans les préférences de Rivage, ou celle du système. Sans son catalogue français, il parle anglais.

## Options de la ligne de commande

    Caravelle [ADRESSE] [ANCRES=fichier] [POLICE=nom/hauteur] [IMAGES] [RIVAGE] [SECONDES=n] [SORTIE=fichier]

- `ANCRES` : une autre liste d'autorités de confiance.
- `POLICE` : une autre police pour la page, cherchée dans `Fonts` à côté du programme, puis dans `FONTS:` ; `POLICE=ECRAN` prend celle de l'écran.
- `IMAGES` : charger toutes les images d'office.
- `RIVAGE` : commencer avec les couleurs du bureau, comme après la touche C.
- `SECONDES` et `SORTIE` servent aux essais : fermer après n secondes, écrire la mise en page dans un fichier.
