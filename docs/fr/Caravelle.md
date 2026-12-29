# Guide de Caravelle

Caravelle est un navigateur web pour l'Amiga. Il ouvre des pages en HTTP et en HTTPS, lit leur mise en forme (CSS) et montre leurs images. Sur une machine rapide à carte graphique, il exécute aussi leurs scripts (JavaScript).

## Ce qu'il faut

- Un processeur 68020 ou mieux ; pas besoin de coprocesseur. Un 68882 n'accélère rien : Caravelle calcule presque tout en nombres entiers.
- AmigaOS 3.0 ou plus récent.
- 4 Mio de mémoire Fast. Une page peut prendre jusqu'à 1 Mio, ses feuilles de styles et ses images 768 Kio chacune.
- Une pile TCP/IP qui fournit `bsdsocket.library` version 4 : Roadshow, AmiTCP, Miami…
- `rivagehttp.library` : rien à installer. Caravelle apporte la version 2.7 dans son tiroir `Libs`, et s'en sert si celle du système manque ou est plus ancienne.
  Sans ce tiroir, une version 2 plus ancienne suffit pour lire, mais pas pour se connecter à un compte ni envoyer un message.
- **Une horloge à l'heure.** HTTPS vérifie des dates : si l'Amiga se croit en 1978, tous les sites sécurisés sont refusés.

## Installer

Copiez le tiroir `Caravelle` où vous voulez, avec tout son contenu : le programme y cherche ses polices (`Fonts`), ses textes français (`Catalogs`), sa bibliothèque réseau
(`Libs`) et la liste des autorités de confiance (`Caravelle.ancres`). Par-dessus une version plus ancienne, faites de même : vos signets et vos réglages restent.

Sur Rivage, Caravelle s'installe comme les autres applications et apparaît dans le menu Applications.

## Ouvrir une page

- **Par l'icône** : Caravelle ouvre sa page d'accueil. Tapez Ctrl-L, puis une adresse, puis Entrée.
- **Avec les boutons** en haut de la fenêtre : précédent, suivant, recharger (ou arrêter, pendant un chargement), accueil. À côté, le champ d'adresse.
- **Depuis un Shell** : `Caravelle https://aminet.net/`. Sans `https://`, Caravelle essaie `http://`. Mettez des guillemets autour d'une adresse qui contient un signe « = ».

La page s'affiche pendant qu'elle arrive. La barre d'état, en bas, compte ce qui est reçu, puis donne le code du serveur, la taille et la mémoire prise.

La **première connexion** à un site sécurisé demande du calcul : quelques secondes sur un 68020 à 28 MHz, davantage sur une machine plus lente. Les pages suivantes du même site
s'ouvrent plus vite.

## Ouvrir une page du disque

Pas besoin de réseau, ni de pile TCP/IP. Trois façons :

- **Ctrl-O**, puis choisissez le fichier.
- **Tapez son nom** dans le champ d'adresse : `Work:Docs/page.html`. Un tiroir s'ouvre aussi : `Work:Docs` montre ce qu'il contient, et `file:///` montre tous les disques. Le
  lien « Parcourir les disques » de la page d'accueil y mène.
- **Depuis un Shell** : `Caravelle Work:Docs/page.html`, ou `Caravelle page.html` depuis son tiroir. Une icône de fichier dont l'outil par défaut est Caravelle marche aussi.

Caravelle montre les pages HTML avec leurs feuilles de styles et leurs images, les images seules et les textes. Pour lire hors ligne une page du web, enregistrez-la sur un PC avec
Chrome (« Page web, complète ») et copiez le fichier et son tiroir sur l'Amiga. Attention à la longueur des noms : 30 caractères au plus sur un disque FFS ordinaire.

Une page du réseau ne peut ni ouvrir ni lire un fichier de vos disques.

## Signaler un problème

Le lien « À propos de cette machine » de la page d'accueil (ou `about:` dans le champ d'adresse) montre l'écran, la bibliothèque graphique, la mémoire, le rendu choisi et la
vitesse. Une photo de cette page suffit pour décrire une machine ; Caravelle n'envoie rien. Si l'écran est illisible, `Caravelle INFOS` écrit la même chose dans le Shell.

## Chercher sur le web

Tapez des mots dans la barre d'adresse (« amiga 1200 ») ou dans le champ de la page d'accueil : Caravelle les cherche avec DuckDuckGo, qui répond sans JavaScript. Ce qui
ressemble à une adresse (« aminet.net », « localhost:8000 ») s'ouvre ; un « ? » devant (« ?aminet.net ») force la recherche.

