/* Document scrollbars. All rectangles and pointer coordinates are physical
 * window pixels, including odd Studio rows. Zero-initialize one per axis. */
#ifndef RIVAGE_SCROLL_H
#define RIVAGE_SCROLL_H
#include "rivage_ui.h"

typedef struct { Rect page,vertical,horizontal,corner; } UiScrollLayout;
enum { UI_SCROLL_VERTICAL, UI_SCROLL_HORIZONTAL };
enum { UI_SCROLL_IDLE, UI_SCROLL_THUMB, UI_SCROLL_LESS, UI_SCROLL_MORE };
typedef struct { int start,size,enabled,less,more; } UiScrollImage;
typedef struct {
    Rect box;
    int horizontal,position,visible,total,line;
    int held,hot,delay,borrowed;
    int pointer,offset,origin,initial,initialRange,initialTravel;
    int painted,unit; /* Optional square RTG arrows. Zero selects the PAL grid. */
    UiScrollImage old;
} UiScroll;

/* Reserve two inside rails, meeting in a caller-painted corner. On a
 * tiny window return the original page and two empty bars. */
static inline UiScrollLayout ui_scroll_layout(Rect area){
    UiScrollLayout l={.page=area};
    if(area.w<=18*4||area.h<=36*SCALE)return l;
    l.page.w-=18;
    l.page.h-=9*SCALE;
    l.vertical=(Rect){area.x+l.page.w,area.y,18,l.page.h};
    l.horizontal=(Rect){area.x,area.y+l.page.h,l.page.w,9*SCALE};
    l.corner=(Rect){l.vertical.x,l.horizontal.y,18,9*SCALE};
    return l;
}
static inline int ui_scroll_max(const UiScroll *s){
    return s->visible>0&&s->total>s->visible?s->total-s->visible:0;
}
static inline int ui_scroll_unit(const UiScroll *s){
    return s->unit?s->unit:s->horizontal?18:9*SCALE;
}
static inline int ui_scroll_track(const UiScroll *s){
    return (s->horizontal?s->box.w:s->box.h)-2*ui_scroll_unit(s);
}
static inline int ui_scroll_size(const UiScroll *s){
    int n=ui_scroll_track(s),min=ui_scroll_unit(s);
    if(n<=0)return 0;
    if(!ui_scroll_max(s)||n<=min)return n;
    int size=gui_ratio(n,s->visible,s->total,0);
    return size<min?min:size;
}
static inline int ui_scroll_start(const UiScroll *s){
    return gui_ratio(ui_scroll_track(s)-ui_scroll_size(s),s->position,ui_scroll_max(s),0);
}
static inline void ui_scroll_move(UiScroll *s,int point){
    int size=ui_scroll_size(s),travel=ui_scroll_track(s)-size,range=ui_scroll_max(s);
    s->pointer=point;
    if(!range){s->position=0;return;}
    if(travel<=0)return;
    if(point==s->origin&&range==s->initialRange&&travel==s->initialTravel){
        s->position=s->initial;
        return;
    }
    int pixel=point-(s->offset<size?s->offset:size-1);
    /* Invert the floor mapping with a ceiling. Returning to the pressed
     * pixel above also restores subpixel document positions exactly. */
    if(pixel<=0)s->position=0;
    else if(pixel>=travel)s->position=range;
    else s->position=range-gui_ratio(range,travel-pixel,travel,0);
}
/* Initialize the bar or supply an explicit document position.
 * A held thumb takes precedence over that position. */
static inline void ui_scroll_set(UiScroll *s,Rect box,int horizontal,int position,
                                 int visible,int total,int line){
    if(s->box.x!=box.x||s->box.y!=box.y||s->box.w!=box.w||s->box.h!=box.h||
       s->horizontal!=horizontal)s->painted=0;
    s->box=box;
    s->horizontal=horizontal;
    s->visible=visible;
    s->total=total;
    s->line=line>0?line:1;
    int limit=ui_scroll_max(s);
    s->position=position<0?0:position>limit?limit:position;
    if(s->held==UI_SCROLL_THUMB)ui_scroll_move(s,s->pointer);
}
/* Update only the extents of an initialized bar. Preserve pending rail
 * clicks and arrow steps, clamp to the new range and honor a held thumb. */
