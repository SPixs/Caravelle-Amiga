/* Fixed-cell Brume forms. Text buffers belong to the caller. Indices are
 * Latin-1 byte offsets, including the first visible cell of a long path. */
#ifndef RIVAGE_FORMS_H
#define RIVAGE_FORMS_H
typedef struct {int anchor,cursor,offset;} UiEdit;
enum { UI_FULL=-1, UI_IGNORED, UI_MOVED, UI_EDITED };

static inline void ui_place(UiEdit *e,int at,int n,int extend){
    e->cursor=at<0?0:at>n?n:at;
    if(!extend)e->anchor=e->cursor;
}
static inline void ui_point(UiEdit *e,int x,int n){
    ui_place(e,e->offset+(x+4)/8,n,0);
}
static inline int ui_first(const UiEdit *e){
    return e->anchor<e->cursor?e->anchor:e->cursor;
}
static inline int ui_last(const UiEdit *e){
    return e->anchor>e->cursor?e->anchor:e->cursor;
}
static inline void ui_move(UiEdit *e,int n,int right,int extend){
    int at=e->cursor+(right?1:-1);
    if(!extend&&e->cursor!=e->anchor)at=right?ui_last(e):ui_first(e);
    ui_place(e,at,n,extend);
}
/* Limit excludes the terminator. Check capacity before changing either
 * selection endpoint or the buffer, even for replacement at the limit. */
static inline int ui_edit(UiEdit *e,char *text,int n,int limit,int key){
    if(key==1){e->anchor=0;e->cursor=n;return UI_MOVED;}
    int first=ui_first(e),last=ui_last(e);
    int insert=key!=8&&key!=127;
    if(insert){
        if(key<32||(key>126&&key<160)||key>255)return UI_IGNORED;
        if(n-(last-first)>=limit)return UI_FULL;
    }else if(first==last){
        if(key==8){if(!first)return UI_IGNORED;first--;}
        else{if(last==n)return UI_IGNORED;last++;}
    }
    if(first==last){
        for(int i=n;i>=first;i--)text[i+1]=text[i];
    }else{
        for(int i=last;i<=n;i++)text[first+insert+i-last]=text[i];
    }
    if(insert)text[first]=key;
    e->anchor=e->cursor=first+insert;
    return UI_EDITED;
}
/* A null edit state displays the end of an inactive path. */
static inline void ui_field(Gui *g,Rect r,const char *text,int n,UiEdit *e){
    int x=r.x+UI_TEXT_PAD,y=r.y+(r.h-8)/2,cells=(r.w-2*UI_TEXT_PAD)/8;
    int start=n>cells?n-cells:0;
    brume_entry(g,r,0);
    if(e){
        if(e->offset>start)e->offset=start;
        if(e->offset>e->cursor)e->offset=e->cursor;
        /* Reserve one visible cell for the block, including at end of line. */
        int last=cells-(e->anchor==e->cursor);
        if(e->cursor>e->offset+last)e->offset=e->cursor-last;
        start=e->offset;
        brume_focus(g,r,1);
    }
    gui_text(g,x,y,text+start,1,cells);
    if(!e)return;
    if(e->anchor==e->cursor){
        int at=x+8*(e->cursor-start);
        gui_box(g,at,y,8,8,4);
        if(e->cursor<n)gui_text(g,at,y,text+e->cursor,2,1);
    }else{
        int a=ui_first(e),b=ui_last(e);
        if(a<start)a=start;
        if(b>start+cells)b=start+cells;
        x+=8*(a-start);
        gui_box(g,x,y-1,8*(b-a),10,MIST_FOCUS);
        gui_text(g,x,y,text+a,2,b-a);
    }
}

/* Preserve the grab point inside a thumb. Clicking the track centres it. */
typedef struct {int offset,y,top;} UiGrab;
static inline UiGrab ui_grab(int height,int count,int rows,int top,int y){
    int off=y-gui_scroll_y(height,count,rows,top),h=gui_thumb(height,count,rows);
    if(off<0||off>=h)return (UiGrab){h/2,y,-1};
    return (UiGrab){off,y,top};
}
static inline int ui_drag(const UiGrab *grab,int height,int count,int rows,int y){
    /* Several entries can map to the same scanline. A stationary click
     * or a drag back to the starting point must restore the exact row. */
    if(grab->top>=0&&y==grab->y)return grab->top;
    return gui_scroll_top(height,count,rows,y-grab->offset);
}
/* The arrow opens a list. A click on the label retains one-click cycling.
 * The caller restores covered controls after dismissal. Rows start at one. */