Le moteur se choisit dans les réglages (`about:reglages`) : DuckDuckGo, FrogFind ou Wiby. Pour un autre encore, donnez son adresse dans un Shell, avec `%s` à la place des mots. La seconde ligne garde ce choix après un redémarrage :

    SetEnv CaravelleRecherche "http://frogfind.com/?q=%s"
    Copy ENV:CaravelleRecherche ENVARC:

Google ne convient pas : sa page de résultats est vide sans JavaScript. DuckDuckGo demande parfois de prouver qu'on n'est pas un robot ; Caravelle ne sait pas répondre à cette
épreuve : réessayez plus tard, ou prenez un autre moteur.

## Le clavier et la souris

| Action | Effet |
|---|---|
| Ctrl-L | aller dans la barre d'adresse |
| Ctrl-R | recharger la page : tout est redemandé au site |
| Ctrl-O | ouvrir une page, une image ou un texte d'un disque |
| Flèches haut et bas ; Maj + flèches, ou barre d'espace | une ligne ; une page |
| Flèches gauche et droite | sur le côté, quand la page est plus large que la fenêtre |
| Clic sur un lien, ou Tab jusqu'à lui puis Entrée | l'ouvrir |
| Clic dans un champ, ou Tab jusqu'à lui puis Entrée | y écrire ; Entrée envoie le formulaire |
| Tab dans un champ | passer au champ suivant |
| F10, ou le bouton ☰ | le menu : tout ce que Caravelle sait faire, avec ses touches |
| Ctrl-D ; Ctrl-B | ajouter la page aux signets, ou l'en retirer ; les montrer |
| Ctrl-T ; Ctrl-W | ouvrir un onglet ; le fermer |
| Clic sur un onglet ; sur sa croix | le montrer ; le fermer |
| Ctrl-N ; Maj + Ctrl-N | onglet suivant ; précédent |
| Ctrl-F ; Ctrl-G | chercher un mot dans la page ; passer au suivant |
| Ctrl-S | enregistrer la page sur un disque |
| Glisser sur du texte ; double-clic ; Ctrl-A | choisir un passage ; un mot ; toute la page |
| Ctrl-C ; Ctrl-X ; Ctrl-V | copier ; couper ; coller |
| Ctrl + clic sur un lien, ou clic du milieu | l'ouvrir dans un onglet |
| Alt + clic sur un lien | enregistrer ce qu'il désigne |
| Maj + clic sur un lien | copier son adresse |
| Alt + flèche gauche, ou touche d'effacement | page précédente |
| Alt + flèche droite | page suivante |
| I | charger toutes les images de la page |
| C | passer des couleurs de la page à celles du bureau, et retour |
| Échap | arrêter le chargement ; sans chargement, quitter |

Un bouton à plat, sans relief, n'a rien à faire pour l'instant : « précédent » au début, par exemple.

## Signets et historique

Ctrl-D ajoute la page que vous lisez aux signets ; Ctrl-B les montre. L'historique (menu, ou `about:historique`) montre les pages vues, la dernière d'abord, même après un
redémarrage. Dans les deux listes, « Retirer » enlève une ligne.

## Les onglets

Dès le deuxième, une rangée de titres paraît sous l'adresse. Un clic sur un titre montre son onglet, un clic sur sa croix le ferme, montré ou non ; le bouton du milieu, sur
l'onglet, le ferme aussi. La rangée disparaît quand il n'en reste qu'un.

Caravelle en garde huit au plus. Chacun a son adresse, son histoire et sa place dans la page. Pour ménager la mémoire, seul l'onglet montré est chargé : les autres sont relus quand
vous y revenez. Un texte commencé dans un formulaire est donc perdu si vous changez d'onglet avant de l'envoyer.

## Télécharger

Un lien vers une archive, une image disque ou tout fichier que Caravelle ne sait pas montrer ouvre une fenêtre : choisissez où l'enregistrer. La barre d'état suit la progression, et
vous pouvez continuer à lire. Alt + clic enregistre un lien que Caravelle saurait montrer.

- **Un fichier incomplet ne passe pas pour un fichier entier** : il s'appelle `nom.part` jusqu'à la fin, et disparaît si le téléchargement est arrêté ou coupé.
- **Rien n'est écrasé sans votre accord.**
- **Un seul à la fois**, et sans reprise : un téléchargement coupé recommence du début.
- **Toujours dans le même tiroir**, sans demander : `SetEnv CaravelleTiroir "Work:Recus"`, puis `Copy ENV:CaravelleTiroir ENVARC:`.

## Se connecter à un compte

Remplissez le nom et le mot de passe comme ailleurs ; le mot de passe s'affiche en étoiles. Caravelle reste connectée d'un lancement à l'autre si le site le permet (case « Rester
connecté »). Elle n'enregistre jamais vos mots de passe.