static inline void ui_scroll_extent(UiScroll *s,int visible,int total){
    ui_scroll_set(s,s->box,s->horizontal,s->position,visible,total,s->line);
}
static inline void ui_scroll_step(UiScroll *s,int more,int amount){
    int limit=ui_scroll_max(s);
    if(more)s->position=amount>=limit-s->position?limit:s->position+amount;
    else s->position=amount>=s->position?0:s->position-amount;
}
static inline void ui_scroll_end(UiScroll *s,struct Window *win){
    if(s->borrowed)ModifyIDCMP(win,win->IDCMPFlags&~IDCMP_INTUITICKS);
    s->borrowed=s->held=s->hot=0;
}
/* Non-blocking. Return true for a handled pointer event or repeat.
 * Always pass ticks to other subscribers too. Keys and close propagate. */
static inline int ui_scroll_event(UiScroll *s,struct Window *win,int type,int code,int x,int y){
    Rect b=s->box;
    int point=s->horizontal?x-b.x:y-b.y;
    int over=x>=b.x&&x<b.x+b.w&&y>=b.y&&y<b.y+b.h;
    int track=ui_scroll_track(s);
    int arrow=point<track?0:point<track+ui_scroll_unit(s)?UI_SCROLL_LESS:UI_SCROLL_MORE;
    if(s->held){
        if(type==IDCMP_MOUSEMOVE){
            if(s->held==UI_SCROLL_THUMB)ui_scroll_move(s,point);
            else{
                s->hot=over&&arrow==s->held;
                if(!s->hot)s->delay=3;
            }
            return 1;
        }
        if(type==IDCMP_INTUITICKS&&s->held!=UI_SCROLL_THUMB){
            if(s->hot&&(!s->delay||!--s->delay))
                ui_scroll_step(s,s->held==UI_SCROLL_MORE,s->line);
            return 1;
        }
        if(type==IDCMP_MOUSEBUTTONS||type==IDCMP_INACTIVEWINDOW||
           type==IDCMP_CLOSEWINDOW||type==IDCMP_RAWKEY||type==IDCMP_VANILLAKEY){
            int released=type==IDCMP_MOUSEBUTTONS&&code==SELECTUP;
            if(released&&s->held==UI_SCROLL_THUMB)ui_scroll_move(s,point);
            ui_scroll_end(s,win);
            return released;
        }
        return 0;
    }
    if(!over||track<ui_scroll_unit(s)||type!=IDCMP_MOUSEBUTTONS||code!=SELECTDOWN)return 0;
    if(!ui_scroll_max(s))return 1;
    if(arrow){
        int more=arrow==UI_SCROLL_MORE;
        if(s->position==(more?ui_scroll_max(s):0))return 1;
        s->held=arrow;
        s->hot=1;
        s->delay=3;
        if(!(win->IDCMPFlags&IDCMP_INTUITICKS))
            s->borrowed=ModifyIDCMP(win,win->IDCMPFlags|IDCMP_INTUITICKS);
        ui_scroll_step(s,more,s->line);
    }else{
        int off=point-ui_scroll_start(s),size=ui_scroll_size(s);
        if(off<0||off>=size)ui_scroll_step(s,off>=size,s->visible);
        else{
            s->held=UI_SCROLL_THUMB;
            s->offset=off;
            s->pointer=s->origin=point;
            s->initial=s->position;
            s->initialRange=ui_scroll_max(s);
            s->initialTravel=track-size;
        }
    }
    return 1;
}

static inline void ui_scroll_erase(Gui *g,const UiScroll *s,int a,int b,int pen){
    if(b<=a)return;
    Rect r=s->box;
    if(s->horizontal)gui_pixels(g,r.x+a,r.y+SCALE,b-a,7*SCALE,pen);
    else gui_pixels(g,r.x+3,r.y+a,12,b-a,pen);
}
/* A short move on a long track should cost two ends and the grip,
 * independent of thumb length. Both interiors have the same cross-section.
 * The old grip is erased before painting any edges that pass over it. */
