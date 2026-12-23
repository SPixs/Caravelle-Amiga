/* Rivage UI Horizon, GCC m68k-amigaos, default 32-bit int and C calling convention.
 * The desktop owns the code and the bank until shutdown. All calls execute
 * synchronously in the window owner's task, including Intuition calls. */
#ifndef RIVAGE_UI_HORIZON_H
#define RIVAGE_UI_HORIZON_H
#include <proto/exec.h>
#include "rivage_scroll.h"

#define UI_HORIZON_SERVICE "Rivage.UI.Horizon.1"
#define UI_HORIZON_MAGIC 0x52485541UL
#define UI_HORIZON_ABI 1UL
enum { UI_H_CARAVELLE=1, UI_H_COMPASS };
enum { UI_H_BACK,UI_H_FORWARD,UI_H_RELOAD,UI_H_STOP,UI_H_HOME,UI_H_GLOBE,
       UI_H_LOCK,UI_H_SAIL,UI_H_ICONS };
enum { UI_H_SMALL,UI_H_BODY,UI_H_BOLD,UI_H_HEADING };
enum { UI_H_PASS,UI_H_HANDLED,UI_H_CLOSE,UI_H_REDRAW,UI_H_ERROR };
enum { UI_H_RAIL=24, UI_H_TITLE=48 };

typedef struct UiHorizonWindow UiHorizonWindow;
typedef struct {
    UBYTE *pixels; /* Borrowed RGB24, renewed on resize. */
    LONG width,height,stride;
    ULONG title,rail,active,accent,light,selected,soft,paper;
} UiHorizonSurface;

typedef struct {
    struct SignalSemaphore service;
    ULONG magic,abi,bytes;
    UiHorizonWindow *(*open)(LONG app,LONG w,LONG h,LONG minw,LONG minh,ULONG events);
    void (*close)(UiHorizonWindow *);
    struct Window *(*window)(UiHorizonWindow *);
    struct IntuiMessage *(*next)(UiHorizonWindow *);
    LONG (*event)(UiHorizonWindow *,const struct IntuiMessage *);
    LONG (*surface)(UiHorizonWindow *,UiHorizonSurface *);
    void (*present)(UiHorizonWindow *,Rect);
    void (*title)(UiHorizonWindow *,const char *);
    void (*fill)(UiHorizonWindow *,Rect,ULONG);
    void (*card)(UiHorizonWindow *,Rect,ULONG);
    void (*icon)(UiHorizonWindow *,LONG id,LONG x,LONG y);
    LONG (*measure)(LONG font,const char *);
    void (*label)(UiHorizonWindow *,LONG font,const char *,LONG x,LONG cy,LONG limit,ULONG rgb);
    void (*field)(UiHorizonWindow *,Rect,UiEdit *,char *,LONG length,LONG active);
    void (*point)(UiEdit *,const char *,LONG length,LONG x);
    void (*meter)(UiHorizonWindow *,Rect,ULONG used,ULONG total,ULONG color);
    void (*scroll)(UiHorizonWindow *,UiScroll *,LONG force);
} UiHorizonAPI;

typedef struct {
    const UiHorizonAPI *api;
    UiHorizonWindow *handle;
    struct Window *win;
} UiHorizon;

static inline int ui_horizon_compatible(const UiHorizonAPI *api){
    return api&&api->magic==UI_HORIZON_MAGIC&&api->abi==UI_HORIZON_ABI&&
           api->bytes==sizeof(*api);
}
/* Zero-initialize once. A failed open leaves no window, bitmap or registration. */
static inline int ui_horizon_open(UiHorizon *client,int app,int width,int height,
                                  int minw,int minh,ULONG events){
    if(client->handle)return 0;
    const UiHorizonAPI *api=(const UiHorizonAPI *)FindSemaphore((STRPTR)UI_HORIZON_SERVICE);
    if(!ui_horizon_compatible(api))return 0;
    UiHorizonWindow *handle=api->open(app,width,height,minw,minh,events);
    if(!handle)return 0;
    *client=(UiHorizon){api,handle,api->window(handle)};
    return 1;
}
static inline void ui_horizon_close(UiHorizon *client){
    if(client->handle)client->api->close(client->handle);
    *client=(UiHorizon){0};
}
/* Physical pixels. The toolbar starts below the title. The footer runs to
 * the bottom of the surface, including the two rows owned by the frame. */
#define RIVAGE_UI_HAS_HORIZON_CONTENT 1
static inline Rect ui_horizon_content(const UiHorizonSurface *s,int toolbar,int footer){
    Rect empty={0};
    if(toolbar<0||footer<0||s->width<=2||s->height<=UI_H_TITLE||
       toolbar>=s->height-UI_H_TITLE)return empty;
    int y=UI_H_TITLE+toolbar;
    if(footer<2)footer=2;
    if(footer>=s->height-y)return empty;
    return (Rect){1,y,s->width-2,s->height-y-footer};
}

/* A tool on a paper strip. Restore the corners from paper before every
 * paint. The caller owns hit testing and posts the strip once. */
#define RIVAGE_UI_HAS_HORIZON_TOOL 1
static inline void ui_horizon_tool(const UiHorizon *client,const UiHorizonSurface *s,
                                   Rect r,int icon,int pressed,int enabled){
    if(r.w<24||r.h<24||r.x<0||r.y<0||r.x+r.w>s->width||r.y+r.h>s->height||
       (unsigned)icon>=UI_H_ICONS)return;
    const UiHorizonAPI *api=client->api;
    api->fill(client->handle,r,s->paper);
    if(enabled)api->card(client->handle,r,pressed?s->selected:0xffffffUL);
    api->icon(client->handle,icon,r.x+(r.w-24)/2,r.y+(r.h-24)/2);
}
static inline UiScrollLayout ui_horizon_layout(Rect r){
    UiScrollLayout l={.page=r};
    if(r.w<=4*UI_H_RAIL||r.h<=4*UI_H_RAIL)return l;
    l.page.w-=UI_H_RAIL;l.page.h-=UI_H_RAIL;
    l.vertical=(Rect){r.x+l.page.w,r.y,UI_H_RAIL,l.page.h};
    l.horizontal=(Rect){r.x,r.y+l.page.h,l.page.w,UI_H_RAIL};
    l.corner=(Rect){l.vertical.x,l.horizontal.y,UI_H_RAIL,UI_H_RAIL};
    return l;
}
static inline void ui_horizon_scroll_set(UiScroll *s,Rect r,int horizontal,
                                         int position,int visible,int total,int step){
    s->unit=UI_H_RAIL;
    ui_scroll_set(s,r,horizontal,position,visible,total,step);
}
#endif
