/* Rivage UI for V39. The caller owns rendering, refresh and action dispatch.
 * IDs are positive. Group limits are inclusive, zero means no focus. */
#ifndef RIVAGE_UI_H
#define RIVAGE_UI_H
#define RIVAGE_UI_VERSION "0.99.0"
#define RIVAGE_UI_VERSION_MAJOR 0
#define RIVAGE_UI_VERSION_MINOR 99
#define RIVAGE_UI_VERSION_PATCH 0
#define RIVAGE_UI_HAS_HORIZON 1
#define RIVAGE_UI_VERSION_CODE ((RIVAGE_UI_VERSION_MAJOR<<16) | (RIVAGE_UI_VERSION_MINOR<<8) | RIVAGE_UI_VERSION_PATCH)
#define RIVAGE_UI_HAS_TOOLS 1
#define RIVAGE_UI_HAS_CRYSTAL 1
#define RIVAGE_UI_HAS_ACTIONS 1
#define RIVAGE_UI_HAS_SCROLL 1
#define RIVAGE_UI_HAS_SCROLL_EXTENT 1
#define RIVAGE_UI_HAS_CRYSTAL_ARROWS 1
#include <intuition/intuition.h>
#include <devices/inputevent.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include "rivage_gui.h"
#include "rivage_controls.h"

/* Pair below a list. A press steps once, then repeats after three ticks.
 * Only borrow INTUITICKS while tracking, preserving the caller's mask. */
typedef struct { int x,y,dir,hot,delay,borrowed; } UiArrows;
static inline void ui_arrows(Gui *g,int x,int y,int hot,int top,int range){
    gui_scroll_arrow(g,x,y*SCALE,18,9,0,top>0?1+(hot<0):0);
    gui_scroll_arrow(g,x,(y+9)*SCALE,18,9,1,top<range?1+(hot>0):0);
}
static inline int ui_step(UiArrows *a,int top,int range){
    return (a->hot<0 && top>0) || (a->hot>0 && top<range)?a->hot:0;
}
static inline int ui_arrows_begin(UiArrows *a,struct Window *win,int x,int y,int down,int top,int range){
    int dir=down?1:-1;
    *a=(UiArrows){x,y+9*down,dir,dir,3,0};
    if(!ui_step(a,top,range)){a->hot=a->dir=0;return 0;}
    if(!(win->IDCMPFlags&IDCMP_INTUITICKS))
        a->borrowed=ModifyIDCMP(win,win->IDCMPFlags|IDCMP_INTUITICKS);
    return dir;
}
static inline int ui_arrows_track(UiArrows *a,struct Window *win,int type,int x,int y,int top,int range){
    if(type==IDCMP_MOUSEMOVE){
        a->hot=x>=a->x&&x<a->x+18&&y>=a->y&&y<a->y+9?a->dir:0;
        if(!a->hot)a->delay=3;
    }else if(type==IDCMP_INTUITICKS){
        if(a->hot && (!a->delay || !--a->delay))return ui_step(a,top,range);
    }else if(type==IDCMP_MOUSEBUTTONS || type==IDCMP_INACTIVEWINDOW ||
             type==IDCMP_RAWKEY || type==IDCMP_VANILLAKEY){
        if(a->borrowed)ModifyIDCMP(win,win->IDCMPFlags&~IDCMP_INTUITICKS);
        a->hot=a->dir=0;
    }
    return 0;
}


/* Tab and Shift+Tab visit the buttons and options of a window in reading
 * order: push buttons, check boxes, choices, cycle buttons, cards and
 * thumbnails. Tabs and pages stay on the digit keys. Lists, their arrows
 * and sliders keep their own keys. The first Tab lands on Close or Cancel.
 * A form also lists its text fields, before its buttons. While the focus
 * is zero or a field, the caller edits that field and passes ui_panel only
 * Tab, Shift+Tab and pointer events. A typed character with a button in
 * focus ends the focus. It goes to the last field unless the window gives
 * letters to underlined shortcuts.
 * Without an order the IDs from first to last are the reading order. */
typedef struct {
    int first,last,start;
    unsigned disabled; /* bit zero is first */
    const unsigned char *order; /* optional, zero-terminated reading order */
} UiGroup;

