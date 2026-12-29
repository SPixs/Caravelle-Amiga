/* http_kit.h : rivagehttp.h du kit. Ses appels (calls.s, en assembleur) lisent leurs paramètres sur la pile ; Caravelle les passe en registres (-mregparm,
   Makefile) : déclarés ainsi d'abord. */
#ifndef HTTP_KIT_H
#define HTTP_KIT_H
struct Library;
struct RHSession;
struct RHOrigin;
__stdargs long RH_Open(struct Library *, const struct RHOrigin *, struct RHSession **);
__stdargs long RH_Get(struct Library *, struct RHSession *, const char *);
__stdargs long RH_Read(struct Library *, struct RHSession *, void *, unsigned long);
__stdargs long RH_Reusable(struct Library *, struct RHSession *);
__stdargs long RH_Close(struct Library *, struct RHSession *);
__stdargs long RH_Request(struct Library *, struct RHSession *, const char *, const char *);
__stdargs long RH_Header(struct Library *, struct RHSession *, const char *, char *, unsigned long);
#include "rivagehttp.h"
#endif
