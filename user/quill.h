// Quill shares the editor's selection, history and atomic Markdown storage.
static int preview_top=0,preview_limit=0;

static void toggle_preview(){
    preview=!preview;
    preview_top=0;
    paint_valid=false;
    dirty=true;
    text_cursor.reset(frame);
}
static void scroll_preview(int delta){
    preview_top+=delta;
    if(preview_top<0)preview_top=0;
    if(preview_top>preview_limit)preview_top=preview_limit;
    dirty=true;
}
#include "office_toolbar.h"
static constexpr OfficeCommand writing[]={
    {NativeIcon::NewFile,"New","New document (Ctrl+N)",'n'},
    {NativeIcon::Open,"Open","Open (Ctrl+O)",'o'},
    {NativeIcon::Save,"Save","Save (Ctrl+S)",'s'},
    {NativeIcon::SaveAs,"Save as","Save As (Ctrl+Shift+S)",'S'},
    {NativeIcon::Undo,"Undo","Undo (Ctrl+Z)",'z',true},
    {NativeIcon::Redo,"Redo","Redo (Ctrl+Y)",'y'},
    {NativeIcon::Heading,"Title","Title",0,true},
    {NativeIcon::Heading,"Heading","Heading",1},
    {NativeIcon::Bold,"Bold","Bold (Ctrl+B)",2},
    {NativeIcon::Italic,"Italic","Italic (Ctrl+I)",5},
    {NativeIcon::Underline,"Underline","Underline (Ctrl+U)",6},
    {NativeIcon::List,"List","List",3},
    {NativeIcon::Quote,"Quote","Quote",4},
    {NativeIcon::Find,"Find","Find (Ctrl+F)",'f',true},
    {NativeIcon::ShowHidden,"Preview","Preview (Ctrl+P)",'p'},
};
static OfficeBar quill_bar{writing,sizeof(writing)/sizeof(*writing)};
static bool selecting=false;
static fmt::Style rich_style(){
    ensure_layout();
    unsigned pos=low()==high()?caret:page::skip_open(low());
    auto st=rich::pool->runs[rich::at(pos)].style;
    if(!st.size&&(page::style[pos]&(page::Title|page::Heading)))st.size=page::style[pos]&page::Title?40:32;
    st.flags=(st.flags&8)|(page::style[pos]&7);
    return st;
}
static void format_text(int action);
static void apply_rich(fmt::Choice c){
    if(c.field>=fmt::Weight&&c.field<=fmt::Under){
        format_text(c.field==fmt::Weight?2:c.field==fmt::Slant?5:6);return;
    }
    unsigned first=low(),last=high();
    if(c.field==fmt::Align){
        first=line_start(first);
        last=line_end(last>first?last-1:last)+1;
    }
    static int remap[4096];
    for(unsigned i=0;i<4096;++i)remap[i]=-1;
    for(unsigned i=first;i<last||i==first;++i){
        unsigned id=first==last?rich::at(i):rich::ids[i];
        if(remap[id]<0){
            auto run=rich::pool->runs[id];
            run.style.set(c.field,c.value);run.changed|=1<<c.field;
            remap[id]=rich::pool->add(run);
            if(remap[id]<0){note("Too many distinct styles.");return;}
        }
        if(first==last){
            rich::pen=remap[id];rich::pending=i;note("Formatting set for typing.");return;
        }
        rich::temp[i]=remap[id];
    }
    if(!snapshot())return;
    rich::pending=CAP+1;
    memcpy(rich::ids+first,rich::temp+first,2*(last-first));
    invalidate_layout();finish_edit();note("Formatted. Save as DOCX to keep styles.");
}
static void draw_page(){
    int w=surface.w,h=surface.h,left=page::side(),width=w-2*left;
    int start=edit_left(),right=w-start;
    surface.rect(0,0,w,h,0xffe9e6f0);
    paper::header(surface,path,modified,false,menu);
    ensure_layout();
    unsigned style=page::style[caret==anchor?caret:page::skip_open(low())],active=0;
    if(style&page::Title)active|=1<<6;
    if(style&page::Heading)active|=1<<7;
    if(style&page::Bold)active|=1<<8;
    if(style&page::Italic)active|=1<<9;
    if(style&page::Underline)active|=1<<10;
    if(style&page::Quote)active|=1<<12;
    quill_bar.layout(surface,w,true,-1,-1,active);
    // The ruler uses the same text bounds as wrapping and pointer placement.
    int origin=paper::bottom(surface.w);
    surface.rect(0,(origin+1),w,1,paper::line);
    surface.rect(left,(origin+4),width,17,0xffd8d4e2);
    surface.rect(start,(origin+4),right-start,17,paper::white);
    for(int x=start;x<right;x+=12){
        int unit=(x-start)/12;
        if(unit&&unit%6==0){
            char n[16];native_number(unit/6,n);
            surface.centered_text(x-9,(origin+4),18,17,n,paper::muted,12);
        }else surface.rect(x,(origin+18)-(unit%3?3:6),1,unit%3?3:6,0xff9790a8);
    }
    for(int i=0;i<5;++i){
        surface.rect(start-4+i,(origin+14)+i,9-2*i,1,paper::violet);
        surface.rect(right-4+i,(origin+14)+i,9-2*i,1,paper::violet);
    }
    surface.rect(left-2,(origin+32),width+4,h-(origin+32),0xffd9d4e4);
    surface.rect(left-1,(origin+30),width+2,h-(origin+30),0xffc6bfd6);
    surface.rect(left,(origin+31),width,h-(origin+31),paper::white);
    int current=caret_row();
    for(int row=top_line;row<top_line+rows()&&(unsigned)row<layout_count;++row){
        TextRow line=row_at(row);
        int y=edit_top()+(row-top_line)*LINE_HEIGHT;
        if(show_line_numbers&&(!line.start||text[line.start-1]=='\n')){
            char number[24];native_number(line.number,number);
            surface.text(start-12-ui_text_width(ui_font_for_pixels(12),number),y+7,number,0xff7e8999,start-8,12);
        }
        if(page::style[line.start]&page::Quote)surface.rect(start-8,y+2,3,LINE_HEIGHT-4,paper::lilac);
        int a=row_x(line,low()<line.start?line.start:low()>line.end?line.end:low());
        int b=row_x(line,high()<line.start?line.start:high()>line.end?line.end:high());
        if(low()<=line.end&&high()>line.end&&line.next>line.end)b+=4;
        if(b>a)surface.rect(start+a,y,b-a,LINE_HEIGHT,paper::selection);
        int x=0,indent=row_indent(line);
        for(unsigned i=line.start;i<line.end;++i){
            int dx=advance(i,x);
            page::glyph(i,start+indent+x,y,dx,right+3);x+=dx;
        }
        if(row==current&&modal==NORMAL&&menu<0){
            auto current=rich_style();
            int height=fmt::face(current.family,current.size?fmt::pixels(current.size):page::size(caret))->height;
            text_cursor.draw(surface,start+row_x(line,caret),y+(LINE_HEIGHT-height)/2,height,paper::ink);
        }
    }
    int bottom=h-(show_status?28:0);
    if(layout_count>(unsigned)rows()){
        int track=bottom-origin-36,thumb=track*rows()/layout_count;
        if(thumb<20)thumb=20;
        surface.rounded(w-10,origin+30+(track-thumb)*top_line/(layout_count-1),6,thumb,3,0xffb3becc);
    }
    if(show_status){
        surface.rect(0,bottom,w,28,paper::base);surface.rect(0,bottom,w,1,paper::edge);
        char count[32];native_number(page::words,count);
        native_copy(count+native_length(count),12,page::words==1?" word":" words");
        surface.text(16,bottom+6,count,paper::text,106,12);
        surface.rect(108,bottom+7,1,14,paper::edge);
        surface.text(122,bottom+6,quill_bar.hint(page::source?"Markup view":message),paper::quiet,w-154,12);
        native_draw_icon(surface,NativeIcon::Minus,w-139,bottom+4,20,paper::lilac);
        surface.centered_text(w-105,bottom,60,28,page::zoom==1?"100%":page::zoom==0?"88%":"113%",paper::text,12);
        native_draw_icon(surface,NativeIcon::Plus,w-32,bottom+4,20,paper::lilac);
    }
    fmt::picker.draw(surface,rich_style(),false);
    render_menu();
    fmt::focus_ring(surface,quill_bar);
    if(fmt::open)fmt::panel(surface,false,rich_style());
}
// Rewrite just the requested marker on affected lines. Keep all unrelated
// markers and rich run IDs, including on partially selected styled text.
static void format_selection(unsigned a,unsigned b,char marker){
    int bit=page::marker(marker);
    bool all=true,any=false;
    for(unsigned i=a;i<b;++i)if(!(page::style[i]&page::Hidden)&&text[i]!='\n'){
        any=true;
        if(!(page::style[i]&bit))all=false;
    }
    if(!any)return;
    unsigned first=line_start(a),last=line_end(b-1),out=0,start=CAP+1,end=0;
    bool on=false;
    auto put=[&](char c,uint16_t id){
        if(out<CAP){clip[out]=c;rich::temp[out]=id;}
        ++out;
    };
    for(unsigned i=first;i<=last;++i){
        unsigned st=page::style[i];
        if(i<last&&(st&page::Hidden)){
            if((st&bit)&&text[i]==marker){++i;continue;}
            put(text[i],rich::ids[i]);continue;
        }
        bool selected=i>=a&&i<b&&text[i]!='\n';
        bool wanted=i<last&&text[i]!='\n'&&(selected?!all:bool(st&bit));
        if(wanted!=on){
            auto id=rich::ids[wanted?i:i-1];
            put(marker,id);put(marker,id);on=wanted;
        }
        if(i==last)break;
        if(selected&&start>CAP)start=out;
        put(text[i],rich::ids[i]);
        if(selected)end=out;
    }
    if(length-(last-first)+out>CAP){note("Document limit is 64 KiB.");return;}
    auto old=revision;
    replace_range(first,last,clip,out);
    if(revision==old)return;
    memcpy(rich::ids+first,rich::temp,2*out);
    anchor=first+start;caret=first+end;
    invalidate_layout();reveal();
}
static void format_text(int action){
    static const char* marker[]={"# ","## ","**","- ","> ","__","++"};
    ensure_layout();
    unsigned a=low(),b=high(),n=native_length(marker[action]);
    text_cursor.reset(frame);
    if(action==2||action==5||action==6){
        if(!page::source&&a!=b){format_selection(a,b,marker[action][0]);return;}
        if(!page::source&&a==b&&a+2<=length&&(page::style[a]&page::Closing)&&same_bytes(text+a,marker[action],2)){
            caret=anchor=a+2;reveal();return;
        }
        if(a>=2&&b+2<=length&&same_bytes(text+a-2,marker[action],2)&&same_bytes(text+b,marker[action],2)){
            memcpy(clip,text+a,b-a);
            memcpy(rich::temp,rich::ids+a,2*(b-a));
            auto old=revision;
            replace_range(a-2,b+2,clip,b-a);
            if(old!=revision){memcpy(rich::ids+a-2,rich::temp,2*(b-a));invalidate_layout();reveal();}
            return;
        }
        if(length+4>CAP){note("Document limit is 64 KiB.");return;}
        memcpy(clip,marker[action],2);
        memcpy(clip+2,text+a,b-a);
        memcpy(clip+2+b-a,marker[action],2);
        uint64_t old=revision;
        memcpy(rich::temp,rich::ids+a,2*(b-a));
        replace_range(a,b,clip,b-a+4);
        if(old!=revision){memcpy(rich::ids+a+2,rich::temp,2*(b-a));invalidate_layout();}
        if(old!=revision){anchor=a+2;caret=b+2;reveal();}
        return;
    }
    a=line_start(a);
    unsigned end=a;
    for(int i=0;i<5;++i){
        unsigned size=native_length(marker[i]);
        if(i!=2&&a+size<=length&&same_bytes(text+a,marker[i],size)){
            end+=size;
            if(action==i)n=0;
            break;
        }
    }
    unsigned pos=caret;
    uint64_t old=revision;
    replace_range(a,end,marker[action],n);
    if(old!=revision){anchor=caret=a+n+(pos>end?pos-end:0);reveal();}
}

