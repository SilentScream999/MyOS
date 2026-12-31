#pragma once

namespace grid {
struct Item {const char* name;const char* shortcut;unsigned command;};
enum Action { Add=256, Previous, Next, Gridlines, ResetWidth, Clear, FormatCells };
static constexpr Item file[]={{"New workbook","Ctrl+N",'n'},{"Open...","Ctrl+O",'o'},{"Save","Ctrl+S",'s'},{"Save as...","Ctrl+Shift+S",'S'}};
static constexpr Item edit[]={{"Undo","Ctrl+Z",'z'},{"Redo","Ctrl+Y",'y'},{"Cut","Ctrl+X",'x'},{"Copy","Ctrl+C",'c'},{"Paste","Ctrl+V",'v'},{"Clear cells","Del",Clear}};
static constexpr Item view[]={{"Gridlines","",Gridlines},{"Narrower columns","",1},{"Wider columns","",2},{"Reset width","",ResetWidth},{"Format cells...","",FormatCells}};
static constexpr Item tabs[]={{"New sheet","",Add},{"Previous sheet","",Previous},{"Next sheet","",Next},{"Sum","",0}};
static constexpr const Item* menus[]={file,edit,view,tabs};
static constexpr int sizes[]={4,6,5,4};
static bool lines=true;
static int menu=-1,hot=-1;
static int menu_left(){return paper::menu_x+menu*paper::menu_w;}
static int item_at(int x,int y){
    if(menu<0||x<menu_left()||x>=menu_left()+232||y<paper::drop_y())return -1;
    int i=(y-paper::drop_y())/30;
    return i<sizes[menu]?i:-1;
}
static bool enabled(unsigned command){
    if(command==Previous)return excel::tab>0;
    if(command==Next)return excel::tab+1<excel::book().size;
    if(command==Add)return excel::book().size<excel::tabs;
    if(command=='z')return editing||history_pos>0;
    if(command=='y')return !editing&&history_pos<history_size;
    return true;
}
static void dropdown(){
    if(menu<0)return;
    int x=menu_left(),y=paper::drop_y();
    paper::popup(canvas,x,y-6,232,12+30*sizes[menu]);
    for(int i=0;i<sizes[menu];++i,y+=30){
        auto item=menus[menu][i];
        if(hot==i)canvas.rounded(x+4,y,224,30,5,0xffe5f3ec);
        canvas.text(x+22,y+7,item.name,enabled(item.command)?ink:0xff929fa9,x+150,14);
        int width=ui_text_width(ui_font_for_pixels(12),item.shortcut);
        canvas.text(x+216-width,y+8,item.shortcut,muted,x+222,12);
        if(item.command==Gridlines&&lines)native_draw_icon(canvas,NativeIcon::Check,x+4,y+7,16,accent);
    }
}
static void formula(){
    char ref[20];address(selected,ref);
    if(range_end>=0&&range_end!=selected){
        auto r=selection();
        address(r.start,ref);unsigned at=native_length(ref);
        ref[at++]=':';address(r.start+(r.height-1)*columns+r.width-1,ref+at);
    }
    int y=paper::bottom(canvas.w);
    canvas.rect(0,y,canvas.w,34,paper::white);
    canvas.rect(0,y,90,34,accent);
    canvas.centered_text(0,y,90,34,ref,paper::white,14);
    canvas.rect(90,y+6,1,22,paper::line);
    canvas.text(105,y+6,"fx",accent,132,16);
    if(editing){
        canvas.rect(135,y+2,canvas.w-145,30,accent);
        canvas.rect(137,y+4,canvas.w-149,26,paper::white);
        input.draw(canvas,143,y+8,canvas.w-18,draft,replace_input,14,ink,paper::white,0,true);
    }else canvas.text(143,y+8,sheet.cells[selected],ink,canvas.w-12,14);
}
static void display_number(double value,int format,char* out){
    bool percent=format==9||format==10;
    bool fraction=format==2||format==10;
    if(percent)value*=100;
    if(value<0){*out++='-';value=-value;}
    uint64_t units=(uint64_t)(value*(fraction?100:1)+0.5);
    uint64_t whole=fraction?units/100:units;
    char digits[24];int n=0;
    do{digits[n++]='0'+whole%10;whole/=10;}while(whole);
    while(n)*out++=digits[--n];
    if(fraction){*out++='.';*out++='0'+units/10%10;*out++='0'+units%10;}
    if(percent)*out++='%';
    *out=0;
}
static void table(){
    const int top=sheet_top();
    const int bottom=canvas.h-34;
    const uint32_t header=0xfff6f8fa,active=0xffccece6,rule=0xffdce2e7;
    const auto r=selection();
    canvas.rect(0,top-rh,canvas.w,rh,header);
    canvas.rect(0,top,left,bottom-top,header);
    canvas.rect(0,top-rh,canvas.w,1,paper::line);
    canvas.rect(0,top-1,canvas.w,1,0xffbcc8d1);
    canvas.rect(left-1,top-rh,1,bottom-top+rh,0xffbcc8d1);
    for(int c=first_col,x=left;x<canvas.w&&c<columns;++c,x+=cw){
        bool in=c>=r.start%columns&&c<r.start%columns+r.width;
        if(in)canvas.rect(x,top-rh+1,cw-1,rh-2,active);
        char col[]={char('A'+c),0};
        canvas.centered_text(x,top-rh,cw,rh,col,in?accent:muted,12);
        canvas.rect(x+cw-1,top-rh,1,lines?bottom-top+rh:rh,rule);
    }
    for(int row=first_row,y=top;y<bottom&&row<rows;++row,y+=rh){
        bool in=row>=r.start/columns&&row<r.start/columns+r.height;
        if(in)canvas.rect(0,y,left-1,rh-1,active);
        char label[32];native_number(row+1,label);
        if(y+rh<=bottom)canvas.centered_text(0,y,left,rh,label,in?accent:muted,12);
        canvas.rect(0,y+rh-1,lines?canvas.w:left,1,rule);
        if(y+rh>bottom)break;
        for(int c=first_col,x=left;x<canvas.w&&c<columns;++c,x+=cw){
            int i=row*columns+c;
            auto st=cell_style(i);
            if(st.fill)canvas.rect(x,y,cw-1,rh-1,st.fill);
            else if(r.contains(i)&&i!=selected)canvas.rect(x,y,cw-1,rh-1,0xffdaf4ee);
            if(st.border){
                canvas.rect(x,y,cw,1,ink);canvas.rect(x,y+rh-1,cw,1,ink);
                canvas.rect(x,y,1,rh,ink);canvas.rect(x+cw-1,y,1,rh,ink);
            }
            const char* value=sheet.cells[i];
            if(!*value)continue;
            bool numeric=excel::numeric(value);
            uint32_t color=st.ink?st.ink:ink;
            if(value[0]=='='){
                if(calc.evaluate(i)){number(calc.values[i],label);value=label;numeric=true;}
                else {value="#ERROR";color=0xffb82323;}
            }
            if(numeric&&(st.number==1||st.number==2||st.number==9||st.number==10)&&calc.evaluate(i)){
                display_number(calc.values[i],st.number,label);value=label;
            }
            auto font=fmt::face(st.family,fmt::pixels(st.size?st.size:22));
            int width=ui_text_width(font,value);
            int start=x+7,ty=y+(rh-font->height)/2;
            if(width<cw-14){
                if(st.align==2)start=x+(cw-width)/2;
                else if(st.align==3||(!st.align&&numeric))start=x+cw-8-width;
            }
            for(int bold=0;bold<=(st.flags&1);++bold){
                if(st.flags&2){
                    for(int dy=0;dy<font->height;++dy)if(ty+dy>=y&&ty+dy<y+rh-1)
                        ui_text_draw(canvas.pixels,canvas.w,canvas.h,canvas.w,font,start+bold+(font->ascent-dy)/5,ty,
                                     value,color,x+1,ty+dy,x+cw-3,ty+dy+1);
                }else ui_text_draw(canvas.pixels,canvas.w,canvas.h,canvas.w,font,start+bold,ty,value,color,
                                   x+1,y,x+cw-4,y+rh-1);
            }
            if(width>x+cw-4-start)width=x+cw-4-start;
            if(st.flags&4)canvas.rect(start,y+clamp(ty-y+font->ascent+1,rh-2),width,1,color);
            if(st.flags&8)canvas.rect(start,ty+font->ascent*2/3,width,1,color);
        }
    }
    int x=left+(r.start%columns-first_col)*cw,y=top+(r.start/columns-first_row)*rh;
    int w=cw*r.width,h=rh*r.height;
    if(x>=left)canvas.rect(x-1,y<top?top:y-1,2,y<top?y+h-top:h,accent);
    if(x+w>left)canvas.rect(x+w-2,y<top?top:y-1,2,y<top?y+h-top:h,accent);
    if(y>=top)canvas.rect(x<left?left:x-1,y-1,x<left?x+w-left:w,2,accent);
    if(y+h>top)canvas.rect(x<left?left:x-1,y+h-2,x<left?x+w-left:w,2,accent);
    if(x+w>left&&y+h>top){
        canvas.rect(x+w-5,y+h-5,8,8,paper::white);
        canvas.rect(x+w-4,y+h-4,6,6,accent);
    }
}
static void footer(){
    int y=canvas.h-34;
    canvas.rect(0,y,canvas.w,34,paper::base);canvas.rect(0,y,canvas.w,1,paper::edge);
    canvas.rect(38,y+1,108,33,accent);
    canvas.rect(38,y+1,108,3,paper::mint);
    const char* name=excel::book().size?excel::book().pages[excel::tab].name:"Sheet1";
    canvas.text(51,y+9,name,paper::white,139,14);
    native_draw_icon(canvas,NativeIcon::Back,12,y+8,18,enabled(Previous)?paper::text:0xff756f86);
    native_draw_icon(canvas,NativeIcon::Forward,153,y+8,18,enabled(Next)?paper::text:0xff756f86);
    native_draw_icon(canvas,NativeIcon::Plus,188,y+7,20,enabled(Add)?paper::mint:paper::muted);
    canvas.text(211,y+9,"New sheet",enabled(Add)?paper::text:paper::muted,282,12);
    canvas.rect(287,y+8,1,18,paper::edge);
    canvas.text(300,y+9,bar.hint(message),paper::quiet,canvas.w-14,12);
}
}
