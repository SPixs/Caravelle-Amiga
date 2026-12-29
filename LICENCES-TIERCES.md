# Ce qui vient d'ailleurs

| Élément | Où | Origine et licence |
|---|---|---|
| Tables du décodeur VP8 (WebP avec perte) | `core/vp8_tables.h` ; `core/webp.c` en suit l'ordre des calculs | Décodeur de référence de la RFC 6386, © Google, licence BSD à trois clauses : `ressources/VP8.licence` |
| Autorités de certification | `ressources/Caravelle.ancres` | Noms et clés publiques des autorités du magasin de Mozilla (paquet `ca-certificates` de Debian), et des certificats intermédiaires de `ressources/intermediaires.pem` |
| Moteur JavaScript QuickJS | `js/quickjs/`, retouché : la liste est dans `MODIFICATIONS` | © Fabrice Bellard et Charlie Gordon, licence MIT : `js/quickjs/LICENSE` |
| Dictionnaire et transformations du format Brotli (polices WOFF 2) | `ressources/Brotli.mots`, `core/brotli_tables.inc` | Bibliothèque Brotli, licence MIT : `ressources/Brotli.licence` |
| Police d'icônes des essais | `tests/pages/icones.woff` | Trois signes de Liberation Sans, sous un autre nom. SIL Open Font License 1.1 |

Faits à la compilation, et livrés dans l'archive :

| Élément | Origine et licence |
|---|---|
| `Fonts/CaravelleA`, `B`, `C`, `D`, `G1` à `G4` | Dessinées depuis DejaVu Sans. Licence Bitstream Vera, modifications DejaVu dans le domaine public : fichiers `.licence` à côté |
| `Fonts/lisses/` | Réductions de Liberation (SIL Open Font License 1.1) et de DejaVu Sans Mono, renommées comme leurs licences le demandent : `Fonts/lisses/OFL.txt` |
| `rivagehttp.library` | Du même auteur que Caravelle, fournie compilée. Elle contient BearSSL 0.6, © Thomas Pornin, licence MIT : `Licences/BearSSL.txt` dans l'archive |

`https/` est du même auteur que Caravelle : c'est le code qui accélère `rivagehttp.library`. Il s'emploie avec BearSSL, © Thomas Pornin, licence MIT, qui n'est pas fourni ici.

Les décodeurs JPEG, PNG, GIF, WebP sans perte, SVG et TrueType, la décompression zlib et SHA-256 ont été écrits pour Caravelle d'après leurs normes. Les images des essais ont été
fabriquées pour eux.