static inline void ui_scroll_patch(Gui *g,const UiScroll *s,UiScrollImage now,int a,int b,
                                   const GuiScrollPens *p){
    int h=s->horizontal,x=s->box.x+(h?0:3),y=s->box.y+(h?SCALE:0);
    int paper=p?p->shine:(1<<DEPTH)-2,edge=p?p->shade:1,body=p?p->body:3;
    int start=now.start,end=start+now.size;
    if(h){
        if(a==start){
            gui_pixels(g,x+a,y,2,6*SCALE,paper);
            gui_pixels(g,x+a,y+6*SCALE,2,SCALE,edge);
            a+=2;
        }
        if(b==end){b-=2;gui_pixels(g,x+b,y,2,7*SCALE,edge);}
        gui_pixels(g,x+a,y,b-a,SCALE,paper);
        gui_pixels(g,x+a,y+SCALE,b-a,5*SCALE,body);
        gui_pixels(g,x+a,y+6*SCALE,b-a,SCALE,edge);
    }else{
        gui_pixels(g,x+10,y+a,2,b-a,edge);
        if(a==start){gui_pixels(g,x,y+a,10,SCALE,paper);a+=SCALE;}
        if(b==end){b-=SCALE;gui_pixels(g,x,y+b,10,SCALE,edge);}
        gui_pixels(g,x,y+a,2,b-a,paper);
        gui_pixels(g,x+2,y+a,8,b-a,body);
    }
}
static inline void ui_scroll_grip(Gui *g,const UiScroll *s,UiScrollImage face,int pen){
    int h=s->horizontal;
    gui_scroll_ribs(g,s->box.x+(h?face.start:3),s->box.y+(h?SCALE:face.start),
                    h?face.size:12,h?7*SCALE:face.size,h,pen);
}
/* Pass NULL for the Rivage palette or dri_Pens on other screens.
 * Force a complete repaint on refresh, palette change or lost backing. */
static inline void ui_scroll_draw(UiScroll *s,Gui *g,const UWORD *pens,int force){
    Rect r=s->box;
    int h=s->horizontal,n=ui_scroll_track(s),unit=ui_scroll_unit(s);
    if(n<unit)return;
    int max=ui_scroll_max(s);
    int size=ui_scroll_size(s);
    UiScrollImage now={gui_ratio(n-size,s->position,max,0),size,max>0,
        s->position>0?1+(s->hot&&s->held==UI_SCROLL_LESS):0,
        s->position<max?1+(s->hot&&s->held==UI_SCROLL_MORE):0};
    UiScrollImage old=s->old;
    int full=force||!s->painted,track=pens?pens[SHADOWPEN]:1;
    GuiScrollPens colors;
    if(pens)colors=(GuiScrollPens){pens[BACKGROUNDPEN],pens[SHINEPEN],pens[SHADOWPEN],
        pens[TEXTPEN],track,pens[now.enabled?FILLPEN:BACKGROUNDPEN],pens[FILLTEXTPEN]};
    if(full){
        if(h)gui_pixels(g,r.x,r.y,n,r.h,track);
        else gui_pixels(g,r.x,r.y,r.w,n,track);
    }
    if(full||old.start!=now.start||old.size!=now.size||old.enabled!=now.enabled){
        int a=now.start,b=a+now.size,end=old.start+old.size;
        int edge=h?2:SCALE;
        int left=(a>old.start?a:old.start)+edge,right=(b<end?b:end)-edge;
        int partial=!full&&old.enabled&&now.enabled&&right-left>=unit;
        if(partial)ui_scroll_grip(g,s,old,pens?colors.body:3);
        if(!full){
            ui_scroll_erase(g,s,old.start,a<end?a:end,track);
            ui_scroll_erase(g,s,b>old.start?b:old.start,end,track);
        }
        if(partial){
            if(a!=old.start)ui_scroll_patch(g,s,now,a,left,pens?&colors:NULL);
            if(b!=end)ui_scroll_patch(g,s,now,right,b,pens?&colors:NULL);
            ui_scroll_grip(g,s,now,pens?colors.grip:(1<<DEPTH)-4);
        }else gui_scroll_face_pens(g,r.x+(h?a:3),r.y+(h?SCALE:a),
            h?now.size:12,h?7*SCALE:now.size,h,now.enabled,pens?&colors:NULL);
    }
    for(int i=0;i<2;i++){
        int state=i?now.more:now.less;
        if(!full&&state==(i?old.more:old.less))continue;
        int offset=n+i*unit;
        if(pens){
            colors.face=pens[state==2?FILLPEN:BACKGROUNDPEN];
            colors.ink=pens[state==2?FILLTEXTPEN:state?TEXTPEN:SHADOWPEN];
            colors.shine=pens[state==2?SHADOWPEN:SHINEPEN];
            colors.shade=pens[state==2?SHINEPEN:SHADOWPEN];
        }
        gui_scroll_arrow_pens(g,r.x+(h?offset:0),r.y+(h?0:offset),18,9,2*h+i,state,pens?&colors:NULL);
    }
    s->old=now;
    s->painted=1;
}
#endif
