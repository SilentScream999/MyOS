#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#define NATIVE_HOST_TEST
#include "../user/explorer.cpp"
#include "../src/core/text_clipboard.h"
#include "../src/drivers/scroll_accumulator.h"
#include "../src/core/file_exchange.h"
static FileExchange test_file_exchange{malloc,free};
static TextClipboard text_clipboard;

namespace fs=std::filesystem;
static fs::path sandbox;
static bool write_failure=false;
static bool create_failure=false;
static bool cross_volume_move=false;
static bool publish_failure=false,exchange_supported=true,flush_failure=false;
static int fail_flush_after=-1;
static std::string unreadable_folder,unremovable_file;
static std::string replace_on_consume;
static std::map<uint64_t,uint64_t> host_versions;
static bool grow_log_at_snapshot=false;
static int64_t eject_result=0;
static std::string ejected_path;
static uint64_t mount_generation=0;
static unsigned spawned=0,presents=0;
static unsigned metadata_reads=0,camera_file_stats=0;
static unsigned partial_presents=0;
static bool publication_failure=false,favourites_save_failure=false;
static std::vector<uint32_t> published_pixels;
static uint64_t damage_x,damage_y,damage_w,damage_h;
static std::string opened_document,opened_app;
static bool launch_failure=false;
static unsigned virtual_count=0,virtual_hidden=0,virtual_revision=0,virtual_reads=0;
static int virtual_read_error=-1;
static std::string resolve(uint64_t value) { return sandbox.string()+(const char*)value; }
static uint64_t native_call(uint64_t n,uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e) {
    switch(n){
    case FILE_EXCHANGE_SYSCALL:return test_file_exchange.call((int)a,(unsigned)b,*(FileExchangeRequest*)c);
    case 0:return read((int)a,(void*)b,c);
    case 1:return write_failure?(uint64_t)-1:write((int)a,(void*)b,c);
    case 2:{if(create_failure&&(b&0x40))return -1;int flags=(int)b;
#ifdef _WIN32
        // Native ABI flags follow Linux values; translate for the Windows host.
        flags=O_BINARY|((b&3)==2?O_RDWR:(b&3)==1?O_WRONLY:O_RDONLY);
        if(b&0x40)flags|=O_CREAT;if(b&0x80)flags|=O_EXCL;
        if(b&0x200)flags|=O_TRUNC;if(b&0x400)flags|=O_APPEND;
#endif
        return open(resolve(a).c_str(),flags,0644);}
    case 3:return close((int)a);
    case 4:{
        if(!strcmp((const char*)a,"/mnt/Camera/sample.wiz"))++camera_file_stats;
        if(virtual_count&&(!strcmp((char*)a,"/virtual-many")||!strncmp((char*)a,"/virtual-many/entry-",20)||!strncmp((char*)a,"/virtual-many/.hidden-",22))){
            auto& info=*(file_info*)b;info={};info.type=!strcmp((char*)a,"/virtual-many")?2:1;
            unsigned id=info.type==1?(unsigned)strtoul(strrchr((char*)a,'-')+1,nullptr,10):0;info.size=info.type==1?id*3:0;
            info.modified.year=info.type==2?2026:2020+id%6;info.modified.month=info.modified.day=1;info.modified.second=info.type==2?virtual_revision:0;return 0;}
        struct stat st{};if(stat(resolve(a).c_str(),&st))return -1;
        auto* info=(file_info*)b;*info={};info->size=st.st_size;info->type=S_ISDIR(st.st_mode)?2:1;return 0;}
    case 137:{auto* info=(fs_info*)b;*info={};info->total_bytes=1024ull*1024*1024;info->free_bytes=512ull*1024*1024;strcpy(info->fs_type,"ext4");return 0;}
    case 8:return lseek((int)a,(off_t)b,(int)c);
    case 39:return 42;
    case 40:{if(unreadable_folder==(const char*)a)return -1;
        if(virtual_count&&!strcmp((char*)a,"/virtual-many")){++virtual_reads;if((int)b==virtual_read_error)return -1;if(b>=virtual_count)return 0;
            snprintf((char*)c,256,b<virtual_hidden?".hidden-%05llu":"entry-%05llu",(unsigned long long)(virtual_count-b-1));
            *(uint64_t*)d=(virtual_count-b-1)*3;*(uint64_t*)e=1;return 1;}
        std::error_code error;std::vector<fs::directory_entry> items;
        for(auto it=fs::directory_iterator(resolve(a),error);!error&&it!=fs::directory_iterator();it.increment(error))items.push_back(*it);
        if(error)return -1;if(b>=items.size())return 0;
        auto& item=items[b];std::strcpy((char*)c,item.path().filename().string().c_str());
        *(uint64_t*)e=item.is_directory()?2:1;*(uint64_t*)d=item.is_directory()?0:item.file_size();return 1;}
    case 236:{
        if(!a)return 1;
        if(strncmp((const char*)a,"/mnt/",5))return -2;
        ++metadata_reads;
        auto& result=*(DirectoryEntryInfo*)c;
        auto rc=native_call(40,a,b,(uint64_t)result.name,(uint64_t)&result.info.size,(uint64_t)&result.info.type);
        if(rc==1)result.info.modified={2026,12,7,10,30,0,0};
        return rc;
    }
    case 59:case 213:++spawned;return 100+spawned;
    case 216:opened_app=(char*)a;opened_document=(char*)b;return launch_failure?(uint64_t)-1:100+(++spawned);
    case 217:return a==0?text_clipboard.set((char*)b,c):a==1?text_clipboard.get((char*)b,c):-1;
    case 218:{static uint64_t tick=0;tick+=100;((ProcessMetadata*)d)->tick_ms=tick;return 0;}
    case 220:ejected_path=(const char*)a;return eject_result;
    case 221:{if(a==0)return mount_generation;
        if(a==3){std::vector<std::string> mounts={"/"};
            if(fs::is_directory(sandbox/"mnt"))for(auto& item:fs::directory_iterator(sandbox/"mnt"))if(item.is_directory())mounts.push_back("/mnt/"+item.path().filename().string());
            if(fs::is_directory(sandbox/"custom-volume"))mounts.push_back("/custom-volume");
            if(b>=mounts.size())return 0;strcpy((char*)c,mounts[b].c_str());return 1;}
        if(a==2){const char* path=(const char*)b;if(!fs::exists(resolve(b)))return -1;std::string mount="/";
            if(strncmp(path,"/mnt/",5)==0){const char* end=strchr(path+5,'/');mount=end?std::string(path,end):std::string(path);}
            if(strncmp(path,"/custom-volume",14)==0&&(path[14]==0||path[14]=='/'))mount="/custom-volume";
            strcpy((char*)c,mount.c_str());return 0;}
        const char* path=(const char*)b;
        return strncmp(path,"/mnt/",5)==0&&fs::is_directory(resolve(b))?1:0;}
    case 229:{
        if(a==3){if(publish_failure)return -1;std::error_code ec;fs::rename(resolve(b),resolve(c),ec);return ec?-1:0;}
        bool live_log=!strcmp((const char*)c,"/bootlog.txt")||!strcmp((const char*)c,"/run/boot.log");
        if(a==0&&live_log&&grow_log_at_snapshot){grow_log_at_snapshot=false;std::ofstream out(resolve(c),std::ios::app);out<<"before snapshot\n";}
        if(a==2&&replace_on_consume==(const char*)c){replace_on_consume.clear();fs::rename(resolve(c),resolve(c)+".old");std::ofstream out(resolve(c));out<<"NEW!";}
        struct stat opened{},named{};
        if(fstat((int)b,&opened)||stat(resolve(c).c_str(),&named)||opened.st_ino!=named.st_ino)return -1;
        uint64_t revision=live_log?FILE_SNAPSHOT_APPEND_ONLY:host_versions[(uint64_t)opened.st_ino];
        FileSnapshot state{(uint64_t)opened.st_ino,revision,(uint64_t)opened.st_size};
        if(a==0){*(FileSnapshot*)d=state;return 0;}
        auto expected=*(FileSnapshot*)d;
        if(state.identity!=expected.identity||state.revision!=expected.revision||
           (live_log?state.size<expected.size:state.size!=expected.size))return -1;
        if(a==1)return 0;
        if(live_log)return -1;
        close((int)b);if(unremovable_file==(const char*)c)return -2;return unlink(resolve(c).c_str())==0?0:-2;}
    case 74:
        if(fail_flush_after>0&&!--fail_flush_after){fail_flush_after=-1;return -1;}
        if(flush_failure)return -1;
#ifdef _WIN32
        return _commit((int)a);
#else
        return fsync((int)a);
#endif
    case 80:return fs::is_directory(resolve(a))?0:-1;
    case 82:{if(publish_failure&&strstr((const char*)a,".explorer-copy-"))return -1;
        if(!strcmp((const char*)a,"/bootlog.txt")||!strcmp((const char*)a,"/run/boot.log"))return -1;
        if(cross_volume_move&&!strstr((const char*)a,".explorer-copy-"))return -1;
        if(fs::exists(resolve(b)))return -1;std::error_code ec;fs::rename(resolve(a),resolve(b),ec);return ec?-1:0;}
    case 211:{if(!exchange_supported||publish_failure)return -1;
        auto first=resolve(a),second=resolve(b),tmp=first+".exchange";
        fs::rename(first,tmp);fs::rename(second,first);fs::rename(tmp,second);return 0;}
    case 83:{std::error_code ec;bool made=fs::create_directory(resolve(a),ec);return made&&!ec?0:-1;}
    case 84:return rmdir(resolve(a).c_str());
    case 87:if(unremovable_file==(const char*)a)return -1;return unlink(resolve(a).c_str());
    case 138:{if(favourites_save_failure)return -1;std::ofstream out(resolve(a),std::ios::binary);out.write((const char*)b,c);return out?0:-1;}
    case 201:++presents;return 0;
    case 222:
        if(publication_failure)return -1;
        published_pixels.assign(surface.pixels,surface.pixels+surface.w*surface.h);
        if(!b)++presents;return 0;
    case 204:assert(d>0&&e>0&&b+d<=(uint64_t)surface.w&&c+e<=(uint64_t)surface.h);
        damage_x=b;damage_y=c;damage_w=d;damage_h=e;++partial_presents;return 0;
    default:return -1;
    }
}
static void put(const char* path,const std::string& text) {
    std::string full=sandbox.string()+path;{std::ofstream out(full,std::ios::binary);out<<text;}
    struct stat info{};assert(stat(full.c_str(),&info)==0);++host_versions[(uint64_t)info.st_ino];
}
static std::string get(const char* path) { std::ifstream in(sandbox.string()+path,std::ios::binary);return std::string(std::istreambuf_iterator<char>(in),{}); }
static void settle_listing(){unsigned steps=0;while(listing.active){if(++steps==100000)fprintf(stderr,"Listing stuck at %s dialog=%d batch=%d zip=%d search=%d index=%llu\n",current_dir,dialog,batch.active,zip_writer.active(),listing.search,(unsigned long long)listing.index);assert(steps<100000);advance_listing();}}
// Operation fixtures wait for the asynchronous browser, while dedicated paging
// checks below drive individual steps and cancellation explicitly.
static bool navigate_ready(const char* path,bool remember=true){bool ok=navigate(path,remember);settle_listing();return ok;}
static void load_directory_ready(){load_directory();settle_listing();}
static void choose_sort_ready(SortColumn column){choose_sort(column);settle_listing();}
#define navigate navigate_ready
#define load_directory load_directory_ready
#define choose_sort choose_sort_ready
static void choose(const char* name) {
    settle_listing();
    for(int i=0;i<entry_count;++i)if(!std::strcmp(entries[i].name,name)){select_row(i);return;}
    start_listing();settle_listing();
    for(unsigned page=0;page<10000;++page){
        for(int i=0;i<entry_count;++i)if(!std::strcmp(entries[i].name,name)){select_row(i);return;}
        if(!listing.has_next)break;change_page(false);settle_listing();
    }
    fprintf(stderr,"Missing entry %s in %s (%d shown / %llu total)\n",name,current_dir,entry_count,(unsigned long long)listing.total);
    assert(false&&"missing explorer entry");
}
static void complete_transfer() {
    unsigned steps=0;
    while(file_import.active||selection_job.active||transfer.active||(batch.active&&dialog==TRANSFER)){assert(++steps<100000);advance_file_import();advance_selection_job();advance_transfer();}
    if(dialog==TRANSFER||dialog==ERROR_ITEM)cancel_transfer();
    settle_listing();
}
static void press_key(unsigned k,unsigned mods=0){handle_event({5,0,0,k,mods,0});}
static void paged_checks(const char* output);
static void enhancement_checks(const char* output);
static void polish_checks(const char* output);
int main(int argc,char** argv) {
    assert(argc==3);sandbox=fs::absolute(argv[1]);
    fs::create_directories(sandbox/"home/destination");fs::create_directories(sandbox/"home/zFolder");
    fs::create_directories(sandbox/"home/Applications");
    put("/home/zeta.txt","hello explorer\n");put("/home/alpha.bin",std::string("a\0b",3));
    put("/home/.hidden","hidden");put("/home/large.txt",std::string(9001,'X'));put("/home/empty.txt","");
    assert(navigate("/home"));assert(entries[0].type==2);assert(entry_count==7);
    assert(!navigate("/missing"));assert(!std::strcmp(current_dir,"/home"));
    assert(!navigate(std::string(300,'x').c_str()));assert(!valid_filename(".."));assert(!valid_filename("a/b"));
    assert(navigate("destination"));history_step(-1);assert(!std::strcmp(current_dir,"/home"));
    history_step(1);assert(!std::strcmp(current_dir,"/home/destination"));navigate("..");
    begin_dialog(NEW_FOLDER);native_copy(edit_text,256,"New folder");commit_dialog();assert(fs::is_directory(sandbox/"home/New folder"));
    begin_dialog(NEW_FILE);native_copy(edit_text,256,"note.txt");commit_dialog();assert(fs::exists(sandbox/"home/note.txt"));
    put("/home/note.txt","do not overwrite");begin_dialog(NEW_FILE);native_copy(edit_text,256,"note.txt");commit_dialog();
    assert(dialog==NEW_FILE&&get("/home/note.txt")=="do not overwrite");dialog=NONE;load_directory();
    choose("note.txt");begin_dialog(RENAME);native_copy(edit_text,256,"renamed.txt");commit_dialog();
    assert(get("/home/renamed.txt")=="do not overwrite"&&!fs::exists(sandbox/"home/note.txt"));
    choose("large.txt");copy_selection(false);navigate("destination");paste_selection();complete_transfer();
    assert(get("/home/destination/large.txt")==std::string(9001,'X'));paste_selection();
    assert(dialog==CONFLICT&&!transfer.active);
    handle_event({5,0,0,27,0,0});assert(dialog==NONE&&!batch.active);
    assert(get("/home/destination/large.txt")==std::string(9001,'X'));
    navigate("/home");choose("empty.txt");copy_selection(false);navigate("destination");paste_selection();complete_transfer();
    assert(fs::exists(sandbox/"home/destination/empty.txt"));
    navigate("/home");choose("zeta.txt");copy_selection(false);navigate("destination");write_failure=true;paste_selection();complete_transfer();write_failure=false;
    assert(!fs::exists(sandbox/"home/destination/zeta.txt")&&get("/home/zeta.txt")=="hello explorer\n");
    for(auto& item:fs::directory_iterator(sandbox/"home/destination"))assert(item.path().filename().string().find(".explorer-copy-")!=0);
    navigate("/home");choose("renamed.txt");copy_selection(true);navigate("destination");paste_selection();complete_transfer();
    assert(!fs::exists(sandbox/"home/renamed.txt")&&get("/home/destination/renamed.txt")=="do not overwrite");
    choose("renamed.txt");begin_dialog(DELETE_FOREVER);assert(fs::exists(sandbox/"home/destination/renamed.txt"));commit_dialog();
    assert(!fs::exists(sandbox/"home/destination/renamed.txt"));
    navigate("/home");choose("destination");begin_dialog(DELETE_FOREVER);
    handle_event({5,0,0,27,0,0});assert(dialog==NONE&&fs::exists(sandbox/"home/destination/large.txt"));
    choose("New folder");begin_dialog(DELETE_FOREVER);commit_dialog();complete_transfer();assert(!fs::exists(sandbox/"home/New folder"));
    choose("zeta.txt");open_selected();assert(dialog==NONE&&opened_document=="/home/zeta.txt"&&opened_app=="/bin/notepad.wiz");
    choose("alpha.bin");open_selected();assert(dialog==PREVIEW&&std::strstr(dialog_text,"binary content"));dialog=NONE;
    put("/home/demo.wiz","fake executable");load_directory();choose("demo.wiz");open_selected();assert(spawned==2);
    choose("alpha.bin");int menu_row=selected;
    handle_event({1,WIDTH-30,LIST_TOP+menu_row*ROW+8,2,0,0});assert(context_open&&selected==menu_row&&context_x+180<=WIDTH&&context_y+CONTEXT_HEIGHT<=HEIGHT-36);
    handle_event({1,context_x+30,context_y+44,1,0,0});assert(dialog==OPEN_WITH&&!context_open);
    handle_event({5,0,0,'\n',0,0});assert(dialog==NONE&&opened_document=="/home/alpha.bin");
    choose_open_with();launch_failure=true;handle_event({5,0,0,'\n',0,0});assert(dialog==OPEN_WITH);launch_failure=false;
    handle_event({5,0,0,27,0,0});assert(dialog==NONE);
    choose("destination");choose_open_with();assert(dialog==NONE);
    put("/home/photo.PNG","fixture");load_directory();choose("photo.PNG");open_selected();
    assert(dialog==NONE&&opened_document=="/home/photo.PNG"&&opened_app=="/bin/image_viewer.wiz");
    choose_open_with();launch_failure=true;handle_event({5,0,0,'\n',0,0});assert(dialog==OPEN_WITH);launch_failure=false;
    handle_event({5,0,0,'i',0,0});assert(dialog==NONE&&opened_app=="/bin/image_viewer.wiz");
    assert(image_document("photo.JPEG")&&image_document("photo.jpg")&&!image_document("photo.png.txt"));
    put("/home/track.MP3","fixture");load_directory();choose("track.MP3");open_selected();
    assert(dialog==NONE&&opened_document=="/home/track.MP3"&&opened_app=="/bin/music_player.wiz");
    choose_open_with();launch_failure=true;handle_event({5,0,0,'\n',0,0});assert(dialog==OPEN_WITH);launch_failure=false;
    handle_event({5,0,0,'m',0,0});assert(dialog==NONE&&opened_app=="/bin/music_player.wiz");
    put("/home/clip.MP4","fixture");load_directory();choose("clip.MP4");open_selected();
    assert(opened_app=="/bin/video_player.wiz"&&opened_document=="/home/clip.MP4");
    choose_open_with();assert(recommended_open_choice()==4&&open_choice==4);
    handle_event({5,0,0,27,0,0});
    fs::remove(sandbox/"home/clip.MP4");load_directory();
    put("/home/bundle.ZIP","fixture");load_directory();choose("bundle.ZIP");open_selected();
    assert(dialog==NONE&&opened_document=="/home/bundle.ZIP"&&opened_app=="/bin/archive_manager.wiz");
    launch_failure=true;open_selected();assert(strstr(status_line,"Archive Manager"));launch_failure=false;

    // Path text is shared independently of file-copy state, including spaces.
    choose("zeta.txt");copy_selection(false);std::string file_copy=clipboard;
    handle_event({1,WIDTH-50,LIST_TOP+selected*ROW+8,2,0,0});assert(context_open);
    handle_event({1,context_x+25,context_y+6+4*31+12,1,0,0});assert(!context_open&&!strcmp(text_clipboard.data(),"/home/zeta.txt"));
    assert(file_copy==clipboard&&!clipboard_cut);
    choose("destination");handle_event({5,0,0,'C',3,0});assert(!strcmp(text_clipboard.data(),"/home/destination"));
    assert(navigate("/home/destination"));
    handle_event({5,0,0,'v',WIN_MOD_CTRL|WIN_MOD_TEXT_PASTE,0});
    assert(!fs::exists(sandbox/"home/destination/zeta.txt"));
    assert(navigate("/home"));
    handle_event({5,0,0,'l',1,0});handle_event({5,0,0,'v',WIN_MOD_CTRL|WIN_MOD_TEXT_PASTE,0});
    assert(!strcmp(address,"/home/destination"));
    handle_event({5,0,0,27,0,0});
    put("/home/name with spaces.txt","");load_directory();choose("name with spaces.txt");copy_as_path();
    assert(!strcmp(text_clipboard.data(),"/home/name with spaces.txt"));
    selected=-1;copy_as_path();assert(!strcmp(text_clipboard.data(),"/home/name with spaces.txt"));
    show_hidden=true;load_directory();choose(".hidden");show_hidden=false;load_directory();
    fs::create_directories(sandbox/"many");for(int i=0;i<513;++i)put(("/many/file"+std::to_string(i)).c_str(),"");
    navigate("/many");assert(entry_count==512&&!listing_truncated&&listing.has_next&&listing.total==513);select_row(511);assert(scroll_row==512-VISIBLE);
    navigate("/home");choose("destination");int row=selected;
    handle_event({1,220,LIST_TOP+row*ROW+10,1,0,0});++frame;
    handle_event({1,220,LIST_TOP+row*ROW+10,1,0,0});assert(!std::strcmp(current_dir,"/home/destination"));
    navigate("/home");choose("demo.wiz");handle_event({3,150,26,0,0,0});
    std::vector<uint32_t> pixels(WIDTH*HEIGHT);surface={pixels.data(),WIDTH,HEIGHT};render();assert(presents==1);
    std::ofstream image(argv[2],std::ios::binary);image<<"P6\n"<<WIDTH<<" "<<HEIGHT<<"\n255\n";
    for(uint32_t p:pixels){char rgb[]={(char)(p>>16),(char)(p>>8),(char)p};image.write(rgb,3);}
    choose("alpha.bin");handle_event({1,WIDTH-15,HEIGHT-48,2,0,0});assert(!context_open);
    handle_event({1,WIDTH-50,LIST_TOP+selected*ROW+8,2,0,0});assert(context_open);render();
    handle_event({5,0,0,27,0,0});assert(!context_open);
    choose_open_with();render();dialog=NONE;
    for(auto size: {std::pair{600,360},std::pair{1200,720},std::pair{860,560}}){
        layout(size.first,size.second);pixels.assign(WIDTH*HEIGHT,0);surface={pixels.data(),WIDTH,HEIGHT};
        for(int i=4;i<BUTTON_COUNT;++i)if(button_visible(i))assert(buttons[i].x>=SIDE&&buttons[i].x+buttons[i].w<=WIDTH-16);
        assert(VISIBLE>0&&LIST_TOP==138&&LIST_TOP+VISIBLE*ROW<=HEIGHT-36);render();
        for(int id=4;id<BUTTON_COUNT;++id)if(button_available(id)){
            if(button_visible(id))assert(buttons[id].y==62&&buttons[id].x+buttons[id].w<more_x());
            else {bool found=false;for(int row=0;row<overflow_count();++row)if(overflow_id(row)==id)found=true;assert(found);}}
        handle_event({1,more_x()+16,76,1,0,0});assert(toolbar_more);render();
        handle_event({5,0,0,27,0,0});assert(!toolbar_more);

        begin_dialog(NEW_FOLDER);render();dialog=NONE;
    }
    address_edit=true;edit_replace=true;native_copy(address,sizeof(address),"abcd");
    handle_event({5,0,0,0x1044,0,0});handle_event({5,0,0,0x1043,0,0});
    handle_event({5,0,0,'X',0,0});assert(!strcmp(address,"aXbcd"));
    handle_event({5,0,0,8,0,0});assert(!strcmp(address,"abcd"));
    handle_event({5,0,0,'a',1,0});handle_event({5,0,0,'Z',0,0});assert(!strcmp(address,"Z"));
    // Clicking the address bar and leaving it idle must not redraw Explorer
    // on each caret blink. The live loop uses the same render_frame function.
    window_id=1;
    int first_glyph=ui_font_glyph(ui_font_for_pixels(14),'a')->advance;
    address_edit=false;native_copy(address,sizeof(address),"abcd");render();
    auto repaint=[&](NativeEvent event,uint64_t x,uint64_t y,uint64_t w,uint64_t h){
        auto before=pixels;
        unsigned full=presents,partial=partial_presents;
        handle_event(event);render_frame();
        assert(presents==full&&partial_presents==partial+1);
        assert(damage_x==x&&damage_y==y&&damage_w==w&&damage_h==h);
        assert(pixels!=before);
        for(unsigned i=0;i<pixels.size();++i)
            if(i%WIDTH<x||i%WIDTH>=x+w||i/WIDTH<y||i/WIDTH>=y+h)assert(pixels[i]==before[i]);
    };
    uint64_t address_w=address_right()-ADDRESS_X;
    uint64_t text_h=ui_font_for_pixels(14)->height;
    repaint({1,ADDRESS_TEXT_X+first_glyph,24,1,0,0},ADDRESS_X,ADDRESS_Y,address_w,ADDRESS_H);
    assert(address_edit&&address_input.position==1&&address_input.anchor==1);
    handle_event({5,0,0,'X',0,0});render_frame();assert(!strcmp(address,"aXbcd"));
    repaint({1,ADDRESS_TEXT_X,24,1,0,0},ADDRESS_TEXT_X,18,address_right()-12-ADDRESS_TEXT_X,text_h);
    frame=100;repaint({1,220,24,1,0,0},ADDRESS_TEXT_X,18,address_right()-12-ADDRESS_TEXT_X,text_h);
    assert(address_input.position==5);
    unsigned full_before=presents,partial_before=partial_presents;auto visible_pixels=pixels;
    for(frame=101;frame<=160;++frame)render_frame();
    assert(!dirty&&presents==full_before&&partial_presents==partial_before+2);
    assert(pixels==visible_pixels);
    assert(damage_w==text_caret_width);
    auto edit_frame=[&](uint32_t key,uint32_t mods,uint64_t x,uint64_t y,uint64_t w){
        repaint({5,0,0,key,mods,0},x,y,w,text_h);
    };
    edit_frame('q',0,168,18,address_right()-12-168);assert(!strcmp(address,"aXbcdq"));
    edit_frame(0x1044,2,168,18,address_right()-12-168);
    handle_event({5,0,0,'c',1,0});assert(!strcmp(text_clipboard.data(),"q"));
    edit_frame('x',1,168,18,address_right()-12-168);assert(!strcmp(address,"aXbcd"));
    full_before=presents;partial_before=partial_presents;
    handle_event({5,0,0,0x203a,0,0});render_frame();
    assert(presents==full_before&&partial_presents==partial_before);
    repaint({5,0,0,27,0,0},ADDRESS_X,ADDRESS_Y,address_w,ADDRESS_H);
    // Moving from a toolbar button and clicking the address bar in one frame
    // updates the former button, its status hint, and the newly focused field.
    handle_event({3,130,26,0,0,0});render_frame();
    full_before=presents;partial_before=partial_presents;
    handle_event({3,220,24,0,0,0});handle_event({1,220,24,1,0,0});render_frame();
    assert(presents==full_before&&partial_presents==partial_before+3);
    auto partial_pixels=pixels;render();assert(pixels==partial_pixels);
    repaint({5,0,0,27,0,0},ADDRESS_X,ADDRESS_Y,address_w,ADDRESS_H);
    full_before=presents;partial_before=partial_presents;
    for(;frame<221;++frame)render_frame();
    assert(presents==full_before&&partial_presents==partial_before);
    begin_dialog(NEW_FOLDER);render_frame();
    edit_frame('n',0,(WIDTH-480)/2+30,(HEIGHT-202)/2+65,420);assert(!strcmp(edit_text,"n"));
    repaint({1,(WIDTH-480)/2+DIALOG_TEXT_INSET,(HEIGHT-202)/2+68,1,0,0},
            (WIDTH-480)/2+DIALOG_TEXT_INSET,(HEIGHT-202)/2+65,420,text_h);
    edit_frame('i',0,(WIDTH-480)/2+30,(HEIGHT-202)/2+65,420);assert(!strcmp(edit_text,"in"));
    dialog=NONE;address_edit=false;
    put("/home/cancel.bin",std::string(200000,'C'));navigate("/home");choose("cancel.bin");
    copy_selection(false);navigate("destination");paste_selection();
    assert(transfer.active&&dialog==TRANSFER&&transfer.done==0);
    render();advance_transfer();assert(transfer.active&&transfer.done==65536);
    render();
    {
        std::ofstream popup(std::string(argv[2])+".transfer.ppm",std::ios::binary);
        popup<<"P6\n"<<WIDTH<<" "<<HEIGHT<<"\n255\n";
        for(uint32_t pixel:pixels){char rgb[]={(char)(pixel>>16),(char)(pixel>>8),(char)pixel};popup.write(rgb,3);}
    }
    handle_event({5,0,0,27,0,0});
    assert(!transfer.active&&!fs::exists(sandbox/"home/destination/cancel.bin"));
    assert(get("/home/cancel.bin")==std::string(200000,'C'));
    for(auto& item:fs::directory_iterator(sandbox/"home/destination"))assert(item.path().filename().string().find(".explorer-copy-")!=0);
    cancel_transfer();paste_selection();while(transfer.active)advance_transfer();
    assert(dialog==NONE&&transfer.success);
    assert(get("/home/destination/cancel.bin")==std::string(200000,'C'));
    put("/home/move.bin",std::string(90000,'M'));navigate("/home");choose("move.bin");
    copy_selection(true);navigate("destination");cross_volume_move=true;paste_selection();
    assert(transfer.active&&fs::exists(sandbox/"home/move.bin"));
    complete_transfer();cross_volume_move=false;
    assert(!fs::exists(sandbox/"home/move.bin")&&get("/home/destination/move.bin")==std::string(90000,'M'));
    put("/home/create-fail.txt","source");navigate("/home");choose("create-fail.txt");
    copy_selection(false);navigate("destination");create_failure=true;paste_selection();create_failure=false;
    assert(dialog==ERROR_ITEM&&!transfer.active&&!transfer.success&&strstr(transfer.message,"Cannot create"));
    assert(!fs::exists(sandbox/"home/destination/create-fail.txt"));complete_transfer();
    fs::create_directories(sandbox/"mnt/Camera");navigate("/mnt");choose("Camera");
    assert(button_enabled(14));eject_result=-2;button_action(14);
    assert(ejected_path=="/mnt/Camera"&&strstr(status_line,"busy"));
    eject_result=0;button_action(14);assert(strstr(status_line,"You can remove"));
    navigate("/mnt/Camera");eject_result=1;button_action(14);
    assert(!strcmp(current_dir,"/mnt")&&strstr(status_line,"no explicit"));
    navigate("/home");choose("zeta.txt");
    fs::create_directories(sandbox/"mnt/TRAVEL");++mount_generation;frame+=31;poll_storage_changes();
    assert(drive_count==2&&selected>=0&&!strcmp(entries[selected].name,"zeta.txt"));
    navigate("/mnt");choose("TRAVEL");open_selected();assert(current_external&&!strcmp(current_dir,"/mnt/TRAVEL"));
    fs::remove(sandbox/"mnt/TRAVEL");++mount_generation;frame+=31;poll_storage_changes();
    assert(!strcmp(current_dir,"/mnt")&&drive_count==1&&!listing_error);
    fs::create_directories(sandbox/"mnt/BACKUP");++mount_generation;address_edit=true;
    frame+=31;poll_storage_changes();assert(drive_count==1&&address_edit);
    address_edit=false;frame+=31;poll_storage_changes();assert(drive_count==2);
    assert(icon_only(7)&&buttons[7].w==32&&!icon_only(14)&&!strcmp(buttons[14].label,"Eject"));
    handle_event({3,buttons[7].x+8,buttons[7].y+8,0,0,0});render_frame();
    assert(hovered_button==7);
    put("/mnt/Camera/sample.wiz","preview");
    unsigned reads_before=metadata_reads,stats_before=camera_file_stats;
    navigate("/mnt/Camera");settle_listing();choose("sample.wiz");
    assert(metadata_reads>reads_before&&camera_file_stats==stats_before);
    assert(entries[selected].modified.year==2026);
    copy_selection(false);
    handle_event({3,buttons[9].x+8,buttons[9].y+8,0,0,0});render_frame();
    {
        std::ofstream snapshot(std::string(argv[2])+".drives.ppm",std::ios::binary);
        snapshot<<"P6\n"<<WIDTH<<" "<<HEIGHT<<"\n255\n";
        for(uint32_t pixel:pixels){char rgb[]={(char)(pixel>>16),(char)(pixel>>8),(char)pixel};snapshot.write(rgb,3);}
    }
    navigate("/mnt");choose("Camera");hovered_button=-1;render();
    assert(entries[selected].external_drive);
    {
        std::ofstream snapshot(std::string(argv[2])+".disks.ppm",std::ios::binary);
        snapshot<<"P6\n"<<WIDTH<<" "<<HEIGHT<<"\n255\n";
        for(uint32_t pixel:pixels){char rgb[]={(char)(pixel>>16),(char)(pixel>>8),(char)pixel};snapshot.write(rgb,3);}
    }
    int camera_row=-1;for(int i=0;i<drive_count;++i)if(!strcmp(drives[i].name,"Camera"))camera_row=i;
    assert(camera_row>=0&&camera_row<visible_drives());
    int disclosure_y=101+5*place_step+place_height()/2;
    handle_event({1,23,disclosure_y,1,0,0});assert(!devices_expanded&&visible_drives()==0);
    assert(!strcmp(current_dir,"/mnt"));
    ++mount_generation;frame+=31;poll_storage_changes();assert(!devices_expanded&&drive_count==2);
    handle_event({1,DRIVE_TEXT_X+5,drive_sidebar_top()+DRIVE_ROW/2,1,0,0});
    assert(!strcmp(current_dir,"/mnt"));render();
    {
        std::ofstream snapshot(std::string(argv[2])+".collapsed.ppm",std::ios::binary);
        snapshot<<"P6\n"<<WIDTH<<" "<<HEIGHT<<"\n255\n";
        for(uint32_t pixel:pixels){char rgb[]={(char)(pixel>>16),(char)(pixel>>8),(char)pixel};snapshot.write(rgb,3);}
    }
    handle_event({1,60,disclosure_y,1,0,0});assert(!devices_expanded&&!strcmp(current_dir,"/mnt"));
    handle_event({1,23,disclosure_y,1,0,0});assert(devices_expanded&&visible_drives()==2);
    press_key(0x203f);assert(side_key==0);
    for(int i=0;i<6+camera_row;++i)press_key(0x1042);
    assert(side_key==6+camera_row);press_key(13);assert(!strcmp(current_dir,"/mnt/Camera"));
    navigate("/mnt");settle_listing();
    handle_event({1,DRIVE_TEXT_X+5,drive_sidebar_top()+camera_row*DRIVE_ROW+DRIVE_ROW/2,1,0,0});
    assert(!strcmp(current_dir,"/mnt/Camera"));
    layout(600,360);pixels.assign(WIDTH*HEIGHT,0);surface={pixels.data(),WIDTH,HEIGHT};render();
    assert(drive_sidebar_top()+DRIVE_ROW<=HEIGHT-36);
    handle_event({1,DRIVE_TEXT_X+5,drive_sidebar_top()+DRIVE_ROW/2,1,0,0});
    assert(!strcmp(current_dir,"/mnt"));
    drive_count=1;layout_sidebar();assert(visible_drives()==1&&drive_sidebar_top()+DRIVE_ROW<=HEIGHT-36);
    auto previous_publication=published_pixels;
    publication_failure=true;dirty=true;render_frame();assert(dirty);
    assert(published_pixels==previous_publication);
    publication_failure=false;render_frame();assert(!dirty);
    assert(published_pixels==pixels);
    // Multi-selection uses the actual mouse/keyboard path, including right-click
    // preservation and range extension after scrolling.
    fs::create_directories(sandbox/"batchsrc");fs::create_directories(sandbox/"batchdest");
    put("/batchsrc/a.txt","new A");put("/batchsrc/b.txt","new B");put("/batchsrc/c.txt","new C");
    navigate("/batchsrc");
    auto click_row=[&](int i,uint32_t mods=0,unsigned button=1){
        handle_event({1,SIDE+75,LIST_TOP+(i-scroll_row)*ROW+8,button,mods,0});if(button==1)handle_event({2,SIDE+75,LIST_TOP+(i-scroll_row)*ROW+8,button,mods,0});++frame;
    };
    click_row(0);click_row(2,WIN_MOD_CTRL);assert(selection_count()==2&&selection[0]&&selection[2]);
    click_row(2,WIN_MOD_CTRL);assert(selection_count()==1&&selection[0]);
    click_row(0);click_row(2,WIN_MOD_SHIFT);assert(selection_count()==3);
    click_row(1,0,2);assert(context_open&&selection_count()==3);
    handle_event({5,0,0,27,0,0});assert(!context_open);
    copy_as_path();assert(!strcmp(text_clipboard.data(),"/batchsrc/a.txt\n/batchsrc/b.txt\n/batchsrc/c.txt"));
    begin_dialog(RENAME);assert(dialog==NONE); // Single-item actions stay explicit.
    handle_event({5,0,0,'c',WIN_MOD_CTRL,0});assert(clipboard_count==3);
    navigate("/batchdest");paste_selection();complete_transfer();
    assert(get("/batchdest/a.txt")=="new A"&&get("/batchdest/b.txt")=="new B"&&get("/batchdest/c.txt")=="new C");
    // Replace-all only applies to this paste, and the old contents remain until
    // a complete, flushed replacement is ready.
    put("/batchdest/a.txt","old A");put("/batchdest/b.txt","old B");
    paste_selection();assert(dialog==CONFLICT&&!batch.apply_all);
    for(auto size:{std::pair{600,360},std::pair{860,560}}){
        layout(size.first,size.second);pixels.assign(WIDTH*HEIGHT,0);surface={pixels.data(),WIDTH,HEIGHT};render();
    }
    {
        std::ofstream snapshot(std::string(argv[2])+".conflict.ppm",std::ios::binary);
        snapshot<<"P6\n"<<WIDTH<<" "<<HEIGHT<<"\n255\n";
        for(uint32_t pixel:pixels){char rgb[]={(char)(pixel>>16),(char)(pixel>>8),(char)pixel};snapshot.write(rgb,3);}
    }
    handle_event({5,0,0,' ',0,0});handle_event({5,0,0,'r',0,0});
    assert(transfer.active&&get("/batchdest/a.txt")=="old A");complete_transfer();
    assert(get("/batchdest/a.txt")=="new A"&&get("/batchdest/b.txt")=="new B");
    paste_selection();assert(dialog==CONFLICT&&!batch.apply_all);
    int conflict_left=(WIDTH-520)/2,conflict_top=(HEIGHT-250)/2;
    handle_event({1,conflict_left+30,conflict_top+132,1,0,0});assert(batch.apply_all);
    handle_event({1,conflict_left+200,conflict_top+206,1,0,0});complete_transfer();
    assert(get("/batchdest/a (1).txt")=="new A"&&get("/batchdest/b (1).txt")=="new B"&&get("/batchdest/c (1).txt")=="new C");
    paste_selection();handle_event({5,0,0,' ',0,0});handle_event({5,0,0,'n',0,0});complete_transfer();
    assert(get("/batchdest/a (2).txt")=="new A");
    // Cancelling a later conflict retains completed work and stops later files.
    fs::remove(sandbox/"batchdest/a.txt");paste_selection();
    advance_transfer();advance_transfer();assert(dialog==CONFLICT&&get("/batchdest/a.txt")=="new A");
    handle_event({5,0,0,27,0,0});assert(!batch.active&&dialog==NONE);
    // Failed and cancelled replacements preserve both the source and old target.
    navigate("/batchsrc");choose("a.txt");copy_selection(true);navigate("/batchdest");
    put("/batchdest/a.txt","keep original");paste_selection();resolve_conflict(1);
    write_failure=true;complete_transfer();write_failure=false;
    assert(get("/batchdest/a.txt")=="keep original"&&get("/batchsrc/a.txt")=="new A");
    paste_selection();resolve_conflict(1);flush_failure=true;complete_transfer();flush_failure=false;
    assert(get("/batchdest/a.txt")=="keep original"&&get("/batchsrc/a.txt")=="new A");
    paste_selection();resolve_conflict(1);cancel_transfer();
    assert(get("/batchdest/a.txt")=="keep original"&&get("/batchsrc/a.txt")=="new A");
    paste_selection();resolve_conflict(1);publish_failure=true;complete_transfer();publish_failure=false;
    assert(get("/batchdest/a.txt")=="keep original"&&get("/batchsrc/a.txt")=="new A");
    // Exercise the backup/restore fallback used by filesystems without exchange.
    exchange_supported=false;paste_selection();resolve_conflict(1);complete_transfer();exchange_supported=true;
    assert(get("/batchdest/a.txt")=="new A"&&!fs::exists(sandbox/"batchsrc/a.txt"));
    navigate("/batchsrc");choose("b.txt");copy_selection(false);navigate("/batchdest");
    put("/batchdest/b.txt","old B");exchange_supported=false;paste_selection();resolve_conflict(1);
    publish_failure=true;complete_transfer();publish_failure=false;exchange_supported=true;
    assert(get("/batchdest/b.txt")=="old B"&&get("/batchsrc/b.txt")=="new B");
    for(auto& item:fs::directory_iterator(sandbox/"batchdest"))assert(item.path().filename().string()[0]!='.');
    // Cutting several files removes only completed sources; same-directory copy
    // can keep both while same-directory replacement is refused.
    navigate("/batchsrc");handle_event({5,0,0,'a',WIN_MOD_CTRL,0});assert(selection_count()==2);
    handle_event({5,0,0,'x',WIN_MOD_CTRL,0});navigate("/batchdest");paste_selection();
    handle_event({5,0,0,' ',0,0});resolve_conflict(2);complete_transfer();
    assert(!fs::exists(sandbox/"batchsrc/b.txt")&&!fs::exists(sandbox/"batchsrc/c.txt")&&clipboard_count==0);
    navigate("/batchdest");choose("a.txt");copy_selection(false);paste_selection();resolve_conflict(1);complete_transfer();
    assert(get("/batchdest/a.txt")=="new A");
    paste_selection();resolve_conflict(2);complete_transfer();assert(get("/batchdest/a (3).txt")=="new A");
    navigate("/batchsrc");put("/batchsrc/delete-a","A");put("/batchsrc/delete-b","B");
    fs::create_directory(sandbox/"batchsrc/empty-folder");load_directory();
    handle_event({5,0,0,'a',WIN_MOD_CTRL,0});assert(selection_count()==3);
    handle_event({5,0,0,0x1102,WIN_MOD_SHIFT,0});assert(dialog==DELETE_FOREVER);
    handle_event({5,0,0,27,0,0});assert(fs::exists(sandbox/"batchsrc/delete-a"));
    begin_dialog(DELETE_FOREVER);commit_dialog();complete_transfer();assert(fs::is_empty(sandbox/"batchsrc"));
    // Trees include empty and hidden folders/files and are independent of the
    // browser's visible-entry limit. Existing folders merge without deletion.
    fs::create_directories(sandbox/"trees/album.data/nested/empty");
    fs::create_directories(sandbox/"trees/album.data/.private");
    put("/trees/album.data/top.txt","top");put("/trees/album.data/nested/photo.txt","new photo");
    put("/trees/album.data/.private/.secret","secret");
    fs::create_directories(sandbox/"tree-dest/album.data/nested");
    put("/tree-dest/album.data/untouched.txt","keep extra");
    put("/tree-dest/album.data/nested/photo.txt","old photo");
    navigate("/trees");choose("album.data");copy_selection(false);navigate("/tree-dest");paste_selection();
    complete_transfer();assert(dialog==CONFLICT&&tree.depth==2);
    assert(!strcmp(transfer.destination,"/tree-dest/album.data/nested/photo.txt"));
    resolve_conflict(1);complete_transfer();
    assert(dialog==NONE&&get("/tree-dest/album.data/nested/photo.txt")=="new photo");
    assert(get("/tree-dest/album.data/untouched.txt")=="keep extra");
    assert(get("/tree-dest/album.data/.private/.secret")=="secret");
    assert(fs::is_directory(sandbox/"tree-dest/album.data/nested/empty"));
    assert(get("/trees/album.data/nested/photo.txt")=="new photo");
    // A fresh paste forgets its policy; rename-all applies to collisions across
    // multiple nesting levels while keeping the destination folder structure.
    paste_selection();complete_transfer();assert(dialog==CONFLICT&&!batch.apply_all);
    batch.apply_all=true;resolve_conflict(2);complete_transfer();
    assert(get("/tree-dest/album.data/top (1).txt")=="top");
    assert(get("/tree-dest/album.data/nested/photo (1).txt")=="new photo");
    assert(get("/tree-dest/album.data/.private/.secret (1)")=="secret");
    navigate("/trees");paste_selection();complete_transfer();assert(dialog==CONFLICT);resolve_conflict(2);complete_transfer();
    assert(get("/trees/album.data (1)/nested/photo.txt")=="new photo");
    assert(!fs::exists(sandbox/"trees/album (1).data"));
    // Self/descendant destinations fail before creating anything, for both
    // Copy and Cut. Similar sibling prefixes remain valid destinations.
    choose("album.data");copy_selection(false);navigate("/trees/album.data/nested");paste_selection();
    assert(!batch.active&&dialog==TRANSFER&&!fs::exists(sandbox/"trees/album.data/nested/album.data"));cancel_transfer();
    navigate("/trees");choose("album.data");copy_selection(true);navigate("/trees/album.data");paste_selection();
    assert(!batch.active&&fs::exists(sandbox/"trees/album.data/top.txt"));cancel_transfer();
    fs::create_directories(sandbox/"trees/album.data-other");
    navigate("/trees");choose("album.data");copy_selection(false);navigate("/trees/album.data-other");paste_selection();complete_transfer();
    assert(get("/trees/album.data-other/album.data/top.txt")=="top");
    // More than 512 children are streamed rather than silently truncated.
    fs::create_directories(sandbox/"wide-source/folder");fs::create_directories(sandbox/"wide-dest");
    for(int i=0;i<520;++i)put(("/wide-source/folder/file"+std::to_string(i)).c_str(),"wide");
    navigate("/wide-source");choose("folder");copy_selection(false);navigate("/wide-dest");paste_selection();complete_transfer();
    assert(std::distance(fs::directory_iterator(sandbox/"wide-dest/folder"),fs::directory_iterator())==520);
    // Cross-filesystem moves walk live directory indexes as children disappear.
    // Empty folders and several adjacent children must all be moved.
    fs::create_directories(sandbox/"move-tree/root/sub/empty");fs::create_directories(sandbox/"move-tree-dest/root/sub");
    put("/move-tree/root/a","A");put("/move-tree/root/b","B");put("/move-tree/root/sub/c","C");
    put("/move-tree/root/sub/d","D");put("/move-tree-dest/root/sub/c","old C");
    put("/move-tree-dest/root/extra","extra");
    navigate("/move-tree");choose("root");copy_selection(true);navigate("/move-tree-dest");cross_volume_move=true;
    paste_selection();complete_transfer();assert(dialog==CONFLICT);
    resolve_conflict(1);complete_transfer();cross_volume_move=false;
    assert(!fs::exists(sandbox/"move-tree/root")&&clipboard_count==0);
    assert(get("/move-tree-dest/root/a")=="A"&&get("/move-tree-dest/root/b")=="B");
    assert(get("/move-tree-dest/root/sub/c")=="C"&&get("/move-tree-dest/root/sub/d")=="D");
    assert(get("/move-tree-dest/root/extra")=="extra"&&fs::is_directory(sandbox/"move-tree-dest/root/sub/empty"));
    // Cancelling while a nested file is staged retains its source and ancestors.
    fs::create_directories(sandbox/"cancel-tree/root/sub");fs::create_directories(sandbox/"cancel-tree-dest");
    put("/cancel-tree/root/sub/big.bin",std::string(200000,'T'));
    navigate("/cancel-tree");choose("root");copy_selection(true);navigate("/cancel-tree-dest");cross_volume_move=true;
    paste_selection();for(int i=0;i<10&&!transfer.active;++i)advance_transfer();assert(transfer.active);
    advance_transfer();assert(transfer.done==65536);cancel_transfer();cross_volume_move=false;
    assert(get("/cancel-tree/root/sub/big.bin")==std::string(200000,'T'));
    assert(!fs::exists(sandbox/"cancel-tree-dest/root/sub/big.bin"));
    for(auto& item:fs::directory_iterator(sandbox/"cancel-tree-dest/root/sub"))assert(item.path().filename().string()[0]!='.');
    // A failed nested replacement or directory read leaves the remaining source
    // tree in place. A failed unlink leaves both complete copies available.
    fs::create_directories(sandbox/"fail-tree/root/sub");fs::create_directories(sandbox/"fail-tree-dest/root/sub");
    put("/fail-tree/root/sub/file.txt","new nested");put("/fail-tree-dest/root/sub/file.txt","old nested");
    navigate("/fail-tree");choose("root");copy_selection(true);navigate("/fail-tree-dest");cross_volume_move=true;
    paste_selection();complete_transfer();assert(dialog==CONFLICT);resolve_conflict(1);
    write_failure=true;complete_transfer();write_failure=false;cross_volume_move=false;
    assert(get("/fail-tree/root/sub/file.txt")=="new nested"&&get("/fail-tree-dest/root/sub/file.txt")=="old nested");
    unreadable_folder="/fail-tree/root/sub";paste_selection();complete_transfer();unreadable_folder.clear();
    assert(!batch.active&&get("/fail-tree/root/sub/file.txt")=="new nested");
    paste_selection();complete_transfer();assert(dialog==CONFLICT);resolve_conflict(1);
    unremovable_file="/fail-tree/root/sub/file.txt";complete_transfer();unremovable_file.clear();
    assert(!batch.active&&get("/fail-tree/root/sub/file.txt")=="new nested");
    assert(get("/fail-tree-dest/root/sub/file.txt")=="new nested"&&fs::is_directory(sandbox/"fail-tree/root/sub"));
    // File/folder type mismatches cannot replace a nonempty destination tree.
    fs::create_directories(sandbox/"mismatch-source");fs::create_directories(sandbox/"mismatch-dest/item");
    put("/mismatch-source/item","source");put("/mismatch-dest/item/keep","keep");
    navigate("/mismatch-source");choose("item");copy_selection(false);navigate("/mismatch-dest");paste_selection();
    assert(dialog==CONFLICT);resolve_conflict(1);complete_transfer();assert(get("/mismatch-dest/item/keep")=="keep");
    paste_selection();resolve_conflict(2);complete_transfer();assert(get("/mismatch-dest/item (1)")=="source");
    // Publication must stop if a source grows while a staged move is in flight.
    navigate("/cancel-tree");choose("root");copy_selection(true);navigate("/cancel-tree-dest");cross_volume_move=true;
    paste_selection();for(int i=0;i<10&&!transfer.active;++i)advance_transfer();assert(transfer.active);
    advance_transfer();put("/cancel-tree/root/sub/big.bin",std::string(210000,'U'));complete_transfer();cross_volume_move=false;
    assert(get("/cancel-tree/root/sub/big.bin")==std::string(210000,'U'));
    assert(!fs::exists(sandbox/"cancel-tree-dest/root/sub/big.bin"));
    // Completing a tree must restore the destination before the next selected
    // root starts, including a mixture of folders and individual files.
    fs::create_directories(sandbox/"mixed-source/one/sub");fs::create_directories(sandbox/"mixed-source/two");
    fs::create_directories(sandbox/"mixed-dest");put("/mixed-source/one/sub/a","A");
    put("/mixed-source/two/b","B");put("/mixed-source/three.txt","C");
    navigate("/mixed-source");handle_event({5,0,0,'a',WIN_MOD_CTRL,0});copy_selection(false);
    navigate("/mixed-dest");paste_selection();complete_transfer();
    assert(get("/mixed-dest/one/sub/a")=="A"&&get("/mixed-dest/two/b")=="B"&&get("/mixed-dest/three.txt")=="C");
    // The popup reports the whole tree. Its byte count and percentage must not
    // reset at a file boundary, including zero-byte files and empty folders.
    fs::create_directories(sandbox/"overall-source/root/sub/empty");fs::create_directories(sandbox/"overall-dest");
    put("/overall-source/root/a.bin",std::string(1572864,'A'));
    put("/overall-source/root/sub/b.bin",std::string(1048576,'B'));put("/overall-source/root/zero","");
    navigate("/overall-source");choose("root");copy_selection(false);navigate("/overall-dest");paste_selection();
    assert(batch.scanning&&!fs::exists(sandbox/"overall-dest/root"));
    cancel_transfer();assert(!fs::exists(sandbox/"overall-dest/root")&&fs::exists(sandbox/"overall-source/root/a.bin"));
    paste_selection();while(batch.scanning&&batch.active)advance_transfer();
    assert(progress.total.bytes==2621440&&progress.total.files==3&&progress.total.folders==3);
    uint64_t previous_bytes=0;unsigned previous_percent=0;bool progress_snapshot=false;
    auto snapshot=[&](const char* suffix){
        render();std::ofstream out(std::string(argv[2])+suffix,std::ios::binary);
        out<<"P6\n"<<WIDTH<<" "<<HEIGHT<<"\n255\n";
        for(uint32_t pixel:pixels){char rgb[]={(char)(pixel>>16),(char)(pixel>>8),(char)pixel};out.write(rgb,3);}
    };
    while(batch.active){
        advance_transfer();assert(operation_bytes()>=previous_bytes&&operation_percent()>=previous_percent);
        previous_bytes=operation_bytes();previous_percent=operation_percent();
        if(!progress_snapshot&&transfer.active&&operation_percent()>20){snapshot(".overall.ppm");progress_snapshot=true;}
    }
    assert(progress_snapshot&&operation_percent()==100&&operation_bytes()==2621440);
    assert(progress.done.files==3&&progress.done.folders==3);
    assert(get("/overall-dest/root/sub/b.bin")==std::string(1048576,'B'));
    // A same-filesystem folder rename credits all descendants at once.
    fs::create_directories(sandbox/"overall-move");navigate("/overall-source");choose("root");copy_selection(true);
    navigate("/overall-move");paste_selection();complete_transfer();
    assert(progress.done.files==3&&progress.done.folders==3&&progress.done.bytes==2621440);
    assert(operation_percent()==100&&!fs::exists(sandbox/"overall-source/root"));
    // A cross-drive move keeps the same aggregate progress after each completed
    // file, including when its already-published source is removed.
    fs::create_directories(sandbox/"overall-cross");navigate("/overall-move");choose("root");copy_selection(true);
    navigate("/overall-cross");cross_volume_move=true;paste_selection();while(batch.scanning&&batch.active)advance_transfer();
    previous_bytes=0;previous_percent=0;bool move_snapshot=false;
    while(batch.active){advance_transfer();assert(operation_bytes()>=previous_bytes&&operation_percent()>=previous_percent);
        previous_bytes=operation_bytes();previous_percent=operation_percent();
        if(!move_snapshot&&transfer.active&&progress.done.files>0){snapshot(".moving-overall.ppm");move_snapshot=true;}}
    cross_volume_move=false;assert(move_snapshot&&!fs::exists(sandbox/"overall-move/root"));
    assert(progress.done.files==3&&progress.done.folders==3&&progress.done.bytes==2621440);
    // All-empty trees still have useful progress through folder counts.
    fs::create_directories(sandbox/"empty-source/root/sub/empty");fs::create_directories(sandbox/"empty-dest");
    navigate("/empty-source");choose("root");copy_selection(false);navigate("/empty-dest");paste_selection();complete_transfer();
    assert(progress.total.bytes==0&&progress.total.files==0&&progress.done.folders==3&&operation_percent()==100);
    // Confirmed recursive deletion handles selected trees, hidden files and
    // individual files together, while cancellation of confirmation is harmless.
    fs::create_directories(sandbox/"delete-trees/first/sub/empty");fs::create_directories(sandbox/"delete-trees/second");
    put("/delete-trees/first/sub/.hidden","hidden");put("/delete-trees/first/a","A");
    put("/delete-trees/second/b","BB");put("/delete-trees/loose","CCC");
    navigate("/mismatch-source");choose("item");copy_selection(false);std::string preserved_clipboard=clipboard_paths[0];
    navigate("/delete-trees");handle_event({5,0,0,'a',WIN_MOD_CTRL,0});begin_dialog(DELETE_FOREVER);
    snapshot(".delete-confirm.ppm");handle_event({5,0,0,27,0,0});
    assert(get("/delete-trees/first/sub/.hidden")=="hidden"&&fs::exists(sandbox/"delete-trees/loose"));
    begin_dialog(DELETE_FOREVER);commit_dialog();assert(batch.scanning&&batch.deleting);
    complete_transfer();assert(fs::is_empty(sandbox/"delete-trees"));
    assert(progress.done.files==4&&progress.done.folders==4&&progress.done.bytes==12);
    assert(clipboard_count==1&&preserved_clipboard==clipboard_paths[0]&&!clipboard_cut);
    // The deletion walk also streams more than 512 children.
    navigate("/wide-dest");choose("folder");begin_dialog(DELETE_FOREVER);commit_dialog();complete_transfer();
    assert(!fs::exists(sandbox/"wide-dest/folder")&&progress.done.files==520&&progress.done.folders==1);
    // A read error during counting leaves every source intact; cancellation
    // after deletion starts retains remaining items without claiming rollback.
    fs::create_directories(sandbox/"delete-stop/root/sub");
    for(int i=0;i<8;++i)put(("/delete-stop/root/sub/file"+std::to_string(i)).c_str(),"keep");
    navigate("/delete-stop");choose("root");unreadable_folder="/delete-stop/root/sub";
    begin_dialog(DELETE_FOREVER);commit_dialog();complete_transfer();unreadable_folder.clear();
    assert(std::distance(fs::directory_iterator(sandbox/"delete-stop/root/sub"),fs::directory_iterator())==8);
    choose("root");begin_dialog(DELETE_FOREVER);commit_dialog();while(batch.scanning&&batch.active)advance_transfer();
    for(int i=0;i<20&&progress.done.files==0;++i)advance_transfer();assert(progress.done.files==1);
    snapshot(".deleting.ppm");handle_event({5,0,0,27,0,0});assert(!batch.active&&dialog==NONE);
    assert(fs::exists(sandbox/"delete-stop/root/sub")&&std::distance(fs::directory_iterator(sandbox/"delete-stop/root/sub"),fs::directory_iterator())==7);
    // A refused unlink stops the walk; the failed child and its ancestors survive.
    put("/delete-stop/root/sub/protected","protected");unremovable_file="/delete-stop/root/sub/protected";
    load_directory();choose("root");begin_dialog(DELETE_FOREVER);commit_dialog();
    while(batch.active&&dialog==TRANSFER)advance_transfer();assert(dialog==ERROR_ITEM&&!transfer.success);
    assert(get("/delete-stop/root/sub/protected")=="protected"&&fs::exists(sandbox/"delete-stop/root"));
    assert(progress.done.files<progress.total.files);cancel_transfer();unremovable_file.clear();
    choose("root");begin_dialog(DELETE_FOREVER);commit_dialog();complete_transfer();assert(fs::is_empty(sandbox/"delete-stop"));
    // Device roots require Eject; recursive deletion must not enter them.
    fs::create_directories(sandbox/"mnt/GuardDrive");put("/mnt/GuardDrive/keep","drive data");
    navigate("/mnt");choose("GuardDrive");begin_dialog(DELETE_FOREVER);commit_dialog();complete_transfer();
    assert(get("/mnt/GuardDrive/keep")=="drive data"&&progress.done.files==0);
    navigate("/");choose("mnt");begin_dialog(DELETE_FOREVER);commit_dialog();complete_transfer();
    assert(get("/mnt/GuardDrive/keep")=="drive data");
    // Normal Delete is recoverable and Trash is a persisted, aggregated view.
    assert(navigate("trash:"));assert(entry_count==0);
    fs::create_directories(sandbox/"trash-source/nested/empty");
    put("/trash-source/file.txt","recover me");put("/trash-source/nested/.hidden","hidden data");
    navigate("/trash-source");choose("file.txt");handle_event({5,0,0,0x1102,0,0});assert(dialog==DELETE_ITEM);
    snapshot(".trash-confirm.ppm");handle_event({5,0,0,27,0,0});assert(get("/trash-source/file.txt")=="recover me");
    begin_dialog(DELETE_ITEM);commit_dialog();complete_transfer();assert(!fs::exists(sandbox/"trash-source/file.txt"));
    handle_event({1,60,HEIGHT-56,1,0,0});assert(trash_view()&&entry_count==1);
    choose("file.txt");std::string stored_box=entries[selected].trash_box;
    assert(get((stored_box+"/item").c_str())=="recover me"&&!strcmp(entries[selected].original,"/trash-source/file.txt"));
    snapshot(".trash.ppm");
    for(auto size:{std::pair{600,360},std::pair{860,560}}){
        layout(size.first,size.second);pixels.assign(WIDTH*HEIGHT,0);surface={pixels.data(),WIDTH,HEIGHT};render();
        for(int i=4;i<BUTTON_COUNT;++i)if(button_visible(i))assert(buttons[i].x>=SIDE&&buttons[i].x+buttons[i].w<=WIDTH-16);
        assert(LIST_TOP+VISIBLE*ROW<=HEIGHT-36);
    }
    put("/trash-source/file.txt","replacement");button_action(15);complete_transfer();
    assert(get("/trash-source/file.txt")=="replacement"&&get("/trash-source/file (1).txt")=="recover me");
    assert(!fs::exists(sandbox/stored_box.substr(1))&&entry_count==0);
    // Successive deletes of the same name reserve separate durable boxes.
    navigate("/trash-source");choose("file.txt");begin_dialog(DELETE_ITEM);commit_dialog();complete_transfer();
    put("/trash-source/file.txt","newest");load_directory();choose("file.txt");begin_dialog(DELETE_ITEM);commit_dialog();complete_transfer();
    navigate("/home");navigate("trash:");assert(entry_count==2);
    select_row(0);std::string selected_box=entries[0].trash_box;++mount_generation;frame+=31;poll_storage_changes();
    assert(selection_count()==1&&selected_box==entries[selected].trash_box);
    handle_event({5,0,0,'a',WIN_MOD_CTRL,0});restore_selection();complete_transfer();
    assert((get("/trash-source/file.txt")=="replacement"&&get("/trash-source/file (2).txt")=="newest")||
           (get("/trash-source/file.txt")=="newest"&&get("/trash-source/file (2).txt")=="replacement"));
    navigate("/trash-source");choose("nested");begin_dialog(DELETE_ITEM);commit_dialog();complete_transfer();
    navigate("trash:");choose("nested");navigate("/home");navigate("trash:");choose("nested");
    handle_event({5,0,0,'\n',0,0});complete_transfer();
    assert(get("/trash-source/nested/.hidden")=="hidden data"&&fs::is_directory(sandbox/"trash-source/nested/empty"));
    // A folder Restore keeps an existing destination folder and all its contents.
    navigate("/trash-source");choose("nested");begin_dialog(DELETE_ITEM);commit_dialog();complete_transfer();
    fs::create_directory(sandbox/"trash-source/nested");put("/trash-source/nested/keep","keep destination");
    navigate("trash:");choose("nested");restore_selection();complete_transfer();
    assert(get("/trash-source/nested/keep")=="keep destination"&&get("/trash-source/nested (1)/.hidden")=="hidden data");
    // Cancellation between roots keeps completed moves recoverable in Trash.
    fs::create_directories(sandbox/"trash-cancel/first");fs::create_directories(sandbox/"trash-cancel/second");
    put("/trash-cancel/first/a","A");put("/trash-cancel/second/b","B");
    navigate("/trash-cancel");handle_event({5,0,0,'a',WIN_MOD_CTRL,0});begin_dialog(DELETE_ITEM);commit_dialog();
    while(batch.scanning&&batch.active)advance_transfer();assert(batch.active&&batch.index==1);
    cancel_transfer();assert(!fs::exists(sandbox/"trash-cancel/first")&&get("/trash-cancel/second/b")=="B");
    navigate("trash:");choose("first");restore_selection();complete_transfer();assert(get("/trash-cancel/first/a")=="A");
    // Restore recreates missing parents and never copies across filesystems.
    fs::create_directories(sandbox/"missing-parent/container");put("/missing-parent/container/lost","restore parents");
    navigate("/missing-parent/container");choose("lost");begin_dialog(DELETE_ITEM);commit_dialog();complete_transfer();
    fs::remove(sandbox/"missing-parent/container");fs::remove(sandbox/"missing-parent");
    navigate("trash:");choose("lost");restore_selection();complete_transfer();assert(get("/missing-parent/container/lost")=="restore parents");
    // Metadata/create/flush/rename errors cannot fall back to permanent deletion.
    fs::create_directories(sandbox/"trash-fail");put("/trash-fail/item","keep original");
    auto try_failed_trash=[&](){navigate("/trash-fail");choose("item");begin_dialog(DELETE_ITEM);commit_dialog();complete_transfer();assert(get("/trash-fail/item")=="keep original");};
    write_failure=true;try_failed_trash();write_failure=false;
    create_failure=true;try_failed_trash();create_failure=false;
    flush_failure=true;try_failed_trash();flush_failure=false;
    cross_volume_move=true;try_failed_trash();cross_volume_move=false;
    // A flush error reported after rename still leaves a visible, restorable item.
    fail_flush_after=2;navigate("/trash-fail");choose("item");begin_dialog(DELETE_ITEM);commit_dialog();complete_transfer();
    assert(!fs::exists(sandbox/"trash-fail/item"));navigate("trash:");choose("item");restore_selection();complete_transfer();
    assert(get("/trash-fail/item")=="keep original");
    navigate("/trash-fail");choose("item");begin_dialog(DELETE_ITEM);commit_dialog();complete_transfer();
    navigate("trash:");choose("item");fail_flush_after=1;restore_selection();
    assert(batch.error&&dialog==ERROR_ITEM&&strstr(transfer.message,"Item restored"));complete_transfer();
    assert(get("/trash-fail/item")=="keep original");
    // Removable volumes keep their own Trash. Disconnected Trash is untouched
    // by Empty Trash, and Restore follows the same volume after its label changes.
    fs::create_directories(sandbox/"mnt/TrashDisk");put("/mnt/TrashDisk/usb.txt","USB data");
    navigate("/mnt/TrashDisk");choose("usb.txt");begin_dialog(DELETE_ITEM);commit_dialog();complete_transfer();
    navigate("trash:");choose("usb.txt");assert(strncmp(entries[selected].trash_box,"/mnt/TrashDisk/.wyzar-trash/",28)==0);
    fs::rename(sandbox/"mnt/TrashDisk",sandbox/"offline-TrashDisk");load_directory();assert(entry_count==0);
    begin_dialog(EMPTY_TRASH);commit_dialog();complete_transfer();
    assert(fs::exists(sandbox/"offline-TrashDisk/.wyzar-trash"));
    fs::rename(sandbox/"offline-TrashDisk",sandbox/"mnt/RenamedDisk");load_directory();choose("usb.txt");restore_selection();complete_transfer();
    assert(get("/mnt/RenamedDisk/usb.txt")=="USB data"&&!fs::exists(sandbox/"mnt/TrashDisk"));
    // Corrupt records do not hide or auto-delete their payloads. Explicit
    // permanent deletion still works after the user confirms it.
    navigate("/trash-fail");choose("item");begin_dialog(DELETE_ITEM);commit_dialog();complete_transfer();
    navigate("trash:");choose("item");stored_box=entries[selected].trash_box;put((stored_box+"/origin").c_str(),"bad metadata");
    load_directory();assert(entry_count==1&&!entries[0].original[0]);select_row(0);restore_selection();complete_transfer();
    assert(get((stored_box+"/item").c_str())=="keep original");select_row(0);begin_dialog(DELETE_ITEM);assert(dialog==DELETE_FOREVER);
    snapshot(".trash-permanent.ppm");commit_dialog();complete_transfer();assert(entry_count==0&&!fs::exists(sandbox/stored_box.substr(1)));
    // Empty Trash traverses the stores, so it includes items beyond the 512-row
    // display limit; progress excludes internal records and container folders.
    fs::create_directories(sandbox/"many-trash");
    for(int i=0;i<520;++i){std::string path="/many-trash/file"+std::to_string(i);put(path.c_str(),"data");char box[256];assert(trash_put(path.c_str(),box)==1);}
    load_directory();assert(entry_count==512&&!listing_truncated&&listing.has_next);
    change_page(false);settle_listing();assert(entry_count>0&&entry_count<512&&listing.has_previous&&!listing.has_next);int trash_page_count=entry_count;begin_dialog(EMPTY_TRASH);
    handle_event({5,0,0,27,0,0});assert(entry_count==trash_page_count);
    begin_dialog(EMPTY_TRASH);commit_dialog();complete_transfer();assert(trash_view()&&entry_count==0);
    assert(progress.done.files==520&&progress.done.bytes==2080&&progress.done.folders==0);
    assert(get("/mnt/RenamedDisk/usb.txt")=="USB data"&&get("/trash-source/nested (1)/.hidden")=="hidden data");
    // Filesystem ownership is discovered through the kernel, not /mnt naming.
    fs::create_directories(sandbox/"custom-volume/folder");put("/custom-volume/folder/item","custom mount");
    navigate("/custom-volume/folder");choose("item");begin_dialog(DELETE_ITEM);commit_dialog();complete_transfer();
    navigate("trash:");choose("item");assert(strncmp(entries[selected].trash_box,"/custom-volume/.wyzar-trash/",27)==0);
    restore_selection();complete_transfer();assert(get("/custom-volume/folder/item")=="custom mount");
    // Retry resumes the failed item. Skip and Skip All keep failed sources and
    // continue later siblings without attempting to remove a partial parent.
    fs::create_directories(sandbox/"retry-source/root/sub");fs::create_directories(sandbox/"retry-dest");
    put("/retry-source/root/sub/a","A");put("/retry-source/root/sub/b","B");
    navigate("/retry-source");choose("root");copy_selection(false);navigate("/retry-dest");write_failure=true;paste_selection();
    while(batch.active&&dialog==TRANSFER)advance_transfer();assert(dialog==ERROR_ITEM&&batch.error);
    snapshot(".error.ppm");write_failure=false;handle_event({5,0,0,'r',0,0});complete_transfer();
    assert(get("/retry-dest/root/sub/a")=="A"&&get("/retry-dest/root/sub/b")=="B");
    fs::create_directories(sandbox/"skip-source/root/sub");fs::create_directories(sandbox/"skip-dest");
    put("/skip-source/root/sub/a","A");put("/skip-source/root/sub/b","B");
    navigate("/skip-source");choose("root");copy_selection(true);navigate("/skip-dest");cross_volume_move=true;write_failure=true;paste_selection();
    while(batch.active&&dialog==TRANSFER)advance_transfer();assert(dialog==ERROR_ITEM);
    std::string skipped_source=clipboard;handle_event({5,0,0,'s',0,0});write_failure=false;complete_transfer();cross_volume_move=false;
    assert(fs::exists(sandbox/skipped_source.substr(1))&&fs::exists(sandbox/"skip-source/root/sub")&&progress.skipped==1);
    assert(progress.done.files==1&&fs::is_directory(sandbox/"skip-dest/root/sub"));
    fs::create_directories(sandbox/"allskip-source");fs::create_directories(sandbox/"allskip-dest");
    put("/allskip-source/a","A");put("/allskip-source/b","B");
    navigate("/allskip-source");handle_event({5,0,0,'a',WIN_MOD_CTRL,0});copy_selection(false);navigate("/allskip-dest");write_failure=true;paste_selection();
    while(batch.active&&dialog==TRANSFER)advance_transfer();handle_event({5,0,0,'a',0,0});complete_transfer();write_failure=false;
    assert(progress.skipped==2&&fs::is_empty(sandbox/"allskip-dest")&&get("/allskip-source/a")=="A");
    // Skipping an unreadable root during counting excludes only that root.
    fs::create_directories(sandbox/"scan-skip/first");fs::create_directories(sandbox/"scan-skip/second");
    fs::create_directories(sandbox/"scan-skip-dest");put("/scan-skip/first/a","A");put("/scan-skip/second/b","B");
    navigate("/scan-skip");handle_event({5,0,0,'a',WIN_MOD_CTRL,0});copy_selection(false);navigate("/scan-skip-dest");
    unreadable_folder="/scan-skip/first";paste_selection();while(batch.active&&dialog==TRANSFER)advance_transfer();
    assert(batch.scanning&&dialog==ERROR_ITEM);handle_event({5,0,0,'s',0,0});complete_transfer();unreadable_folder.clear();
    assert(get("/scan-skip-dest/second/b")=="B"&&!fs::exists(sandbox/"scan-skip-dest/first")&&progress.skipped==1);
    fs::create_directories(sandbox/"guard-source");fs::create_directories(sandbox/"guard-dest");
    put("/guard-source/changing",std::string(200000,'A'));navigate("/guard-source");choose("changing");copy_selection(true);navigate("/guard-dest");
    cross_volume_move=true;paste_selection();advance_transfer();put("/guard-source/changing",std::string(200000,'B'));complete_transfer();
    assert(get("/guard-source/changing")==std::string(200000,'B')&&!fs::exists(sandbox/"guard-dest/changing"));
    put("/guard-source/identity","OLD!");navigate("/guard-source");choose("identity");copy_selection(true);navigate("/guard-dest");
    replace_on_consume="/guard-source/identity";paste_selection();complete_transfer();cross_volume_move=false;
    assert(get("/guard-source/identity")=="NEW!"&&get("/guard-dest/identity")=="OLD!");
    navigate("/guard-source");choose("changing");copy_selection(false);navigate("/guard-dest");paste_selection();++mount_generation;advance_transfer();
    assert(!batch.active&&dialog==TRANSFER&&strstr(transfer.message,"Storage changed"));complete_transfer();
    assert(get("/guard-source/changing")==std::string(200000,'B'));
    // Capture one prefix of an append-only log, including growth between stat
    // and snapshot, while ignoring newer output appended after capture.
    put("/bootlog.txt","boot output\n");navigate("/");choose("bootlog.txt");copy_selection(false);
    navigate("/home");grow_log_at_snapshot=true;paste_selection();
    assert(transfer.active&&(transfer.snapshot.revision&FILE_SNAPSHOT_APPEND_ONLY));
    {std::ofstream out(sandbox/"bootlog.txt",std::ios::app);out<<"after snapshot\n";}
    complete_transfer();assert(get("/home/bootlog.txt")=="boot output\nbefore snapshot\n");
    assert(get("/bootlog.txt")=="boot output\nbefore snapshot\nafter snapshot\n");
    navigate("/");choose("bootlog.txt");copy_selection(true);navigate("/home");paste_selection();
    assert(dialog==CONFLICT);resolve_conflict(2);complete_transfer();
    assert(!fs::exists(sandbox/"home/bootlog (1).txt")&&fs::exists(sandbox/"bootlog.txt"));
    navigate("/home");put("/home/test-browse.zip","ZIP fixture");load_directory();choose("test-browse.zip");
    open_selected();assert(opened_app=="/bin/archive_manager.wiz");
    extract_selected();assert(opened_app=="/share/system/extract.wiz");
    // Sorting preserves selected identities and folders stay first in either direction.
    navigate("/home");put("/home/sort-small.txt","x");put("/home/sort-large.bin",std::string(8192,'Z'));load_directory();
    choose("sort-small.txt");choose_sort(SORT_SIZE);
    assert(selection_count()==1&&!strcmp(entries[selected].name,"sort-small.txt"));
    for(int i=1;i<entry_count;++i)assert(entry_compare(entries[i-1],entries[i])<=0);
    choose_sort(SORT_SIZE);assert(sort_descending);
    for(int i=1;i<entry_count;++i)assert(entry_compare(entries[i-1],entries[i])<=0);
    show_properties();assert(dialog==PROPERTIES&&strstr(dialog_text,"1 bytes")&&strstr(dialog_text,"ext4")&&strstr(dialog_text,"512 MB"));
    commit_dialog();assert(dialog==NONE);
    choose("sort-large.bin");show_properties();assert(strstr(dialog_text,"8192 bytes"));dialog=NONE;
    // Date and extension sorting are independent of names; unknown dates stay explicit.
    for(int i=0;i<entry_count;++i){entries[i].modified={};if(!strcmp(entries[i].name,"sort-small.txt"))entries[i].modified.year=2026;}
    choose_sort(SORT_MODIFIED);assert(!sort_descending);
    for(int i=1;i<entry_count;++i)assert(entry_compare(entries[i-1],entries[i])<=0);
    choose_sort(SORT_TYPE);for(int i=1;i<entry_count;++i)assert(entry_compare(entries[i-1],entries[i])<=0);
    choose("sort-small.txt");for(int i=0;i<entry_count;++i)if(!strcmp(entries[i].name,"sort-large.bin"))select_row(i,WIN_MOD_CTRL);
    show_properties();assert(dialog==PROPERTIES&&strstr(dialog_text,"2 files")&&strstr(dialog_text,"8193"));dialog=NONE;
    clear_selection();show_properties();assert(strstr(dialog_text,"/home")&&strstr(dialog_text,"Volume free"));dialog=NONE;
    sort_column=SORT_NAME;sort_descending=false;load_directory();
    // Header clicks toggle sorting; Alt+Enter provides a keyboard Properties action.
    handle_event({1,WIDTH-60,LIST_TOP-20,1,0,0});assert(sort_column==SORT_SIZE);
    choose("sort-small.txt");handle_event({5,0,0,'\n',4,0});assert(dialog==PROPERTIES);dialog=NONE;
    sort_column=SORT_NAME;sort_descending=false;load_directory();
    assert(!button_available(11)&&!button_available(12)&&!button_available(18)&&!button_available(14));
    // Eject remains inline at every supported size, and the menu fits vertically.
    for(auto size:{std::pair{600,360},std::pair{860,560}}){
        navigate("/mnt");layout(size.first,size.second);assert(button_visible(14)&&!button_enabled(14));
        for(int row=0;row<overflow_count();++row)assert(overflow_id(row)!=14);
        assert(more_menu_y()>=0&&more_menu_y()+more_visible_rows()*more_row_height()+12<=HEIGHT-36);
    }
    layout(860,560);pixels.assign(WIDTH*HEIGHT,0);surface={pixels.data(),WIDTH,HEIGHT};navigate("/home");choose("test-browse.zip");
    // Secondary toolbar actions work through the overflow menu.
    layout(WIDTH,HEIGHT);handle_event({1,more_x()+16,76,1,0,0});assert(toolbar_more);
    int new_file_row=-1;for(int row=0;row<overflow_count();++row)if(overflow_id(row)==5)new_file_row=row;
    assert(new_file_row>=0);handle_event({1,more_menu_x()+60,more_menu_y()+6+new_file_row*more_row_height()+more_row_height()/2,1,0,0});
    assert(!toolbar_more&&dialog==NEW_FILE);handle_event({5,0,0,27,0,0});
    // Explorer's search bar scans recursively within the displayed folder.
    navigate("/home");put("/home/destination/search-target.txt","nested search result");
    handle_event({5,0,0,'f',1,0});assert(search_edit);
    for(char c:std::string("search-target"))handle_event({5,0,0,(uint32_t)c,0,0});
    handle_event({5,0,0,'\n',0,0});assert(search_view&&!search_edit);
    for(unsigned i=0;explorer_search.active&&i<10000;++i)advance_search();
    assert(!explorer_search.active&&entry_count==1&&!strcmp(entries[0].name,"/home/destination/search-target.txt"));
    select_row(0);open_selected();assert(opened_document=="/home/destination/search-target.txt");
    copy_selection(false);handle_event({5,0,0,'v',1,0});
    assert(!batch.active&&dialog==NONE&&strstr(status_line,"Clear search"));

    open_containing_folder();assert(!search_view&&!strcmp(current_dir,"/home/destination"));
    navigate("/home");native_copy(search_query,sizeof(search_query),"search-target");begin_search();
    while(explorer_search.active)advance_search();clear_search();assert(!search_view&&!search_query[0]);
    navigate("trash:");clear_selection();show_properties();assert(dialog==NONE&&strstr(status_line,"Select a Trash item"));
    // Properties streams past the browser limit and can stop, close or report
    // a partial count without starting a mutating Explorer operation.
    fs::create_directories(sandbox/"properties-count/sub/empty");
    for(int i=0;i<700;++i)put(("/properties-count/file-"+std::to_string(i)).c_str(),"XX");
    put("/properties-count/.hidden","hidden");put("/properties-count/sub/note","note");
    navigate("/properties-count");show_properties();assert(dialog==PROPERTIES&&properties_totals.active&&properties_totals.files<702);
    {auto button=properties_layout().button(134,100);
        handle_event({1,button.x+button.w/2,button.y+15,1,0,0});assert(!properties_totals.active&&properties_totals.cancelled&&strstr(dialog_text,"partial"));}
    auto counted=properties_totals.bytes;advance_properties();assert(properties_totals.bytes==counted);commit_dialog();
    show_properties();for(unsigned i=0;properties_totals.active&&i<10000;++i){++frame;advance_properties();}
    assert(!properties_totals.active&&properties_totals.files==702&&properties_totals.bytes==1410&&properties_totals.folders==2&&strstr(dialog_text,"Complete"));
    render();commit_dialog();unreadable_folder="/properties-count/sub";show_properties();
    while(properties_totals.active)advance_properties();assert(properties_totals.skipped==1&&strstr(dialog_text,"Partial"));
    commit_dialog();unreadable_folder.clear();show_properties();++mount_generation;advance_properties();
    assert(properties_totals.storage_changed&&strstr(dialog_text,"Storage changed"));commit_dialog();
    show_properties();handle_event({5,0,0,27,0,0});assert(dialog==NONE&&!properties_totals.active);
    // A short summary fits its contents; long legal paths wrap, scroll and
    // reflow after resize without moving the footer into the content viewport.
    navigate("/home");choose("sort-small.txt");show_properties();
    auto short_panel=properties_layout();assert(short_panel.h<380&&short_panel.max_scroll()==0);
    snapshot(".properties-short.ppm");auto close=short_panel.button();
    handle_event({1,close.x+45,close.y+15,1,0,0});assert(dialog==NONE);
    std::string long_path="/"+std::string(240,'W');fs::create_directory(sandbox/long_path.substr(1));navigate(long_path.c_str());
    layout(600,360);pixels.assign(WIDTH*HEIGHT,0);surface={pixels.data(),WIDTH,HEIGHT};show_properties();
    auto long_panel=properties_layout();assert(long_panel.max_scroll()>0&&long_panel.x>=16&&long_panel.y>=16&&long_panel.y+long_panel.h<=HEIGHT-16);
    snapshot(".properties-long.ppm");handle_event({5,0,0,0x1101,0,0});assert(properties_scroll==properties_max_scroll);
    auto footer=properties_layout().button();snapshot(".properties-scrolled.ppm");
    assert(properties_layout().button().y==footer.y);handle_event({4,0,0,0,0,100});assert(properties_scroll==0);
    handle_event({5,0,0,WIN_KEY_PAGE_DOWN,0,0});assert(properties_scroll>0);
    layout(1000,720);pixels.assign(WIDTH*HEIGHT,0);surface={pixels.data(),WIDTH,HEIGHT};render();assert(properties_scroll==0&&properties_max_scroll==0);
    close=properties_layout().button();handle_event({1,close.x+45,close.y+15,1,0,0});assert(dialog==NONE);
    layout(860,560);pixels.assign(WIDTH*HEIGHT,0);surface={pixels.data(),WIDTH,HEIGHT};
    navigate("/home");
    // A cancelled archive must leave no published or private output.
    put("/home/zip-input.txt","ZIP input");load_directory();choose("zip-input.txt");begin_zip();assert(dialog==ZIP_NAME);native_copy(edit_text,sizeof(edit_text),"cancelled.zip");commit_dialog();
    assert(dialog==ZIP_PROGRESS&&zip_writer.active());advance_zip();
    handle_event({5,0,0,27,0,0});assert(!zip_writer.active()&&dialog==NONE&&!fs::exists(sandbox/"home/cancelled.zip"));
    choose("zip-input.txt");begin_zip();native_copy(edit_text,sizeof(edit_text),"selected.zip");commit_dialog();
    for(unsigned i=0;zip_writer.active()&&i<10000;++i)advance_zip();
    assert(zip_writer.success&&fs::exists(sandbox/"home/selected.zip")&&fs::exists(sandbox/"home/zip-input.txt"));
    paged_checks(argv[2]);enhancement_checks(argv[2]);polish_checks(argv[2]);
    puts("Explorer live-log export, guarded moves, mount discovery, Retry/Skip, Trash, recovery and rendering passed");
}

