/* https.c : une page en HTTPS avec BearSSL, aussi vite qu'un vieux processeur le permet.
 *
 *   https ADRESSE [AUTORITES] > page.html          AUTORITES : ressources/Caravelle.ancres par défaut
 *
 * Tout ce qui rend l'ouverture supportable sur un 68020 ou un 68030 est dans essayer() et ouvrir() : des courbes légères d'abord, l'échange de clés et la
 * vérification rapides (fast25519.c, ecfast.c, fastrsa.c), la mémoire des signatures déjà vérifiées (sigmemo.c), et AES avec des tables si GCMFAST est défini
 * (gcmfast.c, pour un 68020 seulement). Les fonctions de la partie « À remplacer » changent d'une machine à l'autre.
 * La reprise de session, qui évite presque tout le calcul à la deuxième connexion, est montrée par reprendre et garder. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bearssl.h"
#include "ecfast.h"
#include "fast25519.h"
#include "fastrsa.h"
#ifdef GCMFAST
#include "gcmfast.h"
#endif
#include "sigmemo.h"
#include "url.h"

/* ---------------------------------------------------------------- À remplacer ---------------------------------------------------------------- */
#include <netdb.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

struct Lien { int prise, recu; };    /* recu : le serveur a déjà répondu quelque chose */

/* Une connexion TCP. Macintosh : MacTCP ou Open Transport. Amiga : bsdsocket.library. */
static int connecter(struct Lien *l, const char *hote, int port)
{
    struct addrinfo d, *a, *k;
    char p[8];
    memset(&d, 0, sizeof(d));
    d.ai_socktype = SOCK_STREAM;
    sprintf(p, "%d", port);
    l->prise = -1;
    l->recu = 0;
    if (getaddrinfo(hote, p, &d, &a)) return 0;
    for (k = a; k && l->prise < 0; k = k->ai_next) {
        l->prise = socket(k->ai_family, k->ai_socktype, k->ai_protocol);
        if (l->prise >= 0 && connect(l->prise, k->ai_addr, k->ai_addrlen)) close(l->prise), l->prise = -1;
    }
    freeaddrinfo(a);
    return l->prise >= 0;
}
static void raccrocher(struct Lien *l) { if (l->prise >= 0) close(l->prise); l->prise = -1; }

/* Ce que BearSSL appelle : au moins un octet lu ou écrit, ou -1. C'est ici que votre programme peut garder la main : traitez ses événements en attendant. */
static int lire(void *ctx, unsigned char *o, size_t n)
{
    struct Lien *l = ctx;
    ssize_t r = read(l->prise, o, n);
    if (r > 0) l->recu = 1;
    return r > 0 ? (int)r : -1;
}
static int ecrire(void *ctx, const unsigned char *o, size_t n)
{
    ssize_t r = write(((struct Lien *)ctx)->prise, o, n);
    return r > 0 ? (int)r : -1;
}

/* Les secondes depuis 1970, en temps universel. Macintosh : depuis 1904, 2 082 844 800 de plus ; et l'horloge y est à l'heure locale. */
static unsigned long maintenant(void) { return (unsigned long)time(NULL); }

/* 32 octets que personne ne peut deviner. Sans générateur dans le système, mélangez avec SHA-256 (core/sha256.h) tout ce qui bouge : mouvements de la souris,
   instants des frappes, compteurs fins, mémoire. Une graine devinable rend la connexion lisible. */
static int hasard(unsigned char *o)
{
    FILE *f = fopen("/dev/urandom", "rb");
    int bon = f && fread(o, 1, 32, f) == 32;
    if (f) fclose(f);
    return bon;
}

/* --------------------------------------------------------- Les autorités de confiance --------------------------------------------------------- */

