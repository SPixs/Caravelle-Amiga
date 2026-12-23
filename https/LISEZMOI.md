# HTTPS sur un vieux processeur

`rivagehttp.library`, que Caravelle emploie sur l'Amiga, est faite de BearSSL et des fichiers de ce dossier. Ils ne dépendent pas de l'Amiga : ils servent sur toute machine où BearSSL se
compile, et leur assembleur sur tout 68020, 68030 ou 68040.

| Fichier | Rôle |
|---|---|
| `https.c` | un exemple complet : ouvrir une page, vérifier les certificats, reprendre une session. À lire en premier |
| `ecfast.c`, `ecfast_tables.h` | vérifier une signature ECDSA P-256 ou P-384, avec les mêmes réponses que BearSSL |
| `ecfast68k_mul.s`, `ecfast68k_red.s` | ses calculs les plus longs, en assembleur 68020 |
| `sigmemo.c` | retenir les 24 dernières signatures de certificats reconnues valides |
| `ecfast_tables.py`, `ecfast68k_*.py` | les programmes qui écrivent les tables et l'assembleur |
| `test_ecfast.*`, `test_sigmemo.c` | la comparaison avec BearSSL |

## Ce que l'on y gagne

Une vérification de signature sur un 68020 à 28 MHz, mesurée dans un émulateur (une vraie machine peut être plus lente, l'assembleur ne tenant pas dans son cache) :

| Courbe | BearSSL 0.6 | `ecfast.c` en C | avec l'assembleur |
|---|---:|---:|---:|
| P-384 | 25,3 s | 2,8 s | 1,0 s |
| P-256 | 3,0 s | 1,2 s | 0,4 s |

Une chaîne de certificats en demande souvent deux ou trois.

## Essayer sur le PC

```bash
curl -O https://bearssl.org/bearssl-0.6.tar.gz && tar xzf bearssl-0.6.tar.gz
make https BEARSSL=bearssl-0.6
build/hote/https https://aminet.net/ > page.html
make test-https BEARSSL=bearssl-0.6        # demande Python et son module cryptography
```

## Compiler pour une autre machine

- `-DECFAST_ASM` et les deux fichiers `.s` sur 68020 à 68040. Sans eux, `ecfast.c` est du C ordinaire. Le 68060 n'a plus la multiplication de 32 bits à résultat de 64 bits : le système l'y
  imite, lentement ; prenez-y plutôt le C.
- Le compilateur de l'Amiga met un `_` devant les noms du C, pas celui de Retro68 ni la plupart des autres. S'il ne trouve pas `ecfast_mul`, ôtez-le :
  `sed 's/_ecfast/ecfast/g' ecfast68k_mul.s > mul.s`, et de même pour l'autre fichier.
- `-DSIGMEMO_HOST` partout ailleurs que sur l'Amiga : `sigmemo.c` s'y passe des verrous d'`exec`. Un seul fil d'exécution peut alors l'appeler.
- Dans `https.c`, seule la partie « À remplacer » est propre au PC : la connexion, l'horloge, le hasard.

`ecfast.c` ne traite que des données publiques, signatures et clés de certificats. Son temps de calcul en dépend : **ne l'employez pas pour signer**, ni avec un secret.
