#ifndef RIVAGEHTTP_H
#define RIVAGEHTTP_H

/* Amiga m68k, alignement par défaut sur deux octets. Passer la base obtenue par OpenLibrary. */
struct Library;
struct RHSession;

enum {
    RH_HTTP = 1, RH_HTTPS = 2,
    RH_ARGUMENT = -1, RH_MEMORY = -2, RH_STACK = -3, RH_DNS = -4, RH_CONNECT = -5,
    RH_TLS = -6, RH_IO = -7, RH_PROTOCOL = -8, RH_STATE = -9, RH_LIMIT = -10
};

struct RHOrigin {
    const char *host;
    unsigned short port;       /* zéro pour le port par défaut */
    unsigned short scheme;
    /* HTTPS uniquement. Conserver les ancres de confiance BearSSL 0.6 jusqu’à RH_Close. */
    const void *anchors;
    unsigned long count;
    unsigned long utc;         /* heure Unix courante en secondes */
    const unsigned char *seed; /* 32 nouveaux octets imprévisibles par appel */
};

/* Tout appeler depuis la tâche qui a ouvert la session. Une erreur est négative. */
long RH_Open(struct Library *, const struct RHOrigin *, struct RHSession **); /* zéro si succès */
long RH_Get(struct Library *, struct RHSession *, const char *target);       /* code HTTP */
long RH_Read(struct Library *, struct RHSession *, void *data, unsigned long capacity); /* zéro à la fin */
long RH_Reusable(struct Library *, struct RHSession *);                      /* 1 si un nouveau GET est possible */
long RH_Close(struct Library *, struct RHSession *);                         /* même en cours de lecture */

/* Version 2 : ouvrir avec OpenLibrary("rivagehttp.library", 2).
   RH_Request : comme RH_Get, avec des champs d'en-tête en plus (fields : NULL ou des lignes entières
   « Nom: valeur\r\n », 1 024 octets au plus ; Host, Connection, Content-Length, Transfer-Encoding,
   Accept-Encoding, TE, Trailer, Upgrade, Keep-Alive, Proxy-Connection et Expect sont refusés). Elle accepte aussi
   une réponse sans longueur, lue jusqu'à la fermeture de la connexion.
   RH_Header : la valeur d'un champ de la dernière réponse (nom sans casse, champs répétés joints par « , »),
   terminée par un zéro ; rend sa longueur, 0 s'il est absent, RH_LIMIT si value est trop petit ou si les
   champs de la réponse dépassaient les 4 Kio gardés et que celui-ci n'y est pas. */
long RH_Request(struct Library *, struct RHSession *, const char *target, const char *fields); /* code HTTP */
long RH_Header(struct Library *, struct RHSession *, const char *name, char *value, unsigned long capacity);

#endif
