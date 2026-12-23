/* Optional tool buttons and status indicators. Coordinates are logical
 * unless the function name ends in _pixels. The caller owns all state. */
#ifndef RIVAGE_TOOLS_H
#define RIVAGE_TOOLS_H
#include "rivage_ui.h"

/* A tool button covers 24 by 14 units. Its pictogram uses 14 by 7. */
enum { UI_TOOL_W=24, UI_TOOL_H=14, UI_GLYPH_W=14, UI_GLYPH_H=7 };
enum { UI_GLYPH_BACK, UI_GLYPH_FORWARD, UI_GLYPH_RELOAD, UI_GLYPH_STOP, UI_GLYPH_HOME,
       UI_GLYPH_LOCK, UI_GLYPHS };

/* One row a word, bit 13 on the left. Pixels are twice as tall as wide on a
 * PAL screen, so each stroke is two or three columns wide. */
static const unsigned short ui_glyph_rows[UI_GLYPHS][UI_GLYPH_H]={
    {0x00E0,0x0380,0x0E00,0x3FFF,0x0E00,0x0380,0x00E0},  /* back */
    {0x01C0,0x0070,0x001C,0x3FFF,0x001C,0x0070,0x01C0},  /* forward */
    {0x03F0,0x0C0C,0x1806,0x181F,0x180E,0x0C04,0x03F0},  /* reload */
    {0x3807,0x0E1C,0x03F0,0x01E0,0x03F0,0x0E1C,0x3807},  /* stop */
    {0x00C0,0x03F0,0x0FFC,0x3FFF,0x0FFC,0x0F3C,0x0F3C},  /* home */
    {0x03F0,0x0618,0x0618,0x1FFE,0x1F3E,0x1F3E,0x1FFE},  /* lock */
};

/* A pictogram in one ink, drawn as one box per run of a row. */
static inline void ui_glyph(Gui *g,int x,int y,int glyph,int ink){
    if((unsigned)glyph>=UI_GLYPHS)return;
    for(int row=0;row<UI_GLYPH_H;row++){
        unsigned bits=ui_glyph_rows[glyph][row];
        for(int col=0;col<UI_GLYPH_W;){
            if(!(bits&(0x2000>>col))){col++;continue;}
            int run=col;
            while(run<UI_GLYPH_W && (bits&(0x2000>>run)))run++;
            gui_box(g,x+col,y+row,run-col,1,ink);
            col=run;
        }
    }
}

/* A tool button: the push surface with a pictogram instead of a label. The
 * pictogram moves with the face when pressed, as a push label does. */
static inline void ui_tool(Gui *g,Rect r,int glyph,int pressed,int enabled,int focus){
    pressed=enabled&&pressed;
    push_face(g,r,0,pressed,enabled);
    ui_glyph(g,r.x+(r.w-UI_GLYPH_W)/2+2*pressed,r.y+(r.h-UI_GLYPH_H)/2+pressed,glyph,
             enabled?1:UI_DISABLED);
    if(focus&&enabled)ui_focus(g,r);
}

/* RivageBar also builds the historical reduced-depth desktop. */
#if DEPTH == 8 || defined(RIVAGE_DESKTOP_BAR)
/* A rounded pill, as in the desktop bar. */
static inline void ui_pill(Gui *g,int x,int y,int w,int h,int color){
    gui_box(g,x+3,y,w-6,1,color);
    gui_box(g,x+3,y+h-1,w-6,1,color);
    gui_box(g,x,y+1,w,h-2,color);
}
static inline int ui_meter_width(int width,long amount,long total){
    return gui_ratio(width,amount,total,0);
}
static inline void ui_meter_ink(Gui *g,int x,int y,int w,int warm){
    gui_box(g,x,y,w,4,warm?13:6);
    gui_box(g,x,y,w,2,warm?14:gui_accent(g));
}
/* Restore the corners as well when a previously full meter shrinks. */
static inline void ui_meter_track(Gui *g,int x,int y,int w){
    gui_box(g,x,y,w,4,64);
    ui_pill(g,x,y,w,4,68);
}
static inline void ui_meter(Gui *g,int x,int y,int w,long amount,long total,int warm){
    ui_meter_track(g,x,y,w);
    ui_meter_ink(g,x,y,ui_meter_width(w,amount,total),warm);
}
/* Unknown length. Advance phase on progress or an existing timer, at most
 * three times per second. Pass the previous return value, or -1 on expose,
 * resize or mode change. Only the two changed ends need repainting. */
static inline int ui_activity(Gui *g,int x,int y,int w,unsigned phase,int previous){
    if(w<12)return -1;
    int size=w/4,travel=w-6-size;
    int step=phase%16;
    int next=3+travel*(step>8?16-step:step)/8;
    if(previous<3||previous>3+travel){
        ui_meter_track(g,x,y,w);
        ui_meter_ink(g,x+next,y,size,0);
    }else if(previous!=next){
        int delta=previous<next?next-previous:previous-next;
        if(delta>size)delta=size;
        int erase=previous<next?previous:previous+size-delta;
        int paint=previous<next?next+size-delta:next;
        gui_box(g,x+erase,y,delta,4,68);
        ui_meter_ink(g,x+paint,y,delta,0);
    }
    return next;
}
/* Resized windows can start on an odd physical row in Studio. */
static inline void ui_strip_pixels(Gui *g,int x,int y,int w,int h){
    if(h<2*SCALE)return;
    gui_pixels(g,x,y,w,h,64);
    gui_pixels(g,x,y,w,SCALE,5);
    gui_pixels(g,x,y+h-SCALE,w,SCALE,1);
}
static inline void ui_strip(Gui *g,int x,int y,int w,int h){
    ui_strip_pixels(g,x,y*SCALE,w,h*SCALE);
}
#endif
#endif
