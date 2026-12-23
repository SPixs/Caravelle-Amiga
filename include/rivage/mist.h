/* Mist surfaces. The reduced palettes keep light text on dark panels. */
#ifndef RIVAGE_MIST_H
#define RIVAGE_MIST_H
#if DEPTH == 8
enum { MIST_BASE=74, MIST_CARD=78, MIST_EDGE=69, MIST_GLINT=80,
       MIST_INK=28, MIST_MUTED=42, MIST_FOCUS=43, MIST_WARNING=36 };
#else
enum { MIST_BASE=4, MIST_CARD=4, MIST_EDGE=9, MIST_GLINT=8,
       MIST_INK=2, MIST_MUTED=10, MIST_FOCUS=5, MIST_WARNING=14 };
#endif
static inline void mist_sheet(Gui *g,int x,int y,int w,int h){
    /* Draw only the exposed parts of the shadow and face. */
    gui_box(g,x+w,y+1,1,h-1,MIST_EDGE);
    gui_box(g,x+1,y+h,w,1,MIST_EDGE);
    gui_box(g,x,y,w,1,MIST_GLINT);
    gui_box(g,x,y+1,w,h-1,MIST_CARD);
}
static inline void mist_panel(Gui *g,int x,int y,int w,int h){
    gui_box(g,x+w,y+2,4,h-2,1);
    gui_box(g,x+4,y+h,w,2,1);
    gui_box(g,x,y,w,1,2);
    gui_box(g,x,y+1,4,h-1,gui_accent(g));
    gui_box(g,x+4,y+1,w-4,h-1,MIST_CARD);
}
static inline void mist_menu(Gui *g,int x,int y,int width,const char **labels,const char **keys,int count){
    mist_panel(g,x,y,width,4+count*12);
    gui_box(g,x+width-30,y+1,30,2+count*12,DEEP);
    for(int i=0;i<count;i++){
        int line=y+2+i*12;
        if(!(i&1))gui_box(g,x+4,line,width-34,12,MIST_GLINT);
        gui_text(g,x+8,line+1,labels[i],MIST_INK,(width-42)/8);
        gui_text(g,x+width-27,line+1,keys[i],gui_accent(g),3);
    }
}
#endif
