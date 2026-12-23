/* Shared Rivage widgets for Intuition windows. Use PAL logical coordinates
 * throughout, including hit boxes. One square unit is two columns by one row. */
#ifndef RIVAGE_CONTROLS_H
#define RIVAGE_CONTROLS_H
#include "mist.h"

#include "rivage_push.h"
/* Pen 32 keeps a 4.61:1 contrast on INSET and the Classic document
 * listing within its existing 48 KiB planar dictionary. */
enum { UI_COMPACT=12, UI_STANDARD=16, UI_TEXT_PAD=6, UI_DISABLED=DEPTH==8?32:10 };
static inline int inside(Rect r,int x,int y){
    return x>=r.x&&x<r.x+r.w&&y>=r.y&&y<r.y+r.h;
}
/* Zero is the background. A press never transfers to another widget.
 * Recheck the release position even if Intuition coalesced mouse moves. */
typedef struct {int held,hot;} WidgetPress;
static inline int widget_y(int y){
    return y<0?-1:y/SCALE;
}
static inline void widget_begin(WidgetPress *p,int id){
    p->held=p->hot=id;
}
static inline int widget_track(WidgetPress *p,int under){
    int hot=under==p->held?under:0;
    if(hot==p->hot)return 0;
    p->hot=hot;
    return 1;
}
static inline int widget_end(WidgetPress *p,int under){
    int accepted=p->held&&under==p->held;
    p->held=p->hot=0;
    return accepted;
}
/* The caller repaints the held button when hot changes. Only a verified
 * release returns an action. A keyboard command also cancels a held press. */
static inline int widget_route(WidgetPress *p,int under,int type,int code){
    if(type==IDCMP_MOUSEMOVE)widget_track(p,under);
    if(type==IDCMP_INACTIVEWINDOW||type==IDCMP_VANILLAKEY||
       (type==IDCMP_MOUSEBUTTONS&&(code==SELECTUP||code==MENUDOWN)))
        return widget_end(p,type==IDCMP_MOUSEBUTTONS&&code==SELECTUP?under:0);
    return 0;
}
static inline int widget_event(WidgetPress *p,Rect r,int type,int code,int x,int y){
    return widget_route(p,inside(r,x,y)?p->held:0,type,code);
}
static inline void outline(Gui *g,Rect r,int pen){
    if(SCALE==2 && DEPTH==8){
        int x=r.x,y=r.y*2,w=r.w,h=r.h*2;
        gui_pixels(g,x,y,w,1,pen);
        gui_pixels(g,x,y+h-1,w,1,pen);
        gui_pixels(g,x,y+1,1,h-2,pen);
        gui_pixels(g,x+w-1,y+1,1,h-2,pen);
        gui_pixels(g,x+1,y+1,w-2,1,77);
        gui_pixels(g,x+1,y+h-2,w-2,1,77);
        gui_pixels(g,x+1,y+2,1,h-4,77);
        gui_pixels(g,x+w-2,y+2,1,h-4,77);
        return;
    }
    gui_box(g,r.x,r.y,r.w,1,pen);
    gui_box(g,r.x,r.y+r.h-1,r.w,1,pen);
    gui_box(g,r.x,r.y+1,2,r.h-2,pen);
    gui_box(g,r.x+r.w-2,r.y+1,2,r.h-2,pen);
}
static inline void brume_rule(Gui *g,int x,int y,int width){
    gui_box(g,x,y,width,1,MIST_EDGE);
    gui_box(g,x,y+1,width,1,MIST_GLINT);
}
/* A two-row rule and two clear rows before the first action. */
static inline void brume_footer(Gui *g,int x,int button_y,int width){
    brume_rule(g,x,button_y-4,width);
}
/* Shared content inset, footer separator and PAL pictograms. The caller
 * supplies the outside surface (a window in Plume, an overlay in Files). */
static inline void brume_overlay(Gui *g,Rect b){
    int x=b.x,y=b.y,w=b.w,h=b.h;
    gui_box(g,x+w,y+2,4,h,1);
    gui_box(g,x+4,y+h,w,2,1);
    outline(g,(Rect){x-2,y-1,w+4,h+2},1);
    gui_box(g,x,y,w,h,MIST_BASE);
    gui_box(g,x,y,w,1,2);
}
static inline void brume_sheet(Gui *g,Rect b){
    mist_sheet(g,b.x+5,b.y+3,b.w-11,b.h-33);
    brume_footer(g,b.x,b.y+b.h-21,b.w);
}
static inline void brume_symbol(Gui *g,int x,int y,const char *const rows[14],int accent){
    for(int j=0;j<14;j++){
        const char *s=rows[j];
        for(int i=0;s[i];){
            char c=s[i];
            int a=i++;
            while(s[i]==c)i++;
            if(c!=' ')gui_box(g,x+a*2,y+j,2*(i-a),1,c=='x'?MIST_INK:c=='w'?2:accent);
        }
    }
}
/* Paint the focus edge without touching Intuition's string or caret.
 * Without focus the field gets back the plain outline of brume_entry. */