// Preview shares the editor's wrapping and run rendering.
static void render_preview(){
    bool markup=page::source;
    if(markup){page::source=false;invalidate_layout();}
    ensure_layout();
    int visible=(surface.h-68)/LINE_HEIGHT;
    preview_limit=(int)layout_count-visible;
    if(preview_limit<0)preview_limit=0;
    if(preview_top>preview_limit)preview_top=preview_limit;
    int side=page::side(),start=edit_left(),right=surface.w-start;
    surface.rect(0,0,surface.w,surface.h,0xffe9e6f0);
    surface.rect(side,44,surface.w-side*2,surface.h-44,paper::white);
    for(int i=0;i<=visible&&preview_top+i<(int)layout_count;++i){
        auto line=row_at(preview_top+i);
        int x=0,y=68+i*LINE_HEIGHT,indent=row_indent(line);
        if(page::style[line.start]&page::Quote)surface.rect(start-8,y+2,3,LINE_HEIGHT-4,paper::lilac);
        for(unsigned j=line.start;j<line.end;++j){
            int dx=advance(j,x);
            page::glyph(j,start+indent+x,y,dx,right+3,true);x+=dx;
        }
    }
    surface.rect(0,0,surface.w,44,paper::white);
    button(12,6,110,"Back to edit");
    char count[32];native_number(page::words,count);
    native_copy(count+native_length(count),12,page::words==1?" word":" words");
    surface.text(144,13,count,paper::violet);
    if(markup){page::source=true;invalidate_layout();}
    native_call(201,window_id);dirty=false;
}