Le site doit savoir répondre sans JavaScript, sauf sur une machine assez rapide pour les scripts. Ceux qui demandent une épreuve contre les robots ne marchent pas.

## Les réglages

Menu, puis « Réglages », ou `about:reglages` : le moteur de recherche, les scripts, les cookies, l'historique et la place prise sur le disque. Ils sont gardés dans `ENVARC:`.

## Ce que Caravelle garde sur le disque

Trois petits fichiers de texte, à côté du programme :

| Fichier | Contenu | Pour ne pas le garder |
|---|---|---|
| `Caravelle.signets` | vos signets, un par ligne, qu'un éditeur de texte peut changer | |
| `Caravelle.historique` | les pages vues | `about:reglages`, ou « Effacer l'historique » |
| `Caravelle.cookies` | ce qui vous garde connecté aux sites | `about:reglages`, ou « Effacer tous les cookies » |

**`Caravelle.cookies` ouvre vos comptes à qui le copie.** Ne donnez pas ce fichier avec le programme ; effacez les cookies avant de prêter le disque.

Sur l'écran d'une carte graphique, Caravelle garde les images, les styles, les polices et les scripts des pages, dans le tiroir `Cache` à côté du programme. Une page déjà vue se rouvre
sans les redemander, même après un redémarrage. Chaque site dit combien de temps ses fichiers sont bons ; ceux qui interdisent de les garder ne le sont pas, et les pages elles-mêmes sont
toujours redemandées.

- **Taille** : 20 Mio au plus, et jamais plus de la moitié de ce que le volume a de libre ; moins encore si une machine de 64 Mio a besoin de cette place (voir plus bas). Les fichiers les
  moins récemment servis partent d'abord.
- **Changer la taille** (en Mio ; 0 : rien sur le disque) :

      SetEnv CaravelleCache 50
      Copy ENV:CaravelleCache ENVARC:

- **Voir et vider** : tapez `about:` dans la barre d'adresse, puis choisissez « Vider ».

Un disque lent ne sert que ce qu'il rend plus vite que le réseau : Caravelle mesure sa vitesse.

Sur une machine de 64 Mio, une grande page à scripts se sert aussi du disque comme d'une réserve de mémoire : des fichiers `Caravelle.echange000`, `001`… et `Caravelle.page`, à côté du programme,
effacés quand vous quittez la page. Gardez une quinzaine de Mio libres sur ce disque ; s'il est plein ou protégé, ou si `CaravelleCache` vaut 0, Caravelle s'en passe.

## Sur un écran de 256 couleurs ou moins

C'est le cas du Workbench en AGA, de Rivage Classic et de Rivage Studio. Caravelle emploie ici son **moteur en flux** : il affiche la page à mesure qu'elle arrive, et la simplifie. Il est fait
pour un 68020 à 28 MHz.

- **Texte** : une police livrée avec le programme, CaravelleA, et son gras, CaravelleB, dessiné pour que ses lettres ne se touchent pas. Le texte courant a une seule taille : plus petit, il serait illisible. Les titres en ont
  trois sur un écran dont les points sont deux fois plus hauts que larges (640 × 256), aux largeurs de Chrome ; deux ailleurs.
- **Couleurs** : celles de la page, tant que l'écran a des couleurs libres ; sinon, la plus proche. Un écran de 256 couleurs change beaucoup le résultat ; sur 16 couleurs, un gris
  clair peut devenir blanc. Un texte qui serait illisible sur son fond garde la couleur du bureau.
- **Images** : après le texte, celles qui sont à l'écran se chargent seules, puis les suivantes quand vous descendez ; la touche I les charge toutes. Elles sont réduites à la largeur de la page
  et tramées. Une photo demande de une à huit secondes de calcul à 28 MHz : elle se dessine de haut en bas à mesure, et vous pouvez lire, défiler ou suivre un lien pendant ce temps. Pour ne plus charger seules que celles de moins de 100 pixels de haut, comme avant :

      SetEnv CaravelleImages 0
      Copy ENV:CaravelleImages ENVARC:

- **Marges, hauteurs et cadres** : ceux de la page, à la rangée de points près.
- **Colonnes** : flottants, grilles et rangées flexibles sont mis côte à côte quand leurs largeurs sont données. Les tableaux gardent leurs colonnes ; un tableau trop large
  déborde, et la page défile sur le côté.
- **Positions absolues, ombres, polices du site** : non.

## Sur l'écran d'une carte graphique

Sur un écran de 16 bits ou plus géré par Picasso96 ou CyberGraphX (PiStorm, THEA1200, carte RTG, bureau Rivage Horizon), Caravelle emploie son **moteur en arbre**, qui suit Chrome au
pixel près sur la plupart des pages sans JavaScript. Rien à régler : choisissez un tel mode dans les préférences ScreenMode du Workbench, puis relancez Caravelle.

