# HTTPS sur un vieux processeur

`rivagehttp.library`, que Caravelle emploie sur l'Amiga, est faite de BearSSL et des fichiers de ce dossier. Ils ne dépendent pas de l'Amiga : ils servent sur toute machine où BearSSL se
compile, et leur assembleur sur tout 68020, 68030 ou 68040.

| Fichier | Rôle |
|---|---|
| `https.c` | un exemple complet : ouvrir une page, vérifier les certificats, reprendre une session. À lire en premier |
| `fast25519.c`, `fast25519_tables.h` | l'échange de clés X25519, celui que presque tous les sites acceptent |
| `ecfast.c`, `ecfast_tables.h` | vérifier une signature ECDSA P-256 ou P-384 |
| `fastrsa.c` | vérifier une signature RSA, jusqu'à 4 096 bits |
| `gcmfast.c`, `gcmfast_tables.h` | AES-GCM avec des tables, pour ce qui arrive ensuite |
| `sigmemo.c` | retenir les 24 dernières signatures de certificats reconnues valides |
| `ecfast68k_*.s`, `fast25519_68k.s`, `fastrsa_68k.s`, `gcmfast_68k.s` | leurs calculs les plus longs, en assembleur 68020 |
| `x25519_d_abord.py` | corrige BearSSL 0.6, qui propose P-256 avant X25519 |
| `*_tables.py`, `ecfast68k_*.py`, `fast25519_68k.py` | les programmes qui écrivent les tables et l'assembleur |
| `test_*` | la comparaison avec BearSSL : mêmes réponses |

## Ce que l'on y gagne

Sur un 68020 à 28 MHz, mesuré dans un émulateur qui a les temps de l'Amiga 1200 (une vraie machine peut être plus lente, l'assembleur ne tenant pas dans son cache) :

| Calcul | BearSSL 0.6 | ces fichiers, en C | avec l'assembleur |
|---|---:|---:|---:|
| échange X25519 | 1,8 s | 1,2 s | 0,64 s |
| signature P-384 | 35,5 s | 5,5 s | 1,8 s |
| signature P-256 | 4,5 s | 2,3 s | 0,7 s |
| signature RSA, 2 048 bits | 2,3 s | 0,5 s | 0,4 s |
| AES-128-GCM, un Kio | 87 ms | 27 ms | 16 ms |

Une ouverture demande un échange et souvent deux ou trois signatures. Certains serveurs raccrochent après cinq secondes : avec BearSSL seul, ils ne s'ouvrent pas.

## Essayer sur le PC

```bash
curl -O https://bearssl.org/bearssl-0.6.tar.gz && tar xzf bearssl-0.6.tar.gz
python3 https/x25519_d_abord.py bearssl-0.6
make https BEARSSL=bearssl-0.6             # GCMFAST=1 pour y essayer aussi gcmfast.c
build/hote/https https://aminet.net/ > page.html
make test-https BEARSSL=bearssl-0.6        # demande Python et son module cryptography
```

## Compiler pour une autre machine

- Sur 68020 à 68040 : `-DECFAST_ASM` avec `ecfast68k_mul.s`, `ecfast68k_red.s`, `fast25519_68k.s` et `fastrsa_68k.s` ; `-DGCMFAST_ASM` avec `gcmfast_68k.s`. Sans eux, tout est du C
  ordinaire. Le 68060 n'a plus la multiplication de 32 bits à résultat de 64 bits : le système l'y imite, lentement ; prenez-y plutôt le C.
- Le compilateur de l'Amiga met un `_` devant les noms du C, pas celui de Retro68 ni la plupart des autres. S'il ne trouve pas `ecfast_mul`, ôtez-le de chaque fichier :
  `sed -E 's/\b_(ecfast|f25519|fastrsa|gcmfast)/\1/g' ecfast68k_mul.s > mul.s`.
- `-DSIGMEMO_HOST` partout ailleurs que sur l'Amiga : `sigmemo.c` s'y passe des verrous d'`exec`. Un seul fil d'exécution peut alors l'appeler.
- Dans `https.c`, seule la partie « À remplacer » est propre au PC : la connexion, l'horloge, le hasard.

## Ce qui touche un secret

- `ecfast.c` et `fastrsa.c` ne traitent que des données publiques, signatures et clés de certificats. Leur temps de calcul en dépend : **ne les employez pas pour signer**, ni avec un secret.
- `fast25519.c` manie la clé secrète de l'échange. Ni saut, ni adresse, ni lecture de table n'en dépend, et dix clés différentes prennent le même temps à 0,1 % près. Un compilateur peut
  pourtant changer un masque en saut : cela nous est arrivé. Mesurez-le chez vous, ou prenez l'assembleur, qui ne laisse pas ce choix.
- `gcmfast.c` lit des tables à des adresses qui dépendent de la clé. Un 68020 n'a pas de cache de données, qui trahirait ces lectures ; un 68030 ou un 68040 en a un. C'est un choix pour une
  machine à un seul utilisateur, dont le système ne protège de toute façon pas la mémoire. Ailleurs, gardez l'AES de BearSSL.
