/* Shared drawing primitives. Coordinates are in 640 x 256 logical units. */
#ifndef RIVAGE_GUI_H
#define RIVAGE_GUI_H

typedef struct {
    void *rp;
    int warm,flat;
#ifdef RIVAGE_CARD_CACHE
    int origin;
#endif
} Gui;
static inline int gui_x(Gui *g,int x){
#ifdef RIVAGE_CARD_CACHE
    return x+g->origin;
#else
    return x;
#endif
}

static inline void gui_pixels(Gui *g,int x,int y,int w,int h,int color){
    if(w<=0||h<=0)return;
    SetAPen(g->rp,color);
    x=gui_x(g,x);
    RectFill(g->rp,x,y,x+w-1,y+h-1);
}
static inline void gui_box(Gui *g,int x,int y,int w,int h,int color){
    gui_pixels(g,x,y*SCALE,w,h*SCALE,color);
}
static inline int gui_length(const char *s,int limit){
    int n=0;
    while(n<limit && s[n])n++;
    return n;
}
static inline void gui_text(Gui *g,int x,int y,const char *label,int color,int limit){
    int n=gui_length(label,limit);
    if(!n)return;
    SetAPen(g->rp,color);
    Move(g->rp,gui_x(g,x),(y+6)*SCALE);
    Text(g->rp,(CONST_STRPTR)label,n);
}
/* Indices in the full AGA palette are reserved by RivageDock. The reduced
 * colour profiles use the original sixteen shared pens for all controls. */
#if DEPTH == 8
enum { SHADOW=64, RIM=71, INSET=66, FACE=80, LIGHT=83, DEEP=42 };
#else
enum { SHADOW=4, RIM=9, INSET=8, FACE=0, LIGHT=2, DEEP=4 };
#endif
static inline int gui_accent(Gui *g){return g->warm?14:7;}
/* Use physical bounds for a status strip at the bottom of a resizable
 * window. The text area uses pens 0 and 1 so updates need only one plane. */
static inline void gui_status(Gui *g,int x,int y,int w,int h){
    gui_pixels(g,x,y,w,h,1);
    gui_pixels(g,x,y+SCALE,3,h-2*SCALE,gui_accent(g));
}
static inline void gui_band(Gui *g,int x,int y,int w,int h,int active){
    gui_box(g,x,y,w,h,active?3:DEEP);
    gui_box(g,x,y,w,1,active?6:INSET);
    gui_box(g,x,y+h-1,w,1,1);
    gui_box(g,x,y+1,3,h-2,active?gui_accent(g):RIM);
}
static inline void gui_progress(Gui *g,int x,int y,int w,int amount,int total){
    gui_box(g,x,y,w,6,INSET);
    int fill=total>0?(w-4)*amount/total:0;
    gui_box(g,x+2,y+1,fill,4,g->warm?13:6);
    gui_box(g,x+2,y+1,fill,1,g->warm?15:7);
#if DEPTH == 8
    gui_box(g,x+2,y+2,fill,1,g->warm?61:49);
    gui_box(g,x+2,y+4,fill,1,g->warm?55:45);
#endif
}
/* Clamp part to [0,total]. All three inputs fit signed 32 bits. Even
 * when the product overflows, two reduced remainders fit unsigned 32.
 * The loop uses the smaller multiplier for document-to-pixel conversions. */