static inline void brume_focus(Gui *g,Rect r,int active){
    int pen=active?gui_accent(g):2;
    gui_box(g,r.x,r.y+1,2,r.h-2,pen);
    gui_box(g,r.x,r.y+r.h-1,r.w,1,pen);
    if(!active)outline(g,r,MIST_EDGE);
}
static inline void brume_entry(Gui *g,Rect b,int selected){
    gui_box(g,b.x,b.y,b.w,b.h,selected?MIST_FOCUS:2);
    outline(g,b,MIST_EDGE);
}
static inline void section(Gui *g,Rect r,const char *label){
    gui_band(g,r.x,r.y,r.w,r.h,1);
    gui_text(g,r.x+10,r.y+(r.h-7)/2,label,2,(r.w-12)/8);
}
static inline void tab_face(Gui *g,Rect r,int active,int pressed){
    gui_box(g,r.x,r.y,r.w,r.h,pressed?gui_accent(g):active?MIST_FOCUS:MIST_CARD);
    gui_box(g,r.x,r.y+r.h-1,r.w,1,active?gui_accent(g):MIST_EDGE);
}
static inline void tab(Gui *g,Rect r,const char *label,int active,int pressed){
    int n=gui_length(label,(r.w-4)/8);
    tab_face(g,r,active,pressed);
    gui_text(g,r.x+r.w/2-4*n,r.y+(r.h-8)/2,label,pressed?1:active?gui_accent(g):MIST_INK,n);
}
static inline void push(Gui *g,Rect r,const char *label,int primary,int pressed,int enabled){
    int x=r.x,y=r.y,w=r.w,h=r.h;
    int n=gui_length(label,(w-4)/8);
    push_face(g,r,primary,pressed,enabled);
    gui_text(g,x+(w-n*8)/2+2*pressed,y+(h-8)/2+pressed,label,enabled?1:UI_DISABLED,n);
}
#include "rivage_tick.h"
static inline void tick_ink(Gui *g,int x,int y,int pressed){
    /* Quantize against the fixed cool, warm and depressed backgrounds. */
    static const unsigned char ramps[][6]={
        {7,48,46,44,42,1},{14,61,55,36,65,1},{FACE,76,73,69,66,1}
    };
    const unsigned char *pens=ramps[pressed?2:!!g->warm];
    const unsigned char (*rows)[2]=SCALE==1?tick_classic:tick_studio;
    int count=(SCALE==1?sizeof tick_classic:sizeof tick_studio)/2;
    for(int i=0;i<count;i++){
        int pos=rows[i][0],run=rows[i][1];
        gui_pixels(g,x+(pos&15),y+(pos>>4),run>>4,1,pens[run&15]);
    }
}
static inline void tick_mark(Gui *g,int x,int y,int on,int pressed){
    if(SCALE==2 && DEPTH==8){
        y*=2;
        gui_pixels(g,x,y,20,20,pressed?gui_accent(g):on?1:RIM);
        gui_pixels(g,x+2,y+2,16,16,pressed?FACE:on?gui_accent(g):INSET);
        if(!g->flat){
            gui_pixels(g,x+2,y+1,16,1,on?(g->warm?13:6):INSET);
            gui_pixels(g,x+2,y+2,16,1,on?(g->warm?15:2):SHADOW);
            gui_pixels(g,x+2,y+17,16,1,on?(g->warm?13:6):RIM);
            gui_pixels(g,x+2,y+18,16,1,on?3:68);
        }
        if(on)tick_ink(g,x+2,y+2,pressed);
        return;
    }
    /* 20 x 10 on the PAL grid. Leave a full unit around the check. */
    gui_box(g,x,y,20,10,pressed?gui_accent(g):on?1:RIM);
    gui_box(g,x+2,y+1,16,8,pressed?FACE:on?gui_accent(g):INSET);
    if(!g->flat){
        gui_box(g,x+2,y+1,16,1,on?(g->warm?15:2):SHADOW);
        gui_box(g,x+2,y+8,16,1,on?(g->warm?13:6):RIM);
    }
    if(on&&DEPTH==8)tick_ink(g,x+2,y+1,pressed);
    else if(on){
        gui_box(g,x+3,y+4,4,1,1);
        gui_box(g,x+5,y+5,4,1,1);
        for(int i=0;i<5;i++)gui_box(g,x+7+2*i,y+6-i,3,2,1);
    }
}
static inline void tick_box(Gui *g,Rect r,const char *text,int on,int pressed){
    tick_mark(g,r.x,r.y+1,on,pressed);
    gui_text(g,r.x+28,r.y+2,text,pressed?MIST_MUTED:MIST_INK,(r.w-28)/8);
}
#endif