/* Le fichier de Caravelle, fait par outils/ancres.py, où son format est décrit. Il reste en mémoire : les autorités y pointent. */
static br_x509_trust_anchor *autorites;
static size_t nb_autorites;
static int lire_autorites(const char *nom)
{
    static unsigned char o[131072];
    FILE *f = fopen(nom, "rb");
    size_t n = f ? fread(o, 1, sizeof(o), f) : 0, i = 10, k;
    if (f) fclose(f);
    if (n < 10 || n == sizeof(o) || memcmp(o, "CARANC1\n", 8)) return 0;
    nb_autorites = (size_t)o[8] << 8 | o[9];
    if (!(autorites = calloc(nb_autorites + 1, sizeof(*autorites)))) return 0;
#define LONGUEUR(var) { if (i + 2 > n) return 0; var = (size_t)o[i] << 8 | o[i + 1]; i += 2; if (var > n - i) return 0; }
    for (k = 0; k < nb_autorites; k++) {
        br_x509_trust_anchor *a = &autorites[k];
        int genre;
        if (i + 2 > n) return 0;
        genre = o[i];
        a->flags = o[i + 1] & 1 ? BR_X509_TA_CA : 0;
        i += 2;
        LONGUEUR(a->dn.len) a->dn.data = o + i; i += a->dn.len;
        if (genre == 1) {
            a->pkey.key_type = BR_KEYTYPE_RSA;
            LONGUEUR(a->pkey.key.rsa.nlen) a->pkey.key.rsa.n = o + i; i += a->pkey.key.rsa.nlen;
            LONGUEUR(a->pkey.key.rsa.elen) a->pkey.key.rsa.e = o + i; i += a->pkey.key.rsa.elen;
        } else {
            a->pkey.key_type = BR_KEYTYPE_EC;
            if (i + 1 > n) return 0;
            a->pkey.key.ec.curve = o[i++];
            LONGUEUR(a->pkey.key.ec.qlen) a->pkey.key.ec.q = o + i; i += a->pkey.key.ec.qlen;
        }
    }
#undef LONGUEUR
    return i == n;
}

/* ---------------------------------------------------------------- La connexion ---------------------------------------------------------------- */

struct Https {
    struct Lien lien;
    br_ssl_client_context client;
    br_x509_minimal_context certificats;
    br_ec_impl courbes;
    br_sslio_context io;
    unsigned char tampon[BR_SSL_BUFSIZE_BIDI];           /* 33 Kio : une variable globale ou un bloc alloué, jamais la pile */
};

/* L'échange de clé d'un serveur peut être signé sur une courbe que l'on n'a pas proposée : la vérifier avec toutes. */
static uint32_t echange(const br_ec_impl *ec, const void *h, size_t n, const br_ec_public_key *cle, const void *s, size_t m)
{
    (void)ec;
    return ecfast_vrfy_asn1(br_ec_get_default(), h, n, cle, s, m);
}

#ifdef GCMFAST
/* Les multiples d'une clé de GHASH prennent 4 Kio : ceux de la dernière sont gardés. Avec plusieurs connexions à la fois, donnez à chacune les siens. */
static void ghash(void *y, const void *h, const void *o, size_t n)
{
    static struct GcmfastKey cle;
    gcmfast_ghash(&cle, y, h, o, n);
}
#endif

/* Rend 0, ou une erreur de BearSSL (-1 : pas de connexion). tout : 0 au premier essai. garde : une session précédente du même serveur, ou NULL. */
static int essayer(struct Https *t, const char *hote, int port, int tout, const br_ssl_session_parameters *garde)
{
    static const uint16_t chiffres[] = {
        BR_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256, BR_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256,      /* le plus rapide sans matériel */
        BR_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256, BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
        BR_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384, BR_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384};                 /* au second essai seulement */
    br_ssl_engine_context *moteur = &t->client.eng;
    unsigned long heure = maintenant();
    unsigned char graine[32];
    if (!hasard(graine) || !connecter(&t->lien, hote, port)) return -1;
    br_ssl_client_init_full(&t->client, &t->certificats, autorites, nb_autorites);
    br_x509_minimal_set_ecdsa(&t->certificats, br_ec_get_default(), sigmemo_ecdsa);    /* 35 s par signature P-384 avec BearSSL seul, 2 s ainsi, à 28 MHz */
    br_x509_minimal_set_rsa(&t->certificats, sigmemo_rsa);
    br_ssl_engine_set_ecdsa(moteur, echange);
    br_ssl_engine_set_rsavrfy(moteur, fastrsa_vrfy);     /* un serveur à clé RSA de 2 048 bits : 0,4 s au lieu de 2,2 */
#ifdef GCMFAST
    br_ssl_engine_set_aes_ctr(moteur, &gcmfast_ctr_vtable);
    br_ssl_engine_set_ghash(moteur, ghash);
#endif
    t->courbes = *br_ec_get_default();
    t->courbes.mul = fast25519_mul;                      /* X25519 : 0,64 s l'échange au lieu de 1,8 ; les autres courbes vont à BearSSL */
    t->courbes.mulgen = fast25519_mulgen;
    if (!tout) t->courbes.supported_curves &= (uint32_t)1 << BR_EC_secp256r1 | (uint32_t)1 << BR_EC_curve25519;   /* un échange P-384 prend 35 s à 28 MHz */
    br_ssl_engine_set_ec(moteur, &t->courbes);
    br_x509_minimal_set_time(&t->certificats, (uint32_t)(heure / 86400 + 719528), (uint32_t)(heure % 86400));
    br_ssl_engine_set_versions(moteur, BR_TLS12, BR_TLS12);
    br_ssl_engine_set_suites(moteur, chiffres, tout ? 6 : 4);
    br_ssl_engine_set_buffer(moteur, t->tampon, sizeof(t->tampon), 1);
    br_ssl_engine_inject_entropy(moteur, graine, sizeof(graine));
    if (garde) br_ssl_engine_set_session_parameters(moteur, garde);
    if (!br_ssl_client_reset(&t->client, hote, garde != NULL)) return br_ssl_engine_last_error(moteur);
    br_sslio_init(&t->io, moteur, lire, &t->lien, ecrire, &t->lien);
    return br_sslio_flush(&t->io) < 0 ? br_ssl_engine_last_error(moteur) : 0;
}