#undef navigate
#undef load_directory
#undef choose_sort
static void paged_checks(const char* output){
    dialog=NONE;sort_column=SORT_NAME;sort_descending=false;show_hidden=false;virtual_count=12000;
    std::vector<uint32_t> canvas(860*560);layout(860,560);surface={canvas.data(),860,560};
    unsigned reads=virtual_reads;assert(navigate("/virtual-many",true)&&listing.active&&entry_count==0&&virtual_reads-reads<=32);
    reads=virtual_reads;advance_listing();assert(virtual_reads-reads<=32);settle_listing();assert(listing.total==12000&&entry_count==512&&!listing_truncated);
    std::set<std::string> names;
    for(unsigned page=0;page<24;++page){
        for(int i=0;i<entry_count;++i){if(i)assert(entry_compare(entries[i-1],entries[i])<0);assert(names.insert(entries[i].name).second);}
        if(!listing.has_next)break;change_page(false);settle_listing();
    }
    assert(names.size()==12000&&*names.begin()=="entry-00000"&&*names.rbegin()=="entry-11999");
    change_page(true);settle_listing();assert(listing.has_next&&entry_count==512);
    start_listing();settle_listing();select_row(3);std::string first=entries[3].name;
    std::string old_page=entries[0].name;change_page(false);assert(listing.active&&old_page==entries[0].name);
    select_row(4,WIN_MOD_CTRL);settle_listing();assert(selection_count()==2&&selected==-1);select_row(5,WIN_MOD_CTRL);assert(selection_count()==3);
    copy_selection(false);assert(clipboard_count==3&&strstr(clipboard_paths[0],first.c_str()));
    handle_event({5,0,0,'a',WIN_MOD_CTRL|WIN_MOD_SHIFT,0});assert(selection_count()==512);change_page(false);settle_listing();select_row(0,WIN_MOD_CTRL);
    assert(selection_count()==513&&selection[0]);
    std::string primary=primary_entry().name;choose_sort(SORT_SIZE);settle_listing();assert(selection_count()==513&&primary==primary_entry().name);
    choose_sort(SORT_SIZE);settle_listing();assert(sort_descending&&selection_count()==513);
    for(int i=1;i<entry_count;++i)assert(entry_compare(entries[i-1],entries[i])<0);
    select_row(90);std::string refresh_focus=primary_entry().name;scroll_row=20;load_directory();assert(listing.active&&scroll_row==20);
    settle_listing();assert(scroll_row==20&&primary_entry().name==refresh_focus);
    old_page=entries[0].name;change_page(true);assert(listing.active);cancel_listing();assert(!listing.active&&old_page==entries[0].name);
    start_listing();++mount_generation;advance_listing();assert(!listing.active&&listing_error&&old_page==entries[0].name);
    start_listing();virtual_read_error=100;settle_listing();assert(listing_error&&old_page==entries[0].name);virtual_read_error=-1;
    start_listing();++virtual_revision;settle_listing();assert(listing_error&&strstr(status_line,"Folder changed"));
    clear_selection();sort_column=SORT_NAME;sort_descending=false;virtual_count=10300;virtual_hidden=9000;
    reads=virtual_reads;start_listing();assert(listing.active&&virtual_reads-reads<=32);cancel_listing();assert(listing.cancelled);
    start_listing();settle_listing();assert(listing.total==1300&&entry_count==512&&listing.has_next);
    virtual_count=1600;virtual_hidden=0;native_copy(search_query,sizeof(search_query),"entry-");begin_search();settle_listing();
    assert(search_view&&!explorer_search.truncated&&listing.total==1600&&entry_count==512);
    names.clear();for(unsigned page=0;page<4;++page){for(int i=0;i<entry_count;++i)assert(names.insert(entries[i].name).second);
        if(!listing.has_next)break;change_page(false);settle_listing();}assert(names.size()==1600);
    begin_search();assert(listing.active);handle_event({5,0,0,27,0,0});assert(!listing.active&&!explorer_search.active&&entry_count==0);
    start_listing();assert(navigate("/home",true));settle_listing();assert(!search_view&&!strcmp(current_dir,"/home"));virtual_count=0;
    fs::create_directory(sandbox/"paged-ops");for(int i=0;i<600;++i){char path[80];snprintf(path,sizeof(path),"/paged-ops/file-%04d",i);put(path,"P");}
    assert(navigate("/paged-ops",true));settle_listing();select_row(0);std::string one=entries[0].name;
    change_page(false);settle_listing();select_row(0,WIN_MOD_CTRL);std::string two=entries[0].name;assert(selection_count()==2);
    copy_selection(false);assert(clipboard_count==2);copy_as_path();assert(strchr(text_clipboard.data(),'\n'));
    begin_zip();assert(zip_count==2&&dialog==ZIP_NAME);handle_event({5,0,0,27,0,0});
    show_properties();while(properties_totals.active)advance_properties();assert(properties_totals.files==2&&properties_totals.bytes==2);commit_dialog();
    render();if(output){std::ofstream out(std::string(output)+".pages.ppm",std::ios::binary);out<<"P6\n860 560\n255\n";
        for(auto pixel:canvas){char rgb[]={(char)(pixel>>16),(char)(pixel>>8),(char)pixel};out.write(rgb,3);}}
    begin_dialog(DELETE_FOREVER);commit_dialog();complete_transfer();
    assert(!fs::exists(sandbox/"paged-ops"/one)&&!fs::exists(sandbox/"paged-ops"/two));
    assert(std::distance(fs::directory_iterator(sandbox/"paged-ops"),fs::directory_iterator())==598);
    fs::create_directory(sandbox/"case-pages");for(int i=0;i<511;++i){char path[80];snprintf(path,sizeof(path),"/case-pages/a%04d",i);put(path,"");}
    put("/case-pages/B","");put("/case-pages/b","");put("/case-pages/z","");sort_column=SORT_NAME;sort_descending=false;
    navigate("/case-pages",true);settle_listing();assert(entry_count==512&&!strcmp(entries[511].name,"B"));
    change_page(false);settle_listing();assert(entry_count==2&&!strcmp(entries[0].name,"b")&&!strcmp(entries[1].name,"z"));
    puts("PASS: bounded global paging beyond 8,192 entries, cross-page selection/actions, search paging, cancellation and storage/read changes");
}

