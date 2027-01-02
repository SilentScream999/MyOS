#include <cassert>
#include <cstring>
#include <cstdio>
#include <vector>
#define NATIVE_HOST_TEST
#ifdef WYZAR_QUILL
#include "../user/notepad.cpp"
#else
#include "../user/ledger.cpp"
#endif
static bool fail;
static FILE* input_file;
static bool use_files;
static uint64_t native_call(uint64_t n,uint64_t a,uint64_t b,uint64_t c,uint64_t,uint64_t){
    if(use_files){
        if(n==4){
            FILE* f=fopen((const char*)a+1,"rb");
            if(!f)return -1;
            fseek(f,0,SEEK_END);
            auto* info=(file_info*)b;info->size=ftell(f);info->type=1;fclose(f);return 0;
        }
        if(n==2){input_file=fopen((const char*)a+1,"rb");return input_file?4:-1;}
        if(n==8)return fseek(input_file,b,SEEK_SET)?-1:b;
        if(n==0)return fread((void*)b,1,c,input_file);
        if(n==3){fclose(input_file);return 0;}
        if(n==138&&!fail){
            FILE* f=fopen((const char*)a+1,"wb");if(!f)return -1;
            bool ok=fwrite((const void*)b,1,c,f)==c;
            fclose(f);return ok?0:-1;
        }
    }
    if(n==138)return fail?-1:0;
    return 0;
}
static void check_toolbar(NativeSurface& s,const OfficeBar& tools,int compact){
    // Explorer and the document header must show the same application artwork.
    s.file_icon(tools.ledger?"test.xlsx":"test.docx",0,0,32);
    s.office_icon(tools.ledger,32,0,32);
    bool visible=false;
    for(int y=0;y<32;++y){
        assert(!memcmp(s.pixels+y*s.w,s.pixels+y*s.w+32,32*sizeof(uint32_t)));
        for(int x=0;x<32;++x)visible|=s.pixels[y*s.w+x]!=0;
    }
    assert(visible);
    assert(ui_text_width(fmt::face(4,16),"iiii")==ui_text_width(fmt::face(4,16),"WWWW"));
    assert(ui_text_width(fmt::face(3,16),"iiii")<ui_text_width(fmt::face(3,16),"WWWW"));
    for(int width:{compact,689,690,s.w,1024}){
        int last=-1;
        for(int x=0;x<width;++x){
            int i=tools.hit(s,width,x,paper::actions_y(width)+20);
            if(i==OfficeBar::toggle)continue;
            if(i<0||i==last)continue;
            while(last+1<tools.count&&!tools.visible(last+1,width))++last;
            assert(i==last+1);
            last=i;
        }
        assert(last==tools.count-1);
    }
}
int main(int argc,char**){
    std::vector<uint32_t> pixels(760*520);
#ifdef WYZAR_QUILL
    surface={pixels.data(),760,520};
    check_toolbar(surface,quill_bar,480);
    auto key=[](unsigned k,unsigned mods=0){handle_event({5,0,0,k,mods,0});};
    key(0x203f);assert(quill_bar.focus==0);key(9);assert(quill_bar.focus==1);
    key(9,2);key(13);assert(fmt::picker.field==fmt::Family);
    key(27);key(0x203f,2);key(13);assert(fmt::open);
    key(9,2);key(13);assert(!fmt::open&&quill_bar.focus<0);
    auto choose=[](int key,int row){
        handle_event({1,fmt::picker.left(surface.w,key)+8,paper::tools_y()+12,1});
        assert(fmt::picker.field==key);render();
        handle_event({1,fmt::picker.left(surface.w,key)+8,paper::drop_y()+row*fmt::picker.step(surface.h)+5,1});
        assert(fmt::picker.field<0);
    };
    choose(fmt::Family,3);choose(fmt::Size,3);
    insert("Test",4);
    assert(rich::pool->runs[rich::ids[1]].style.family==4);
    assert(rich::pool->runs[rich::ids[1]].style.size==22);
    restore_history(false);assert(!length);
    insert("Chapter\nhello world",19);
    caret=anchor=0;format_text(0);
    assert(!strcmp(text,"# Chapter\nhello world"));
    anchor=10;caret=15;key_event('b',1);
    assert(!strcmp(text,"# Chapter\n**hello** world"));
    key_event('b',1);
    assert(!strcmp(text,"# Chapter\nhello world"));
    key_event('z',1);
    assert(!strcmp(text,"# Chapter\n**hello** world"));
    render();
    assert((page::style[2]&page::Title)&&(page::style[12]&page::Bold));
    int after_title=edit_left()+row_x(row_at(0),9);
    assert(pixels[edit_top()*surface.w+after_title]==paper::white);
    assert(advance(0,0)==0&&advance(10,0)==0&&page::words==3);
    assert(pixels[edit_top()*surface.w+edit_left()-1]==paper::white);
    assert(row_position(row_at(0),0)==2);
    anchor=12;caret=17;key_event(0x1043,0);assert(caret==19&&anchor==19);
    caret=anchor=10;key_event(0x1043,0);assert(caret==13);
    key_event(0x1044,0);assert(caret==12);
    handle_event({1,paper::menu_x+105,paper::tools_y()+12,1});assert(menu==2);
    handle_event({1,180,paper::drop_y()+menu_row_height()*2+5,1});assert(page::source&&advance(0,0)>0);
    menu=2;menu_item=2;menu_execute();assert(!page::source);
    surface.w=480;surface.h=300;reveal();render();
    handle_event({1,463,288,1});render();assert(page::zoom==2);
    handle_event({1,410,288,1});assert(page::zoom==1);
    surface.w=760;surface.h=520;reveal();render();
    int old_top=edit_top();
    handle_event({1,740,paper::tools_y()+20,1});render();assert(edit_top()<old_top);
    handle_event({1,740,paper::tools_y()+20,1});render();assert(edit_top()==old_top);
    handle_event({1,704,paper::tools_y()+20,1});render();assert(preview);
    key_event(27,0);render();assert(!preview);
    anchor=0;caret=length;
    format_text(2);ensure_layout();
    assert(!strcmp(text,"# **Chapter**\n**hello world**"));
    format_text(2);assert(!strcmp(text,"# Chapter\nhello world"));
    restore_history(false);restore_history(false);
    assert(save_to("/home/test.md")&&!modified);
    use_files=true;
    anchor=10;caret=15;
    choose(fmt::Family,2);choose(fmt::Size,6);
    assert(rich_style().family==3&&rich_style().size==28);
    restore_history(false);assert(rich_style().family==3&&!rich_style().size);
    restore_history(true);
    apply_rich({fmt::Foreground,0xff6546c8});
    apply_rich({fmt::Background,0xffffed99});apply_rich({fmt::Strike,1});
    apply_rich({fmt::Align,2});render();
    assert(rich_style().align==2&&rich_style().ink==0xff6546c8);
    restore_history(false);assert(!rich_style().align);restore_history(true);
    assert(save_to("/.storage-test/new.docx"));
    assert(load("/.storage-test/new.docx")&&!strcmp(text,"# Chapter\n**hello** world"));
    anchor=10;caret=15;
    assert(rich_style().family==3&&rich_style().align==2&&rich_style().size==28&&rich_style().fill==0xffffed99);
    assert(rich_style().ink==0xff6546c8&&(rich_style().flags&8));
    if(argc>1){
        assert(load("/.storage-test/input.docx"));
        assert(!strcmp(text,"# Test & <sample>\n**Numbers** and text"));
        caret=anchor=length;insert(" edited",7);
        anchor=20;caret=27;assert(rich_style().ink==0xffbb3355&&rich_style().size==26);
        assert(!strcmp(rich_style().unavailable,"Cambria"));
        apply_rich({fmt::Background,0xffcae3ff});
        assert(save_to("/.storage-test/output.docx"));
        caret=anchor=0;insert("Preface\n",8);
        assert(save_to("/.storage-test/shifted.docx"));
        anchor=28;caret=35;choose(fmt::Family,1);choose(fmt::Size,4);
        assert(save_to("/.storage-test/refont.docx"));
        assert(load("/.storage-test/refont.docx"));
        anchor=28;caret=35;assert(rich_style().family==2&&rich_style().size==24);
        assert(load("/.storage-test/table.docx")&&word::protected_path[0]);
        assert(!save_to("/.storage-test/table.docx"));
        assert(!load("/.storage-test/bad.docx"));
    }
    puts("Quill formatting, undo, preview and save passed");
#else
    canvas={pixels.data(),760,520};
    check_toolbar(canvas,bar,540);
    const char* sample="2,3,=A1*B1\r\n4.5,=sum(A1:A2),=(B2-1)/2\r\n\"a,b\",\"say \"\"hi\"\"\",=C3";
    assert(sheet.read(sample,strlen(sample)));
    reset_sheet();
    assert(calc.evaluate(2)&&calc.values[2]==6);
    assert(calc.evaluate(28)&&calc.values[28]==2.75);
    assert(!calc.evaluate(54));
    assert(!strcmp(sheet.cells[52],"a,b")&&!strcmp(sheet.cells[53],"say \"hi\""));
    assert(spare.read(csv,sheet.write(csv)));
    for(int i=0;i<count;++i)assert(!strcmp(spare.cells[i],sheet.cells[i]));
    assert(!spare.read("\"abc",4)&&!spare.read("\"a\"x",4));
    memset(csv,'a',64);assert(!spare.read(csv,64));
    memset(csv,',',26);assert(!spare.read(csv,26));
    memset(csv,'\n',101);assert(!spare.read(csv,101));
    for(const char* bad:{"=1/0","=A101","=AA1","=SUM(A0:B1)","=B4","=2+","=S","=SU"}){
        strcpy(sheet.cells[79],bad);calc.reset(sheet);assert(!calc.evaluate(79));
    }
    render();
    auto key=[](unsigned k,unsigned mods=0){event({5,0,0,k,mods,0});};
    key(0x203f,2);key(13);assert(fmt::open);
    key(9,2);assert(fmt::panel_focus==38);key(13);assert(!fmt::open);
    key(9);assert(selected==1);key(9,2);assert(selected==0);
    event({1,paper::menu_x+104,paper::tools_y()+12,1});render();assert(grid::menu==2);
    event({1,175,paper::drop_y()+10,1});assert(!grid::lines);command(grid::Gridlines);
    int old_top=sheet_top();
    event({1,740,paper::tools_y()+12,1});render();assert(sheet_top()<old_top);
    event({1,150,paper::bottom(canvas.w)+12,1});assert(editing);key_event(27,0);
    event({1,740,paper::tools_y()+12,1});render();assert(sheet_top()==old_top);
    event({1,150,paper::bottom(canvas.w)+12,1});assert(editing);key_event(27,0);
    assert(pixels[(sheet_top()+rh+4)*canvas.w+left+2]==paper::white);
    key_event('7',0);key_event('\t',0);render();
    assert(selected==1&&modified&&calc.evaluate(2)&&calc.values[2]==21);
    key_event('8',0);key_event(27,0);assert(!strcmp(sheet.cells[1],"3"));
    selected=52;auto_sum();assert(!strcmp(draft,"=SUM(A1:A2)"));
    commit();assert(calc.evaluate(52)&&calc.values[52]==11.5);
    fail=true;write_file("/home/test.csv");assert(modified);
    fail=false;write_file("/home/test.csv");assert(!modified);
    key_event('z',1);assert(modified&&!strcmp(sheet.cells[52],"a,b"));
    key_event('y',1);assert(!modified&&calc.evaluate(52)&&calc.values[52]==11.5);
    selected=count-1;canvas.w=540;canvas.h=320;reveal();render();
    canvas.w=760;canvas.h=520;reveal();render();
    assert(first_row+visible_rows()==rows&&first_col+visible_cols()==columns);
    range_end=-1;selected=0;
    const char* matrix="10\t20\r\n30\t40";
    assert(paste_range(matrix,strlen(matrix)));
    assert(!strcmp(sheet.cells[27],"40"));
    assert(!paste_range("1\t2\n3",5));
    undo(false);assert(!modified&&strcmp(sheet.cells[27],"40"));
    undo(true);assert(!strcmp(sheet.cells[27],"40"));
    const char* formulas[]={"=MIN(A1:B2)","=MAX(A1:B2)","=AVERAGE($A$1:B2)","=COUNT(A1:B2)"};
    int values[]={10,40,25,4};
    for(int i=0;i<4;++i){
        strcpy(sheet.cells[2],formulas[i]);calc.reset(sheet);
        assert(calc.evaluate(2)&&calc.values[2]==values[i]);
    }
    undo(false);
    use_files=true;
    request(NewSheet);assert(mode==Grid);
    strcpy(sheet.cells[0],"12");strcpy(sheet.cells[1],"=A1*2");strcpy(sheet.cells[2],"A & B");
    selected=0;range_end=1;
    format_range({fmt::Weight,1});format_range({fmt::Slant,1});format_range({fmt::Under,1});
    format_range({fmt::Foreground,0xff1758ae});format_range({fmt::Background,0xffb9eedb});
    auto choose=[](int key,int row){
        event({1,fmt::picker.left(canvas.w,key)+8,paper::tools_y()+12,1});
        assert(fmt::picker.field==key);render();
        event({1,fmt::picker.left(canvas.w,key)+8,paper::drop_y()+row*fmt::picker.step(canvas.h)+4,1});
        assert(fmt::picker.field<0);
    };
    choose(fmt::Family,3);choose(fmt::Size,6);
    assert(cell_style(0).family==4&&cell_style(1).family==4);
    format_range({fmt::Border,1});format_range({fmt::Align,2});
    format_range({fmt::Number,2});undo(false);assert(cell_style(1).number==0);undo(true);
    assert(cell_style(0).number==2&&cell_style(1).number==2);
    selected=29;range_end=-1;format_range({fmt::Background,0xffffed99});
    write_file("/.storage-test/new.xlsx");
    assert(load("/.storage-test/new.xlsx")&&calc.evaluate(1)&&calc.values[1]==24);
    assert(cell_style(0).family==4&&cell_style(1).family==4);
    assert(cell_style(0).flags==7&&cell_style(1).fill==0xffb9eedb);
    assert(cell_style(29).fill==0xffffed99&&cell_style(0).size==28);
    render();assert(excel::add_sheet()&&excel::tab==1);
    selected=0;begin();strcpy(draft,"new tab");commit();
    write_file("/.storage-test/tabs.xlsx");
    assert(load("/.storage-test/tabs.xlsx")&&excel::book().size==2);
    if(argc>1){
        assert(load("/.storage-test/input.xlsx"));
        assert(excel::book().size==2&&!strcmp(sheet.cells[0],"Name & role"));
        assert(calc.evaluate(27)&&calc.values[27]==46);
        selected=1;begin();strcpy(draft,"25");commit();
        assert(cell_style(1).flags==1&&cell_style(1).fill==0xffcceeff&&cell_style(1).number==10);
        assert(!strcmp(cell_style(1).unavailable,"Cambria"));
        choose(fmt::Size,5);
        format_range({fmt::Under,1});format_range({fmt::Align,2});
        event({1,155,canvas.h-12,1});assert(excel::tab==1&&!strcmp(sheet.cells[0],"Second"));
        selected=1;begin();strcpy(draft,"Extra");commit();
        write_file("/.storage-test/output.xlsx");assert(!modified);
        assert(!load("/.storage-test/bad.xlsx")&&!strcmp(sheet.cells[1],"Extra"));
        assert(load("/.storage-test/shared.xlsx")&&!strcmp(sheet.cells[0],"Shared text"));
        choose(fmt::Family,2);choose(fmt::Size,3);
        format_range({fmt::Foreground,0xff6546c8});
        write_file("/.storage-test/restyled.xlsx");assert(!modified);
    }
    puts("Ledger formulas, CSV, editing, rendering and failed saves passed");
#endif
}
