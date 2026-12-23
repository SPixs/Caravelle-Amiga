/* Optional D3 switch for the eight-plane Rivage palette. Logical coordinates,
 * like ui_button. The caller owns the label, focus, hit area and on/off state. */
#ifndef RIVAGE_SWITCH_H
#define RIVAGE_SWITCH_H
#include <exec/memory.h>
#include <proto/exec.h>
#include "rivage_ui.h"
#include "rivage_switch_art.h"

enum { UI_SWITCH_WIDTH=48, UI_SWITCH_HEIGHT=12 };

static inline void ui_capsule(Gui *g,int x,int y,int w,int h,int pen){
    gui_box(g,x+6,y,w-12,h,pen);
    gui_box(g,x+2,y+1,w-4,h-2,pen);
    gui_box(g,x,y+3,w,h-6,pen);
}

/* Both sizes can coexist in one client. A constant SCALE eliminates the
 * unused tables. No bitmap survives this call, including on a refresh. */
static inline void ui_switch(Gui *g,int x,int y,int on,int pressed){
    int height=UI_SWITCH_HEIGHT*SCALE;
    int state=!!on+2*!!pressed;
    const UBYTE *src=SCALE==2?ui_index_2[state]:ui_index_1[state];
    const UBYTE (*rows)[6]=SCALE==2?ui_rows_2:ui_rows_1;
    ULONG size=height*6*8;
    UBYTE *bits=AllocMem(size,MEMF_CHIP);
    if(!bits){
        gui_box(g,x,y,UI_SWITCH_WIDTH,UI_SWITCH_HEIGHT,pressed?43:MIST_CARD);
        ui_capsule(g,x+2,y+1,44,10,on?46:68);
        ui_capsule(g,x+(on?27:5),y+2,16,8,85);
        return;
    }
    struct BitMap bm;
    InitBitMap(&bm,8,UI_SWITCH_WIDTH,height);
    UBYTE *out=bits;
    for(int p=0;p<8;p++){
        bm.Planes[p]=out;
        for(int i=0;i<height;i++){
            const UBYTE *row=rows[*src++];
            for(int j=0;j<6;j++)*out++=row[j];
        }
    }
    BltBitMapRastPort(&bm,0,0,g->rp,gui_x(g,x),y*SCALE,UI_SWITCH_WIDTH,height,0xc0);
    WaitBlit();
    FreeMem(bits,size);
}
#endif