static void enhancement_checks(const char* output){
    auto settle_job=[](){unsigned steps=0;while(selection_job.active){unsigned old=selection_job.index;advance_selection_job();assert(selection_job.index-old<=32&&++steps<10000);}};
    dialog=NONE;sort_column=SORT_NAME;sort_descending=false;virtual_count=12000;
    navigate("/virtual-many",true);settle_listing();select_row(0);begin_select_all();assert(dialog==SELECTION_PROGRESS&&listing.active);
    advance_listing();handle_event({5,0,0,27,0,0});assert(chosen_count==1&&!bulk_selection.active&&!listing.active&&dialog==NONE);
    begin_select_all();settle_listing();assert(chosen_count==12000&&selection_count()==12000);
    copy_selection(false);assert(selection_job.active);settle_job();assert(clipboard_count==12000);
    assert(strstr(clipboard_paths[11999],"entry-11999"));
    copy_as_path();assert(strstr(status_line,"text clipboard limit"));
    // Memory exhaustion rolls back a whole-result selection and clipboard preparation.
    clear_selection();select_row(0);void* held[native_list_slabs];unsigned held_count=0;
    while(void* slab=native_list_allocate())held[held_count++]=slab;
    begin_select_all();assert(!bulk_selection.active&&chosen_count==1&&strstr(status_line,"workspace"));
    copy_selection(false);assert(!selection_job.active&&clipboard_count==12000&&strstr(status_line,"workspace"));
    while(held_count)native_list_release(held[--held_count]);
    virtual_count=0;navigate("/paged-ops",true);settle_listing();begin_select_all();settle_listing();assert(chosen_count==598);
    copy_selection(false);assert(selection_job.active&&clipboard_count==12000);cancel_selection_job();assert(clipboard_count==12000&&chosen_count==598);
    copy_selection(false);settle_job();assert(clipboard_count==598);
    show_properties();settle_job();while(properties_totals.active)advance_properties();assert(properties_totals.files==598&&properties_totals.bytes==598);dialog=NONE;
    begin_zip();settle_job();assert(dialog==ZIP_NAME&&zip_count==598);native_copy(edit_text,sizeof(edit_text),"bulk.zip");commit_dialog();
    for(unsigned i=0;zip_writer.active()&&i<100000;++i)advance_zip();assert(zip_writer.success);
    fs::copy_file(sandbox/"paged-ops/bulk.zip",std::string(output)+".bulk.zip",fs::copy_options::overwrite_existing);
    fs::create_directory(sandbox/"bulk-dest");navigate("/bulk-dest",true);settle_listing();paste_selection();assert(file_import.active&&!batch.active);complete_transfer();
    assert(std::distance(fs::directory_iterator(sandbox/"bulk-dest"),fs::directory_iterator())==598);
    begin_select_all();settle_listing();begin_dialog(DELETE_ITEM);commit_dialog();complete_transfer();assert(fs::is_empty(sandbox/"bulk-dest"));
    navigate("trash:",true);settle_listing();begin_select_all();settle_listing();assert(chosen_count>=598);restore_selection();complete_transfer();
    assert(std::distance(fs::directory_iterator(sandbox/"bulk-dest"),fs::directory_iterator())==598);
    // Persistent favourites retain unavailable paths and failed saves leave the old config intact.
    navigate("/bulk-dest",true);settle_listing();clear_selection();toggle_favourite();assert(favourite_count==1&&favourite_available[0]);
    std::string config=get(favourites_file);favourite_count=0;read_favourites();assert(favourite_count==1&&!strcmp(favourites[0],"/bulk-dest"));
    navigate("/home");settle_listing();
    press_key(0x203f);press_key(9,2);assert(side_key==side_trash());
    press_key(0x1041);assert(side_key==side_pins());press_key(' ');settle_listing();
    assert(!strcmp(current_dir,"/bulk-dest"));
    favourites_save_failure=true;remove_favourite(0);assert(favourite_count==1&&get(favourites_file)==config);favourites_save_failure=false;
    fs::rename(sandbox/"bulk-dest",sandbox/"bulk-away");refresh_favourites();assert(favourite_count==1&&!favourite_available[0]);
    fs::rename(sandbox/"bulk-away",sandbox/"bulk-dest");refresh_favourites();assert(favourite_available[0]);
    put(favourites_file,"WYZAR-FAVOURITES-1\n/../bad\n");read_favourites();assert(favourite_count==1);
    put(favourites_file,"WYZAR-FAVOURITES-1\n/bulk-dest\n/bulk-dest\n");read_favourites();assert(favourite_count==1);
    put(favourites_file,config);remove_favourite(0);assert(favourite_count==0);
    char pins[32][256];for(unsigned i=0;i<32;++i)snprintf(pins[i],256,"/unavailable-%u",i);
    assert(save_favourites(pins,32));layout(600,360);std::vector<uint32_t> pixels(WIDTH*HEIGHT);surface={pixels.data(),WIDTH,HEIGHT};
    handle_event({4,50,200,0,0,-100});assert(sidebar_scroll==sidebar_max_scroll()&&sidebar_scroll>0);
    int last_y=favourites_top()+28+31*30;assert(sidebar_visible(last_y,30));handle_event({1,50,last_y+12,2,0,0});assert(favourite_context==31);
    handle_event({1,context_x+60,context_y+50,1,0,0});assert(favourite_count==31);
    assert(save_favourites(pins,0));sidebar_scroll=0;layout(860,560);pixels.assign(WIDTH*HEIGHT,0);surface={pixels.data(),WIDTH,HEIGHT};
    // Rubber-band selection, Ctrl toggle, Shift union and edge scrolling.
    navigate("/bulk-dest",true);settle_listing();clear_selection();last_click=-1;
    handle_event({1,WIDTH-50,LIST_TOP+5,1,0,0});handle_event({3,WIDTH-150,LIST_TOP+ROW*3+10,0,0,0});assert(drag.active&&selection_count()==4);
    handle_event({2,WIDTH-150,LIST_TOP+ROW*3+10,1,0,0});assert(!drag.armed);
    handle_event({1,WIDTH-50,LIST_TOP+ROW+5,1,WIN_MOD_CTRL,0});handle_event({3,WIDTH-150,LIST_TOP+ROW*2+10,0,WIN_MOD_CTRL,0});assert(selection_count()==2&&selection[0]&&selection[3]);
    handle_event({2,WIDTH-150,LIST_TOP+ROW*2+10,1,0,0});
    handle_event({1,WIDTH-50,LIST_TOP+ROW*5+5,1,WIN_MOD_SHIFT,0});handle_event({3,WIDTH-150,LIST_TOP+ROW*6+10,0,WIN_MOD_SHIFT,0});assert(selection[0]&&selection[3]&&selection[5]&&selection[6]);
    drag.py=LIST_TOP+VISIBLE*ROW;frame+=3-frame%3;int old_scroll=scroll_row;advance_drag();assert(scroll_row>old_scroll);handle_event({5,0,0,27,0,0});assert(!drag.armed);
    // Default drag action follows mounted volumes; modifiers explicitly override it.
    fs::create_directories(sandbox/"mnt/drop-other");put("/mnt/drop-other/source.txt","other volume");
    assert(file_drop_moves("/bulk-dest/file-0001","/home",0));
    assert(!file_drop_moves("/mnt/drop-other/source.txt","/home",0));
    assert(!file_drop_moves("/bulk-dest/file-0001","/home",WIN_MOD_CTRL));
    assert(file_drop_moves("/mnt/drop-other/source.txt","/home",WIN_MOD_SHIFT));
    assert(!file_drop_moves("/mnt/drop-other/source.txt","/home",WIN_MOD_CTRL|WIN_MOD_SHIFT));
    // Keep one useful pin for a screenshot, with the updated toolbar artwork.
    clear_selection();toggle_favourite();toolbar_more=true;render();
    {std::ofstream out(std::string(output)+".enhancements.ppm",std::ios::binary);out<<"P6\n"<<WIDTH<<' '<<HEIGHT<<"\n255\n";
        for(auto pixel:pixels){char rgb[]={(char)(pixel>>16),(char)(pixel>>8),(char)pixel};out.write(rgb,3);}}
    toolbar_more=false;assert(native_list_in_use<native_list_slabs);
    puts("PASS: 12,000-item selection, cancellable preparation/exhaustion rollback, 598-file copy/ZIP/Properties/Trash/Restore, persistent favourites and drag selection");
}