/* Un serveur qui n'a aucune des courbes ou aucun des chiffres proposés le dit par une alerte, ou raccroche sans un mot. On le rappelle en proposant tout. */
static int ouvrir(struct Https *t, const char *hote, int port, const br_ssl_session_parameters *garde)
{
    int e = essayer(t, hote, port, 0, garde);
    if (e == BR_ERR_RECV_FATAL_ALERT + BR_ALERT_HANDSHAKE_FAILURE || e == BR_ERR_RECV_FATAL_ALERT + BR_ALERT_ILLEGAL_PARAMETER ||
        e == BR_ERR_RECV_FATAL_ALERT + BR_ALERT_INSUFFICIENT_SECURITY || (e == BR_ERR_IO && !t->lien.recu)) {
        raccrocher(&t->lien);
        e = essayer(t, hote, port, 1, garde);
    }
    if (e) raccrocher(&t->lien);
    return e;
}

int main(int argc, char **argv)
{
    static struct Https t;           /* trop gros pour une pile */
    static br_ssl_session_parameters session;
    static char champs[URL_CHEMIN + URL_HOTE + 200], o[4096], debut[32768 + 1];     /* debut : les en-têtes de la réponse ; ceux de Wikipédia font 9 Kio */
    struct Url u;
    int e, n, d = 0, corps = 0, tour;
    char *fin;
    if (argc < 2 || url_lire(&u, argv[1]) != URL_OK || u.schema != SCHEMA_HTTPS) { fprintf(stderr, "https https://ADRESSE [AUTORITES] > page.html\n"); return 2; }
    if (!lire_autorites(argc > 2 ? argv[2] : "ressources/Caravelle.ancres")) { fprintf(stderr, "autorites illisibles\n"); return 1; }
    for (tour = 0; tour < 2; tour++) {                   /* deux ouvertures, pour montrer la reprise ; votre navigateur garde session une heure, par serveur */
        clock_t avant = clock();
        if ((e = ouvrir(&t, u.hote, u.port ? u.port : 443, tour ? &session : NULL)) != 0) {
            fprintf(stderr, "%s : %s (%d)\n", u.hote, e == -1 ? "pas de connexion" : e == BR_ERR_X509_NOT_TRUSTED ? "autorite inconnue" : e == BR_ERR_X509_EXPIRED ? "certificat perime, ou horloge fausse" :
                    e == BR_ERR_X509_BAD_SERVER_NAME ? "certificat d'un autre nom" : "connexion refusee", e);
            return 1;
        }
        fprintf(stderr, "%s, courbe %d, %.1f ms de calcul\n", tour ? "deuxieme ouverture" : "ouverture", t.client.eng.ecdhe_curve, (double)(clock() - avant) * 1000 / CLOCKS_PER_SEC);
        if (tour) break;
        br_ssl_engine_get_session_parameters(&t.client.eng, &session);
        raccrocher(&t.lien);
    }
    n = sprintf(champs, "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: https.c (Caravelle)\r\nAccept: text/html\r\nConnection: close\r\n\r\n", u.chemin, u.hote);
    if (br_sslio_write_all(&t.io, champs, (size_t)n) < 0 || br_sslio_flush(&t.io) < 0) return 1;
    while ((n = br_sslio_read(&t.io, o, sizeof(o))) > 0) {
        if (corps) { fwrite(o, 1, (size_t)n, stdout); continue; }
        if (d + n > (int)sizeof(debut) - 1) { fprintf(stderr, "en-tetes trop longs\n"); break; }
        memcpy(debut + d, o, (size_t)n);
        debut[d += n] = 0;
        if (!(fin = strstr(debut, "\r\n\r\n"))) continue;
        fprintf(stderr, "%.*s\n", (int)strcspn(debut, "\r"), debut);
        fwrite(fin + 4, 1, (size_t)(debut + d - fin - 4), stdout);
        corps = 1;
    }
    if (n < 0 && br_ssl_engine_last_error(&t.client.eng) != 0) fprintf(stderr, "le serveur a raccroche sans dire que c'etait fini : la page est peut-etre coupee\n");
    raccrocher(&t.lien);
    return !corps;
}