Il faut environ 7 Mio de mémoire Fast libre en 1280 × 720, et 10 Mio en 1920 × 1080 ; avec moins, Caravelle revient d'elle-même au rendu simplifié. Une machine lente affichera la page
avec beaucoup de patience.

- **Mise en page** : blocs, flottants, positions, colonnes, `flex`, grilles, tableaux, listes, contenus ajoutés par les styles, compteurs, variables, `calc()`, `@media`,
  `@supports`, `@layer`.
- **Texte** lissé, aux largeurs de Chrome sous Linux. Le grec et le cyrillique sont dessinés ; le chinois, le japonais, l'arabe et l'hébreu ne le sont pas. Les polices TTF, WOFF
  et WOFF2 des sites servent.
- **Images** en couleurs vraies, toutes chargées d'office, celles de l'écran d'abord ; SVG simples, fonds, masques, dégradés, coins arrondis, transparence.
- **Animations** : un élément animé est montré dans son état final.

### Les scripts des pages

Sur cet écran, et si la machine est assez rapide (PiStorm, émulateur avec JIT) et a 16 Mio de mémoire Fast libre, Caravelle exécute le JavaScript des pages, en deux temps :

1. La page s'affiche d'abord sans ses scripts. Vous pouvez la lire et cliquer tout de suite.
2. Ils travaillent ensuite, sans gêner la lecture. Quelques secondes plus tard (une minute pour les sites les plus lourds), la page prend sa forme définitive : un menu devient cliquable, un carrousel se range, un contenu
   chargé après coup apparaît. Le texte que vous lisiez reste à sa place.

Si le résultat montrait nettement moins de texte, Caravelle garde la première version. La publicité et la mesure d'audience ne sont jamais chargées. Un script trop long est arrêté ;
la touche Échap l'arrête aussi. Pour les éteindre : `SetEnv CaravelleScripts 0`, puis relancez Caravelle. À `1`, elle les exécute même sur une machine lente.

Les scripts d'un grand site prennent beaucoup de mémoire. Avec 64 Mio, presque tous passent : au besoin, Caravelle rend tout ce qui ne sert pas à lire la page, images comprises, puis le
reprend. Ils restent ensuite en mémoire, même chez un grand marchand : un clic leur répond en quelques secondes. S'il n'y a plus la place pour eux et pour ce qui se voit, la page se montre
sans eux : ses liens et ses formulaires marchent, et un bouton qui dépend d'un script les fait revenir, le temps d'un nouveau chargement (la barre d'état le dit). S'ils manquent quand même
de place, la page reste dans sa première version. 128 Mio évitent tout cela, et vont plus vite.

Ce qui ne marche pas : les animations continues, les vidéos, les jeux, et la connexion aux comptes qui passe par un contrôle contre les robots.

## Les limites

- **JavaScript sans carte graphique**, ou sur une machine lente : les menus qui s'ouvrent, les contenus chargés après coup et les carrousels manquent. Un site construit entièrement ainsi reste vide.
- **Certains scripts**, même sur une machine rapide : animations, vidéos, jeux, et les sites les plus lourds. Voir « Les scripts des pages ».
- **Formulaires** : les cases à cocher, les listes déroulantes et les textes de plusieurs lignes se remplissent sur l'écran d'une carte graphique seulement. Ailleurs, un formulaire
  part avec ses champs d'une ligne et ses boutons ; une case déjà cochée par le site n'est pas envoyée. Envoyer un fichier n'est pas possible.
- **Choisir du texte** : le geste ne peut pas commencer sur un lien, car cliquer l'ouvre.
- **Images** : JPEG, PNG, GIF (la première image d'une animation) et WebP, jusqu'à 1 Mio par fichier, 4 Mio sur une carte graphique. Pas d'AVIF.
- **Cookies** : 200 au plus. Ceux que le site ne date pas sont oubliés en quittant.
- **Redirections** : cinq de suite au plus.
- **Page très grosse** : au-delà de 1 Mio de mémoire, la page est coupée, et la barre d'état l'indique.
- **Contrôles contre les robots** : ceux qui demandent du JavaScript ou une épreuve en images bloquent la page. Caravelle ne cherche pas à les contourner.

## Quand un site sécurisé est refusé

Le message dit que la connexion a été refusée, sans préciser encore pourquoi. Dans l'ordre, vérifiez :

1. **l'horloge** de l'Amiga (commande `Date`) ;
2. que `Caravelle.ancres` est à côté du programme ;
3. que le tiroir `Libs`, à côté du programme, contient bien `rivagehttp.library`.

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
