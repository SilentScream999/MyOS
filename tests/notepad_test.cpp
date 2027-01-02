#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <fstream>
#include <set>
#define NATIVE_HOST_TEST
#include "../user/notepad.cpp"
#include "../src/core/text_clipboard.h"
static TextClipboard text_clipboard;
static std::map<std::string,std::string> files;
static std::string reading;
static unsigned offset=0;
static bool fail_save=false,fail_read=false,fail_role=false;
static std::set<std::string> directories={"/","/home","/home/Applications","/home/projects","/mnt"};
static std::map<uint64_t,std::vector<uint32_t>> windows;
static std::map<uint64_t,uint64_t> window_roles;
static uint64_t next_window=100;
static unsigned field_presents=0,live_presents=0;
static bool reject_publication=false;
static std::vector<uint32_t> published_picker;
static uint64_t native_call(uint64_t n,uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e){
    switch(n){
    case 2:if(!files.count((char*)a))return -1;reading=(char*)a;offset=0;return 10;
    case 3:return 0;
    case 0:{if(fail_read)return -1;auto& data=files[reading];unsigned count=(unsigned)c;
        if(count>7)count=7;if(count>data.size()-offset)count=(unsigned)data.size()-offset;
        memcpy((void*)b,data.data()+offset,count);offset+=count;return count;}
    case 4:*(file_info*)b={};if(directories.count((char*)a)){((file_info*)b)->type=2;return 0;}
        if(!files.count((char*)a))return -1;((file_info*)b)->type=1;((file_info*)b)->size=files[(char*)a].size();return 0;
    case 40:{std::vector<std::pair<std::string,unsigned>> listing;std::string prefix=(char*)a;if(!directories.count(prefix))return -1;
        if(prefix!="/")prefix+="/";
        for(const auto& dir:directories)if(dir.starts_with(prefix)&&dir.size()>prefix.size()&&dir.find('/',prefix.size())==std::string::npos)listing.push_back({dir.substr(prefix.size()),2});
        for(const auto& [name,value]:files)if(name.starts_with(prefix)&&name.find('/',prefix.size())==std::string::npos)listing.push_back({name.substr(prefix.size()),1});
        if(b>=listing.size())return 0;strcpy((char*)c,listing[b].first.c_str());*(uint64_t*)d=0;*(uint64_t*)e=listing[b].second;return 1;}
    case 138:if(fail_save)return -1;files[(char*)a]=std::string((char*)b,c);return 0;
    case 201:++live_presents;return 0;
    case 222:
        if(reject_publication||!windows.count(a))return -1;
        published_picker=windows.at(a);
        return 0;
    case 204:if(windows.count(a)&&d>1)++field_presents;return 0;
    case 200:windows[++next_window].resize(d*e);return next_window;
    case 202:windows.erase(a);window_roles.erase(a);return 0;
    case 203:case 206:return (uint64_t)windows[a].data();
    case 209:if(fail_role||!windows.count(a)||b>1)return -1;window_roles[a]=b;return 0;
    case 217:return a==0?text_clipboard.set((char*)b,c):a==1?text_clipboard.get((char*)b,c):-1;
    default:return -1;
    }
}
static void image(const std::string& filename,const NativeSurface& canvas){
    std::ofstream out(filename,std::ios::binary);out<<"P6\n"<<canvas.w<<" "<<canvas.h<<"\n255\n";
    for(int i=0;i<canvas.w*canvas.h;++i){uint32_t p=canvas.pixels[i];char rgb[]={(char)(p>>16),(char)(p>>8),(char)p};out.write(rgb,3);}
}
static void history_checks(){
    auto reset=[](){modal=NORMAL;menu=-1;pending=NEW_DOCUMENT;perform_pending();};
    reset();std::string pages;for(int i=0;i<40;++i)pages+="a line\n";insert(pages.data(),pages.size());
    int end_row=caret_row();key_event(WIN_KEY_PAGE_UP,0);assert(caret_row()<end_row);key_event(WIN_KEY_PAGE_DOWN,0);assert(caret_row()==end_row);
    unsigned before_insert_key=caret;key_event(0x2049,0);assert(caret==before_insert_key); // HID Insert is not Page Up.
    reset();for(char c:std::string("abc"))key_event(c,0);assert(history_at==1);
    key_event('z',1);assert(!length&&!modified);key_event('z',3);assert(!strcmp(text,"abc")&&modified);
    frame+=46;key_event('d',0);assert(history_at==2);key_event('z',1);assert(!strcmp(text,"abc"));
    key_event('y',1);assert(!strcmp(text,"abcd"));
    key_event(0x1044,0);key_event(0x1043,0);key_event('e',0);assert(history_at==3);
    key_event(8,0);key_event(8,0);assert(!strcmp(text,"abc")&&history_at==4);
    key_event('z',1);assert(!strcmp(text,"abcde")&&caret==5&&anchor==5);
    key_event('y',1);assert(!strcmp(text,"abc"));
    key_event(0x1100,1);key_event(0x1102,0);key_event(0x1102,0);assert(!strcmp(text,"c"));
    key_event('z',1);assert(!strcmp(text,"abc")&&caret==0);key_event('y',1);assert(!strcmp(text,"c"));
    // Replacement and cut retain selection direction and are one history step.
    reset();insert("abcdef",6);caret=1;anchor=5;insert("X",1);assert(!strcmp(text,"aXf"));
    key_event('z',1);assert(!strcmp(text,"abcdef")&&caret==1&&anchor==5);
    key_event('y',1);assert(!strcmp(text,"aXf")&&caret==2&&anchor==2);
    key_event('z',1);key_event('x',1);assert(!strcmp(text,"af"));key_event('z',1);assert(!strcmp(text,"abcdef")&&caret==1&&anchor==5);
    key_event('y',1);key_event('v',1);assert(!strcmp(text,"abcdef"));key_event('z',1);assert(!strcmp(text,"af"));
    // Save checkpoints survive undo/redo and failed saves, including saving
    // an older version with redo still available.
    reset();insert("one",3);assert(save_to("/home/history.txt")&&!modified);
    insert(" two",4);assert(modified);key_event('z',1);assert(!modified&&!strcmp(text,"one"));
    key_event('y',1);assert(modified);assert(save_to(path)&&!modified);
    key_event('z',1);assert(modified);key_event('y',1);assert(!modified);
    key_event('z',1);assert(save_to(path)&&!modified);key_event('y',1);assert(modified);key_event('z',1);assert(!modified);
    fail_save=true;insert("!",1);assert(!save_to(path)&&modified);fail_save=false;key_event('z',1);assert(!modified);
    // A new edit branches history; a no-op does not discard redo.
    auto redo_count=history_count;insert("",0);assert(history_count==redo_count&&history_at<history_count);
    insert("?",1);assert(history_at==history_count);auto content=std::string(text,length);key_event('y',1);assert(content==std::string(text,length));
    // The oldest states are evicted at the fixed budget; both directions keep
    // their exact text after the ring wraps several times.
    reset();for(unsigned i=0;i<100;++i)insert("x",1);assert(history_count==HISTORY_LIMIT);
    for(unsigned i=0;i<HISTORY_LIMIT+4;++i)key_event('z',1);assert(length==100-HISTORY_LIMIT&&modified);
    for(unsigned i=0;i<HISTORY_LIMIT+4;++i)key_event('y',1);assert(length==100&&history_at==HISTORY_LIMIT);
    reset();insert("aaa",3);native_copy(find_text,sizeof(find_text),"a");native_copy(replace_text,sizeof(replace_text),"bb");replace_all();
    assert(!strcmp(text,"bbbbbb"));key_event('z',1);assert(!strcmp(text,"aaa"));key_event('y',1);assert(!strcmp(text,"bbbbbb"));
    reset();std::string full(CAP,'W');insert(full.data(),CAP);unsigned states=history_count;insert("!",1);assert(length==CAP&&history_count==states);
    key_event('a',1);insert("",0);key_event('z',1);assert(length==CAP&&low()==0&&high()==CAP);key_event('y',1);assert(!length);
    files["/home/history-load.txt"]="loaded";assert(load("/home/history-load.txt")&&!history_at&&!history_count&&!modified);
    menu=1;assert(!menu_enabled(0)&&!menu_enabled(1));menu=-1;key_event('z',1);assert(!strcmp(text,"loaded"));
    puts("PASS: bounded undo/redo, typing/deletion groups, selection restore, saved checkpoints, branching, eviction and atomic failures");
}
int main(int argc,char** argv){
    std::vector<uint32_t> pixels(760*520);surface={pixels.data(),760,520};
    assert(text_clipboard.set("old",3)==0);char tiny[2]={'X','Y'};
    assert(text_clipboard.get(tiny,2)==-1&&tiny[0]=='X'&&tiny[1]=='Y');
    assert(text_clipboard.set("bad\0value",9)==-1&&!strcmp(text_clipboard.data(),"old"));
    assert(text_clipboard.set("x",TextClipboard::capacity+1)==-1&&!strcmp(text_clipboard.data(),"old"));
    assert(text_clipboard.set("new",3)==0&&text_clipboard.history_size()==2);
    assert(text_clipboard.select(1)&&!strcmp(text_clipboard.data(),"old"));
    assert(text_clipboard.set("new",3)==0&&text_clipboard.history_size()==2);
    std::string big(TextClipboard::capacity,'x'),readback(big.size()+1,'\0');
    assert(text_clipboard.set(big.data(),big.size())==0);
    for(unsigned i=0;i<TextClipboard::history_limit;++i){
        char digit='a'+i;assert(text_clipboard.set(&digit,1)==0);
    }
    assert(text_clipboard.history_size()==TextClipboard::history_limit);
    assert(!text_clipboard.select(TextClipboard::history_limit));
    assert(text_clipboard.select(TextClipboard::history_limit-1)&&!strcmp(text_clipboard.data(),"a"));
    assert(text_clipboard.set(big.data(),big.size())==0&&text_clipboard.get(readback.data(),readback.size())==(int64_t)big.size());
    assert(readback.compare(0,big.size(),big)==0);
    assert(text_clipboard.set("",0)==0&&text_clipboard.get(tiny,sizeof(tiny))==0);
    assert(text_clipboard.select(0)&&text_clipboard.data()[0]=='x');
    text_clipboard.clear_unpinned();assert(!text_clipboard.history_size()&&text_clipboard.get(tiny,sizeof(tiny))==0);
    assert(text_clipboard.set("Keep me",7)==0&&text_clipboard.toggle_pin(0));
    for(unsigned i=0;i<TextClipboard::history_limit;++i){
        char value='a'+i;assert(text_clipboard.set(&value,1)==0);
    }
    assert(text_clipboard.history(TextClipboard::history_limit-1).pinned);
    assert(text_clipboard.set("Keep me",7)==0&&text_clipboard.history(0).pinned);
    assert(text_clipboard.erase(1)&&!strcmp(text_clipboard.data(),"Keep me"));
    assert(text_clipboard.set("Discard me",10)==0);
    text_clipboard.clear_unpinned();
    assert(text_clipboard.history_size()==1&&text_clipboard.history(0).pinned&&!text_clipboard.data()[0]);
    assert(text_clipboard.select(0)&&!strcmp(text_clipboard.data(),"Keep me"));
    assert(text_clipboard.erase(0)&&!text_clipboard.history_size()&&!text_clipboard.data()[0]);
    for(unsigned i=0;i<TextClipboard::pin_limit;++i){
        char value='a'+i;assert(text_clipboard.set(&value,1)==0&&text_clipboard.toggle_pin(0));
    }
    assert(text_clipboard.set("first",5)==0&&!text_clipboard.toggle_pin(0));
    assert(text_clipboard.set("second",6)==0&&text_clipboard.pinned_count()==TextClipboard::pin_limit);
    assert(text_clipboard.history_size()==TextClipboard::history_limit&&!strcmp(text_clipboard.data(),"second"));
    for(unsigned i=0;i<text_clipboard.history_size();++i)
        if(text_clipboard.history(i).pinned)assert(text_clipboard.toggle_pin(i));
    text_clipboard.clear_unpinned();
    files["/home/notes.txt"]="one\ntwo\n";assert(load("/home/notes.txt"));assert(!modified&&length==8);
    caret=anchor=3;insert("!",1);assert(!strcmp(text,"one!\ntwo\n"));
    anchor=0;caret=4;insert("A",1);assert(!strcmp(text,"A\ntwo\n")); // overlapping shrink
    anchor=0;caret=1;insert("longer",6);assert(!strcmp(text,"longer\ntwo\n")); // overlapping grow
    key_event('z',1);assert(!strcmp(text,"A\ntwo\n"));
    fail_save=true;assert(!save_to(path));assert(modified&&files[path]=="one\ntwo\n");fail_save=false;
    assert(save_to(path));assert(!modified&&files[path]=="A\ntwo\n");
    files["/home/binary"]=std::string("a\0b",3);assert(!load("/home/binary"));assert(!strcmp(text,"A\ntwo\n"));
    files["/home/unicode"]="caf\xc3\xa9";assert(!load("/home/unicode"));
    files["/home/huge"]=std::string(CAP+1,'x');assert(!load("/home/huge"));assert(!load("relative.txt"));
    fail_read=true;assert(!load("/home/notes.txt"));fail_read=false;assert(!strcmp(text,"A\ntwo\n"));
    key_event('a',1);key_event('c',1);key_event('x',1);assert(length==0);key_event('v',1);assert(!strcmp(text,"A\ntwo\n"));
    request(NEW_DOCUMENT);assert(modal==UNSAVED);key_event(27,0);assert(modal==NORMAL&&modified);
    request(NEW_DOCUMENT);save();assert(length==0&&!modified&&path[0]==0);
    insert("new notes",9);request(CLOSE_DOCUMENT);assert(modal==UNSAVED&&!exiting);
    for(auto choice:{NativeSavePrompt::Cancel,NativeSavePrompt::Discard,NativeSavePrompt::Save}){
        NativeSavePrompt dialog(surface);auto button=dialog.button(choice);
        assert(dialog.click(button.x+button.w/2,button.y+15)==choice);
    }
    assert(NativeSavePrompt::key('d')==NativeSavePrompt::Wait);
    using Prompt=NativeSavePrompt;
    assert(Prompt::navigate(9,2,false)==Prompt::Wait&&Prompt::selected==Prompt::Discard);
    assert(Prompt::navigate(27,0,false)==Prompt::Cancel&&Prompt::selected==Prompt::Save);
    assert(Prompt::navigate(9,2,true)==Prompt::Wait&&Prompt::selected==Prompt::Cancel);
    assert(Prompt::navigate(' ',0,true)==Prompt::Cancel&&Prompt::selected==Prompt::Save);
    {
        NativeFileDialog dialog;
        dialog.focus=NativeFileDialog::NAME;
        auto tab=[&](unsigned mods){dialog.event({5,0,0,9,mods,0},0);};
        tab(2);assert(dialog.focus==NativeFileDialog::LIST);
        tab(0);tab(0);assert(dialog.focus==NativeFileDialog::FORMAT);
        tab(0);tab(0);assert(dialog.focus==NativeFileDialog::DISMISS);
        assert(dialog.event({5,0,0,' ',0,0},0)==NativeFileDialog::CANCEL);
        tab(0);assert(dialog.focus==NativeFileDialog::ADDRESS);
        tab(2);assert(dialog.focus==NativeFileDialog::DISMISS);
    }
    assert(!native_save_as(picker,"/home/test.txt",".txt")&&!picker.window);
    key_event(13,0);assert(modal==SAVE_PATH);native_copy(field,sizeof(field),"/home/notes.txt");submit_path();assert(modal==OVERWRITE);
    fail_save=true;key_event('\n',0);assert(!exiting&&modified&&modal==OVERWRITE);fail_save=false;
    key_event(27,0);assert(!exiting&&modified);request(CLOSE_DOCUMENT);save();native_copy(field,sizeof(field),"/home/new.txt");submit_path();
    assert(exiting&&!modified&&files["/home/new.txt"]=="new notes");exiting=false;
    request(NEW_DOCUMENT);std::string full(CAP,'x');insert(full.data(),CAP);insert("!",1);assert(length==CAP);
    key_event('a',1);insert("",0);assert(length==0);key_event('z',1);assert(length==CAP);
    request(NEW_DOCUMENT);perform_pending();insert("first\nsecond\nthird",18);caret=anchor=2;
    int desired_x=row_x(row_at(0),caret);
    key_event(0x1042,0);assert(caret==row_position(row_at(1),desired_x));
    desired_x=row_x(row_at(1),caret);key_event(0x1041,0);assert(caret==row_position(row_at(0),desired_x));
    key_event(0x1100,0);assert(caret==0);key_event(0x1101,0);assert(caret==5);
    key_event(0x1102,0);assert(!strcmp(text,"firstsecond\nthird"));
    key_event(0x1101,1);assert(caret==length);key_event(0x1100,1);assert(caret==0);
    key_event(0x1043,1);assert(caret==12&&anchor==12);
    key_event(0x1044,3);assert(low()==0&&high()==12);
    key_event(0x1043,3);assert(caret==12&&anchor==12);
    unsigned before=length;key_event(0x203a,0);assert(length==before); // Function keys are not text.
    // Compare arbitrary overlapping replacements against the standard string implementation.
    std::string model(text,length);unsigned random=12345;
    for(unsigned round=0;round<2000;++round){auto next=[&](){random=random*1664525u+1013904223u;return random;};
        caret=next()%(length+1);anchor=next()%(length+1);unsigned first=low(),count=high()-low();
        std::string replacement(next()%25,(char)('a'+next()%26));
        model.replace(first,count,replacement);insert(replacement.data(),(unsigned)replacement.size());
        assert(model==std::string(text,length));assert(caret<=length&&anchor<=length);}
    // Typing beyond both edges wraps and scrolls without changing document bytes.
    request(NEW_DOCUMENT);perform_pending();std::string overflow="Short line\n"+std::string(2400,'W')+"\nLast line";
    for(char c:overflow)key_event((uint32_t)c,0);
    assert(std::string(text,length)==overflow&&top_line>0);
    assert(caret_row()>=top_line&&caret_row()<top_line+rows());render();
    assert(save_to("/home/wrapped.txt")&&files["/home/wrapped.txt"]==overflow);
    key_event(0x1100,1);assert(caret==0&&top_line==0);render();
    if(argc>1)image(std::string(argv[1])+"-wrapped.ppm",surface);
    TextRow wrapped=row_at(1);assert(wrapped.end<line_end(wrapped.start));
    for(int r=0;r<6;++r){TextRow line=row_at(r);unsigned at=line.start+1;
        int x=row_x(line,at);handle_event({1,EDIT_LEFT+x,edit_top()+r*LINE_HEIGHT+5,1,0,0});assert(caret==at);}
    key_event(0x1101,1);unsigned saved_caret=caret;
    for(auto size: {std::pair{480,300},std::pair{1200,720},std::pair{760,520}}){
        pixels.assign(size.first*size.second,0);surface={pixels.data(),size.first,size.second};reveal();render();
        assert(caret==saved_caret&&std::string(text,length)==overflow);
        assert(caret_row()>=top_line&&caret_row()<top_line+rows());}
    key_event('a',1);key_event('c',1);assert(std::string(clip,text_clipboard.get(clip,sizeof(clip)))==overflow);
    assert(load("/home/wrapped.txt")&&std::string(text,length)==overflow);
    // Tabs use tab stops, CRLF is preserved, and a final newline has an empty row.
    request(NEW_DOCUMENT);perform_pending();insert("i\tW\r\n",5);
    assert(row_x(row_at(0),2)==4*ui_font_glyph(ui_font_for_pixels(EDIT_SIZE),' ')->advance);
    assert(caret_row()==1&&row_at(1).start==length);key_event(8,0);
    assert(std::string(text,length)=="i\tW\r"&&caret_row()==0);key_event('z',1);
    assert(std::string(text,length)=="i\tW\r\n"&&caret_row()==1);
    request(NEW_DOCUMENT);perform_pending();const char* sample="Notes\n\nWelcome to Notepad.\nYour text files can now be edited in WyzarOS.\n\nCtrl+S saves. Ctrl+O opens a file.";
    insert(sample,native_length(sample));
    // Menus use the same commands as shortcuts and suppress editing while open.
    handle_event({1,20,15,1,0,0});assert(menu==0);unsigned size_before=length;
    key_event('Q',0);assert(length==size_before);key_event(0x1043,0);assert(menu==1);
    key_event(27,0);assert(menu==-1);key_event('e',4);assert(menu==1);
    menu_item=6;key_event('\n',0);assert(low()==0&&high()==length);
    key_event('v',4);key_event('\n',0);assert(!show_status&&menu==-1);show_status=true;
    key_event('h',4);key_event('\n',0);assert(modal==ABOUT);key_event(27,0);assert(modal==NORMAL);
    // The common picker browses real listings, retains folders under filtering,
    // selects existing files, and returns a path for a new save name.
    files["/home/projects/draft.txt"]="draft";files["/home/projects/notes.md"]="notes";files["/home/.hidden.txt"]="hidden";
    NativeFileDialog browser;
    // Native _start does not run static constructors: reproduce its zeroed
    // picker storage rather than relying on the hosted constructor above.
    memset(&browser,0,sizeof(browser));
    fail_role=true;assert(!browser.show(false,"/home/")&&!browser.window&&windows.empty());fail_role=false;
    assert(browser.show(false,"/home/"));assert(window_roles[browser.window]==1);assert(browser.entries[0].type==2);
    browser.render();
    unsigned before_fields=field_presents,before_live=live_presents;
    auto before_edit=published_picker;
    browser.event({5,0,0,'q',0,0},1);browser.tick(1);
    assert(browser.dirty&&published_picker==before_edit&&!strcmp(browser.filename,"q"));
    browser.render();
    assert(!browser.dirty&&published_picker!=before_edit);
    browser.tick(31);
    assert(browser.dirty&&field_presents==before_fields&&live_presents==before_live);
    browser.render();
    browser.event({5,0,0,'a',1,0},2);browser.event({5,0,0,'c',1,0},2);
    assert(!strcmp(text_clipboard.data(),"q"));
    browser.event({5,0,0,'a',1,0},2);browser.event({5,0,0,8,0,0},2);browser.tick(2);
    assert(browser.dirty&&field_presents==before_fields&&!browser.filename[0]);
    browser.render();
    anchor=0;caret=5;key_event('c',1);
    browser.event({5,0,0,'v',1,0},3);assert(!strcmp(browser.filename,"Notes"));
    assert(text_clipboard.select(1));
    browser.event({5,0,0,'a',1,0},4);browser.event({5,0,0,'v',1,0},4);assert(!strcmp(browser.filename,"q"));
    browser.event({5,0,0,'a',1,0},5);browser.event({5,0,0,8,0,0},5);
    for(const auto& nav:browser.navigation){
        unsigned ink=0;for(int y=nav.y+6;y<nav.y+nav.h-6;++y)for(int x=nav.x+6;x<nav.x+nav.w-6;++x)
            if((browser.canvas.pixels[y*browser.canvas.w+x]&0xffffff)>0xb0b0b0)++ink;
        assert(ink>10); // Both icons must actually be drawn from zeroed storage.
    }
    // Even if the compositor is still holding its prior frame, a scroll
    // redraw cannot expose the cleared or partially drawn canvas.
    directories.insert("/home/picker-scroll");
    for(unsigned i=0;i<20;++i)files["/home/picker-scroll/item-"+std::to_string(i+10)]="";
    assert(browser.navigate("/home/picker-scroll")&&browser.count>browser.visible());
    browser.render();
    auto before_scroll=published_picker;
    reject_publication=true;
    browser.event({4,220,120,0,0,-1},5);
    browser.render();
    assert(browser.scroll==1&&browser.dirty&&published_picker==before_scroll);
    reject_publication=false;
    browser.render();
    assert(!browser.dirty&&published_picker!=before_scroll);
    assert(field_presents==before_fields&&live_presents==before_live);
    assert(browser.navigate("/home"));
    directories.erase("/home/picker-scroll");
    browser.event({1,30,28,1,0,0},0);assert(!strcmp(browser.directory,"/"));
    browser.event({1,74,28,1,0,0},0);assert(!strcmp(browser.directory,"/"));
    assert(browser.navigate("/home"));
    auto choose=[&](const char* name){for(int i=0;i<browser.count;++i)if(!strcmp(browser.entries[i].name,name)){browser.select(i);browser.focus=NativeFileDialog::LIST;return;}assert(false);};
    choose("projects");int project_row=browser.selected;browser.last_click=-1;
    assert(browser.event({1,200,106+project_row*30,1,0,0},1)==NativeFileDialog::WAIT);
    assert(browser.event({1,200,106+project_row*30,1,0,0},2)==NativeFileDialog::WAIT&&!strcmp(browser.directory,"/home/projects"));
    assert(!browser.navigate("missing")&&!strcmp(browser.directory,"/home/projects"));
    browser.text_only=true;browser.navigate(".");assert(browser.count==1&&!strcmp(browser.entries[0].name,"draft.txt"));
    choose("draft.txt");assert(browser.submit()==NativeFileDialog::ACCEPT&&!strcmp(browser.result,"/home/projects/draft.txt"));
    browser.event({5,0,0,'l',1,0},1);for(const char* p="../";*p;++p)browser.event({5,0,0,(uint32_t)*p,0,0},1);
    browser.event({5,0,0,'\n',0,0},1);assert(!strcmp(browser.directory,"/home"));
    browser.focus=NativeFileDialog::NAME;native_copy(browser.filename,256,"missing.txt");assert(browser.submit()==NativeFileDialog::WAIT);
    browser.saving=true;assert(browser.submit()==NativeFileDialog::ACCEPT&&!strcmp(browser.result,"/home/missing.txt"));
    char resolved[256];assert(NativeFileDialog::absolute("/home/projects","../../mnt/./",resolved)&&!strcmp(resolved,"/mnt"));
    assert(!NativeFileDialog::absolute("/",std::string(256,'x').c_str(),resolved));browser.hide();
    // Full paths in the address field reveal and select files, without opening
    // them until the user confirms. Relative and quoted paths work too.
    assert(browser.show(false,"/home/"));
    browser.event({5,0,0,'l',1,0},3);
    assert(native_clipboard_set("/home/projects/draft.txt",native_length("/home/projects/draft.txt")));
    browser.event({5,0,0,'v',1,0},3);assert(browser.event({5,0,0,'\n',0,0},3)==NativeFileDialog::WAIT);
    assert(!strcmp(browser.directory,"/home/projects")&&!strcmp(browser.filename,"draft.txt"));
    assert(browser.selected>=0&&!strcmp(browser.entries[browser.selected].name,"draft.txt"));
    assert(browser.submit()==NativeFileDialog::ACCEPT&&!strcmp(browser.result,"/home/projects/draft.txt"));
    browser.text_only=true;browser.focus=NativeFileDialog::ADDRESS;native_copy(browser.address,256,"\"notes.md\"");
    assert(browser.submit()==NativeFileDialog::WAIT&&browser.selected>=0&&!strcmp(browser.entries[browser.selected].name,"notes.md"));
    browser.focus=NativeFileDialog::ADDRESS;native_copy(browser.address,256,"/home/.hidden.txt");
    assert(browser.submit()==NativeFileDialog::WAIT&&browser.selected>=0&&!strcmp(browser.filename,".hidden.txt"));
    files["/root note.txt"]="root";browser.focus=NativeFileDialog::ADDRESS;native_copy(browser.address,256,"\"/root note.txt\"");
    assert(browser.submit()==NativeFileDialog::WAIT&&!strcmp(browser.directory,"/")&&!strcmp(browser.filename,"root note.txt"));
    browser.focus=NativeFileDialog::ADDRESS;native_copy(browser.address,256,"/missing/nothing.txt");
    assert(browser.submit()==NativeFileDialog::WAIT&&!strcmp(browser.directory,"/"));
    browser.saving=true;native_copy(browser.address,256,"/home/projects/new name.txt");
    assert(browser.submit()==NativeFileDialog::WAIT&&!strcmp(browser.directory,"/home/projects")&&!strcmp(browser.filename,"new name.txt"));
    assert(browser.submit()==NativeFileDialog::ACCEPT&&!strcmp(browser.result,"/home/projects/new name.txt"));browser.hide();
    assert(text_clipboard.set("/home/projects/draft.txt",native_length("/home/projects/draft.txt"))==0);
    assert(browser.show(false,"/home/"));browser.event({5,0,0,'v',1,0},3);
    assert(!strcmp(browser.filename,"/home/projects/draft.txt")&&browser.submit()==NativeFileDialog::ACCEPT);browser.hide();
    assert(!windows.size());
    // Accepting a browser selection loads the file; Cancel preserves edits.
    modified=false;request(OPEN_DOCUMENT);assert(picker.window&&modal==OPEN_PATH);
    assert(picker.navigate("/home/projects"));picker.focus=NativeFileDialog::NAME;native_copy(picker.filename,256,"draft.txt");
    picker_event({5,0,0,'\n',0,0});assert(modal==NORMAL&&!picker.window&&!strcmp(text,"draft"));
    insert("!",1);key_event('s',1);
    assert(!picker.window&&modal==NORMAL&&!modified&&files["/home/projects/draft.txt"]==text);
    insert("!",1);
    handle_event({7,0,0,0,0,0});assert(modal==UNSAVED&&!exiting&&!picker.window);
    key_event(27,0);assert(modified&&modal==NORMAL&&!exiting);
    save(true);assert(picker.window&&modal==SAVE_PATH);picker_event({7,0,0,0,0,0});assert(modified&&modal==NORMAL&&!picker.window);
    save(true);picker.focus=NativeFileDialog::NAME;native_copy(picker.filename,256,"new draft.txt");fail_save=true;
    picker_event({5,0,0,'\n',0,0});assert(modified&&picker.window&&modal==SAVE_PATH&&!files.count("/home/projects/new draft.txt"));
    fail_save=false;picker_event({5,0,0,'\n',0,0});assert(!modified&&!picker.window&&files["/home/projects/new draft.txt"]==text);
    request(OPEN_DOCUMENT);picker.focus=NativeFileDialog::NAME;native_copy(picker.filename,256,"draft.txt");fail_read=true;
    picker_event({5,0,0,'\n',0,0});assert(picker.window&&modal==OPEN_PATH);fail_read=false;picker_event({7,0,0,0,0,0});
    request(NEW_DOCUMENT);perform_pending();insert(sample,native_length(sample));
    // A path copied by another app replaces the current selection as text.
    assert(native_clipboard_set("/home/name with spaces.txt",native_length("/home/name with spaces.txt")));caret=anchor=length;
    key_event('v',1);assert(std::string(text,length).ends_with("/home/name with spaces.txt"));
    handle_event({1,20,edit_top()+5,1,0,0});assert(caret==0&&anchor==0);
    for(auto size: {std::pair{480,300},std::pair{760,520},std::pair{1200,720}}){
        pixels.assign(size.first*size.second,0);surface={pixels.data(),size.first,size.second};
        for(int i=NORMAL;i<=ABOUT;++i){modal=(Modal)i;render();}modal=NORMAL;
        for(int i=0;i<4;++i){menu=i;menu_item=0;render();}menu=-1;}
    assert(browser.show(false,"/home/"));assert(window_roles[browser.window]==1);
    native_copy(browser.filename,256,"abcd");browser.focus=NativeFileDialog::NAME;browser.replace_input=true;
    browser.event({5,0,0,0x1044,0,0},100);browser.event({5,0,0,0x1043,0,0},101);
    browser.event({5,0,0,'X',0,0},102);assert(!strcmp(browser.filename,"aXbcd"));
    browser.event({5,0,0,8,0,0},103);assert(!strcmp(browser.filename,"abcd"));
    browser.tick(133);assert(!browser.name_input.cursor.visible);
    browser.event({5,0,0,0x1101,0,0},134);assert(browser.name_input.cursor.visible);
    int glyph_width=ui_font_glyph(ui_font_for_pixels(12),'a')->advance;
    browser.event({1,NativeFileDialog::name_text_x+glyph_width,browser.canvas.h-90,1,0,0},135);
    browser.event({5,0,0,'X',0,0},136);assert(!strcmp(browser.filename,"aXbcd"));
    glyph_width=ui_font_glyph(ui_font_for_pixels(12),'/')->advance;
    browser.event({1,NativeFileDialog::address_text_x+glyph_width,25,1,0,0},137);
    browser.event({5,0,0,'X',0,0},138);assert(!strcmp(browser.address,"/Xhome"));
    for(auto size: {std::pair{560,360},std::pair{1000,680}}){std::vector<uint32_t> dialog_pixels(size.first*size.second);
        browser.canvas={dialog_pixels.data(),size.first,size.second};browser.bound_scroll();browser.render();}
    browser.hide();
    pixels.assign(760*520,0);surface={pixels.data(),760,520};
    native_copy(path,sizeof(path),"/home/projects/notes.txt");note("Saved.");modified=false;render();
    if(argc>1){image(argv[1],surface);menu=0;render();image(std::string(argv[1])+"-file-menu.ppm",surface);menu=-1;
        assert(browser.show(false,"/home/projects/"));browser.render();image(std::string(argv[1])+"-open.ppm",browser.canvas);browser.hide();
        assert(browser.show(true,"/home/Untitled.txt"));browser.render();image(std::string(argv[1])+"-save-as.ppm",browser.canvas);browser.hide();}
    // Search wraps, ignores case by default, and can search backwards.
    modal=NORMAL;menu=-1;modified=false;request(NEW_DOCUMENT);insert("One two ONE\nsecond line\nthird",native_length("One two ONE\nsecond line\nthird"));
    caret=anchor=0;native_copy(find_text,sizeof(find_text),"one");match_case=false;
    assert(find_next()&&low()==0&&high()==3);assert(find_next()&&low()==8);
    assert(find_next()&&low()==0);assert(find_next(true)&&low()==8);
    match_case=true;caret=anchor=0;assert(!find_next());match_case=false;
    native_copy(replace_text,sizeof(replace_text),"1");replace_all();assert(!strcmp(text,"1 two 1\nsecond line\nthird"));
    key_event('z',1);assert(!strcmp(text,"One two ONE\nsecond line\nthird"));
    caret=anchor=0;assert(find_next());replace_once();assert(!strncmp(text,"1 two ONE",9));
    native_copy(line_field,sizeof(line_field),"3");modal=GOTO_LINE;go_to_line();assert(modal==NORMAL&&caret==length-5);
    unsigned old=caret;native_copy(line_field,sizeof(line_field),"99");modal=GOTO_LINE;go_to_line();assert(caret==old&&modal==GOTO_LINE);
    native_copy(line_field,sizeof(line_field),"0");go_to_line();assert(caret==old);key_event(27,0);
    key_event('f',1);assert(modal==FIND_TEXT);key_event(27,0);key_event('h',1);assert(modal==REPLACE_TEXT);
    key_event('\t',0);assert(search_focus==1);key_event(27,0);key_event('g',1);assert(modal==GOTO_LINE);key_event(27,0);
    // Expanding replace-all must fail atomically, preserving bytes and undo state.
    modified=false;request(NEW_DOCUMENT);std::string almost(CAP-1,'a');insert(almost.data(),almost.size());
    native_copy(find_text,sizeof(find_text),"a");native_copy(replace_text,sizeof(replace_text),"aa");
    replace_all();assert(std::string(text,length)==almost);key_event('z',1);assert(length==0);
    // Replacements containing the query are not repeatedly searched during Replace All.
    insert("aaa",3);replace_all();assert(!strcmp(text,"aaaaaa"));key_event('z',1);assert(!strcmp(text,"aaa"));
    modified=false;request(NEW_DOCUMENT);insert("first\nA long wrapped line that keeps its logical line number across visual rows.\nlast",native_length("first\nA long wrapped line that keeps its logical line number across visual rows.\nlast"));
    show_line_numbers=true;paint_valid=false;reveal();render();assert(row_at(0).number==1&&row_at(1).number==2);
    if(argc>1){image(std::string(argv[1])+"-line-numbers.ppm",surface);open_search(REPLACE_TEXT);render();image(std::string(argv[1])+"-replace.ppm",surface);cancel();}
    show_line_numbers=false;
    // Folder mode never accepts a regular file and resets when reused for Open.
    assert(browser.show_folder("/home"));assert(browser.folder_only&&browser.focus==NativeFileDialog::LIST);
    for(int i=0;i<browser.count;++i)assert(browser.entries[i].type==2);
    assert(browser.submit(true)==NativeFileDialog::ACCEPT&&!strcmp(browser.result,"/home"));
    for(int i=0;i<browser.count;++i)if(!strcmp(browser.entries[i].name,"projects"))browser.select(i);
    assert(browser.submit(true)==NativeFileDialog::ACCEPT&&!strcmp(browser.result,"/home/projects"));
    assert(browser.submit()==NativeFileDialog::WAIT&&!strcmp(browser.directory,"/home/projects"));
    assert(browser.event({5,0,0,'\n',1,0},1)==NativeFileDialog::ACCEPT);
    browser.focus=NativeFileDialog::NAME;native_copy(browser.filename,256,"draft.txt");assert(browser.submit()==NativeFileDialog::WAIT);
    browser.focus=NativeFileDialog::ADDRESS;native_copy(browser.address,256,"/home/projects/draft.txt");assert(browser.submit(true)==NativeFileDialog::WAIT);
    native_copy(browser.address,256,"/home");assert(browser.submit(true)==NativeFileDialog::ACCEPT&&!strcmp(browser.result,"/home"));
    if(argc>1){browser.render();image(std::string(argv[1])+"-folder-picker.ppm",browser.canvas);}
    assert(browser.event({7,0,0,0,0,0},1)==NativeFileDialog::CANCEL);browser.hide();
    assert(browser.show(false,"/home/"));assert(!browser.folder_only);browser.hide();
    // Saving a ZIP member exports a persistent copy instead of modifying a
    // temporary file which its Archive Manager may delete after the editor exits.
    modal=NORMAL;pending=NO_ACTION;files["/tmp/.wyzar-archive-42-1/demo/hello.txt"]="temporary text";
    assert(load("/tmp/.wyzar-archive-42-1/demo/hello.txt")&&strstr(message,"Archive copy"));
    insert("!",1);save();assert(picker.window&&modal==SAVE_PATH&&picker.saving&&!strcmp(picker.directory,"/home")&&!strcmp(picker.filename,"hello.txt"));
    assert(!save_to(path)&&modified&&files[path]=="temporary text");
    assert(save_to("/home/exported-from-zip.txt")&&!modified&&files["/home/exported-from-zip.txt"]==text);
    assert(files["/tmp/.wyzar-archive-42-1/demo/hello.txt"]=="temporary text");
    history_checks();
    puts("Notepad editing, folder picking, ZIP-copy Save As, atomic-save failure, prompts, limits and rendering passed");
}
