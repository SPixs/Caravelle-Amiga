/* Crystal B2 navigation for the Rivage eight-plane palette.
 * Zero-initialize one scratch bitmap per event loop. Open it after checking
 * the public screen and font. A failed open leaves usable plain controls. */
#ifndef RIVAGE_CRYSTAL_H
#define RIVAGE_CRYSTAL_H
#include <exec/memory.h>
#include <proto/exec.h>
#include "rivage_tools.h"

#if DEPTH == 8
#include "rivage_crystal_art.h"
enum { UI_CRYSTAL_STEP=26, UI_CRYSTAL_PREFIX=24 };
typedef struct { struct BitMap bitmap; ULONG *bits; } UiCrystal;

static inline void ui_crystal_close(UiCrystal *c){
    if(c->bits)FreeMem(c->bits,32UL*c->bitmap.Rows);
    c->bits=NULL;
}
static inline int ui_crystal_open(UiCrystal *c){
    int h=UI_TOOL_H*SCALE;
    ui_crystal_close(c);
    if(SCALE!=1&&SCALE!=2)return 0;
    c->bits=AllocMem(32UL*h,MEMF_CHIP);
    if(!c->bits)return 0;
    InitBitMap(&c->bitmap,8,32,h);
    for(int p=0;p<8;p++)c->bitmap.Planes[p]=(PLANEPTR)(c->bits+p*h);
    return 1;
}

/* Each tile expands into eight planes with one long per physical line.
 * The caller may reuse the buffer immediately after the blit. */
static inline void ui_crystal_blit(UiCrystal *c,Gui *g,int x,int y,int width,int tile){
    int h=UI_TOOL_H*SCALE;
    for(int line=0;line<h;line++){
        int index=SCALE==1?crystal_classic[tile][line]:crystal_studio[tile][line];
        for(int p=0;p<8;p++)c->bits[p*h+line]=crystal_words[crystal_lines[index][p]];
    }
    BltBitMapRastPort(&c->bitmap,0,0,g->rp,gui_x(g,x),y*SCALE,width,h,0xc0);
    WaitBlit();
}
static inline int ui_crystal_ready(const UiCrystal *c,Rect r){
    return c->bits&&c->bitmap.Rows==UI_TOOL_H*SCALE&&r.h==UI_TOOL_H;
}

/* Two pairs in order: Back/Forward, Reload (or Stop)/Home. Each button
 * owns one extra column inside the pair, outside its 24 x 14 click area. */
static inline void ui_crystal_tool(UiCrystal *c,Gui *g,Rect r,int glyph,int pressed,int enabled,int focus){
    if(!ui_crystal_ready(c,r)||r.w!=UI_TOOL_W||(unsigned)glyph>UI_GLYPH_HOME){
        ui_tool(g,r,glyph,pressed,enabled,focus);
        return;
    }
    int right=glyph==UI_GLYPH_FORWARD||glyph==UI_GLYPH_HOME;
    int state=enabled?!!pressed:2;
    ui_crystal_blit(c,g,r.x-right,r.y,UI_TOOL_W+1,3*glyph+state);
    if(focus&&enabled)ui_focus(g,r);
}

/* Use the same inset for clicks and drawing, including low-memory fallback.
 * While editing, ui_field on the returned rectangle updates just the text. */
static inline Rect ui_crystal_entry(const UiCrystal *c,Rect r){
    if(ui_crystal_ready(c,r)&&r.w>=UI_CRYSTAL_PREFIX+2*UI_TEXT_PAD+16){
        r.x+=UI_CRYSTAL_PREFIX;
        r.w-=UI_CRYSTAL_PREFIX;
    }
    return r;
}
static inline void ui_crystal_point(const UiCrystal *c,Rect r,UiEdit *edit,int mouse_x,int n){
    Rect entry=ui_crystal_entry(c,r);
    if(mouse_x<entry.x)ui_place(edit,0,n,0);
    else ui_point(edit,mouse_x-entry.x-UI_TEXT_PAD,n);
}
static inline void ui_crystal_field(UiCrystal *c,Gui *g,Rect r,const char *url,int n,UiEdit *edit){
    Rect entry=ui_crystal_entry(c,r);
    if(entry.x==r.x){
        ui_field(g,r,url,n,edit);
        return;
    }
    ui_crystal_blit(c,g,r.x,r.y,UI_CRYSTAL_PREFIX,UI_GLYPH_HOME*3+3+(edit!=NULL));
    if(edit){
        ui_field(g,entry,url,n,edit);
        return;
    }
    int x=entry.x,y=r.y*SCALE,w=entry.w,h=r.h*SCALE;
    gui_pixels(g,x,y,w,h,85);
    gui_pixels(g,x,y+2,1,h-4,77);
    gui_pixels(g,x,y,w,1,68);
    gui_pixels(g,x,y+h-1,w,1,68);
    gui_pixels(g,x+w-1,y,1,h,68);
    int dy=SCALE==1?1:3;
    for(int i=0;i<dy;i++){
        int dx=3-i;
        gui_pixels(g,x+w-dx,y+i,dx,1,MIST_BASE);
        gui_pixels(g,x+w-dx,y+h-1-i,dx,1,MIST_BASE);
        gui_pixels(g,x+w-dx,y+1+i,dx,1,68);
        gui_pixels(g,x+w-dx,y+h-2-i,dx,1,68);
    }
    gui_text(g,x+UI_TEXT_PAD,r.y+3,url,MIST_INK,(w-2*UI_TEXT_PAD)/8);
}
#endif
#endif