static inline int gui_ratio(int units,int part,int total,int nearest){
    if(units<=0||part<=0||total<=0)return 0;
    if(part>=total)return units;
    unsigned w=units,a=part,t=total,bias=nearest?t/2:0;
    if((w|a|t)<=65535)return (w*a+bias)/t;
    /* Inverse mapping: split the large document range before multiplying
     * by a pixel offset. Both factors in the remainder fit 16 bits. */
    if(t<=65535)return (w/t)*a+((w%t)*a+bias)/t;
    if(w<=(0xffffffffU-bias)/a)return (w*a+bias)/t;
    unsigned q=0,r=0,bit=1;
    if(w>a&&w<t){unsigned swap=w;w=a;a=swap;}
    while(bit<=w/2)bit*=2;
    for(;bit;bit>>=1){
        q+=q;r+=r;
        if(r>=t){r-=t;q++;}
        if(w&bit){
            r+=a;
            if(r>=t){r-=t;q++;}
        }
    }
    return q+(r+bias>=t);
}
static inline int gui_thumb(int height,int count,int rows){
    if(height<=0)return 0;
    if(height<=9||count<=rows||rows<=0)return height;
    int h=gui_ratio(height,rows,count,0);
    return h<9?9:h;
}
static inline int gui_scroll_y(int height,int count,int rows,int top){
    if(rows<=0||count<=rows)return 0;
    return gui_ratio(height-gui_thumb(height,count,rows),top,count-rows,0);
}
static inline int gui_scroll_top(int height,int count,int rows,int y){
    if(rows<=0||count<=rows)return 0;
    return gui_ratio(count-rows,y,height-gui_thumb(height,count,rows),1);
}
typedef struct { int face,shine,shade,ink,track,body,grip; } GuiScrollPens;
#if DEPTH == 8
#include "rivage_arrow_art.h"
/* The compact cell omits the leading gutter. Paint each span once so a
 * state change never clears the button underneath the pointer. */
static inline void gui_crystal_arrow(Gui *g,int x,int y,int w,int h,int tile){
    int left=(w-15)/2,top=(h-9)*SCALE;
    gui_pixels(g,x,y,w,top,1);
    y+=top;
    gui_pixels(g,x,y,left,8*SCALE,1);
    gui_pixels(g,x+left+15,y,w-left-15,8*SCALE,1);
    gui_pixels(g,x,y+8*SCALE,w,SCALE,1);
    for(int i=0;i<8*SCALE;i++){
        const unsigned char *row=SCALE==1?arrow_rows_1[arrow_index_1[tile][i]]:
                                          arrow_rows_2[arrow_index_2[tile][i]];
        for(int start=0,end;start<15;start=end){
            end=start+1;
            while(end<15&&row[end]==row[start])end++;
            gui_pixels(g,x+left+start,y+i,end-start,1,row[start]);
        }
    }
}
#endif
/* Match the public screen's drawer tiles. Physical coordinates
 * allow GadTools to start a button on an odd Studio row. The three
 * states follow native_gadgets.tile (inactive, active, pressed). */
static inline void gui_scroll_arrow_pens(Gui *g,int x,int y,int w,int h,int direction,int state,const GuiScrollPens *pens){
#if DEPTH == 8
    if(!pens){
        gui_crystal_arrow(g,x,y,w,h,3*direction+state);
        return;
    }
#endif
    int held=state==2;
    int face=held?6:state?((1<<DEPTH)-4):10;
    int shine=held?5:state?((1<<DEPTH)-2):0;
    int shade=held?7:state?6:9;
    int ink=held?2:state?1:8;
    if(pens){
        face=pens->face;shine=pens->shine;shade=pens->shade;ink=pens->ink;
    }
    int left=x+(w-15)/2;
    gui_pixels(g,x,y,w,h*SCALE,pens?pens->track:1);
    /* Omit only the leading gutter on a compact 18 x 9 button.
     * The visible 15 x 8 face is identical at both sizes. */
    gui_pixels(g,left,y+(h-8)*SCALE,15,6*SCALE,face);
    gui_pixels(g,left+2,y+(h-9)*SCALE,11,SCALE,shine);
    gui_pixels(g,left+2,y+(h-2)*SCALE,11,SCALE,shade);
    if(SCALE==2){
        /* Rotate the Studio drawer chevron. Both button heights use the
         * same glyph offset relative to the top of the visible face. */
        if(direction>=2){
            x+=(w-8)/2+held;
            y+=h-6+2*held;
            for(int i=0;i<6;i++){
                int run=i==5?2:3;
                int dx=direction==2?i:8-i-run;
                gui_pixels(g,x+dx,y+5-i,run,1,ink);
                gui_pixels(g,x+dx,y+6+i,run,1,ink);
            }
        }else{
            x+=(w-12)/2+held;
            y+=2*(h-7+held);
            for(int i=0;i<7;i++){
                int line=y+(direction?7-i:i);
                if(i<3)gui_pixels(g,x+5-i,line,2+2*i,1,ink);
                else{
                    int dx=i==6?0:5-i,run=i==6?2:3;
                    gui_pixels(g,x+dx,line,run,1,ink);
                    gui_pixels(g,x+12-dx-run,line,run,1,ink);
                }
            }
        }
        return;
    }
    if(direction>=2){
        /* Left and right rotate the drawer glyph on the logical grid. */
        for(int i=0;i<6;i++){
            int d=i<3?i:5-i;
            int dx=direction==3?d:2-d;
            gui_pixels(g,x+(w-8)/2+2*dx+held,y+((h-6)/2+i+held)*SCALE,
                       4,SCALE,ink);
        }
        return;
    }
    x+=(w-12)/2+held;
    y+=((h-4)/2+held)*SCALE;
    for(int i=0;i<4;i++){
        int line=y+(direction?3-i:i)*SCALE;
        if(i<2)gui_pixels(g,x+4-i*2,line,4+i*4,SCALE,ink);
        else{
            int run=i==2?4:2;
            gui_pixels(g,x,line,run,SCALE,ink);
            gui_pixels(g,x+12-run,line,run,SCALE,ink);
        }
    }
}