typedef struct {int row;WidgetPress press;} UiList;
enum { UI_ARROW=16, UI_ROW=12 };
static inline void ui_cycle(Gui *g,Rect r,const char *label,int down){
    push_face(g,r,0,down,1);
    int n=gui_length(label,(r.w-UI_ARROW-4)/8);
    gui_text(g,r.x+UI_ARROW+(r.w-UI_ARROW-8*n)/2,r.y+2,label,1,n);
    gui_box(g,r.x+UI_ARROW-1,r.y+1,1,r.h-2,1);
    if(SCALE==2){
        for(int i=0;i<5;i++)gui_pixels(g,r.x+3+i,2*r.y+10+i,9-2*i,1,1);
    }else{
        for(int i=0;i<4;i++)gui_box(g,r.x+3+i,r.y+4+i,9-2*i,1,1);
    }
}
static inline Rect ui_menu_box(Rect r,int count){
    r.h=count*UI_ROW+2;
    r.y-=r.h;
    return r;
}
static inline void ui_list_paint(Gui *g,Rect r,UiList *list,const char *const *labels,int count,int selected){
    Rect b=ui_menu_box(r,count);
    outline(g,b,1);
    for(int i=1;i<=count;i++){
        int y=b.y+1+UI_ROW*(i-1),active=i==list->row,down=list->press.hot==i;
        int n=gui_length(labels[i-1],(b.w-UI_ARROW-4)/8);
        int ink=active&&!down?2:MIST_INK;
        gui_box(g,b.x+2,y,b.w-4,UI_ROW,down?gui_accent(g):active?MIST_FOCUS:MIST_CARD);
        if(active)gui_box(g,b.x+2,y,3,UI_ROW,gui_accent(g));
        /* Keep the committed check in the arrow gutter as the highlight moves. */
        if(i==selected){
            gui_box(g,b.x+6,y+5,3,1,ink);
            gui_box(g,b.x+8,y+6,3,1,ink);
            for(int j=0;j<4;j++)gui_box(g,b.x+10+2*j,y+7-j,2,1,ink);
        }
        gui_text(g,b.x+UI_ARROW+(b.w-UI_ARROW-8*n)/2,y+2,labels[i-1],ink,n);
    }
}
/* Zero keeps the list open, -1 cancels, positive values commit the row.
 * Pressing outside consumes the click so the control below cannot fire. */
static inline int ui_list_event(UiList *list,Rect r,int count,int type,int key,int qual,int x,int y){
    if(type==IDCMP_INACTIVEWINDOW||(type==IDCMP_MOUSEBUTTONS&&key==MENUDOWN))return -1;
    if(type==IDCMP_VANILLAKEY||type==IDCMP_RAWKEY){
        if(list->press.held)return -1;
        if(type==IDCMP_VANILLAKEY&&key==27)return -1;
        if(type==IDCMP_VANILLAKEY&&(key==13||key==32)&&!(qual&IEQUALIFIER_REPEAT))return list->row;
        int direction=0;
        if(type==IDCMP_RAWKEY&&key==0x4c)direction=-1;
        if(type==IDCMP_RAWKEY&&key==0x4d)direction=1;
        if((type==IDCMP_VANILLAKEY&&key==9)||(type==IDCMP_RAWKEY&&key==0x42))
            direction=qual&(IEQUALIFIER_LSHIFT|IEQUALIFIER_RSHIFT)?-1:1;
        list->row+=direction;
        if(list->row<1)list->row=count;
        if(list->row>count)list->row=1;
    }else if(type==IDCMP_MOUSEBUTTONS||type==IDCMP_MOUSEMOVE){
        Rect b=ui_menu_box(r,count);
        int row=inside((Rect){b.x+2,b.y+1,b.w-4,b.h-2},x,y)?1+(y-b.y-1)/UI_ROW:0;
        if(type==IDCMP_MOUSEBUTTONS&&key==SELECTDOWN){
            if(!row)return -1;
            widget_begin(&list->press,row);
        }else if(list->press.held){
            if(widget_route(&list->press,row,type,key))return row;
            if(!list->press.held)return -1;
        }
        if(row)list->row=row;
    }
    return 0;
}
#endif
