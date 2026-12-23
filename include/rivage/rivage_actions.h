/* Compact document actions. Keep the ten-line PAL tab strip and the same
 * command order in RGB. The caller owns focus and mouse capture. */
#ifndef RIVAGE_ACTIONS_H
#define RIVAGE_ACTIONS_H
#include "rivage_crystal.h"
#include "rivage_action_art.h"
#if DEPTH == 8
enum { UI_NEW,UI_OPEN,UI_SAVE,UI_UNDO,UI_REDO,UI_FIND,UI_CROSS,UI_ACTIONS };

/* The tab is ten logical lines high, including its bottom rule. Leave
 * two lines of clear space above and below the mark on both PAL grids. */
static inline void ui_tab_close(UiCrystal *c,Gui *g,int x,int y,int active,int pressed){
    if(SCALE!=1&&SCALE!=2)return;
    int state=!!active+2*!!pressed,h=5*SCALE;
    const UWORD (*rows)[8]=SCALE==1?tab_close_classic[state]:tab_close_studio[state];
    if(c->bits&&c->bitmap.Rows==UI_TOOL_H*SCALE){
        for(int p=0;p<8;p++)for(int j=0;j<h;j++)
            c->bits[p*c->bitmap.Rows+j]=(ULONG)rows[j][p]<<16;
        BltBitMapRastPort(&c->bitmap,0,0,g->rp,gui_x(g,x),(y+2)*SCALE,10,h,0xc0);
        WaitBlit();
    }else{
        /* Draw the same samples directly if Chip RAM is exhausted. */
        for(int j=0;j<h;j++)for(int i=0;i<10;i++){
            int pen=0;
            for(int p=0;p<8;p++)pen|=((rows[j][p]>>(15-i))&1)<<p;
            if(pen!=(active?MIST_FOCUS:MIST_CARD))gui_pixels(g,x+i,(y+2)*SCALE+j,1,1,pen);
        }
    }
}

static inline void ui_compact_tool(UiCrystal *c,Gui *g,int x,int y,int id,int down,int focus){
    if((unsigned)id>=UI_ACTIONS||(SCALE!=1&&SCALE!=2))return;
    const UBYTE *ink=SCALE==1?action_classic[id]:action_studio[id];
    int h=8*SCALE;
    gui_box(g,x,y,24,10,down?47:focus?gui_accent(g):66);
    if(c->bits&&c->bitmap.Rows==14*SCALE){
        for(int p=0;p<8;p++)for(int j=0;j<h;j++){
            ULONG bits=0;
            for(int i=0;i<16;i++)bits=(bits<<1)|((ink[j*16+i]>>p)&1);
            c->bits[p*c->bitmap.Rows+j]=bits<<16;
        }
        BltBitMapRastPort(&c->bitmap,0,0,g->rp,gui_x(g,x+4+down),(y+1)*SCALE,16,h,0xc0);
        WaitBlit();
    }else{
        static const char *letters[]={"+","O","S","<",">","?","x"};
        gui_text(g,x+8,y+1,letters[id],85,1);
    }
}
#endif
#endif
