/* Shared button surface. Intuition supplies its own labels in requesters. */
#ifndef RIVAGE_PUSH_H
#define RIVAGE_PUSH_H
typedef struct {short x,y,w,h;} Rect;
static inline void bevel(Gui *g,Rect r,int down,int pen){
    int x=r.x,y=r.y,w=r.w,h=r.h;
    gui_box(g,x,y,w,h,1);
    gui_box(g,x+1,y+1,w-2,h-2,pen);
    if(g->flat)return;
    gui_box(g,x+1,y+1,w-3,1,down?SHADOW:LIGHT);
    gui_box(g,x+1,y+1,2,h-2,down?SHADOW:LIGHT);
    gui_box(g,x+w-3,y+1,2,h-2,down?RIM:DEEP);
    gui_box(g,x+3,y+h-2,w-5,1,down?RIM:DEEP);
}
static inline void disabled_face(Gui *g,Rect r){
    gui_box(g,r.x,r.y,r.w,r.h,SHADOW);
    gui_box(g,r.x+2,r.y+1,r.w-4,r.h-2,INSET);
}
/* Some native GadTools buttons use a fixed eight-line font even on
 * interlaced screens. Keep the same colours with a one-line edge. */
static inline void satin_face(Gui *g,int x,int y,int w,int h,int step,int primary){
    int top=LIGHT,face=FACE,bottom=10,rim=RIM,glint=2;
    if(primary){
#if DEPTH == 8
        top=g->warm?62:51;face=g->warm?61:49;bottom=g->warm?59:48;
        rim=g->warm?55:45;glint=g->warm?63:52;
#else
        top=face=gui_accent(g);bottom=g->warm?13:6;rim=3;
#endif
    }
    gui_pixels(g,x,y,w,h,1);
    if(step==2){
        /* A one-line glint backed by three lighter rows on Studio. */
        gui_pixels(g,x+1,y+1,w-2,h-2,face);
        gui_pixels(g,x+1,y+1,w-2,1,glint);
        gui_pixels(g,x+1,y+2,w-2,3,top);
        gui_pixels(g,x+1,y+h-5,w-2,3,bottom);
        gui_pixels(g,x+1,y+h-2,w-2,1,rim);
        gui_pixels(g,x+1,y+1,1,h-4,glint);
        return;
    }
    gui_pixels(g,x+3,y,w-6,step,glint);
    gui_pixels(g,x+1,y+step,w-2,h-2*step,rim);
    gui_pixels(g,x+2,y+step,w-4,2*step,top);
    gui_pixels(g,x+2,y+3*step,w-4,h-6*step,face);
    gui_pixels(g,x+2,y+h-3*step,w-4,2*step,bottom);
    gui_pixels(g,x+1,y+step,1,h-4*step,glint);
}
static inline void push_face(Gui *g,Rect r,int primary,int pressed,int enabled){
    int accent=gui_accent(g);
    if(!enabled){
        /* A quiet, flat face. No raised highlight on unavailable actions. */
        disabled_face(g,r);
    }else if(pressed||g->flat){
        bevel(g,r,pressed,pressed||primary?accent:FACE);
    }else{
        satin_face(g,r.x,r.y*SCALE,r.w,r.h*SCALE,SCALE,primary);
    }
}
#endif