static inline void gui_scroll_arrow(Gui *g,int x,int y,int w,int h,int direction,int state){
    gui_scroll_arrow_pens(g,x,y,w,h,direction,state,0);
}

static inline void gui_scroll_ribs(Gui *g,int x,int y,int w,int h,int horizontal,int mark){
    if(horizontal){
        for(int i=-1;i<=1;i++){
            int height=i?2:4;
            gui_pixels(g,x+w/2-1+4*i,y+(h-height*SCALE)/2,2,height*SCALE,mark);
        }
    }else{
        int cy=y+(h-5*SCALE)/2;
        for(int i=-1;i<=1;i++){
            if(i && h<7*SCALE)continue;
            int width=i?4:w-4;
            gui_pixels(g,x+(w-width)/2,cy+(i+1)*2*SCALE,width,SCALE,mark);
        }
    }
}
/* The square-grid grip has two short ribs and a longer centre rib.
 * Keep both edges inside the knob, even on a short native track. */
static inline void gui_scroll_face_pens(Gui *g,int x,int y,int w,int h,int horizontal,int active,const GuiScrollPens *pens){
    int paper=active?(1<<DEPTH)-2:0,mark=active?(1<<DEPTH)-4:0;
    int body=active?3:8,edge=1;
    if(pens){
        body=pens->body;edge=pens->shade;paper=pens->shine;mark=pens->grip;
    }
    if(h<3*SCALE){
        gui_pixels(g,x,y,w,h,body);
        return;
    }
    gui_pixels(g,x,y,w-2,SCALE,paper);
    gui_pixels(g,x,y+SCALE,2,h-2*SCALE,paper);
    gui_pixels(g,x+w-2,y,2,h,edge);
    gui_pixels(g,x,y+h-SCALE,w-2,SCALE,edge);
    gui_pixels(g,x+2,y+SCALE,w-4,h-2*SCALE,body);
    gui_scroll_ribs(g,x,y,w,h,horizontal,mark);
}

static inline void gui_scroll_face(Gui *g,int x,int y,int w,int h,int horizontal,int active){
    gui_scroll_face_pens(g,x,y,w,h,horizontal,active,0);
}
static inline void gui_scroll(Gui *g,int x,int y,int height,int count,int rows,int top){
    int h=gui_thumb(height,count,rows);
    if(count>rows)gui_box(g,x,y,12,height,1);
    y+=gui_scroll_y(height,count,rows,top);
    gui_scroll_face(g,x,y*SCALE,12,h*SCALE,0,count>rows);
}
/* Compact file-list mark, centred in an eleven-line row. */
static inline void gui_check(Gui *g,int x,int y,int on){
    gui_box(g,x,y,14,7,on?1:RIM);
    gui_box(g,x+2,y+1,10,5,on?gui_accent(g):INSET);
    if(on){
        gui_box(g,x+2,y+3,3,1,1);
        gui_box(g,x+4,y+4,3,1,1);
        gui_box(g,x+6,y+3,3,1,1);
        gui_box(g,x+8,y+2,3,1,1);
    }
}
#endif