/* Disable gaps and unavailable controls in a group of up to 32 IDs. */
static inline void ui_skip(UiGroup *group,int id){
    unsigned bit=id-group->first;
    if(bit<8*sizeof(group->disabled))group->disabled|=1u<<bit;
}
static inline int ui_enabled(UiGroup group,int id){
    unsigned bit=id-group.first;
    return group.first&&id<=group.last&&bit<8*sizeof(group.disabled)&&!(group.disabled&(1u<<bit));
}
/* The neighbour of id in the reading order, wrapping at both ends. An ID
 * missing from the order still lands on one of its entries. */
static inline int ui_next(UiGroup group,int id,int back){
    const unsigned char *order=group.order;
    unsigned n=0,at=id-group.first;
    if(order)while(order[n]){if(order[n]==id)at=n;n++;}
    else n=group.last-group.first+1;
    at=(at+(back?n-1:1))%n;
    return order?order[at]:group.first+at;
}
/* Focus is transient. A pointer press, deactivation or any other typed
 * character gives it back. A confirmation requires an explicit Tab, never
 * an implicit default. */
static inline int ui_keys(int *focus,UiGroup group,int type,int key,int qual){
    if(type==IDCMP_INACTIVEWINDOW||(type==IDCMP_MOUSEBUTTONS&&(key==SELECTDOWN||key==MENUDOWN)))*focus=0;
    if(type!=IDCMP_VANILLAKEY)return 0;
    if(key!='\t'&&key!='\r'&&key!=' '){*focus=0;return 0;}
    if(!group.first)return 0;
    if(key=='\t'){
        int id=*focus,back=qual&(IEQUALIFIER_LSHIFT|IEQUALIFIER_RSHIFT);
        for(int i=group.first;i<=group.last;i++){
            id=id?ui_next(group,id,back):group.start;
            if(ui_enabled(group,id)){*focus=id;return 0;}
        }
        *focus=0;
    }else if(!(qual&IEQUALIFIER_REPEAT)&&ui_enabled(group,*focus))
        return *focus;
    return 0;
}
/* Keep the accent distinct from a primary face and outside the label.
 * Leave the corners free on rows with a check, colour swatch or icon. */
static inline void ui_focus(Gui *g,Rect r){
    int w=r.w>96?76:r.w-12,x=r.x+(r.w-w)/2;
    gui_box(g,x-2,r.y,w+4,2,1);
    gui_box(g,x-2,r.y+r.h-2,w+4,2,1);
    gui_box(g,x,r.y,w,1,gui_accent(g));
    gui_box(g,x,r.y+r.h-1,w,1,gui_accent(g));
}
/* Check boxes and choices draw no face. Clear their mark with the panel
 * base before repainting them. */
static inline void ui_unfocus(Gui *g,Rect r,int base){
    int w=r.w>96?76:r.w-12,x=r.x+(r.w-w)/2;
    gui_box(g,x-2,r.y,w+4,2,base);
    gui_box(g,x-2,r.y+r.h-2,w+4,2,base);
}
static inline void ui_button(Gui *g,Rect r,const char *label,int primary,int pressed,int enabled,int focus){
    push(g,r,label,primary,pressed,enabled);
    if(focus&&enabled)ui_focus(g,r);
}

/* Panels supply one hit-test result for the current page. Temporary feedback
 * belongs to the old and new highlighted controls, never to the page cache. */
typedef struct {int action,clear,paint;} UiChange;
static inline UiChange ui_panel(WidgetPress *press,int *focus,UiGroup group,
                           int type,int key,int qual,int under){
    /* With both IDCMP classes requested V39 delivers multi-byte keys
     * (including Shift-Tab) only as raw downstrokes. */
    if(type==IDCMP_RAWKEY&&key==0x42&&(qual&(IEQUALIFIER_LSHIFT|IEQUALIFIER_RSHIFT))){
        type=IDCMP_VANILLAKEY;
        key='\t';
    }
    int hot=press->hot,old=hot?hot:*focus;
    int id=ui_keys(focus,group,type,key,qual);
    if(type==IDCMP_MOUSEBUTTONS&&key==SELECTDOWN)widget_begin(press,under);
    else if(press->held){
        int held=press->held;
        if(widget_route(press,under,type,key))id=held;
    }
    if(id)*focus=0;
    int now=press->hot?press->hot:*focus;
    /* A click on a focused button changes its face even though the
     * highlighted ID stays the same. Repaint at most two controls. */
    return (UiChange){id,old!=now?old:0,old!=now||press->hot!=hot?now:0};
}
#include "rivage_forms.h"
#endif