static void polish_checks(const char* output){
    ExplorerPreferences model,loaded;char encoded[ExplorerPreferences::capacity],ext[32];
    assert(ExplorerPreferences::extension("/home/PHOTO.JPEG",ext)&&!strcmp(ext,".jpeg"));
    assert(!ExplorerPreferences::extension("/home/.profile",ext)&&!ExplorerPreferences::extension("app.wiz",ext));
    model.sort=3;model.descending=model.hidden=true;assert(model.set(".txt","/bin/notepad.wiz")&&model.set(".png","/bin/image_viewer.wiz"));
    assert(model.encode(encoded,sizeof(encoded))&&loaded.parse(encoded,strlen(encoded))&&loaded.sort==3&&loaded.count==2);
    assert(!loaded.parse(encoded,strlen(encoded)-1)&&loaded.sort==3&&loaded.count==2);
    std::string duplicate=encoded;duplicate+=".txt\t/bin/music_player.wiz\n";assert(!loaded.parse(duplicate.c_str(),duplicate.size())&&loaded.count==2);
    assert(!model.set(".wiz","/bin/notepad.wiz")&&!model.set(".bad","/bin/../bad.wiz"));
    for(unsigned i=model.count;i<32;++i){char extension[32];snprintf(extension,32,".type%u",i);assert(model.set(extension,"/bin/notepad.wiz"));}
    assert(!model.set(".extra","/bin/notepad.wiz"));assert(model.set(".png",nullptr)&&model.count==31);
    // Merge independently changed view and association settings; fail atomically.
    ExplorerPreferences clean;assert(clean.save());sort_column=SORT_MODIFIED;sort_descending=true;show_hidden=true;assert(save_view_preferences());
    assert(save_association(".txt","/bin/music_player.wiz"));sort_column=SORT_SIZE;sort_descending=false;assert(save_view_preferences());
    assert(loaded.load()&&loaded.sort==SORT_SIZE&&loaded.hidden&&loaded.application("a.txt")&&!strcmp(loaded.application("a.txt"),"/bin/music_player.wiz"));
    std::string previous=get(ExplorerPreferences::path);favourites_save_failure=true;assert(!save_association(".txt","/bin/notepad.wiz"));favourites_save_failure=false;assert(get(ExplorerPreferences::path)==previous);
    put(ExplorerPreferences::path,"bad config");assert(!loaded.load()&&loaded.sort==SORT_SIZE);put(ExplorerPreferences::path,previous);
    load_preferences(true);assert(sort_column==SORT_SIZE&&show_hidden&&!sort_descending);
    fs::create_directory(sandbox/"polish");put("/polish/note.txt","hello");put("/polish/picture.png","image");put("/polish/readme.md","markdown");put("/polish/tool.wiz","app");put("/home/custom-editor.wiz","custom");
    dialog=NONE;navigate("/polish");choose("note.txt");open_selected();assert(opened_app=="/bin/music_player.wiz");
    choose_open_with();auto layout=open_with_layout();auto remember=layout.remember();handle_event({1,remember.x+8,remember.y+10,1,0,0});assert(open_remember);
    open_choice=0;auto open=layout.panel.button(90,100);handle_event({1,open.x+40,open.y+15,1,0,0});assert(dialog==NONE&&opened_app=="/bin/notepad.wiz");
    assert(loaded.load()&&!strcmp(loaded.application("x.txt"),"/bin/notepad.wiz"));
    choose_open_with();reset_open_default();assert(!preferences.application("note.txt"));handle_event({5,0,0,27,0,0});
    choose_open_with();open_remember=true;previous=get(ExplorerPreferences::path);launch_failure=true;activate_open_choice();launch_failure=false;
    assert(dialog==OPEN_WITH&&open_message[0]&&get(ExplorerPreferences::path)==previous);handle_event({5,0,0,27,0,0});
    assert(save_association(".md","/home/custom-editor.wiz"));choose("readme.md");choose_open_with();assert(open_choice==builtin_open_count&&open_choice_count()==builtin_open_count+1);
    std::vector<uint32_t> pixels;auto snapshot=[&](const char* suffix){pixels.assign(WIDTH*HEIGHT,0);surface={pixels.data(),WIDTH,HEIGHT};render();
        std::ofstream out(std::string(output)+suffix,std::ios::binary);out<<"P6\n"<<WIDTH<<' '<<HEIGHT<<"\n255\n";
        for(auto pixel:pixels){char rgb[]={(char)(pixel>>16),(char)(pixel>>8),(char)pixel};out.write(rgb,3);}};
    layout= open_with_layout();assert(layout.panel.y>=16&&layout.panel.y+layout.panel.h<=HEIGHT-16);snapshot(".open-with.ppm");
    ::layout(600,360);reveal_open_choice();layout=open_with_layout();assert(layout.rows==4&&open_choice>=open_first&&open_choice<open_first+layout.rows);snapshot(".open-with-small.ppm");
    open_first=0;
    auto first_choice=layout.row(0);
    dirty=false;
    handle_open_with({4,first_choice.x-1,first_choice.y+4,0,0,-1});
    assert(!dirty&&open_first==0);
    handle_open_with({4,first_choice.x+4,first_choice.y+4,0,0,1});
    assert(!dirty&&open_first==0);
    handle_open_with({4,first_choice.x+4,first_choice.y+4,0,0,-1});
    assert(dirty&&open_first==1&&open_hover==1);
    assert(layout.remember().y+24<layout.panel.button().y);activate_open_choice();assert(opened_app=="/home/custom-editor.wiz");
    choose("tool.wiz");choose_open_with();assert(!open_extension[0]);handle_event({5,0,0,27,0,0});
    ::layout(860,560);pixels.assign(WIDTH*HEIGHT,0);surface={pixels.data(),WIDTH,HEIGHT};
    // Sidebar hit testing and destination scrolling use the rendered geometry.
    dialog=NONE;sidebar_scroll=0;char path[256];int row=-1;assert(file_drop_destination(60,101+place_height()/2,path,row)&&row==-100&&!strcmp(path,"/home"));
    sidebar_scroll=sidebar_max_scroll();assert(file_drop_destination(60,favourites_top()+28+15,path,row)&&row==-300&&!strcmp(path,"/bulk-dest"));
    assert(drive_count>0);assert(file_drop_destination(DRIVE_TEXT_X+4,drive_sidebar_top()+DRIVE_ROW/2,path,row)&&row==-200&&!strcmp(path,drives[0].path));
    fs::rename(sandbox/"bulk-dest",sandbox/"bulk-temporarily-away");assert(!file_drop_destination(60,favourites_top()+28+15,path,row));fs::rename(sandbox/"bulk-temporarily-away",sandbox/"bulk-dest");
    navigate("/bulk-dest");settle_listing();int before=scroll_row;FileExchangeInfo info{};info.x=WIDTH-80;info.y=LIST_TOP+VISIBLE*ROW-2;frame+=5-frame%5;
    assert(advance_drop_hover(info)&&scroll_row>before);info.y=LIST_TOP+1;frame+=5;assert(advance_drop_hover(info)&&scroll_row==0);
    // Slow touchpad motion carries its signed remainder across packets.
    ScrollAccumulator wheel;
    for(int i=0;i<20;++i){assert(!wheel.add(12,150));assert(!wheel.add(-12,150));}
    assert(!wheel.add(140,150)&&!wheel.add(-20,150));
    assert(wheel.add(40,150)==1&&wheel.remainder==10);
    wheel.reset();assert(wheel.add(-310,150)==-2&&wheel.remainder==-10);

    NativeFileDialog picker;
    picker.canvas={nullptr,600,420};picker.count=20;picker.dirty=false;
    picker.event({4,170,110,0,0,1},0);assert(!picker.dirty&&!picker.scroll);
    picker.event({4,60,110,0,0,-1},0);assert(!picker.dirty&&!picker.scroll);
    picker.last_click=3;
    picker.event({4,170,110,0,0,-1},0);assert(picker.dirty&&picker.scroll==1&&picker.last_click==-1);
    picker.event({4,170,110,0,0,1},0);assert(picker.scroll==0);

    // Actual driver/system deltas are down-positive; native events are up-positive.
    static_assert(win_scroll_delta(-1)==1&&win_scroll_delta(1)==-1&&win_scroll_delta(0)==0);
    scroll_row=12;handle_event({4,WIDTH-50,LIST_TOP+40,0,0,win_scroll_delta(-1)});assert(scroll_row==9);
    handle_event({4,WIDTH-50,LIST_TOP+40,0,0,win_scroll_delta(1)});assert(scroll_row==12);
    // Restore a neutral view for independent fixtures/reopened windows.
    clean.save();load_preferences(true);dialog=NONE;
    puts("PASS: saved views/default apps, settings merge/malformed/atomic failure, Open with keyboard/mouse/custom choice and compact layouts, sidebar targets and destination edge scrolling");
    assert(native_file_kind("/a.mp4/SONG.FLAC")==NativeFileKind::Audio);
    assert(native_file_kind("MOVIE.MKV")==NativeFileKind::Video);
    assert(native_file_kind("backup.tar.gz")==NativeFileKind::Archive);
    assert(native_file_kind("main.cpp")==NativeFileKind::Code);
    assert(native_file_kind(".mp3")==NativeFileKind::File);
    assert(native_file_kind("unknown")==NativeFileKind::File);
    const char* legacy="WYZAR-EXPLORER-1\nview=0,0,0\n";
    assert(loaded.parse(legacy,strlen(legacy))&&!loaded.icons);
    fs::create_directory(sandbox/"view-icons");fs::create_directory(sandbox/"view-icons/Albums");
    for(const char* name:{"Song.FLAC","Movie.mp4","Photo.png","Backup.zip","Readme.txt","main.cpp","Tool.wiz","Unknown.bin","A very long file name that must stay inside its own tile.txt"})put((std::string("/view-icons/")+name).c_str(),"sample");
    sort_column=SORT_NAME;sort_descending=false;show_hidden=false;navigate("/view-icons");
    ::layout(860,560);snapshot(".details-icons.ppm");
    handle_event({1,WIDTH-80,76,1,0,0});assert(view_menu&&!icon_view);
    snapshot(".view-menu.ppm");
    handle_event({1,view_menu_x()+80,106+2*32+16,1,0,0});assert(!view_menu&&icon_view&&columns()==5);
    ExplorerPreferences saved;assert(saved.load()&&saved.icons);
    for(int i=0;i<entry_count;++i){auto r=entry_rect(i);assert(entry_at(r.x+r.w/2,r.y+30)==i);}
    auto r=entry_rect(1);handle_event({1,r.x+20,r.y+20,1,0,0});end_drag();assert(selected==1);
    handle_event({5,0,0,0x1042,0,0});assert(selected==6);
    handle_event({5,0,0,0x1044,0,0});assert(selected==5);
    handle_event({5,0,0,0x1043,WIN_MOD_SHIFT,0});assert(selected==6&&selection_count()==2);
    clear_selection();snapshot(".icon-view.ppm");
    for(unsigned size=0;size<4;++size){
        open_view_menu();handle_event({1,view_menu_x()+80,106+(3-(int)size)*32+16,1,0,0});
        assert(!view_menu&&icon_view&&icon_size==size);
        assert(saved.load()&&saved.icon_size==size);
        for(int i=0;i<entry_count&&i<VISIBLE;++i){auto cell=entry_rect(i);assert(entry_at(cell.x+cell.w/2,cell.y+20)==i);}
        const char* previews[]={".small-icons.ppm",".medium-icons.ppm",".large-icons.ppm",".extra-large-icons.ppm"};snapshot(previews[size]);
    }
    open_view_menu();handle_event({5,0,0,27,0,0});assert(!view_menu&&icon_size==3);
    handle_event({5,0,0,'v',WIN_MOD_ALT,0});assert(view_menu);
    handle_event({1,15,15,1,0,0});assert(!view_menu&&icon_size==3);
    open_view_menu();handle_event({5,0,0,0x1041,0,0});handle_event({5,0,0,'\r',0,0});assert(!icon_view);
    set_view(true,0);handle_event({4,WIDTH-30,LIST_TOP+20,0,WIN_MOD_CTRL,1});assert(icon_size==1);
    set_view(true,3);handle_event({4,WIDTH-30,LIST_TOP+20,0,WIN_MOD_CTRL,1});assert(icon_size==3);
    set_view(true,1);
    const char* previous_mode="WYZAR-EXPLORER-1\nview=0,0,0\nmode=1\n";
    assert(loaded.parse(previous_mode,strlen(previous_mode))&&loaded.icons&&loaded.icon_size==1);
    const char* invalid_size="WYZAR-EXPLORER-1\nview=0,0,0\nmode=1\nsize=4\n";
    assert(!loaded.parse(invalid_size,strlen(invalid_size))&&loaded.icon_size==1);
    handle_event({1,WIDTH-14,LIST_TOP+20,1,0,0});end_drag();assert(selected==-1);
    for(int i=0;i<45;++i)put((std::string("/view-icons/item-")+std::to_string(i)+".txt").c_str(),"text");
    load_directory();while(listing.active)advance_listing();assert(entry_count==55);
    set_icon_view(true);select_row(entry_count-1);assert(scroll_row==max_scroll()&&scroll_row>0&&scroll_row%columns()==0);
    int previous_scroll=scroll_row;handle_event({4,WIDTH-30,LIST_TOP+20,0,0,1});assert(scroll_row==previous_scroll-3*columns());
    select_row(0);drag.armed=true;drag.active=true;drag.candidate=false;drag.x=SIDE+8;drag.y=0;drag.px=WIDTH-22;drag.py=LIST_TOP+90;drag.mods=0;
    for(bool& b:drag.base)b=false;update_drag();assert(selection_count()==columns());end_drag();
    ::layout(600,360);assert(columns()==3&&scroll_row%3==0);snapshot(".icon-view-small.ppm");
    set_icon_view(false);assert(saved.load()&&!saved.icons);assert(columns()==1);
    clean.save();load_preferences(true);::layout(860,560);
    puts("PASS: typed file icons, legacy view preferences, saved grid/details modes, grid hit testing, keyboard ranges, marquee, scrolling and compact layout");
}
