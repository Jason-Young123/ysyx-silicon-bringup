#include "ui_scene.h"
#include <string.h>

#pragma GCC optimize ("O2")

#define TILE 16u
#define MAX_CMDS 112u
enum { C_RECT,C_ROUND,C_TEXT,C_MASK,C_OUTLINE };
typedef struct {
    uint8_t x,y,w,h,type,style,space;
    uint16_t fg,bg;
    const uint32_t *mask;
    char text[32];
} command_t;
typedef struct { uint32_t n; uint16_t bg; command_t c[MAX_CMDS]; } scene_t;
static scene_t scenes[2];
static scene_t *current=&scenes[0],*previous=&scenes[1];
static bool valid,ok;
// Physical row = logical column reversed. Up to eight packed words per row;
// crop dirty tile runs to their exact bounds (even height for RGB565 pairs).
static uint32_t pixels[128u*TILE/2u];
static uint32_t sx,ex,sy,ey,row_words,vertical_mask;

void uis_invalidate(void) {valid=false;}
bool uis_begin(uint16_t bg) {current->n=0;current->bg=bg;ok=true;return true;}
static command_t *add(uint32_t t,uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint16_t fg) {
    if(!ok||current->n==MAX_CMDS||!w||!h||x+w>128u||y+h>128u) {ok=false;return 0;}
    command_t *c=&current->c[current->n++];memset(c,0,sizeof(*c));
    c->type=t;c->x=x;c->y=y;c->w=w;c->h=h;c->fg=fg;return c;
}
bool uis_rect(uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint16_t color) {return !w||!h||add(C_RECT,x,y,w,h,color)!=0;}
bool uis_outline(uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint16_t color,uint8_t *handle) {
    if(w<3u||h<3u||!handle){ok=false;return false;}
    if(!add(C_OUTLINE,x,y,w,h,color))return false;
    *handle=(uint8_t)(current->n-1u);return true;
}
bool uis_recolor_outline(uint8_t handle,uint16_t color) {
    if(!valid||handle>=previous->n)return false;
    command_t *c=&previous->c[handle];
    if(c->type!=C_OUTLINE)return false;
    if(c->fg==color)return true;
    uint32_t x=c->x,y=c->y,w=c->w,h=c->h;
    if(!ui_fill(x,y,w,1u,color)||!ui_fill(x,y+h-1u,w,1u,color)||
       !ui_fill(x,y+1u,1u,h-2u,color)||!ui_fill(x+w-1u,y+1u,1u,h-2u,color)) {
        valid=false;return false;
    }
    c->fg=color;return true;
}
bool uis_round(uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint16_t bg,uint16_t edge) {
    if(w<6u||h<6u) return uis_rect(x,y,w,h,bg);
    command_t *c=add(C_ROUND,x,y,w,h,bg);if(!c)return false;c->bg=edge;return true;
}
bool uis_mask(uint32_t x,uint32_t y,uint32_t w,uint32_t h,const uint32_t *mask,uint16_t fg) {
    if(!mask||h>32u) {ok=false;return false;}
    command_t *c=add(C_MASK,x,y,w,h,fg);if(!c)return false;c->mask=mask;return true;
}
static uint32_t advance(char c,uint32_t style,uint32_t space) {
    if(style==UIS_COMPACT) {uint32_t w;(void)ui_caption_glyph(c,&w);return w+1u;}
    if(style==UIS_HINT&&c==' ')return space;
    return style==UIS_LARGE?12u:6u;
}
static bool glyphs(uint32_t x,uint32_t y,uint32_t w,const char *s,uint32_t style,uint32_t align,uint16_t fg,bool ellipsis,bool full_advance) {
    uint32_t n=0,used=0,space=style==UIS_HINT?ui_hint_space(s,w):6u;
    const uint32_t margin=full_advance?0u:1u;
    while(s[n]&&n<sizeof(((command_t*)0)->text)-1u) {
        uint32_t step=advance(s[n],style,space);
        if(used+step-margin>w) break;
        used+=step;++n;
    }
    if(!n)return true;
    used-=margin;
    if(align==UIS_CENTER)x+=(w-used)>>1;
    else if(align==UIS_RIGHT)x+=w-used;
    command_t *c=add(C_TEXT,x,y,used,style==UIS_LARGE?14u:7u,fg);
    if(!c)return false;
    c->style=style;c->space=space;
    memcpy(c->text,s,n);if(ellipsis&&s[n])c->text[n-1u]='>';
    return true;
}
bool uis_glyphs(uint32_t x,uint32_t y,uint32_t w,const char *s,uint32_t style,uint32_t align,uint16_t fg,bool ellipsis) {
    return glyphs(x,y,w,s,style,align,fg,ellipsis,false);
}
bool uis_text(uint32_t x,uint32_t y,uint32_t w,const char *s,uint16_t fg,uint16_t bg,bool center) {
    return uis_rect(x,y,w,10u,bg)&&glyphs(x,y+1u,w,s,UIS_NORMAL,center?UIS_CENTER:UIS_LEFT,fg,false,true);
}
bool uis_hint(uint32_t y,const char *s,uint16_t fg,uint16_t bg) {
    return uis_rect(4u,y,120u,10u,bg)&&glyphs(4u,y+1u,120u,s,UIS_HINT,UIS_CENTER,fg,false,true);
}
bool uis_center(uint32_t y,const char *s,uint16_t fg,uint16_t bg) {return uis_text(4u,y,120u,s,fg,bg,true);}
bool uis_number(uint32_t x,uint32_t y,uint32_t digits,uint32_t value,uint16_t fg,uint16_t bg) {
    static const uint32_t powers[]={1,10,100,1000,10000,100000,1000000,10000000};
    if(!digits||digits>7u)return false;
    if(value>=powers[digits])value=powers[digits]-1u;
    char s[8];for(uint32_t i=0;i<digits;++i){uint32_t base=powers[digits-i-1u];char d='0';while(value>=base){value-=base;++d;}s[i]=d;}s[digits]=0;
    return uis_text(x,y,digits*6u,s,fg,bg,false);
}
bool uis_message_card(const char *title,const char *detail,const char *hint,uint16_t accent) {
    return uis_rect(4,42,120,44,UI_PANEL)&&uis_rect(4,42,120,2,accent)&&uis_rect(4,85,120,1,UI_LINE)&&
           uis_text(10,47,108,title,accent,UI_PANEL,true)&&uis_text(10,59,108,detail,UI_TEXT,UI_PANEL,true)&&uis_text(10,71,108,hint,UI_MUTED,UI_PANEL,true);
}
static inline uint32_t max(uint32_t a,uint32_t b){return a>b?a:b;}
static inline uint32_t min(uint32_t a,uint32_t b){return a<b?a:b;}
static inline uint32_t tile_mask(uint32_t x,uint32_t w) {return ((2u<<((x+w-1u)>>4))-1u)&~((1u<<(x>>4))-1u);}
typedef struct {uint8_t bits,x0,x1,y0,y1;} dirty_t;
static void mark(dirty_t dirty[8],const command_t *c) {
    uint32_t m=tile_mask(c->x,c->w),a=c->y>>4,b=(c->y+c->h-1u)>>4;
    for(;a<=b;++a) {
        dirty_t *d=&dirty[a];uint32_t lo=max(c->y,a<<4),hi=min(c->y+c->h,(a+1u)<<4);
        if(!d->bits){d->x0=c->x;d->x1=c->x+c->w;d->y0=lo;d->y1=hi;}
        else {d->x0=min(d->x0,c->x);d->x1=max(d->x1,c->x+c->w);d->y0=min(d->y0,lo);d->y1=max(d->y1,hi);}
        d->bits|=(uint8_t)m;
    }
}
static inline bool overlaps(const command_t *c) {return c->x+c->w>sx&&c->x<ex&&c->y+c->h>sy&&c->y<ey;}
// At most eight words per physical row; shift/add rather than RV32E soft MUL.
static inline uint32_t row_offset(uint32_t n) {
    uint32_t w=row_words;
    if(w==8u)return n<<3;
    return ((w&1u)?n:0u)+((w&2u)?n<<1:0u)+((w&4u)?n<<2:0u);
}
static void fill(uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint16_t color) {
    uint32_t left=max(x,sx),right=min(x+w,ex),lo=max(y,sy),hi=min(y+h,ey);
    if(left>=right||lo>=hi)return;
    lo-=sy;hi-=sy;
    uint32_t pair=LCD_PACK(color,color);
    uint32_t *p=pixels+row_offset(ex-right);
    for(uint32_t px=right;px>left;--px,p+=row_words) {
        uint32_t i=lo;
        if(i&1u){p[i>>1]=(p[i>>1]&0xffff0000u)|color;++i;}
        for(;i+1u<hi;i+=2u)p[i>>1]=pair;
        if(i<hi)p[i>>1]=(p[i>>1]&0xffffu)|((uint32_t)color<<16);
    }
}
static inline void column(uint32_t x,uint32_t y,uint32_t bits,uint16_t c) {
    if(x<sx||x>=ex||!bits)return;
    int32_t shift=(int32_t)y-(int32_t)sy;
    if(shift>=(int32_t)(ey-sy)||shift<=-32)return;
    bits=(shift<0?bits>>(uint32_t)-shift:bits<<(uint32_t)shift)&vertical_mask;
    uint32_t *p=pixels+row_offset(ex-1u-x),pair=LCD_PACK(c,c);
    while(bits) {
        uint32_t b=bits&3u;
        if(b==3u)*p=pair;
        else if(b==1u)*p=(*p&0xffffu)|((uint32_t)c<<16);
        else if(b==2u)*p=(*p&0xffff0000u)|c;
        ++p;bits>>=2;
    }
}
static inline uint32_t double_bits(uint32_t b) {
    b=(b|(b<<4))&0x0f0fu;b=(b|(b<<2))&0x3333u;b=(b|(b<<1))&0x5555u;return b|(b<<1);
}
static void text(const command_t *c) {
    uint32_t x=c->x,scale=c->style==UIS_LARGE?2u:1u;
    for(uint32_t i=0;c->text[i]&&x<ex;++i) {
        char ch=c->text[i];uint32_t step=advance(ch,c->style,c->space);
        if(ch!=' '&&x+step>sx) {
            uint32_t cols=5u,packed=0;
            if(c->style==UIS_COMPACT)packed=ui_caption_glyph(ch,&cols);
            for(uint32_t col=0;col<cols;++col) {
                uint32_t b=c->style==UIS_COMPACT?(uint8_t)(packed>>(col<<3)):ui_glyph_col(ch,col);
                if(scale==2u){b=double_bits(b);column(x+(col<<1),c->y,b,c->fg);column(x+(col<<1)+1u,c->y,b,c->fg);}
                else column(x+col,c->y,b,c->fg);
            }
        }
        x+=step;
    }
}
static void rounded(const command_t *c) {
    uint32_t x=c->x,y=c->y,w=c->w,h=c->h;uint16_t edge=c->bg,bg=c->fg;
    // Radius two: straight spans and short corner runs, no per-pixel MUL/RMW.
    fill(x+2u,y,w-4u,h,edge);fill(x,y+2u,2u,h-4u,edge);fill(x+w-2u,y+2u,2u,h-4u,edge);
    fill(x+1u,y+1u,w-2u,h-2u,edge);
    fill(x+2u,y+1u,w-4u,h-2u,bg);fill(x+1u,y+2u,w-2u,h-4u,bg);
    // Keep dx=dy=1 and axis corners as stroke (matches previous card shape).
}
static void render(const command_t *c) {
    if(!overlaps(c))return;
    if(c->type==C_RECT)fill(c->x,c->y,c->w,c->h,c->fg);
    else if(c->type==C_ROUND)rounded(c);
    else if(c->type==C_TEXT)text(c);
    else if(c->type==C_OUTLINE) {
        uint32_t x=c->x,y=c->y,w=c->w,h=c->h;
        fill(x,y,w,1u,c->fg);fill(x,y+h-1u,w,1u,c->fg);
        fill(x,y+1u,1u,h-2u,c->fg);fill(x+w-1u,y+1u,1u,h-2u,c->fg);
    }
    else for(uint32_t x=max(c->x,sx);x<min(c->x+c->w,ex);++x)column(x,c->y,c->mask[x-c->x],c->fg);
}
bool uis_present(void) {
    if(!ok){valid=false;return false;}
    dirty_t dirty[8]={{0}};
    if(!valid||previous->bg!=current->bg)for(uint32_t i=0;i<8u;++i)dirty[i]=(dirty_t){255u,0u,128u,(uint8_t)(i<<4),(uint8_t)((i+1u)<<4)};
    else {
        uint32_t n=max(current->n,previous->n);
        for(uint32_t i=0;i<n;++i) {
            if(i<current->n&&i<previous->n&&!memcmp(&current->c[i],&previous->c[i],sizeof(command_t)))continue;
            if(i<current->n)mark(dirty,&current->c[i]);
            if(i<previous->n)mark(dirty,&previous->c[i]);
        }
    }
    for(uint32_t row=0;row<8u;++row) {
        uint32_t flags=dirty[row].bits;if(!flags)continue;
        sy=dirty[row].y0&~1u;ey=(dirty[row].y1+1u)&~1u;row_words=(ey-sy)>>1;vertical_mask=(1u<<(ey-sy))-1u;
        for(uint32_t col=0;flags&&col<8u;) {
            if(!(flags&(1u<<col))){++col;continue;}
            sx=max(col<<4,dirty[row].x0);
            do{flags&=~(1u<<col);++col;}while(col<8u&&(flags&(1u<<col)));
            ex=min(col<<4,dirty[row].x1);
            // Start from the last opaque command covering this strip, if any.
            // A blank/uniform region bypasses the scratch buffer entirely.
            uint32_t first=0;uint16_t bg=current->bg;bool any=false;
            for(uint32_t j=0;j<current->n;++j) {
                const command_t *c=&current->c[j];
                if(!overlaps(c))continue;
                if(c->type==C_RECT&&c->x<=sx&&c->x+c->w>=ex&&c->y<=sy&&c->y+c->h>=ey){first=j+1u;bg=c->fg;any=false;}
                else any=true;
            }
            bool success;
            if(!any)success=lcd_fill_rect(sy,128u-ex,ey-sy,ex-sx,bg);
            else {
                uint32_t pair=LCD_PACK(bg,bg);
                uint32_t count=row_offset(ex-sx);for(uint32_t j=0;j<count;++j)pixels[j]=pair;
                for(uint32_t j=first;j<current->n;++j)render(&current->c[j]);
                success=lcd_draw_rect(sy,128u-ex,ey-sy,ex-sx,pixels);
            }
            if(!success){valid=false;return false;}
        }
    }
    scene_t *tmp=previous;previous=current;current=tmp;valid=true;return true;
}
