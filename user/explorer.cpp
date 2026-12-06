// Native, freestanding file manager. Host tests exercise the same filesystem
// and input code through NATIVE_HOST_TEST; no host GUI toolkit is involved.
#include "user/native_ui.h"
#include "user/native_audio.h"
#include "user/native_tools.h"
#include "user/native_dialog.h"
#include "user/file_search_engine.h"
#include "user/native_file_totals.h"
#include "user/zip_create.h"
#include "user/native_text.h"
#include "user/native_controls.h"
#include "src/gui/window_input.h"
#include "src/core/app.h"
#include "src/core/process_info.h"
static char current_dir[256]="/home";
static char operation_log[2048];
static void print(const char* s) {
    unsigned at=native_length(operation_log);
    while(*s && at+1<sizeof(operation_log)) operation_log[at++]=*s++;
    operation_log[at]=0;
}
static void print_dec(uint64_t n) { char b[24]; native_number(n,b); print(b); }
#include "user/wiz_cmd.h"

constexpr int SIDE=164,ROW=34,ADDRESS_X=156,ADDRESS_Y=12,ADDRESS_H=30,
    ADDRESS_TEXT_X=168,DIALOG_TEXT_INSET=30;
static int WIDTH=860,HEIGHT=560,LIST_TOP=138,VISIBLE=11,place_step=43;
constexpr uint32_t BG=0xff1a1925, PANEL=0xff222131, LINE=0xff39334b,
    INK=0xffeeebf8, MUTED=0xffa49bb6, BLUE=0xffc9b5ff;
struct ExplorerEntry { char name[256]; uint64_t size,type; bool external_drive; char trash_box[256],original[256]; file_datetime modified; };
static ExplorerEntry entries[512];
static int entry_count=0, selected=-1, scroll_row=0;
enum SortColumn { SORT_NAME, SORT_TYPE, SORT_SIZE, SORT_MODIFIED };
static SortColumn sort_column=SORT_NAME;
static bool sort_descending=false;
static void sort_entries();
static bool show_hidden=false, listing_truncated=false, listing_error=false, dirty=true;
static char history[32][256]; static int history_count=0, history_at=-1;
static bool selection[512];
static int selection_anchor=-1;
static int selection_count(){int n=0;for(int i=0;i<entry_count;++i)if(selection[i])++n;return n;}
static void clear_selection(){for(bool& value:selection)value=false;selected=-1;selection_anchor=-1;}
static char clipboard_paths[512][256];
static int clipboard_count=0;
static struct { bool active, apply_all, deleting, scanning, trashing, restoring, purging, ready, error, skip_errors,omit[512]; int index, count, policy;
    uint64_t mount_generation;
    char paths[512][256],records[512][256],directory[256],root_directory[256]; } batch;
struct OperationCount {uint64_t bytes,files,folders;};
static struct {
    OperationCount total,done,roots[512];
    uint64_t started,elapsed,skipped;
    int scan_root;
} progress;
// A resumable depth-first walk keeps large trees out of the UI's 512-row limit
// and avoids using the userspace call stack for recursion.
static struct {
    struct Level {char source[256],destination[256];uint64_t next;bool incomplete;};
    Level levels[128];
    unsigned depth;
    bool pending;
} tree;
static bool replacing=false;
static int conflict_choice=0;
static char clipboard[256]; static bool clipboard_cut=false;
static char status_line[192]="Double-click a folder or app to open it.";
static char edit_text[256], dialog_target[256], dialog_text[4097];
enum Dialog { NONE, NEW_FOLDER, RENAME, DELETE_ITEM, PREVIEW, PACKAGE_RESULT, NEW_FILE, OPEN_WITH, TRANSFER, CONFLICT, DELETE_FOREVER, EMPTY_TRASH, ERROR_ITEM, ZIP_NAME, ZIP_PROGRESS, PROPERTIES };
static Dialog dialog=NONE;
static NativeFileTotals properties_totals;
static char properties_base[4097];
static NativeDialogRows properties_rows;
static bool properties_recursive=false;
static int properties_scroll=0,properties_max_scroll=0;
static bool address_edit=false, edit_replace=false;
static NativeTextInput address_input,dialog_input;
static bool field_dirty=false,painted_address_edit=false;
static char address[256]="/home";
static ZipCreator zip_writer;
static char zip_paths[512][256];
static unsigned zip_count=0;
static NativeFileSearch<512> explorer_search;
static char search_query[128];
static NativeTextInput search_input;
static bool search_view=false,search_edit=false,search_replace=true;
static int search_width(){return WIDTH>=760?220:160;}
static int search_x(){return WIDTH-18-search_width();}
static int address_right(){return search_x()-8;}
static bool navigate(const char* path,bool remember=true);
static void begin_zip();
static void advance_zip();
static void clear_search();
static void begin_search();
static void advance_search();
static uint64_t window_id=0, frame=0, last_click_frame=0;
static int last_click=-1;
static int hovered_button=-1,painted_hovered_button=-1;
static NativeSurface surface{};
static bool context_open=false,toolbar_more=false;
static int more_item=0;
struct ExplorerDrive { char name[256], path[256]; };
static ExplorerDrive drives[8];
static int drive_count=0;
static bool devices_expanded=true;
static bool current_external=false;
static uint64_t storage_generation=0,last_storage_poll=0;
constexpr int DRIVE_ROW=30,DRIVE_ICON_X=38,DRIVE_TEXT_X=66,DRIVE_LEFT=32;
static int place_height(){return place_step<36?place_step:36;}
static void layout_sidebar(){
    int reserve=drive_count?36:0;
    place_step=(HEIGHT-72-101-reserve)/6;
    if(place_step>43)place_step=43;
}
static struct {
    bool active, move, success;
    file_info source_info;
    FileSnapshot snapshot;
    uint64_t input, output, total, done, started, elapsed;
    char source[256], destination[256], temporary[256], name[256], message[192];
} transfer;
static uint64_t transfer_clock() {
    ProcessTotals totals{}; ProcessMetadata metadata{};
    native_call(218,0,0,(uint64_t)&totals,(uint64_t)&metadata);
    return metadata.tick_ms;
}
static int context_x=0,context_y=0;
constexpr int CONTEXT_ITEMS=11;
static int CONTEXT_ROW=31,CONTEXT_HEIGHT=CONTEXT_ITEMS*31+14;

static void status(const char* text) { native_copy(status_line,sizeof(status_line),text); dirty=true; }
static int compare(const char* a,const char* b) {
    while(*a&&*b) { unsigned x=(unsigned char)*a++,y=(unsigned char)*b++;
        if(x>='A'&&x<='Z')x+=32;if(y>='A'&&y<='Z')y+=32;if(x!=y)return x<y?-1:1; }
    return *a?1:*b?-1:0;
}
static uint64_t date_key(const file_datetime& d){
    return (((((uint64_t)d.year*13+d.month)*32+d.day)*24+d.hour)*60+d.minute)*60+d.second;
}
static const char* entry_extension(const ExplorerEntry& e){
    const char* ext="";for(const char* p=e.name;*p;++p){if(*p=='/')ext="";else if(*p=='.')ext=p;}return ext;
}
static int entry_compare(const ExplorerEntry& a,const ExplorerEntry& b){
    if((a.type==2)!=(b.type==2))return a.type==2?-1:1;
    int result=0;
    if(sort_column==SORT_SIZE)result=a.size<b.size?-1:a.size>b.size?1:0;
    else if(sort_column==SORT_TYPE)result=compare(entry_extension(a),entry_extension(b));
    else if(sort_column==SORT_MODIFIED){auto x=date_key(a.modified),y=date_key(b.modified);result=x<y?-1:x>y?1:0;}
    if(!result)result=compare(a.name,b.name);
    return sort_descending?-result:result;
}
static void sort_entries(){
    for(int i=1;i<entry_count;++i)for(int j=i;j>0&&entry_compare(entries[j],entries[j-1])<0;--j){
        auto value=entries[j];entries[j]=entries[j-1];entries[j-1]=value;
        bool chosen=selection[j];selection[j]=selection[j-1];selection[j-1]=chosen;
        if(selected==j)selected=j-1;else if(selected==j-1)selected=j;
    }
    selection_anchor=selected;last_click=-1;
}
static void choose_sort(SortColumn column){
    if(search_view&&explorer_search.active){status("Wait for search to finish before sorting.");return;}
    sort_descending=sort_column==column?!sort_descending:false;sort_column=column;
    sort_entries();scroll_row=0;dirty=true;
}
static void date_text(const file_datetime& d,char* out){
    if(!d.year){native_copy(out,32,"Unknown");return;}
    char number[24];native_number(d.year,out);
    const unsigned parts[]={d.month,d.day,d.hour,d.minute};
    for(int i=0;i<4;++i){wz_append(out,32,i<2?"-":i==2?" ":":");if(parts[i]<10)wz_append(out,32,"0");native_number(parts[i],number);wz_append(out,32,number);}
}
static bool inside_folder(const char* path,const char* folder){
    // Be conservative about case aliases on FAT/exFAT as well as exact paths.
    unsigned n=native_length(folder);
    if(native_length(path)<n)return false;
    for(unsigned i=0;i<n;++i){unsigned a=(unsigned char)path[i],b=(unsigned char)folder[i];
        if(a>='A'&&a<='Z')a+=32;if(b>='A'&&b<='Z')b+=32;if(a!=b)return false;}
    return (n==1&&folder[0]=='/')||!path[n]||path[n]=='/';
}
static bool join_path(const char* dir,const char* name,char* out) {
    if(name[0]=='/')return native_copy(out,256,name);
    return wz_join(out,256,dir,wiz_str_equal(dir,"/")?"":"/",name);
}
static bool selected_path(char* path) {
    if(wiz_str_equal(current_dir,"trash:"))return selected>=0&&selected<entry_count&&selection[selected]&&join_path(entries[selected].trash_box,"item",path);
    return selected>=0&&selected<entry_count&&selection[selected]&&join_path(current_dir,entries[selected].name,path);
}
static bool valid_filename(const char* name);
#include "user/explorer_trash.h"
static bool trash_view(){return wiz_str_equal(current_dir,"trash:");}
static bool trash_has_items=false;
static void refresh_trash_icon(){
    trash_has_items=false;
    static char roots[32][256];int count=0;trash_roots(roots,count);
    for(int root=0;root<count;++root)for(uint64_t i=0;i<8192;++i){
        char name[256],box[256],payload[256],metadata[256];uint64_t size=0,type=0;
        if(sys_readdir(roots[root],i,name,&size,&type)<=0)break;
        if(type!=2||!valid_filename(name)||!join_path(roots[root],name,box)||!trash_box_paths(box,payload,metadata))continue;
        file_info info{};
        if(sys_stat(payload,&info)==0&&(info.type==1||info.type==2)){trash_has_items=true;return;}
    }
}
static void layout(int width,int height);
static void restore_selection();
static void load_trash(){
    static char roots[32][256];int count=0;
    listing_error=!trash_roots(roots,count);
    for(int root=0;root<count;++root){uint64_t i=0;for(;i<8192;++i){
        char name[256],box[256],payload[256],metadata[256];uint64_t size=0,type=0;
        int64_t result=sys_readdir(roots[root],i,name,&size,&type);
        if(result<0){listing_error=true;break;}if(!result)break;
        if(type!=2||!valid_filename(name)||!join_path(roots[root],name,box)||!trash_box_paths(box,payload,metadata))continue;
        file_info info{};if(sys_stat(payload,&info)!=0)continue;
        if(info.type!=1&&info.type!=2){listing_error=true;continue;}
        if(entry_count==512){listing_truncated=true;return;}
        ExplorerEntry value{};value.type=info.type;value.size=info.size;value.modified=info.modified;native_copy(value.trash_box,256,box);
        TrashRecord record{};
        if(trash_read(box,record)&&record.type==info.type){
            const char* leaf=record.original;for(const char* p=leaf;*p;++p)if(*p=='/')leaf=p+1;
            native_copy(value.name,256,leaf);native_copy(value.original,256,record.original);
        }else wz_join(value.name,256,"Recovered item ",name,"");
        int at=entry_count++;while(at>0&&compare(value.name,entries[at-1].name)<0){entries[at]=entries[at-1];--at;}entries[at]=value;
    }if(i==8192)listing_truncated=true;}
}
static void refresh_drives() {
    uint64_t generation=native_call(221,0);
    drive_count=0;
    char name[256];uint64_t size,type;
    for(uint64_t i=0;i<8192;++i){
        if(sys_readdir("/mnt",i,name,&size,&type)<=0)break;
        if(type!=2||wiz_str_equal(name,".")||wiz_str_equal(name,".."))continue;
        ExplorerDrive drive{};
        if(!join_path("/mnt",name,drive.path)||(int64_t)native_call(221,1,(uint64_t)drive.path)!=1)continue;
        native_copy(drive.name,sizeof(drive.name),name);
        if(drive_count==8)break;
        int at=drive_count++;
        while(at>0&&compare(drive.name,drives[at-1].name)<0){drives[at]=drives[at-1];--at;}
        drives[at]=drive;
    }
    storage_generation=generation;
    layout_sidebar();
}
static void load_directory() {
    explorer_search.cancel();search_view=search_edit=false;search_query[0]=0;
    refresh_drives();
    current_external=(int64_t)native_call(221,1,(uint64_t)current_dir)==1;
    context_open=toolbar_more=false;
    clear_selection();entry_count=0;scroll_row=0;last_click=-1;listing_truncated=false;listing_error=false;
    if(trash_view()){
        current_external=false;load_trash();sort_entries();trash_has_items=entry_count>0;native_copy(address,256,"trash:");
        status(listing_error?"Some Trash locations could not be read. Reconnect storage, then Refresh.":listing_truncated?
            "Showing the first 512 Trash items. Empty Trash removes all connected Trash contents.":"Select items to Restore or permanently delete. Trash continues to use disk space.");return;
    }
    refresh_trash_icon();
    char name[256]; uint64_t size,type;
    // Bound work even on broken drivers or directories full of hidden files.
    uint64_t i=0;
    for(;i<8192;++i) {
        int64_t result=sys_readdir(current_dir,i,name,&size,&type);
        if(result<=0) { listing_error=result<0;break; }
        if(wiz_str_equal(name,".")||wiz_str_equal(name,"..")||compare(name,TRASH_STORE)==0||(!show_hidden&&name[0]=='.'))continue;
        if(entry_count==512) { listing_truncated=true;break; }
        ExplorerEntry value{};native_copy(value.name,sizeof(value.name),name);value.size=size;value.type=type;
        char metadata_path[256];file_info metadata{};
        if(join_path(current_dir,name,metadata_path)&&sys_stat(metadata_path,&metadata)==0)value.modified=metadata.modified;
        if(wiz_str_equal(current_dir,"/mnt")&&type==2){
            char path[256];value.external_drive=join_path(current_dir,name,path)&&(int64_t)native_call(221,1,(uint64_t)path)==1;
        }
        int at=entry_count++;
        while(at>0 && ((value.type==2&&entries[at-1].type!=2) ||
              ((value.type==2)==(entries[at-1].type==2)&&compare(value.name,entries[at-1].name)<0))) {
            entries[at]=entries[at-1];--at;
        }
        entries[at]=value;
    }
    if(i==8192)listing_truncated=true;
    sort_entries();
    native_copy(address,sizeof(address),current_dir);
    if(listing_error)status("Folder read failed. Reconnect storage, then Refresh.");
    else if(listing_truncated)status("Showing the first 512 items; this folder has more entries.");
    else status("Ctrl-click to toggle, Shift-click for a range, Ctrl+A for all. Double-click to open.");
    dirty=true;
}
static void clear_search(){
    explorer_search.cancel();search_view=search_edit=false;search_query[0]=0;load_directory();
}
static void begin_search(){
    if(trash_view()){status("Search is available in ordinary folders.");return;}
    if(!search_query[0]){clear_search();return;}
    explorer_search.cancel();
    if(!explorer_search.begin(current_dir,search_query)){status("Cannot search this folder.");return;}
    search_view=true;search_edit=false;address_edit=context_open=false;clear_selection();entry_count=0;scroll_row=0;
    listing_error=listing_truncated=false;status("Searching this folder and its subfolders...");
}
static void advance_search(){
    if(!search_view||!explorer_search.active||dialog!=NONE)return;
    unsigned before=explorer_search.count;explorer_search.step();
    for(unsigned i=before;i<explorer_search.count;++i){auto& value=entries[i];value={};
        native_copy(value.name,256,explorer_search.results[i].path);value.size=explorer_search.results[i].size;value.type=explorer_search.results[i].type;}
    entry_count=(int)explorer_search.count;
    if(!explorer_search.active){
        for(int i=0;i<entry_count;++i){file_info info{};if(sys_stat(entries[i].name,&info)==0)entries[i].modified=info.modified;}
        sort_entries();
    }listing_error=explorer_search.skipped>0;listing_truncated=explorer_search.truncated;
    if(before!=explorer_search.count||!explorer_search.active||frame%15==0){
        char line[192],number[24];native_number(entry_count,number);native_copy(line,sizeof(line),number);
        wz_append(line,sizeof(line),explorer_search.active?" matches. Searching...":explorer_search.truncated?" matches. Result limit reached.":" matches. Search complete.");
        if(explorer_search.skipped)wz_append(line,sizeof(line)," Some folders/items were skipped.");
        wz_append(line,sizeof(line)," Clear search to return to the folder.");status(line);
    }
}
static void open_containing_folder(){
    char path[256],parent[256];if(!selected_path(path))return;
    const char* leaf=path;for(const char* p=path;*p;++p)if(*p=='/')leaf=p+1;
    char name[256];native_copy(name,256,leaf);tool_parent(path,parent);
    if(navigate(parent))for(int i=0;i<entry_count;++i)if(tool_equal(entries[i].name,name)){
        selection[i]=true;selected=selection_anchor=i;scroll_row=i>VISIBLE-1?i-VISIBLE+1:0;break;}
}
static bool navigate(const char* path,bool remember) {
    char absolute[256]; file_info info{};
    if(wiz_str_equal(path,"trash:"))native_copy(absolute,256,"trash:");
    else {
        if(!wz_absolute(path,absolute,sizeof(absolute))) { status("That path is too long.");return false; }
        if(trash_internal(absolute)){status("Open Trash from the sidebar to Restore or permanently delete its contents.");return false;}
        if(sys_stat(absolute,&info)!=0||info.type!=2) { status("Cannot open that folder. Check the path and storage.");return false; }
    }
    if(remember) {
        history_count=history_at+1;
        if(history_count==32) { for(int i=1;i<32;++i)native_copy(history[i-1],256,history[i]);--history_count; }
        native_copy(history[history_count++],256,absolute);history_at=history_count-1;
    }
    native_copy(current_dir,sizeof(current_dir),absolute);
    if(!trash_view())native_call(80,(uint64_t)current_dir); // App launches inherit the folder being browsed.
    address_edit=false;load_directory();layout(WIDTH,HEIGHT);return true;
}
static void poll_storage_changes() {
    if(frame-last_storage_poll<30||dialog!=NONE||address_edit||search_edit||context_open||search_view)return;
    last_storage_poll=frame;
    uint64_t generation=native_call(221,0);
    if((int64_t)generation<0||generation==storage_generation)return;
    file_info info{};
    if(current_external&&sys_stat(current_dir,&info)!=0){navigate("/mnt",false);return;}
    static char chosen[512][256];int chosen_count=0,previous_scroll=scroll_row;
    for(int i=0;i<entry_count;++i)if(selection[i])native_copy(chosen[chosen_count++],256,trash_view()?entries[i].trash_box:entries[i].name);
    load_directory();
    for(int i=0;i<entry_count;++i)for(int j=0;j<chosen_count;++j)if(wiz_str_equal(trash_view()?entries[i].trash_box:entries[i].name,chosen[j])){
        selection[i]=true;if(selected<0)selected=selection_anchor=i;break;}
    scroll_row=previous_scroll;
    int maximum=entry_count-VISIBLE;if(maximum<0)maximum=0;
    if(scroll_row>maximum)scroll_row=maximum;
}
static void history_step(int direction) {
    int next=history_at+direction;
    if(next>=0&&next<history_count&&navigate(history[next],false))history_at=next;
}
static void select_row(int index,uint32_t mods=0) {
    if(index<0||index>=entry_count)return;
    if((mods&WIN_MOD_SHIFT)&&selection_anchor>=0){
        if(!(mods&WIN_MOD_CTRL))for(bool& value:selection)value=false;
        int first=index<selection_anchor?index:selection_anchor,last=index>selection_anchor?index:selection_anchor;
        for(int i=first;i<=last;++i)selection[i]=true;
    }else if(mods&WIN_MOD_CTRL){selection[index]=!selection[index];selection_anchor=index;}
    else {for(bool& value:selection)value=false;selection[index]=true;selection_anchor=index;}
    selected=index;if(selected<scroll_row)scroll_row=selected;
    if(selected>=scroll_row+VISIBLE)scroll_row=selected-VISIBLE+1;
    last_click=-1;dirty=true;
    if(trash_view()&&selection_count()==1)status(entries[selected].original[0]?entries[selected].original:"Original location unavailable. This item remains in Trash.");
    else if(selection_count()>1){char n[24],line[80];native_number(selection_count(),n);wz_join(line,sizeof(line),n," items selected","");status(line);}
    else if(wiz_name_is_package(entries[selected].name))status("Double-click runs this app. Install adds it to Start; Pin keeps it in this location.");
}
static void open_with_notepad();
static void open_with_viewer();
static void open_with_music();
static bool image_document(const char* name) {
    return native_image_file(name);
}
static bool text_document(const char* name) {
    const char* extension=name;for(const char* p=name;*p;++p)if(*p=='.')extension=p;
    const char* supported[]={".txt",".md",".log",".cfg",".ini",".json",".csv",".c",".cpp",".h"};
    for(const char* candidate:supported)if(compare(extension,candidate)==0)return true;
    return false;
}
static void open_selected() {
    if(trash_view()){restore_selection();return;}
    char path[256];if(!selected_path(path))return;
    if(entries[selected].type==2) { navigate(path);return; }
    if(app_name_supported(path)) {
        int64_t pid=native_call(213,(uint64_t)path,1);
        if(pid<=0){status("Could not launch this app. Its package may be invalid or unsupported.");return;}
        status("App opened independently. Console apps use their own terminal.");return;
    }
    if(text_document(path)){open_with_notepad();return;}
    if(image_document(path)){open_with_viewer();return;}
    if(native_music_file(path)){open_with_music();return;}
    if(tool_extension(path,".zip")){
        if(tool_open(path)<=0)status("Could not open Archive Manager. Check /bin/archive_manager.wiz.");
        else status("ZIP opened in Archive Manager.");return;
    }
    uint64_t fd=sys_open(path,0);if(fd==(uint64_t)-1){status("Cannot read that file.");return;}
    uint64_t n=sys_read(fd,dialog_text,sizeof(dialog_text)-1);sys_close(fd);
    if(n>=sizeof(dialog_text)){status("File read failed.");return;}
    bool binary=false;for(uint64_t i=0;i<n;++i)if((uint8_t)dialog_text[i]<32&&dialog_text[i]!='\n'&&dialog_text[i]!='\r'&&dialog_text[i]!='\t')binary=true;
    if(binary)native_copy(dialog_text,sizeof(dialog_text),"This file has binary content. A viewer for this file type is not installed.");
    else dialog_text[n]=0;
    native_copy(dialog_target,sizeof(dialog_target),entries[selected].name);dialog=PREVIEW;dirty=true;
}
static void open_with_notepad() {
    char path[256];if(!selected_path(path)||entries[selected].type!=1)return;
    int64_t pid=native_call(216,(uint64_t)"/bin/notepad.wiz",(uint64_t)path);
    if(pid<=0){status("Could not open Notepad. Check that /bin/notepad.wiz is available.");return;}
    dialog=NONE;status("File opened in Notepad.");
}
static void extract_selected(){
    char path[256];if(selection_count()!=1||!selected_path(path)||entries[selected].type!=1||!tool_extension(path,".zip"))return;
    if((int64_t)native_call(216,(uint64_t)"/share/system/extract.wiz",(uint64_t)path,0)<=0)
        status("Could not open the extraction dialog. Check /share/system/extract.wiz.");
}
static void choose_open_with() {
    if(selected<0||entries[selected].type!=1)return;
    dialog=OPEN_WITH;address_edit=false;dirty=true;
}
static void open_with_viewer() {
    char path[256];if(!selected_path(path)||entries[selected].type!=1)return;
    int64_t pid=native_call(216,(uint64_t)"/bin/image_viewer.wiz",(uint64_t)path);
    if(pid<=0){status("Could not open Image Viewer. Check /bin/image_viewer.wiz.");return;}
    dialog=NONE;status("File opened in Image Viewer.");
}
static void open_with_music() {
    char path[256];if(!selected_path(path)||entries[selected].type!=1)return;
    int64_t pid=native_call(216,(uint64_t)"/bin/music_player.wiz",(uint64_t)path);
    if(pid<=0){status("Could not open Music Player. Check /bin/music_player.wiz.");return;}
    dialog=NONE;status("File opened in Music Player.");
}
static void begin_dialog(Dialog kind) {
    if(search_view){status("Open the containing folder before changing this item.");return;}
    if(trash_view()&&kind==DELETE_ITEM)kind=DELETE_FOREVER;
    if(kind==RENAME&&selection_count()!=1){status("Select one item to rename.");return;}
    if(trash_view()&&(kind==RENAME||kind==NEW_FILE||kind==NEW_FOLDER))return;
    if(kind==RENAME&&!selected_path(dialog_target))return;
    if(kind==DELETE_ITEM||kind==DELETE_FOREVER){
        if(!selection_count())return;
        for(int i=0;i<entry_count;++i)if(selection[i]){
            if(trash_view())native_copy(dialog_target,256,entries[i].name);
            else if(!join_path(current_dir,entries[i].name,dialog_target))return;break;}
    }
    if((kind==DELETE_ITEM||kind==DELETE_FOREVER)&&selection_count()>1){char n[24];native_number(selection_count(),n);wz_join(dialog_target,sizeof(dialog_target),n," selected items","");}
    if(kind==EMPTY_TRASH){if(!trash_view())return;native_copy(dialog_target,256,"All Trash contents on connected drives.");}
    edit_text[0]=0;
    if(kind==RENAME)native_copy(edit_text,sizeof(edit_text),entries[selected].name);
    if(kind==NEW_FOLDER)native_copy(edit_text,sizeof(edit_text),"New folder");
    if(kind==NEW_FILE)native_copy(edit_text,sizeof(edit_text),"New file.txt");
    dialog_input.first=0;dialog_input.cursor.reset((unsigned)frame);
    edit_replace=true;address_edit=false;dialog=kind;dirty=true;
}
static void begin_zip(){
    if(trash_view()||batch.active||zip_writer.active()||!selection_count())return;
    explorer_search.cancel();zip_count=0;
    for(int i=0;i<entry_count;++i)if(selection[i]){
        if(!join_path(current_dir,entries[i].name,zip_paths[zip_count])){status("A selected path is too long.");return;}++zip_count;}
    native_copy(edit_text,sizeof(edit_text),"Archive.zip");
    if(zip_count==1){const char* leaf=zip_paths[0];for(const char* p=leaf;*p;++p)if(*p=='/')leaf=p+1;
        if(native_length(leaf)+4<sizeof(edit_text)){native_copy(edit_text,sizeof(edit_text),leaf);wz_append(edit_text,sizeof(edit_text),".zip");}}
    dialog=ZIP_NAME;context_open=address_edit=search_edit=false;edit_replace=true;dialog_input={};
    status("Choose a new ZIP filename. Selected sources will be kept.");
}
static void advance_zip(){
    if(!zip_writer.active())return;
    zip_writer.step();
    if(!zip_writer.active()){
        dialog=NONE;load_directory();status(zip_writer.message);
        if(zip_writer.success){const char* leaf=zip_writer.target;for(const char* p=leaf;*p;++p)if(*p=='/')leaf=p+1;
            for(int i=0;i<entry_count;++i)if(tool_equal(entries[i].name,leaf)){selection[i]=true;selected=selection_anchor=i;
                scroll_row=i>=VISIBLE?i-VISIBLE+1:0;break;}}
    }else if(frame%6==0)dirty=true;
}
static bool valid_filename(const char* name) {
    if(!*name||wiz_str_equal(name,".")||wiz_str_equal(name,".."))return false;
    for(const unsigned char* p=(const unsigned char*)name;*p;++p)if(*p=='/'||*p<32)return false;
    return true;
}
static void delete_selection(bool empty=false);
static void trash_selection();
static void commit_dialog() {
    if(dialog==PROPERTIES)properties_totals.cancel();
    if(dialog==PREVIEW||dialog==PACKAGE_RESULT||dialog==PROPERTIES){dialog=NONE;dirty=true;return;}
    char path[256];int64_t result=-1;
    if(dialog==ZIP_NAME){
        if(!tool_extension(edit_text,".zip")&&!wz_append(edit_text,sizeof(edit_text),".zip")){status("ZIP filename is too long.");return;}
        char destination[256];
        if(!valid_filename(edit_text)||!zip_path(edit_text,false)||!join_path(current_dir,edit_text,destination)){
            status("Use a valid ZIP filename without folders, trailing spaces or dots.");return;}
        static const char* chosen[512];for(unsigned i=0;i<zip_count;++i)chosen[i]=zip_paths[i];
        if(!zip_writer.begin(chosen,zip_count,current_dir,destination)){status(zip_writer.message);return;}
        dialog=ZIP_PROGRESS;status(zip_writer.message);return;
    }
    if(dialog==DELETE_ITEM){trash_selection();return;}
    if(dialog==EMPTY_TRASH){delete_selection(true);return;}
    if(dialog==DELETE_FOREVER) {
        delete_selection();return;
    } else {
        if(!valid_filename(edit_text)||!join_path(current_dir,edit_text,path)){status("Use a nonempty name without '/' that fits the path.");return;}
        if(dialog==NEW_FOLDER)result=sys_mkdir(path,0755);
        else if(dialog==RENAME)result=sys_rename(dialog_target,path);
        else if(dialog==NEW_FILE) {
            file_info existing{};
            if(sys_stat(path,&existing)!=0) { uint64_t fd=sys_open(path,0xc1);if(fd!=(uint64_t)-1){sys_close(fd);result=0;} }
        }
    }
    if(result!=0){status("Operation failed: name exists, folder is not empty, or storage is unavailable.");return;}
    dialog=NONE;load_directory();status("Done.");
}
static void copy_selection(bool cut) {
    if(search_view&&cut){status("Open the containing folder before moving this item.");return;}
    if(trash_view())return;
    if(!selection_count())return;
    clipboard_count=0;
    for(int i=0;i<entry_count;++i)if(selection[i]){
        if(!join_path(current_dir,entries[i].name,clipboard_paths[clipboard_count])){status("A selected path is too long.");clipboard_count=0;clipboard[0]=0;return;}
        ++clipboard_count;
    }
    if(!clipboard_count)return;
    native_copy(clipboard,sizeof(clipboard),clipboard_paths[0]);
    clipboard_cut=cut;status(cut?"Ready to move. Open a destination folder, then Paste.":"Ready to copy. Open a destination folder, then Paste.");
}
static void copy_as_path(){
    if(selected<0||!selection_count())return;
    static char paths[512*257];paths[0]=0;
    for(int i=0;i<entry_count;++i)if(selection[i]){
        char path[256];if(!(trash_view()?join_path(entries[i].trash_box,"item",path):join_path(current_dir,entries[i].name,path))){status("A selected path is too long.");return;}
        if(paths[0])wz_append(paths,sizeof(paths),"\n");wz_append(paths,sizeof(paths),path);
    }
    status(native_clipboard_set(paths,native_length(paths))?"Selected paths copied.":"Could not copy the paths.");
}
static void start_next_transfer();
static void skip_failed_item();
static void pause_error(const char* message){
    native_copy(transfer.message,sizeof(transfer.message),message);status(message);
    if(batch.active&&batch.ready){batch.error=true;dialog=ERROR_ITEM;if(batch.skip_errors)skip_failed_item();}
    else {batch.active=false;dialog=TRANSFER;}
}
static void credit_operation(uint64_t bytes,uint64_t files,uint64_t folders){
    progress.done.bytes+=bytes;progress.done.files+=files;progress.done.folders+=folders;
    // Trees can change after scanning; never display more work than the total.
    if(progress.total.bytes<progress.done.bytes)progress.total.bytes=progress.done.bytes;
    if(progress.total.files<progress.done.files)progress.total.files=progress.done.files;
    if(progress.total.folders<progress.done.folders)progress.total.folders=progress.done.folders;
}
static bool trash_bookkeeping(const char* path){
    if(!batch.purging)return false;
    const char* suffix=nullptr;
    for(const char* p=path;*p;++p)if(*p=='/'&&p[1]=='.'){
        unsigned i=0;while(TRASH_STORE[i]&&p[i+1]==TRASH_STORE[i])++i;
        if(!TRASH_STORE[i]&&(!p[i+1]||p[i+1]=='/')){suffix=p+i+1;break;}
    }
    if(!suffix)return false;
    if(!*suffix)return true; // store
    ++suffix;while(*suffix&&*suffix!='/')++suffix;
    if(!*suffix)return true; // entry box
    return wiz_str_equal(suffix,"/origin");
}
static void complete_transfer_item(){
    if(tree.depth){
        // Moves remove children from the live directory listing, shifting the
        // next child into the current index. Copies leave the listing intact.
        if(!batch.deleting&&!clipboard_cut)++tree.levels[tree.depth-1].next;
        tree.pending=false;dialog=TRANSFER;dirty=true;return;
    }
    ++batch.index;start_next_transfer();
}
static void finish_transfer(const char* message,bool success=false) {
    if(transfer.input!=(uint64_t)-1)sys_close(transfer.input);
    if(transfer.output!=(uint64_t)-1)sys_close(transfer.output);
    transfer.input=transfer.output=(uint64_t)-1;
    transfer.active=false;
    transfer.success=success;
    if(transfer.temporary[0]){sys_unlink(transfer.temporary);transfer.temporary[0]=0;}
    if(!success){pause_error(message);return;}
    if(!batch.active)load_directory();native_copy(transfer.message,sizeof(transfer.message),message);
    status(message);dialog=NONE;
    if(success&&batch.active)complete_transfer_item();
}
static void cancel_transfer() {
    bool deleting=batch.deleting,scanning=batch.scanning;
    batch.active=false;batch.error=false;
    if(transfer.active)finish_transfer("Transfer cancelled. The source file was kept.");
    else {dialog=NONE;load_directory();status(scanning?"Cancelled before any changes.":
        deleting?"Deletion stopped. Items already deleted cannot be restored.":"Transfer cancelled. Completed items were kept.");}
}
static void begin_transfer(int choice);
static void walk_folder();
static void scan_operation();
static void transfer_problem(const char* message);
static void advance_transfer() {
    if(batch.error)return;
    if(batch.active&&batch.ready&&native_call(221,0)!=batch.mount_generation){
        batch.ready=false;
        const char* message="Storage changed. Operation stopped. Verify the drives before starting again.";
        if(transfer.active)finish_transfer(message);else transfer_problem(message);
        return;
    }
    if(batch.active){
        if(batch.scanning){
            for(unsigned i=0;i<32&&batch.active&&batch.scanning&&!batch.error;++i)scan_operation();
            return;
        }
        progress.elapsed=transfer_clock()-progress.started;
    }
    if(!transfer.active){if(batch.active&&dialog==TRANSFER){
        if(tree.depth&&!tree.pending)walk_folder();else begin_transfer(batch.policy);
    }return;}
    static char block[65536];
    uint64_t want=transfer.total-transfer.done;if(want>sizeof(block))want=sizeof(block);
    if(want){
        uint64_t read=sys_read(transfer.input,block,want);
        if(!read||read>want||sys_write(transfer.output,block,read)!=read){
            finish_transfer("Transfer failed. Check free space and the drive connection.");return;}
        transfer.done+=read;
    }
    transfer.elapsed=transfer_clock()-transfer.started;dirty=true;
    if(transfer.done<transfer.total)return;
    if(native_call(74,transfer.output)!=0){finish_transfer("Could not flush the destination drive. The source file was kept.");return;}
    file_info current{};
    bool append_only=transfer.snapshot.revision&FILE_SNAPSHOT_APPEND_ONLY;
    if(sys_validate(transfer.input,transfer.source,&transfer.snapshot)!=0||sys_stat(transfer.source,&current)!=0||current.type!=1||
       (append_only?current.size<transfer.total:current.size!=transfer.source_info.size)||(!append_only&&(
       current.modified.year!=transfer.source_info.modified.year||current.modified.month!=transfer.source_info.modified.month||
       current.modified.day!=transfer.source_info.modified.day||current.modified.hour!=transfer.source_info.modified.hour||
       current.modified.minute!=transfer.source_info.modified.minute||current.modified.second!=transfer.source_info.modified.second))){
        finish_transfer("The source changed during copying. Transfer stopped; the source was kept.");return;
    }
    sys_close(transfer.output);transfer.output=(uint64_t)-1;
    // The kernel owns replacement transactions and their cold-boot recovery.
    if((replacing?sys_publish(transfer.temporary,transfer.destination):sys_rename(transfer.temporary,transfer.destination))!=0){
        finish_transfer("Publication failed or could not be confirmed. The source was retained. Refresh to recover the drive.");return;}
    transfer.temporary[0]=0;
    if(transfer.move){
        int result=sys_consume(transfer.input,transfer.source,&transfer.snapshot);
        if(result!=-1)transfer.input=(uint64_t)-1;
        if(result!=0){finish_transfer("File copied; source changed or could not be removed, so it was kept.");return;}
        for(int i=0;i<clipboard_count;++i)if(wiz_str_equal(clipboard_paths[i],transfer.source))clipboard_paths[i][0]=0;
    }
    credit_operation(transfer.total,1,0);
    finish_transfer(transfer.move?"File moved.":"File copied.",true);
}
static void transfer_problem(const char* message) {
    transfer={};transfer.input=transfer.output=(uint64_t)-1;
    const char* name=clipboard;for(const char* p=clipboard;*p;++p)if(*p=='/')name=p+1;
    native_copy(transfer.name,sizeof(transfer.name),name);
    native_copy(transfer.destination,sizeof(transfer.destination),batch.deleting?clipboard:batch.directory);
    context_open=false;address_edit=false;pause_error(message);
}
static bool deletable_path(const char* path){
    const char* protected_paths[]={"/","/mnt","/dev","/proc","/sys"};
    for(const char* value:protected_paths)if(compare(path,value)==0)return false;
    char volume[256];if((int64_t)native_call(221,2,(uint64_t)path,(uint64_t)volume,256)!=0||compare(path,volume)==0)return false;
    // External volumes are removed through Eject, not recursive Delete.
    if(inside_folder(path,"/mnt")&&path[4]=='/'){
        bool root=true;for(const char* p=path+5;*p;++p)if(*p=='/')root=false;
        if(root&&(int64_t)native_call(221,1,(uint64_t)path)==1)return false;
    }
    return true;
}
static void delete_current_item(const file_info& info){
    if(!deletable_path(clipboard)||(!batch.purging&&trash_internal(clipboard))){transfer_problem("Use Trash for its contents and Eject for drives. This location cannot be deleted.");return;}
    transfer={};transfer.input=transfer.output=(uint64_t)-1;
    const char* name=clipboard;for(const char* p=clipboard;*p;++p)if(*p=='/')name=p+1;
    native_copy(transfer.name,sizeof(transfer.name),name);
    native_copy(transfer.destination,sizeof(transfer.destination),clipboard);
    if(info.type==1){
        if(sys_unlink(clipboard)!=0){transfer_problem("Could not delete this file. Remaining items were kept.");return;}
        if(!trash_bookkeeping(clipboard))credit_operation(info.size,1,0);finish_transfer("File deleted.",true);return;
    }
    if(tree.depth==128){transfer_problem("Folder nesting is too deep. Remaining items were kept.");return;}
    auto& level=tree.levels[tree.depth++];level={};native_copy(level.source,256,clipboard);
    tree.pending=false;dialog=TRANSFER;dirty=true;
}
static void begin_transfer(int choice=0) {
    if(batch.trashing){
        if(!deletable_path(clipboard)||trash_internal(clipboard)){transfer_problem("This location cannot be moved to Trash. The original was kept.");return;}
        char box[256];int result=trash_put(clipboard,box);
        if(!result){transfer_problem("Could not move this item to Trash. It was not permanently deleted.");return;}
        const auto& count=progress.roots[batch.index];credit_operation(count.bytes,count.files,count.folders);
        if(result==2){transfer_problem("Item is in Trash, but storage could not confirm a flush. Remaining items were kept.");return;}
        finish_transfer("Item moved to Trash.",true);return;
    }
    if(batch.restoring){
        char restored[256];int result=trash_restore(batch.records[batch.index],restored);if(!result){
            transfer_problem("Could not restore this item. It remains in Trash; its original location may be unavailable.");return;}
        const auto& count=progress.roots[batch.index];credit_operation(count.bytes,count.files,count.folders);
        if(result==2){transfer_problem("Item restored, but storage could not confirm a flush. Remaining items were kept.");return;}
        finish_transfer("Item restored. Existing names were kept.",true);return;
    }
    if(batch.deleting){file_info info{};
        if(sys_stat(clipboard,&info)!=0|| (info.type!=1&&info.type!=2)){transfer_problem("Cannot read this item. Deletion stopped.");return;}
        delete_current_item(info);return;
    }
    const char* name=clipboard;for(const char* p=clipboard;*p;++p)if(*p=='/')name=p+1;
    char destination[256];file_info info{},existing{};
    if(!join_path(batch.directory,name,destination)){transfer_problem("Destination path is too long.");return;}
    if(sys_stat(clipboard,&info)!=0){transfer_problem("The source is no longer available.");return;}
    if(info.type!=1&&info.type!=2){transfer_problem("Only regular files and folders can be copied or moved.");return;}
    if(info.type==2&&inside_folder(batch.directory,clipboard)){
        transfer_problem("Cannot copy or move a folder into itself or a subfolder.");return;
    }
    if(clipboard_cut&&compare(clipboard,destination)==0){
        const auto& count=progress.roots[batch.index];credit_operation(count.bytes,count.files,count.folders);
        transfer={};transfer.input=transfer.output=(uint64_t)-1;
        finish_transfer("Item is already in this folder.",true);return;
    }
    replacing=false;
    bool destination_exists=sys_stat(destination,&existing)==0;
    bool merge=destination_exists&&info.type==2&&existing.type==2&&!inside_folder(destination,clipboard);
    if(destination_exists&&!merge){
        if(!choice){
            native_copy(transfer.name,sizeof(transfer.name),name);native_copy(transfer.destination,256,destination);
            conflict_choice=0;context_open=false;address_edit=false;dialog=CONFLICT;dirty=true;return;
        }
        if(choice==2){
            bool found=false;
            const char* dot=nullptr;if(info.type==1)for(const char* p=name;*p;++p)if(*p=='.'&&p!=name)dot=p;
            unsigned stem=dot?(unsigned)(dot-name):native_length(name);
            for(unsigned i=1;i<=9999;++i){char leaf[256],number[24];if(stem>=sizeof(leaf))break;
                for(unsigned j=0;j<stem;++j)leaf[j]=name[j];leaf[stem]=0;
                native_number(i,number);
                if(!wz_append(leaf,sizeof(leaf)," (")||!wz_append(leaf,sizeof(leaf),number)||
                   !wz_append(leaf,sizeof(leaf),")")||(dot&&!wz_append(leaf,sizeof(leaf),dot)))break;
                if(join_path(batch.directory,leaf,destination)&&sys_stat(destination,&existing)!=0){found=true;break;}}
            if(!found){transfer_problem("Cannot find an available name that fits this path.");return;}
            destination_exists=false;
        }else{
            if(compare(clipboard,destination)==0){transfer_problem("Cannot replace an item with itself. Choose Rename to keep a copy.");return;}
            file_info source{};
            if(sys_stat(clipboard,&source)!=0||source.type!=1||existing.type!=1){transfer_problem("Replace supports files only. Choose Rename to keep both items.");return;}
            replacing=true;
        }
    }
    if(clipboard_cut && !replacing && !merge && (info.type==1||!tree.depth) && sys_rename(clipboard,destination)==0) {
        if(!tree.depth){const auto& count=progress.roots[batch.index];credit_operation(count.bytes,count.files,count.folders);}
        else credit_operation(info.size,1,0);
        for(int i=0;i<clipboard_count;++i)if(wiz_str_equal(clipboard_paths[i],clipboard))clipboard_paths[i][0]=0;
        transfer={};transfer.input=transfer.output=(uint64_t)-1;finish_transfer("Item moved.",true);return;
    }
    if(info.type==2){
        if(tree.depth==128){transfer_problem("Folder nesting is too deep. Remaining sources were kept.");return;}
        if(!destination_exists&&sys_mkdir(destination,0755)!=0){transfer_problem("Cannot create the destination folder.");return;}
        auto& level=tree.levels[tree.depth++];level={};
        native_copy(level.source,256,clipboard);native_copy(level.destination,256,destination);
        tree.pending=false;transfer={};transfer.input=transfer.output=(uint64_t)-1;
        native_copy(transfer.name,sizeof(transfer.name),name);native_copy(transfer.destination,256,destination);
        context_open=false;address_edit=false;dialog=TRANSFER;dirty=true;return;
    }
    fs_info capacity{};
    if(native_call(137,(uint64_t)batch.directory,(uint64_t)&capacity)==0){
        if(wiz_str_equal(capacity.fs_type,"FAT32")&&info.size>0xffffffffULL){transfer_problem("FAT32 files must be smaller than 4 GiB.");return;}
        if(info.size>capacity.free_bytes){transfer_problem("The destination drive does not have enough free space.");return;}
    }
    // Stage the copy with an exclusive name. The destination is never visible
    // partially written and rename never overwrites another user's file.
    char temporary[256];uint64_t out=(uint64_t)-1;
    for(unsigned attempt=0;attempt<64;++attempt) {
        char number[24],leaf[64];native_number(native_call(39)*64+attempt,number);
        wz_join(leaf,sizeof(leaf),".explorer-copy-",number,".tmp");
        if(!join_path(batch.directory,leaf,temporary)){transfer_problem("Destination path is too long.");return;}
        out=sys_open(temporary,0xc1);if(out!=(uint64_t)-1)break;
    }
    if(out==(uint64_t)-1){transfer_problem("Cannot create a temporary file in this folder. Check the drive and boot log.");return;}
    uint64_t in=sys_open(clipboard,0);
    if(in==(uint64_t)-1){sys_close(out);sys_unlink(temporary);transfer_problem("Cannot open the source file.");return;}
    transfer={};transfer.active=true;transfer.move=clipboard_cut;
    transfer.source_info=info;
    transfer.input=in;transfer.output=out;transfer.total=info.size;transfer.started=transfer_clock();
    native_copy(transfer.source,256,clipboard);native_copy(transfer.destination,256,destination);
    native_copy(transfer.temporary,256,temporary);native_copy(transfer.name,256,name);
    if(sys_snapshot(in,clipboard,&transfer.snapshot)!=0){finish_transfer("Cannot establish a stable source identity. The source was kept.");return;}
    if(transfer.snapshot.revision&FILE_SNAPSHOT_APPEND_ONLY){
        if(transfer.move){finish_transfer("Live logs can be copied, but cannot be moved.");return;}
        if(transfer.snapshot.size<info.size){finish_transfer("The log changed unexpectedly. Retry to capture a new copy.");return;}
        uint64_t added=transfer.snapshot.size-info.size;
        if(added>UINT64_MAX-progress.total.bytes||added>UINT64_MAX-progress.roots[batch.index].bytes){finish_transfer("The operation is too large to count safely.");return;}
        progress.total.bytes+=added;progress.roots[batch.index].bytes+=added;
        transfer.total=transfer.snapshot.size;
    }else if(transfer.snapshot.size!=info.size){finish_transfer("Cannot establish a stable source identity. The source was kept.");return;}
    context_open=false;address_edit=false;dialog=TRANSFER;dirty=true;
}
static void walk_folder(){
    auto& level=tree.levels[tree.depth-1];
    char name[256];uint64_t size=0,type=0;
    int64_t result=sys_readdir(level.source,level.next,name,&size,&type);
    if(result<0){transfer_problem("Could not read this folder. Remaining items were kept.");return;}
    if(!result){
        if(level.incomplete&&(batch.deleting||clipboard_cut)){
            --tree.depth;
            if(tree.depth){auto& parent=tree.levels[tree.depth-1];parent.incomplete=true;++parent.next;tree.pending=false;dialog=TRANSFER;}
            else {++batch.index;start_next_transfer();}
            dirty=true;return;
        }
        if(batch.deleting||clipboard_cut){
            if(sys_rmdir(level.source)!=0){native_copy(clipboard,256,level.source);
                transfer_problem(batch.deleting?"Could not remove the folder. Deletion stopped.":"Contents moved, but the source folder could not be removed.");return;}
            if(!batch.deleting)for(int i=0;i<clipboard_count;++i)if(wiz_str_equal(clipboard_paths[i],level.source))clipboard_paths[i][0]=0;
        }
        if(!trash_bookkeeping(level.source))credit_operation(0,0,1);
        --tree.depth;complete_transfer_item();return;
    }
    if(wiz_str_equal(name,".")||wiz_str_equal(name,"..")){++level.next;return;}
    if(!valid_filename(name)||!join_path(level.source,name,clipboard)){
        transfer_problem("A nested source path is invalid or too long. Remaining sources were kept.");return;
    }
    native_copy(batch.directory,256,level.destination);
    tree.pending=true;begin_transfer(batch.policy);
}
static void start_next_transfer(){
    tree.depth=0;tree.pending=false;
    native_copy(batch.directory,256,batch.root_directory);
    while(batch.index<batch.count&&batch.omit[batch.index])++batch.index;
    if(batch.index>=batch.count){
        batch.active=false;
        transfer.success=progress.skipped==0;
        if(clipboard_cut&&!batch.deleting&&!batch.trashing&&!batch.restoring){int n=0;for(int i=0;i<clipboard_count;++i)if(clipboard_paths[i][0])native_copy(clipboard_paths[n++],256,clipboard_paths[i]);clipboard_count=n;}
        if(clipboard_count)native_copy(clipboard,256,clipboard_paths[0]);else clipboard[0]=0;
        dialog=NONE;load_directory();status(progress.skipped?"Finished with skipped items. Remaining source items were kept.":batch.trashing?"Moved to Trash. Open Trash to Restore items.":batch.restoring?
            "Restored. Existing names were kept; duplicates received numbered names.":batch.deleting?"Deletion complete.":"Transfer complete.");return;
    }
    native_copy(clipboard,256,batch.paths[batch.index]);
    // Defer each item to the event loop; large batches must remain cancellable.
    transfer={};transfer.input=transfer.output=(uint64_t)-1;
    const char* name=clipboard;for(const char* p=clipboard;*p;++p)if(*p=='/')name=p+1;
    native_copy(transfer.name,sizeof(transfer.name),name);
    native_copy(transfer.destination,sizeof(transfer.destination),batch.directory);
    dialog=TRANSFER;dirty=true;
}
static void rewind_scan_root(){
    auto& count=progress.roots[progress.scan_root];
    progress.total.bytes-=count.bytes;progress.total.files-=count.files;progress.total.folders-=count.folders;
    count={};tree.depth=0;tree.pending=false;
}
static void retry_failed_item(){
    if(!batch.active||!batch.error)return;
    if(batch.scanning)rewind_scan_root();
    batch.error=false;dialog=TRANSFER;dirty=true;
}
static void skip_failed_item(){
    if(!batch.active||!batch.error)return;
    ++progress.skipped;batch.error=false;dialog=TRANSFER;
    if(batch.scanning){rewind_scan_root();batch.omit[progress.scan_root++]=true;dirty=true;return;}
    if(tree.depth){
        if(!tree.pending)--tree.depth; // skip the unreadable/unfinished folder
        if(tree.depth){auto& parent=tree.levels[tree.depth-1];parent.incomplete=true;++parent.next;tree.pending=false;dirty=true;return;}
    }
    ++batch.index;start_next_transfer();
}
static void resolve_conflict(int choice){
    if(!batch.active)return;
    if(choice==3){batch.active=false;dialog=NONE;status("Transfer cancelled. Completed items were kept.");return;}
    if(batch.apply_all)batch.policy=choice;
    begin_transfer(choice);
}
static bool count_scan_item(const file_info& info){
    if(info.type!=1&&info.type!=2){transfer_problem("Only regular files and folders are supported. Nothing changed.");return false;}
    if((batch.deleting||batch.trashing)&&(!deletable_path(clipboard)||(!batch.purging&&trash_internal(clipboard)))){
        transfer_problem("Use Eject for drives. This location cannot be deleted or moved to Trash.");return false;}
    if(trash_bookkeeping(clipboard))return true;
    auto& count=progress.roots[progress.scan_root];
    if(info.type==1){
        if(info.size>UINT64_MAX-progress.total.bytes){transfer_problem("The operation is too large to count safely.");return false;}
        count.bytes+=info.size;++count.files;progress.total.bytes+=info.size;++progress.total.files;
    }else {++count.folders;++progress.total.folders;}
    return true;
}
static void scan_operation(){
    while(progress.scan_root<batch.count&&batch.omit[progress.scan_root])++progress.scan_root;
    if(progress.scan_root==batch.count){
        batch.scanning=false;tree.depth=0;progress.started=transfer_clock();
        status(batch.trashing?"Moving selected items to Trash...":batch.restoring?"Restoring selected items...":
            batch.deleting?"Deleting selected items...":clipboard_cut?"Moving selected items...":"Copying selected items...");
        start_next_transfer();if(batch.active)begin_transfer(batch.policy);return;
    }
    file_info info{};
    if(!tree.depth){
        native_copy(clipboard,256,batch.paths[progress.scan_root]);
        if(sys_stat(clipboard,&info)!=0){transfer_problem("Cannot inspect a source item. Nothing changed.");return;}
        if(!count_scan_item(info))return;
        if(info.type==1){++progress.scan_root;dirty=true;return;}
    }else{
        auto& level=tree.levels[tree.depth-1];char name[256];uint64_t size=0,type=0;
        int64_t result=sys_readdir(level.source,level.next,name,&size,&type);
        if(result<0){native_copy(clipboard,256,level.source);transfer_problem("Cannot read a source folder. Nothing changed.");return;}
        if(!result){if(!--tree.depth)++progress.scan_root;dirty=true;return;}
        ++level.next;
        if(wiz_str_equal(name,".")||wiz_str_equal(name,".."))return;
        if(!valid_filename(name)||!join_path(level.source,name,clipboard)){
            transfer_problem("A nested source path is invalid or too long. Nothing changed.");return;
        }
        if(sys_stat(clipboard,&info)!=0){transfer_problem("Cannot inspect a nested item. Nothing changed.");return;}
        if(!count_scan_item(info))return;
        if(info.type==1){dirty=true;return;}
    }
    if(tree.depth==128){transfer_problem("Folder nesting is too deep. Nothing changed.");return;}
    auto& level=tree.levels[tree.depth++];level={};native_copy(level.source,256,clipboard);
    native_copy(transfer.name,sizeof(transfer.name),clipboard);dirty=true;
}
static void prepare_operation(){
    progress={};tree={};transfer={};transfer.input=transfer.output=(uint64_t)-1;
    batch.mount_generation=native_call(221,0);
    batch.ready=true;batch.scanning=true;context_open=false;address_edit=false;dialog=TRANSFER;dirty=true;
    status("Calculating totals. Cancel to stop before any changes.");
    // File-only selections can be counted without a directory walk. Folder
    // scans yield after every entry and remain cancellable before any changes.
    for(int i=0;i<batch.count;++i){file_info info{};
        if(sys_stat(batch.paths[i],&info)!=0||info.type==2)return;
    }
    while(batch.active&&batch.scanning&&!batch.error)scan_operation();
}
static void delete_selection(bool empty){
    if(batch.active||(!empty&&!selection_count()))return;
    batch={};batch.active=true;batch.deleting=true;
    batch.purging=trash_view();
    native_copy(batch.directory,256,current_dir);native_copy(batch.root_directory,256,current_dir);
    if(empty){
        static char roots[32][256];int count=0;
        if(!trash_roots(roots,count)){transfer_problem("Could not read every connected Trash location. Nothing was deleted.");return;}
        for(int i=0;i<count;++i)native_copy(batch.paths[batch.count++],256,roots[i]);
        prepare_operation();return;
    }
    for(int i=0;i<entry_count;++i)if(selection[i]){
        if(trash_view())native_copy(batch.paths[batch.count],256,entries[i].trash_box);
        else if(!join_path(current_dir,entries[i].name,batch.paths[batch.count])){
            transfer_problem("A selected path is too long. Nothing was deleted.");return;
        }
        ++batch.count;
    }
    prepare_operation();
}
static void trash_selection(){
    if(batch.active||trash_view()||!selection_count())return;
    batch={};batch.active=true;batch.trashing=true;
    native_copy(batch.directory,256,current_dir);native_copy(batch.root_directory,256,current_dir);
    for(int i=0;i<entry_count;++i)if(selection[i]){
        if(!join_path(current_dir,entries[i].name,batch.paths[batch.count])){transfer_problem("A selected path is too long. Nothing changed.");return;}
        ++batch.count;
    }
    prepare_operation();
}
static void restore_selection(){
    if(batch.active||!trash_view()||!selection_count())return;
    batch={};batch.active=true;batch.restoring=true;
    native_copy(batch.directory,256,current_dir);native_copy(batch.root_directory,256,current_dir);
    for(int i=0;i<entry_count;++i)if(selection[i]){
        if(!join_path(entries[i].trash_box,"item",batch.paths[batch.count])){transfer_problem("Trash path is too long.");return;}
        native_copy(batch.records[batch.count],256,entries[i].trash_box);++batch.count;
    }
    prepare_operation();
}
static void paste_selection(){
    if(search_view){status("Clear search before pasting into this folder.");return;}
    if(trash_view())return;
    if(transfer.active||batch.active)return;
    batch={};progress={};tree={};
    if(!clipboard_count){transfer_problem("Copy or cut items first.");return;}
    batch.active=true;
    native_copy(batch.directory,256,current_dir);
    native_copy(batch.root_directory,256,current_dir);
    // Validate every selected root before changing any of them.
    for(int i=0;i<clipboard_count;++i)if(clipboard_paths[i][0]){
        file_info info{};
        if(sys_stat(clipboard_paths[i],&info)==0&&info.type==2&&inside_folder(current_dir,clipboard_paths[i])){
            transfer_problem("Cannot copy or move a folder into itself or a subfolder.");return;
        }
    }
    for(int i=0;i<clipboard_count;++i)if(clipboard_paths[i][0])native_copy(batch.paths[batch.count++],256,clipboard_paths[i]);
    prepare_operation();
}
static void package_action(bool install) {
    char path[256];if(!selected_path(path)||!wiz_name_is_package(path)){status("Select a .wiz package first.");return;}
    operation_log[0]=0;if(install)wz_install(path,0);else wz_pin(path);
    native_copy(dialog_text,sizeof(dialog_text),operation_log);dialog=PACKAGE_RESULT;dirty=true;
}
static void file_size(uint64_t n,char* out) {
    const char* unit=" B";if(n>=1024*1024){n=(n+524288)/(1024*1024);unit=" MB";}else if(n>=1024){n=(n+512)/1024;unit=" KB";}
    native_number(n,out);wz_append(out,32,unit);
}
static void update_properties_text(){
    native_copy(dialog_text,sizeof(dialog_text),properties_base);
    if(properties_recursive){
    char number[32];
    wz_append(dialog_text,sizeof(dialog_text),"\nFile bytes: ");native_number(properties_totals.bytes,number);wz_append(dialog_text,sizeof(dialog_text),number);
    wz_append(dialog_text,sizeof(dialog_text),"\n");native_number(properties_totals.files,number);wz_append(dialog_text,sizeof(dialog_text),number);
    wz_append(dialog_text,sizeof(dialog_text)," files, ");native_number(properties_totals.folders,number);wz_append(dialog_text,sizeof(dialog_text),number);
    wz_append(dialog_text,sizeof(dialog_text)," subfolders\n");
    const char* state=properties_totals.active?"Counting...":properties_totals.cancelled?"Stopped: partial totals":
        properties_totals.storage_changed?"Storage changed: partial totals":properties_totals.overflow?"Size limit reached: partial totals":
        properties_totals.skipped?"Partial totals: some items were skipped":"Complete (live count)";
    wz_append(dialog_text,sizeof(dialog_text),state);
    if(properties_totals.skipped){native_number(properties_totals.skipped,number);wz_append(dialog_text,sizeof(dialog_text)," (");wz_append(dialog_text,sizeof(dialog_text),number);wz_append(dialog_text,sizeof(dialog_text)," skipped)");}
    }
    properties_rows.clear();unsigned lines=1;for(const char* p=dialog_text;*p;++p)if(*p=='\n')++lines;
    unsigned row=0;const char* p=dialog_text;
    do{char value[512],label[48]{};unsigned n=0;while(*p&&*p!='\n'){if(n+1<sizeof(value))value[n++]=*p;++p;}value[n]=0;
        if(properties_recursive&&row+2==lines)native_copy(label,sizeof(label),"Contains");
        else if(properties_recursive&&row+1==lines)native_copy(label,sizeof(label),"Status");
        else if(value[0]!='/'){
            unsigned split=0;while(value[split]&&value[split]!=':')++split;
            if(value[split]&&split<sizeof(label)){memcpy(label,value,split);label[split]=0;unsigned start=split+1;if(value[start]==' ')++start;
                unsigned i=0;do{value[i]=value[start+i];}while(value[i++]);}
        }
        properties_rows.add(label,value,row==0&&!label[0]?NativeDialogStyle::accent:NativeDialogStyle::ink);++row;
    }while(*p&&*p++=='\n');
    dirty=true;
}
static NativeDialogLayout properties_layout(){
    int width=NativeDialogLayout::width(WIDTH)-NativeDialogStyle::padding*2;
    auto panel=NativeDialogLayout::fit(WIDTH,HEIGHT,properties_rows.lines(width));
    properties_max_scroll=panel.max_scroll();if(properties_scroll>properties_max_scroll)properties_scroll=properties_max_scroll;
    return panel;
}
static void advance_properties(){
    if(dialog!=PROPERTIES||!properties_totals.active)return;
    properties_totals.step();
    if(!properties_totals.active||frame%8==0)update_properties_text();
}
static void show_properties(){
    if(dialog!=NONE)return;
    properties_totals.reset();properties_recursive=false;properties_scroll=properties_max_scroll=0;
    char path[256],number[32];int chosen=selection_count();
    if(!chosen&&trash_view()){status("Select a Trash item to inspect its properties.");return;}
    if(chosen==1||!chosen){
        if(chosen){if(!selected_path(path))return;}else native_copy(path,256,trash_view()?"/":current_dir);
        file_info info{};
        if(sys_stat(path,&info)!=0){status("This item is no longer available.");return;}
        native_copy(properties_base,sizeof(properties_base),path);wz_append(properties_base,sizeof(properties_base),"\nType: ");
        wz_append(properties_base,sizeof(properties_base),info.type==2?"Folder":info.type==1?"File":"Device");
        if(info.type==1){wz_append(properties_base,sizeof(properties_base),"\nSize: ");native_number(info.size,number);wz_append(properties_base,sizeof(properties_base),number);wz_append(properties_base,sizeof(properties_base)," bytes");}
        else if(info.type==2&&(!trash_view()||chosen)){properties_recursive=properties_totals.add(path);}
        date_text(info.modified,number);wz_append(properties_base,sizeof(properties_base),"\nModified: ");wz_append(properties_base,sizeof(properties_base),number);
    }else {
        native_copy(path,256,current_dir);native_copy(properties_base,sizeof(properties_base),"Selected: ");native_number(chosen,number);
        wz_append(properties_base,sizeof(properties_base),number);wz_append(properties_base,sizeof(properties_base)," items");
        for(int i=0;i<entry_count;++i)if(selection[i]){char item[256];
            bool valid=trash_view()?join_path(entries[i].trash_box,"item",item):join_path(current_dir,entries[i].name,item);
            if(valid)properties_totals.add(item);
        }
        properties_recursive=true;
    }
    fs_info volume{};
    if((int64_t)native_call(137,(uint64_t)path,(uint64_t)&volume)==0){
        wz_append(properties_base,sizeof(properties_base),"\nFilesystem: ");wz_append(properties_base,sizeof(properties_base),volume.fs_type);
        file_size(volume.free_bytes,number);wz_append(properties_base,sizeof(properties_base),"\nVolume free: ");wz_append(properties_base,sizeof(properties_base),number);
        file_size(volume.total_bytes,number);wz_append(properties_base,sizeof(properties_base)," / ");wz_append(properties_base,sizeof(properties_base),number);
    }
    if(properties_recursive)properties_totals.begin();
    dialog=PROPERTIES;context_open=toolbar_more=address_edit=search_edit=false;update_properties_text();advance_properties();
}
static void operation_amount(uint64_t bytes,uint64_t unit,char* out){
    native_number(bytes/unit,out);
    if(unit>1){char digit[4];native_number((bytes%unit)*10/unit,digit);wz_append(out,32,".");wz_append(out,32,digit);}
}
static uint64_t operation_bytes(){return progress.done.bytes+(transfer.active?transfer.done:0);}
static unsigned operation_percent(){
    uint64_t total=progress.total.bytes,done=operation_bytes();
    if(!total){total=progress.total.files+progress.total.folders;done=progress.done.files+progress.done.folders;}
    if(!total)return transfer.success?100:0;
    if(done>total)done=total;
    unsigned value=(unsigned)(total<=UINT64_MAX/100?done*100/total:done/(total/100));
    if(batch.active&&value>=100)return 99;
    return value>100?100:value;
}
static void operation_counts(char* line,unsigned capacity){
    char number[24];native_number(progress.done.files,number);native_copy(line,capacity,number);
    wz_append(line,capacity," / ");native_number(progress.total.files,number);wz_append(line,capacity,number);
    wz_append(line,capacity," files, ");native_number(progress.done.folders,number);wz_append(line,capacity,number);
    wz_append(line,capacity," / ");native_number(progress.total.folders,number);wz_append(line,capacity,number);wz_append(line,capacity," folders");
    if(progress.skipped){wz_append(line,capacity,", ");native_number(progress.skipped,number);wz_append(line,capacity,number);wz_append(line,capacity," skipped");}
}
struct Button { int x,y,w,h;const char* label; };
static Button buttons[]={
    {12,12,32,30,"Back"},{48,12,32,30,"Forward"},{84,12,32,30,"Up"},{120,12,32,30,"Refresh"},
    {176,62,104,30,"New folder"},{266,62,32,30,"New file"},{344,62,32,30,"Rename"},
    {410,62,32,30,"Copy"},{468,62,32,30,"Cut"},{520,62,32,30,"Paste"},
    {578,62,32,30,"Delete"},{642,62,80,30,"Install"},{708,62,64,30,"Pin"},{762,62,32,30,"Hidden"},
    {0,62,74,30,"Eject"},{0,62,90,30,"Restore"},{0,62,112,30,"Empty Trash"},{0,62,32,30,"Compress to ZIP"},{0,62,32,30,"Extract all..."},{0,62,32,30,"Properties"},{0,62,32,30,"Sort by date"}
};
constexpr int BUTTON_COUNT=sizeof(buttons)/sizeof(buttons[0]);
static bool toolbar_inline[BUTTON_COUNT];
static bool button_available(int id){
    if(id<4)return true;
    if(trash_view())return id==10||id==15||id==16;
    if(id==14)return current_external||wiz_str_equal(current_dir,"/mnt");
    if(id==11||id==12)return selected>=0&&entries[selected].type==1&&wiz_name_is_package(entries[selected].name);
    if(id==18)return selected>=0&&entries[selected].type==1&&tool_extension(entries[selected].name,".zip");
    if(search_view&&(id==4||id==5||id==6||id==8||id==9||id==10||id==13))return false;
    return id!=15&&id!=16;
}
static bool button_visible(int id){return id>=0&&id<BUTTON_COUNT&&button_available(id)&&(id<4||toolbar_inline[id]);}
static int overflow_count(){int n=0;for(int id=4;id<BUTTON_COUNT;++id)if(button_available(id)&&!toolbar_inline[id])++n;return n;}
static int overflow_id(int index){for(int id=4;id<BUTTON_COUNT;++id)if(button_available(id)&&!toolbar_inline[id]){if(!index--)return id;}return -1;}
static int more_x(){return WIDTH-48;}
static int more_menu_x(){return WIDTH-236;}
static int more_menu_y(){int y=HEIGHT-36-(overflow_count()*30+12);return y<100?y:100;}

static bool icon_only(int id){return (id>=5&&id<=10)||id==13||id==17||id==18||id==19||id==20;}
static int drive_sidebar_top(){return 101+5*place_step+place_height()+6;}
static int visible_drives(){
    if(!devices_expanded)return 0;
    int room=HEIGHT-72-drive_sidebar_top();
    int slots=room/DRIVE_ROW;
    if(slots<1)return 0;
    if(drive_count>slots)return slots-1;
    return drive_count;
}
static void eject_drive() {
    char path[256];
    if(wiz_str_equal(current_dir,"/mnt")){
        if(!selected_path(path))return;
    }else native_copy(path,sizeof(path),current_dir);
    int64_t result=native_call(220,(uint64_t)path);
    if(result>=0){
        navigate("/mnt");
        status(result==0?"Drive ejected. You can remove it.":"Drive ejected. This device provides no explicit cache-flush guarantee.");
    }else if(result==-2)status("Drive is busy. Finish transfers and close files, then Eject again.");
    else if(result==-3)status("Drive could not be flushed. Check the boot log before removing it.");
    else status("Choose an external drive under Devices.");
}
static void layout(int width,int height) {
    WIDTH=width;HEIGHT=height;CONTEXT_ROW=HEIGHT>=400?31:27;CONTEXT_HEIGHT=CONTEXT_ITEMS*CONTEXT_ROW+14;int x=SIDE+12,y=62;
    toolbar_more=false;more_item=0;
    buttons[10].label=trash_view()?"Delete forever":"Delete";
    for(bool& value:toolbar_inline)value=false;
    int limit=more_x()-6;
    if(button_available(14)){toolbar_inline[14]=true;buttons[14].x=more_x()-86;buttons[14].y=y;limit=buttons[14].x-6;}
    const int normal[]={4,8,7,9,6,10,17,18};const int trashed[]={15,10};
    const int* primary=trash_view()?trashed:normal;unsigned count=trash_view()?2:8;
    for(unsigned i=0;i<count;++i){int id=primary[i];
        if((id!=18&&!button_available(id))||x+buttons[id].w>limit)continue;
        toolbar_inline[id]=true;buttons[id].x=x;buttons[id].y=y;x+=buttons[id].w+6;}
    LIST_TOP=138;VISIBLE=(HEIGHT-36-LIST_TOP)/ROW;if(VISIBLE<1)VISIBLE=1;
    layout_sidebar();
    int maximum=entry_count-VISIBLE;if(maximum<0)maximum=0;
    if(scroll_row>maximum)scroll_row=maximum;hovered_button=-1;dirty=true;
}
static bool hit(int x,int y,int rx,int ry,int w,int h){return x>=rx&&x<rx+w&&y>=ry&&y<ry+h;}
static bool button_enabled(int id) {
    if(id==17)return !trash_view()&&selection_count()>0;
    if(id==18)return !trash_view()&&selection_count()==1&&entries[selected].type==1&&tool_extension(entries[selected].name,".zip");
    if(search_view&&(id==4||id==5||id==6||id==8||id==9||id==10||id==11||id==12||id==13||id==15||id==16))return false;
    if(trash_view()){
        if(id==15||id==10)return selection_count()>0;
        if(id==16)return true;
        if(id==2||id==4||id==5||id==6||id==7||id==8||id==9||id==11||id==12||id==13||id==14)return false;
    }
    if(id==14)return current_external||(wiz_str_equal(current_dir,"/mnt")&&selected>=0&&entries[selected].external_drive);
    if(id==0)return history_at>0;if(id==1)return history_at+1<history_count;
    if(id==2)return !wiz_str_equal(current_dir,"/");if(id==9)return clipboard_count>0;
    if(id==6)return selection_count()==1;
    if(id==7||id==8||id==10)return selection_count()>0;
    if(id==11||id==12)return selected>=0&&entries[selected].type==1&&wiz_name_is_package(entries[selected].name);
    return true;
}
static void button_symbol(int id,int x,int y,uint32_t color) {
    static constexpr NativeIcon icons[]={
        NativeIcon::Back,NativeIcon::Forward,NativeIcon::Up,NativeIcon::Refresh,
        NativeIcon::NewFolder,NativeIcon::NewFile,NativeIcon::Rename,NativeIcon::Copy,
        NativeIcon::Cut,NativeIcon::Paste,NativeIcon::Delete,NativeIcon::Install,
        NativeIcon::Pin,NativeIcon::ShowHidden,NativeIcon::Eject,NativeIcon::Back,NativeIcon::Delete,NativeIcon::Archive,NativeIcon::Install,NativeIcon::NewFile,NativeIcon::Refresh
    };
    native_draw_icon(surface,icons[id],x,y,20,color);
}
static void draw_button(const Button& b,bool active=false,int id=-1) {
    bool enabled=id<0||button_enabled(id),hover=enabled&&id>=0&&hovered_button==id;
    uint32_t edge=active?0xff9971cb:hover?0xff87729f:0xff41394f;
    uint32_t fill=active?0xff44315f:hover?0xff3b304e:0xff2c273b;
    uint32_t ink=enabled?(active?0xffe3c9ff:INK):0xff756d85;
    if(id==10&&hover){edge=0xffa8667c;fill=0xff4a2c3d;ink=0xffffc1d2;}
    surface.rounded(b.x,b.y,b.w,b.h,6,edge);
    surface.rounded(b.x+1,b.y+1,b.w-2,b.h-2,5,fill);
    if((id>=0&&id<4)||icon_only(id)){button_symbol(id,b.x+(b.w-20)/2,b.y+(b.h-20)/2,ink);return;}
    int label_width=ui_text_width(ui_font_for_pixels(12),b.label);
    bool symbol=id>=0&&label_width+30<=b.w;
    int start=b.x+(b.w-label_width-(symbol?26:0))/2;
    if(symbol)button_symbol(id,start,b.y+(b.h-20)/2,ink);
    surface.text(start+(symbol?26:0),b.y+(b.h-ui_font_for_pixels(12)->height)/2,b.label,ink,b.x+b.w-4,12);
}
static int multiline(const char* text,int x,int y,int width,int rows,int skip=0) {
    const UiFont* font=ui_font_for_pixels(14);char line[192];int used=0,pixels=0,row=0;
    for(const unsigned char* p=(const unsigned char*)text;;++p) {
        unsigned char c=*p;if(c=='\r')continue;
        if(!c||c=='\n'||pixels+ui_font_glyph(font,c)->advance>width||used==190) {
            line[used]=0;if(row>=skip&&row<rows+skip)surface.text(x,y+(row-skip)*20,line,INK,x+width);used=0;pixels=0;++row;if(!c)return row;
            if(c=='\n')continue;
        }
        if(c=='\t')c=' ';line[used++]=c<32||c>126?'?':c;pixels+=ui_font_glyph(font,c)->advance;
    }
}
static bool editing_dialog(){
    return dialog==NEW_FOLDER||dialog==NEW_FILE||dialog==RENAME||dialog==ZIP_NAME;
}
static void draw_address(bool chrome,uint64_t present=0){
    int width=address_right()-ADDRESS_X;
    uint32_t fill=address_edit?0xff58416f:0xff15131e;
    if(chrome){
        surface.rect(ADDRESS_X,ADDRESS_Y,width,ADDRESS_H,PANEL);
        surface.rounded(ADDRESS_X,ADDRESS_Y,width,ADDRESS_H,6,fill);
    }
    if(address_edit)address_input.draw(surface,ADDRESS_TEXT_X,18,address_right()-12,address,edit_replace,14,INK,fill,chrome?0:present);
    else surface.text(ADDRESS_TEXT_X,18,address,INK,address_right()-12);
    if(chrome&&present)native_call(204,present,ADDRESS_X,ADDRESS_Y,width,ADDRESS_H);
    painted_address_edit=address_edit;
}
static void draw_search(){
    int x=search_x(),width=search_width();uint32_t fill=search_edit?0xff58416f:0xff15131e;
    surface.rounded(x,ADDRESS_Y,width,ADDRESS_H,6,fill);
    if(search_edit){search_input.cursor.visible=true;search_input.draw(surface,x+10,19,x+width-28,search_query,search_replace,12,INK,fill);}
    else surface.text(x+10,19,search_query[0]?search_query:"Search this folder",search_query[0]?INK:MUTED,x+width-28,12);
    if(search_view||search_query[0])surface.centered_text(x+width-26,ADDRESS_Y,24,ADDRESS_H,"x",INK,14);
}
static void draw_dialog_field(uint64_t present=0){
    int left=(WIDTH-480)/2,top=(HEIGHT-202)/2;
    dialog_input.draw(surface,left+DIALOG_TEXT_INSET,top+65,left+450,edit_text,edit_replace,14,BLUE,0xff111925,present);
}
static void draw_status(){
    surface.rect(0,HEIGHT-36,WIDTH,36,PANEL);
    surface.text(14,HEIGHT-25,hovered_button>=0&&hovered_button<4?buttons[hovered_button].label:status_line,
                 MUTED,WIDTH-12,12);
}
static void repaint_hover(){
    const int changed[]={painted_hovered_button,hovered_button};
    for(int id:changed){
        if(id<0)continue;
        const Button& b=buttons[id];
        surface.rect(b.x,b.y,b.w,b.h,id<4?PANEL:BG);
        draw_button(b,id==13&&show_hidden,id);
        native_call(204,window_id,b.x,b.y,b.w,b.h);
    }
    if((painted_hovered_button>=0&&painted_hovered_button<4)||(hovered_button>=0&&hovered_button<4)){
        draw_status();
        native_call(204,window_id,0,HEIGHT-36,WIDTH,36);
    }
    painted_hovered_button=hovered_button;
}
static void render() {
    surface.rect(0,0,WIDTH,HEIGHT,BG);surface.rect(0,0,WIDTH,52,PANEL);
    surface.rect(0,52,SIDE,HEIGHT-52,PANEL);surface.rect(SIDE,52,1,HEIGHT-52,LINE);
    for(int i=0;i<BUTTON_COUNT;++i)if(button_visible(i))draw_button(buttons[i],i==13&&show_hidden,i);
    draw_button({more_x(),62,32,30,"..."},toolbar_more);
    draw_address(true);draw_search();
    surface.text(16,72,"PLACES",MUTED,150,12);
    const char* labels[]={"Home","Applications","App samples","Installed apps","System","Devices"};
    const char* paths[]={"/home","/home/Applications","/share/samples","/apps","/","/mnt"};
    int place_h=place_height();
    for(int i=0;i<6;++i){int y=101+i*place_step;
        bool selected_place=wiz_str_equal(current_dir,paths[i])||(i==5&&!devices_expanded&&current_external);
        if(selected_place)surface.rounded(8,y,148,place_h,5,0xff3b2d50);
        if(i==5)native_draw_icon(surface,devices_expanded?NativeIcon::DisclosureDown:NativeIcon::Forward,
            19,y+(place_h-16)/2,16,INK);
        else surface.folder(17,y+(place_h-20)/2,20);
        surface.text(46,y+(place_h-ui_font_for_pixels(14)->height)/2,labels[i],INK,155);
    }
    int shown=visible_drives(),drive_top=drive_sidebar_top();
    int child_rows=devices_expanded?shown+(shown<drive_count?1:0):0;
    if(child_rows)surface.rect(27,drive_top-6,1,(child_rows-1)*DRIVE_ROW+DRIVE_ROW/2+6,LINE);
    for(int i=0;i<shown;++i){int y=drive_top+i*DRIVE_ROW;
        if(wiz_str_equal(current_dir,drives[i].path))surface.rounded(DRIVE_LEFT,y+1,SIDE-DRIVE_LEFT-8,DRIVE_ROW-2,5,0xff3b2d50);
        surface.rect(27,y+DRIVE_ROW/2,7,1,LINE);
        surface.external_disk(DRIVE_ICON_X,y+(DRIVE_ROW-20)/2,20);
        surface.text(DRIVE_TEXT_X,y+(DRIVE_ROW-ui_font_for_pixels(12)->height)/2,drives[i].name,INK,155,12);
    }
    if(devices_expanded&&shown<drive_count){int y=drive_top+shown*DRIVE_ROW;
        surface.rect(27,y+DRIVE_ROW/2,7,1,LINE);
        surface.text(DRIVE_ICON_X,y+(DRIVE_ROW-ui_font_for_pixels(12)->height)/2,"All drives...",MUTED,155,12);
    }
    if(trash_view())surface.rounded(8,HEIGHT-71,148,30,5,0xff3b2d50);
    surface.trash(16,HEIGHT-69,24,trash_has_items);
    surface.text(46,HEIGHT-65,"Trash",INK,155);
    int type_x=WIDTH-233,size_x=WIDTH-90,header=LIST_TOP-33,name_right=WIDTH>=1000?WIDTH-407:type_x-17;
    surface.rect(SIDE+1,header,WIDTH-SIDE-1,32,0xff2b273b);
    surface.rect(SIDE,header,1,33,LINE);
    surface.rect(SIDE+1,header+32,WIDTH-SIDE-1,1,LINE);
    surface.text(216,header+7,sort_column==SORT_NAME?(sort_descending?"Name v":"Name ^"):search_view?"Name / location":"Name",MUTED,name_right,12);
    if(WIDTH>=1000)surface.text(WIDTH-390,header+7,sort_column==SORT_MODIFIED?(sort_descending?"Modified v":"Modified ^"):"Modified",MUTED,type_x-17,12);
    surface.text(type_x,header+7,sort_column==SORT_TYPE?(sort_descending?"Type v":"Type ^"):"Type",MUTED,size_x-20,12);surface.text(size_x,header+7,sort_column==SORT_SIZE?(sort_descending?"Size v":"Size ^"):"Size",MUTED,WIDTH-20,12);
    for(int row=0;row<VISIBLE;++row) {
        int index=scroll_row+row;if(index>=entry_count)break;int y=LIST_TOP+row*ROW;
        auto& e=entries[index];if(selection[index]){surface.rounded(SIDE+7,y,WIDTH-SIDE-20,ROW,5,0xff3c2f51);surface.rect(SIDE+8,y+6,2,ROW-12,0xffc8a4ed);}
        else if(row%2)surface.rect(SIDE+7,y,WIDTH-SIDE-20,ROW,0xff201d2d);
        if(e.external_drive)surface.external_disk(180,y+(ROW-28)/2,28);
        else if(e.type==2)surface.folder(180,y+8+(ui_font_for_pixels(14)->height-28)/2,28);
        else if(wiz_name_is_package(e.name))surface.wizard(179,y+1,30);
        else if(image_document(e.name))surface.image_file(180,y+2);
        else surface.document(180,y+2,app_name_supported(e.name)?0xff9a82db:0xff8598b5);
        if(search_view){const char* leaf=e.name;for(const char* p=leaf;*p;++p)if(*p=='/')leaf=p+1;
            char parent[256];tool_parent(e.name,parent);surface.text(216,y+1,leaf,INK,name_right,14);
            surface.text(216,y+18,parent,MUTED,name_right,10);}
        else surface.text(216,y+8,e.name,INK,name_right);
        const char* type=e.external_drive?"External disk":e.type==2?"Folder":wiz_name_is_package(e.name)?"Wyzar app":app_name_supported(e.name)?"Program":image_document(e.name)?"Image":"File";
        surface.text(type_x,y+8,type,MUTED,size_x-20,12);
        if(WIDTH>=1000){char date[32];date_text(e.modified,date);surface.text(WIDTH-390,y+8,date,MUTED,type_x-17,12);}
        if(e.type!=2){char size[32];file_size(e.size,size);surface.text(size_x,y+8,size,MUTED,WIDTH-18,12);}
    }
    if(entry_count==0)surface.centered_text(SIDE,LIST_TOP,WIDTH-SIDE,HEIGHT-36-LIST_TOP,
            search_view?(explorer_search.active?"Searching...":"No matching files or folders."):listing_error?"This folder could not be read.":trash_view()?"Trash is empty.":"This folder is empty.",MUTED,16);
    if(entry_count>VISIBLE){int track=VISIBLE*ROW,thumb=track*VISIBLE/entry_count;if(thumb<20)thumb=20;
        surface.rect(WIDTH-10,LIST_TOP,4,track,LINE);surface.rect(WIDTH-10,LIST_TOP+(track-thumb)*scroll_row/(entry_count-VISIBLE),4,thumb,0xff6486b2);}
    draw_status();
    if(context_open) {
        const char* labels[]={trash_view()?"Restore":"Open","Open with...","Copy","Cut",trash_view()?"Copy stored path":"Copy as path","Rename",trash_view()?"Delete forever":"Delete","Compress to ZIP...","Open folder location","Extract all...","Properties"};
        surface.rounded(context_x+3,context_y+3,180,CONTEXT_HEIGHT,6,0xff0c1019);
        surface.rounded(context_x,context_y,180,CONTEXT_HEIGHT,6,0xff332a42);
        for(int i=0;i<CONTEXT_ITEMS;++i)surface.text(context_x+14,context_y+10+i*CONTEXT_ROW,labels[i],
            (i==1&&entries[selected].type!=1)||(trash_view()&&(i==2||i==3||i==5||i==7||i==8))||(search_view&&(i==3||i==5||i==6))||(i==9&&!button_enabled(18))?MUTED:INK,context_x+172);
    }
    if(toolbar_more&&dialog==NONE){
        int left=more_menu_x(),top=more_menu_y(),count=overflow_count();
        surface.rounded(left+3,top+3,220,count*30+12,5,0xff0c1019);
        surface.rounded(left,top,220,count*30+12,5,0xff332a42);
        for(int row=0;row<count;++row){int id=overflow_id(row);bool enabled=button_enabled(id);
            if(row==more_item&&enabled)surface.rounded(left+4,top+6+row*30,212,30,4,0xff514063);
            button_symbol(id,left+12,top+11+row*30,enabled?INK:MUTED);
            if(id==13&&show_hidden)surface.rect(left+5,top+13+row*30,2,16,BLUE);
            surface.text(left+42,top+13+row*30,buttons[id].label,enabled?INK:MUTED,left+208,12);
        }
    }
    if(dialog==NONE&&!context_open&&!toolbar_more&&icon_only(hovered_button)){
        const Button& b=buttons[hovered_button];int width=ui_text_width(ui_font_for_pixels(12),b.label)+20;
        int x=b.x;if(x+width>WIDTH-8)x=WIDTH-8-width;
        surface.rounded(x,b.y+b.h+5,width,26,4,0xff100e19);
        surface.text(x+10,b.y+b.h+11,b.label,INK,x+width-6,12);
    }
    if(dialog==ZIP_PROGRESS){
        int left=(WIDTH-520)/2,top=(HEIGHT-224)/2;
        surface.rounded(left,top,520,224,8,PANEL);
        surface.text(left+24,top+20,zip_writer.stage==ZipCreator::SCAN?"Counting ZIP contents...":"Creating ZIP archive",INK,left+496,18);
        surface.text(left+24,top+56,zip_writer.target,MUTED,left+496,12);
        if(zip_writer.index<zip_writer.count)surface.text(left+24,top+84,zip_writer.entries[zip_writer.index].name,INK,left+496,12);
        surface.rect(left+24,top+120,472,10,LINE);
        unsigned percent=tool_progress(zip_writer.done,zip_writer.total,100);if(percent>100)percent=100;
        surface.rect(left+24,top+120,472*(int)percent/100,10,BLUE);
        char line[128],number[24];native_number(zip_writer.index,number);native_copy(line,sizeof(line),number);
        wz_append(line,sizeof(line)," / ");native_number(zip_writer.count,number);wz_append(line,sizeof(line),number);
        wz_append(line,sizeof(line)," entries; ");native_number(zip_writer.done,number);wz_append(line,sizeof(line),number);
        wz_append(line,sizeof(line)," / ");native_number(zip_writer.total,number);wz_append(line,sizeof(line),number);wz_append(line,sizeof(line)," bytes");
        surface.text(left+24,top+146,line,MUTED,left+496,12);draw_button({left+404,top+178,92,30,"Cancel"});
    }else if(dialog==ERROR_ITEM){
        int left=(WIDTH-520)/2,top=(HEIGHT-284)/2;
        surface.rounded(left,top,520,284,8,PANEL);
        surface.text(left+24,top+20,"Could not finish this item",INK,left+496,18);
        surface.text(left+24,top+54,transfer.name,INK,left+496);
        surface.text(left+24,top+80,transfer.destination,MUTED,left+496,12);
        multiline(transfer.message,left+24,top+108,472,4);
        surface.text(left+24,top+204,batch.scanning?"Skip omits this selected root before making changes.":"Skip keeps remaining source items. Completed work stays.",MUTED,left+496,12);
        const char* labels[]={"Retry (R)","Skip (S)","Skip All (A)","Cancel (Esc)"};
        for(int i=0;i<4;++i)draw_button({left+24+i*120,top+238,112,30,labels[i]},i==0);
    }else if(dialog==CONFLICT){
        int left=(WIDTH-520)/2,top=(HEIGHT-250)/2;
        surface.rounded(left,top,520,250,8,PANEL);
        surface.text(left+24,top+20,"An item with this name already exists",INK,left+496,18);
        surface.text(left+24,top+60,transfer.name,INK,left+496);
        surface.text(left+24,top+84,transfer.destination,MUTED,left+496,12);
        surface.text(left+24,top+106,"Rename keeps both, adding (1), (2), ... to the name.",MUTED,left+496,12);
        draw_button({left+24,top+124,26,26,batch.apply_all?"X":""});
        surface.text(left+60,top+129,"Do this for all remaining conflicts (Space)",INK,left+496,12);
        const char* labels[]={"Replace (R)","Rename (N)","Cancel (Esc)"};
        for(int i=0;i<3;++i)draw_button({left+24+i*160,top+194,152,32,labels[i]},conflict_choice==i);
    }else if(dialog==TRANSFER) {
        int left=(WIDTH-520)/2,top=(HEIGHT-284)/2;
        surface.rounded(left+4,top+4,520,284,8,0xff0c1019);
        surface.rounded(left,top,520,284,8,PANEL);
        char title[80],number[24];
        native_copy(title,sizeof(title),batch.active?(batch.scanning?"Calculating totals...":batch.trashing?"Moving to Trash":batch.restoring?"Restoring items":batch.deleting?"Deleting items":clipboard_cut?"Moving items":"Copying items"):
            batch.deleting?"Deletion":"File transfer");
        surface.text(left+24,top+20,title,INK,left+496,18);
        surface.text(left+24,top+54,transfer.name,INK,left+496);
        surface.text(left+24,top+80,transfer.destination,MUTED,left+496,12);
        unsigned percent=operation_percent();
        char amount[32],total[32],line[128];
        native_number(percent,number);wz_join(line,sizeof(line),number,"% complete","");
        if(batch.scanning&&batch.active)native_copy(line,sizeof(line),"Scanning files and folders...");
        surface.text(left+24,top+108,line,INK,left+496);
        surface.rounded(left+24,top+138,472,20,4,LINE);
        if(percent&&!batch.scanning)surface.rounded(left+24,top+138,472*percent/100,20,4,0xff8fcaa7);
        if(batch.scanning&&batch.active)surface.rounded(left+24+(frame%80)*5,top+138,60,20,4,BLUE);
        uint64_t unit=progress.total.bytes>=1024ULL*1024*1024?1024ULL*1024*1024:progress.total.bytes>=1024*1024?1024*1024:progress.total.bytes>=1024?1024:1;
        operation_amount(operation_bytes(),unit,amount);operation_amount(progress.total.bytes,unit,total);
        wz_join(line,sizeof(line),amount," / ",total);wz_append(line,sizeof(line),unit==1?" B":unit==1024?" KB":unit==1024*1024?" MB":" GB");
        surface.text(left+24,top+164,line,INK,left+496);
        operation_counts(line,sizeof(line));surface.text(left+24,top+185,line,MUTED,left+496,12);
        if(batch.active){
            uint64_t speed=progress.elapsed?operation_bytes()/progress.elapsed*1000+(operation_bytes()%progress.elapsed)*1000/progress.elapsed:0;
            if(speed){file_size(speed,amount);wz_join(line,sizeof(line),amount,"/s","");
                uint64_t remaining=progress.total.bytes>operation_bytes()?progress.total.bytes-operation_bytes():0;
                native_number(remaining/speed+(remaining%speed!=0),number);
                wz_append(line,sizeof(line)," - about ");wz_append(line,sizeof(line),number);wz_append(line,sizeof(line)," seconds remaining");}
            else native_copy(line,sizeof(line),"Estimating time remaining...");
            if(batch.scanning)native_copy(line,sizeof(line),"No changes until counting finishes.");
            else if(batch.deleting)native_copy(line,sizeof(line),"Deleted items cannot be restored.");
            surface.text(left+24,top+207,line,MUTED,left+496,12);
        }else multiline(transfer.message,left+24,top+203,472,2);
        draw_button({left+404,top+238,92,30,batch.active?"Cancel":"Close"});
    } else if(dialog==OPEN_WITH) {
        int left=(WIDTH-480)/2,top=(HEIGHT-240)/2;
        surface.rounded(left,top,480,240,8,0xff332a42);
        surface.text(left+22,top+18,"Open with",INK,left+458,18);
        surface.text(left+22,top+52,entries[selected].name,MUTED,left+458);
        draw_button({left+22,top+88,436,38,"Notepad - edit text files"},true);
        draw_button({left+22,top+128,436,28,"Image Viewer - PNG / JPEG (press I)"},true);
        draw_button({left+22,top+162,436,28,"Music Player - MP3 (press M)"},true);
        draw_button({left+366,top+202,92,30,"Cancel"});
    } else if(dialog==PROPERTIES){
        auto panel=properties_layout();panel.draw(surface,"Properties");properties_rows.draw(surface,panel,properties_scroll);
        native_dialog_button(surface,panel.button(),"Close");
        if(properties_totals.active)native_dialog_button(surface,panel.button(134,100),"Stop counting");
    } else if(dialog!=NONE) {
        bool reading=dialog==PREVIEW||dialog==PACKAGE_RESULT;int height=reading?380:202;if(height>HEIGHT-40)height=HEIGHT-40;
        int top=(HEIGHT-height)/2,left=(WIDTH-480)/2;
        surface.rect(left+5,top+5,480,height,0xff0c1019);surface.rect(left,top,480,height,0xff283449);
        const char* title=dialog==NEW_FOLDER?"Create folder":dialog==NEW_FILE?"Create file":dialog==RENAME?"Rename item":
            dialog==ZIP_NAME?"Create ZIP archive":dialog==DELETE_ITEM?"Move selected items to Trash?":dialog==DELETE_FOREVER?"Delete permanently?":dialog==EMPTY_TRASH?"Empty Trash?":dialog==PREVIEW?dialog_target:"Package manager";
        surface.text(left+22,top+16,title,INK,left+458,18);
        if(reading)multiline(dialog_text,left+22,top+55,434,(height-110)/20);
        else if(dialog==DELETE_ITEM||dialog==DELETE_FOREVER||dialog==EMPTY_TRASH){multiline(dialog_target,left+22,top+54,434,2);
            surface.text(left+22,top+100,dialog==DELETE_ITEM?"You can Restore these items from Trash.":"Includes every file and subfolder. This cannot be undone.",MUTED,left+458,12);}
        else {surface.rect(left+20,top+57,438,34,0xff111925);draw_dialog_field();}
        int bottom=top+height-44;
        draw_button({left+(reading?372:266),bottom,90,30,reading?"Close":"Cancel"});
        if(!reading)draw_button({left+366,bottom,92,30,dialog==DELETE_ITEM?"Move to Trash":dialog==DELETE_FOREVER?"Delete":dialog==EMPTY_TRASH?"Empty":dialog==ZIP_NAME?"Create ZIP":"Save"},true);
        if(!reading&&dialog!=DELETE_ITEM&&dialog!=DELETE_FOREVER&&dialog!=EMPTY_TRASH)surface.text(left+22,top+height-74,status_line,MUTED,left+457,12);
    }
    dirty=(int64_t)native_call(222,window_id)<0;
    field_dirty=false;painted_hovered_button=hovered_button;
}
static void button_action(int id) {
    address_edit=search_edit=toolbar_more=false;
    switch(id){case 0:history_step(-1);break;case 1:history_step(1);break;case 2:navigate("..");break;
    case 3:if(search_view)begin_search();else load_directory();break;case 4:begin_dialog(NEW_FOLDER);break;case 5:begin_dialog(NEW_FILE);break;
    case 6:begin_dialog(RENAME);break;case 7:copy_selection(false);break;case 8:copy_selection(true);break;
    case 9:paste_selection();break;case 10:begin_dialog(DELETE_ITEM);break;case 11:package_action(true);break;
    case 12:package_action(false);break;case 13:show_hidden=!show_hidden;load_directory();break;
    case 14:eject_drive();break;case 15:restore_selection();break;case 16:begin_dialog(EMPTY_TRASH);break;case 17:begin_zip();break;case 18:extract_selected();break;case 19:show_properties();break;case 20:choose_sort(SORT_MODIFIED);break;}dirty=true;
}
static void edit_key(char* buffer,unsigned capacity,uint32_t key,uint32_t mods=0) {
    if((address_edit?address_input:dialog_input).key(buffer,capacity,key,edit_replace,(unsigned)frame,mods))
        field_dirty=true;
}
static void paste_text(char* buffer,unsigned capacity){
    char value[256];int64_t n=native_clipboard_get(value,sizeof(value));
    if(n<0){status("Clipboard text is too long or unavailable.");return;}
    for(int64_t i=0;i<n;++i)if((unsigned char)value[i]<32){status("Paste a single path or name.");return;}
    if(!(address_edit?address_input:dialog_input).insert(buffer,capacity,value,(unsigned)n,edit_replace,(unsigned)frame)){
        status("The pasted text is too long.");return;}field_dirty=true;
}
static void handle_event(const NativeEvent& event) {
    if(event.type==8){context_open=toolbar_more=false;if(native_accept_resize(window_id,surface))layout(surface.w,surface.h);return;}
    if(dialog==PROPERTIES){
        auto panel=properties_layout();if(native_dialog_scroll(event,panel,properties_scroll))dirty=true;
        if((event.type==5&&(event.key==27||event.key=='\n'||event.key=='\r'))||
           (event.type==1&&event.key==1&&panel.button().contains(event.x,event.y))){properties_totals.cancel();dialog=NONE;dirty=true;}
        else if(event.type==1&&event.key==1&&properties_totals.active&&panel.button(134,100).contains(event.x,event.y)){
            properties_totals.cancel();update_properties_text();
        }
        return;
    }
    if(dialog==ZIP_PROGRESS){
        int left=(WIDTH-520)/2,top=(HEIGHT-224)/2;
        if((event.type==5&&event.key==27)||(event.type==1&&event.key==1&&hit(event.x,event.y,left+404,top+178,92,30))){
            zip_writer.cancel();dialog=NONE;load_directory();status(zip_writer.message);}
        return;
    }
    if(dialog==ERROR_ITEM){
        int action=-1,left=(WIDTH-520)/2,top=(HEIGHT-284)/2;
        if(event.type==5){if(event.key==27)action=3;else if(event.key=='r'||event.key=='R'||event.key=='\n'||event.key=='\r')action=0;
            else if(event.key=='s'||event.key=='S')action=1;else if(event.key=='a'||event.key=='A')action=2;}
        if(event.type==1&&event.key==1)for(int i=0;i<4;++i)if(hit(event.x,event.y,left+24+i*120,top+238,112,30))action=i;
        if(action==0)retry_failed_item();else if(action==1)skip_failed_item();else if(action==2){batch.skip_errors=true;skip_failed_item();}else if(action==3)cancel_transfer();
        return;
    }
    if(dialog==CONFLICT){
        int left=(WIDTH-520)/2,top=(HEIGHT-250)/2;
        if(event.type==5){
            if(event.key==27)resolve_conflict(3);
            else if(event.key==' ') {batch.apply_all=!batch.apply_all;dirty=true;}
            else if(event.key=='r'||event.key=='R')resolve_conflict(1);
            else if(event.key=='n'||event.key=='N')resolve_conflict(2);
            else if(event.key==9){conflict_choice=(conflict_choice+1)%3;dirty=true;}
            else if(event.key=='\n'||event.key=='\r')resolve_conflict(conflict_choice+1);
        }else if(event.type==1&&event.key==1){
            if(hit(event.x,event.y,left+24,top+120,472,36)){batch.apply_all=!batch.apply_all;dirty=true;}
            for(int i=0;i<3;++i)if(hit(event.x,event.y,left+24+i*160,top+194,152,32))resolve_conflict(i+1);
        }
        return;
    }
    if(dialog==TRANSFER){
        int left=(WIDTH-520)/2,top=(HEIGHT-284)/2;
        if((event.type==5&&(event.key==27||(!batch.active&&(event.key=='\n'||event.key=='\r'))))||
            (event.type==1&&event.key==1&&hit(event.x,event.y,left+404,top+238,92,30)))cancel_transfer();
        return;
    }
    if(toolbar_more&&dialog==NONE&&event.type==5){
        int count=overflow_count();
        if(event.key==27){toolbar_more=false;dirty=true;}
        else if(event.key==0x1041||event.key==0x1042){more_item=(more_item+count+(event.key==0x1042?1:-1))%count;dirty=true;}
        else if(event.key=='\r'||event.key=='\n'){int id=overflow_id(more_item);toolbar_more=false;
            if(id>=0&&button_enabled(id))button_action(id);dirty=true;}
        return;
    }
    if(toolbar_more&&dialog==NONE&&event.type==3){
        if(hit(event.x,event.y,more_menu_x(),more_menu_y()+6,220,overflow_count()*30)){
            int next=(event.y-more_menu_y()-6)/30;if(next!=more_item){more_item=next;dirty=true;}}
        return;
    }
    if(event.type==3){int next=-1;if(dialog==NONE)for(int i=0;i<BUTTON_COUNT;++i)
            if(button_visible(i)&&hit(event.x,event.y,buttons[i].x,buttons[i].y,buttons[i].w,buttons[i].h)){next=i;break;}
        if(next!=hovered_button){if(icon_only(next)||icon_only(hovered_button)||dialog!=NONE||context_open)dirty=true;
            hovered_button=next;}return;}
    if(event.type==5) {
        uint32_t key=event.key;
        if(context_open){context_open=false;dirty=true;if(key==27)return;}
        if((event.mods&4)&&(key=='m'||key=='M')){toolbar_more=true;more_item=0;address_edit=search_edit=false;dirty=true;return;}
        if(dialog==OPEN_WITH){if(key==27){dialog=NONE;dirty=true;}else if(key=='i'||key=='I')open_with_viewer();else if(key=='m'||key=='M')open_with_music();else if(key=='\n'||key=='\r'){if(image_document(entries[selected].name))open_with_viewer();else if(native_music_file(entries[selected].name))open_with_music();else open_with_notepad();}return;}
        if(dialog!=NONE){if(key==27){dialog=NONE;dirty=true;}else if(key=='\n'||key=='\r')commit_dialog();
            else if(editing_dialog()){
                if((event.mods&1)&&(key=='v'||key=='V'))paste_text(edit_text,sizeof(edit_text));else edit_key(edit_text,sizeof(edit_text),key,event.mods);}return;}
        if((event.mods&1)&&(key=='f'||key=='F')){address_edit=false;search_edit=true;search_replace=true;dirty=true;return;}
        if(search_edit){
            if(key==27){search_edit=false;if(search_view&&explorer_search.active){explorer_search.cancel();status("Search cancelled. Partial results are kept.");}else clear_search();dirty=true;}
            else if(key=='\n'||key=='\r')begin_search();
            else if(tool_input_key(search_input,search_query,sizeof(search_query),key,event.mods,search_replace,(unsigned)frame))dirty=true;
            return;
        }
        if(address_edit){if(key==27){address_edit=false;native_copy(address,sizeof(address),current_dir);field_dirty=true;}
            else if(key=='\n'||key=='\r')navigate(address);else if((event.mods&1)&&(key=='v'||key=='V'))paste_text(address,sizeof(address));
            else edit_key(address,sizeof(address),key,event.mods);return;}
        if((event.mods&WIN_MOD_CTRL)&&(key=='a'||key=='A')){
            for(int i=0;i<entry_count;++i)selection[i]=true;
            if(entry_count){selected=0;selection_anchor=0;}dirty=true;
        }
        else if(key==27){if(search_view&&explorer_search.active){explorer_search.cancel();status("Search cancelled. Clear search to return to the folder.");}else if(search_view)clear_search();else clear_selection();dirty=true;}
        else if(key==0x1102){begin_dialog((event.mods&WIN_MOD_SHIFT)?DELETE_FOREVER:DELETE_ITEM);}
        else if((event.mods&3)==3&&(key=='z'||key=='Z'))begin_zip();
        else if((event.mods&3)==3&&(key=='c'||key=='C'))copy_as_path();
        else if((event.mods&1)&&(key=='c'||key=='C'))copy_selection(false);
        else if((event.mods&1)&&(key=='x'||key=='X'))copy_selection(true);
        else if((event.mods&1)&&!(event.mods&WIN_MOD_TEXT_PASTE)&&(key=='v'||key=='V'))paste_selection();
        else if((event.mods&1)&&(key=='l'||key=='L')){search_edit=false;address_edit=true;edit_replace=true;address_input.cursor.reset((unsigned)frame);field_dirty=true;}
        else if((event.mods&4)&&(key=='\n'||key=='\r'))show_properties();
        else if((event.mods&4)&&key==0x1044)history_step(-1);
        else if((event.mods&4)&&key==0x1043)history_step(1);
        else if(key==0x1041)select_row(selected<0?0:selected-1,event.mods);
        else if(key==0x1042)select_row(selected<0?0:selected+1,event.mods);
        else if(key=='\n'||key=='\r')open_selected();
        else if(key==8||key==127){if(trash_view())history_step(-1);else navigate("..");}
    } else if(event.type==1&&event.key==2&&dialog==NONE){
        context_open=toolbar_more=false;address_edit=false;last_click=-1;
        if(hit(event.x,event.y,SIDE,LIST_TOP,WIDTH-SIDE,VISIBLE*ROW)){
            int index=scroll_row+(event.y-LIST_TOP)/ROW;
            if(index<entry_count){if(!selection[index])select_row(index);else selected=index;context_open=true;context_x=event.x;context_y=event.y;
                if(context_x+180>WIDTH)context_x=WIDTH-180;if(context_y+CONTEXT_HEIGHT>HEIGHT-36)context_y=HEIGHT-36-CONTEXT_HEIGHT;}}
        dirty=true;return;
    } else if(event.type==4&&dialog==NONE){context_open=false;scroll_row-=event.delta*3;if(scroll_row<0)scroll_row=0;
        int max=entry_count-VISIBLE;if(max<0)max=0;if(scroll_row>max)scroll_row=max;dirty=true;}
    else if(event.type==1&&event.key==1){int x=event.x,y=event.y;
        if(dialog==NONE&&toolbar_more){
            toolbar_more=false;dirty=true;
            if(hit(x,y,more_menu_x(),more_menu_y()+6,220,overflow_count()*30)){
                int id=overflow_id((y-more_menu_y()-6)/30);if(id>=0&&button_enabled(id))button_action(id);}
            return;
        }
        if(dialog==NONE&&hit(x,y,more_x(),62,32,30)){
            toolbar_more=true;more_item=0;context_open=address_edit=search_edit=false;dirty=true;return;}

        if(dialog==NONE&&hit(x,y,search_x(),ADDRESS_Y,search_width(),ADDRESS_H)){
            if(x>=search_x()+search_width()-26&&(search_view||search_query[0])){clear_search();return;}
            bool focused=search_edit;search_edit=true;address_edit=false;context_open=false;
            search_input.click(search_query,search_replace,x-search_x()-10,12,(unsigned)frame,focused,event.mods);dirty=true;return;
        }
        if(search_edit){search_edit=false;dirty=true;}

        if(context_open){context_open=false;dirty=true;
            if(hit(x,y,context_x,context_y+6,180,CONTEXT_ITEMS*CONTEXT_ROW)){int action=(y-context_y-6)/CONTEXT_ROW;
                if(action==0)open_selected();else if(action==1)choose_open_with();else if(action==2)copy_selection(false);
                else if(action==3)copy_selection(true);else if(action==4)copy_as_path();else if(action==5)begin_dialog(RENAME);else if(action==6)begin_dialog(DELETE_ITEM);else if(action==7)begin_zip();else if(action==8)open_containing_folder();else if(action==9)extract_selected();else if(action==10)show_properties();}
            return;}
        if(dialog==OPEN_WITH){int left=(WIDTH-480)/2,top=(HEIGHT-240)/2;
            if(hit(x,y,left+22,top+88,436,38))open_with_notepad();
            else if(hit(x,y,left+22,top+128,436,28))open_with_viewer();
            else if(hit(x,y,left+22,top+162,436,28))open_with_music();
            else if(hit(x,y,left+366,top+202,92,30)){dialog=NONE;dirty=true;}return;}
        if(dialog!=NONE){bool reading=dialog==PREVIEW||dialog==PACKAGE_RESULT;int h=reading?380:202;if(h>HEIGHT-40)h=HEIGHT-40;
            int top=(HEIGHT-h)/2,left=(WIDTH-480)/2;
            if(editing_dialog()&&hit(x,y,left+20,top+57,438,34)){
                int offset=(x<left+450?x:left+449)-left-DIALOG_TEXT_INSET;
                dialog_input.click(edit_text,edit_replace,offset,14,(unsigned)frame,true,event.mods);field_dirty=true;return;}
            if(hit(x,y,left+(reading?372:266),top+h-44,90,30)){dialog=NONE;dirty=true;}
            else if(!reading&&hit(x,y,left+366,top+h-44,92,30))commit_dialog();return;}
        if(hit(x,y,SIDE,LIST_TOP-33,WIDTH-SIDE,33)){
            if(search_view&&explorer_search.active){status("Wait for search to finish before sorting.");return;}
            choose_sort(x>=WIDTH-90?SORT_SIZE:x>=WIDTH-233?SORT_TYPE:WIDTH>=1000&&x>=WIDTH-390?SORT_MODIFIED:SORT_NAME);return;}
        if(hit(x,y,ADDRESS_X,ADDRESS_Y,address_right()-ADDRESS_X,ADDRESS_H)){
            int offset=(x<address_right()-12?x:address_right()-13)-ADDRESS_TEXT_X;
            address_input.click(address,edit_replace,offset,14,(unsigned)frame,address_edit,event.mods);
            address_edit=true;field_dirty=true;return;}
        for(int i=0;i<BUTTON_COUNT;++i)if(button_visible(i)&&hit(x,y,buttons[i].x,buttons[i].y,buttons[i].w,buttons[i].h)){if(button_enabled(i))button_action(i);return;}
        if(hit(x,y,8,HEIGHT-71,148,30)){navigate("trash:");return;}
        const char* paths[]={"/home","/home/Applications","/share/samples","/apps","/","/mnt"};
        if(hit(x,y,8,101+5*place_step,30,place_height())){
            devices_expanded=!devices_expanded;dirty=true;return;
        }
        for(int i=0;i<6;++i)if(hit(x,y,8,101+i*place_step,148,place_height())){navigate(paths[i]);return;}
        int shown=visible_drives(),drive_top=drive_sidebar_top();
        for(int i=0;i<shown;++i)if(hit(x,y,DRIVE_LEFT,drive_top+i*DRIVE_ROW,SIDE-DRIVE_LEFT-8,DRIVE_ROW)){navigate(drives[i].path);return;}
        if(devices_expanded&&shown<drive_count&&hit(x,y,DRIVE_LEFT,drive_top+shown*DRIVE_ROW,SIDE-DRIVE_LEFT-8,DRIVE_ROW)){navigate("/mnt");return;}
        if(address_edit){address_edit=false;field_dirty=true;}
        if(hit(x,y,SIDE,LIST_TOP,WIDTH-SIDE,VISIBLE*ROW)){int index=scroll_row+(y-LIST_TOP)/ROW;
            if(index<entry_count){bool twice=!(event.mods&3)&&last_click==index&&frame-last_click_frame<=30;
                select_row(index,event.mods);
                last_click=(event.mods&3)?-1:index;last_click_frame=frame;dirty=true;
                if(twice){last_click=-1;open_selected();}}
            else {clear_selection();dirty=true;}}
    }
}
static void render_frame(){
    bool address_caret=address_input.cursor.visible,dialog_caret=dialog_input.cursor.visible,search_caret=search_input.cursor.visible;
    if(address_input.cursor.animate(surface,window_id,(unsigned)frame,address_edit,dirty||field_dirty))dirty=true;
    if(dialog_input.cursor.animate(surface,window_id,(unsigned)frame,editing_dialog(),dirty||field_dirty))dirty=true;
    if(search_input.cursor.animate(surface,window_id,(unsigned)frame,search_edit,dirty))dirty=true;
    if(dirty){render();return;}
    bool publish=field_dirty || hovered_button!=painted_hovered_button ||
        address_caret!=address_input.cursor.visible || dialog_caret!=dialog_input.cursor.visible||search_caret!=search_input.cursor.visible;
    if(field_dirty){
        if(editing_dialog())draw_dialog_field(window_id);
        else draw_address(!address_edit||!painted_address_edit,window_id);
        field_dirty=false;
    }
    if(hovered_button!=painted_hovered_button)repaint_hover();
    if(publish)dirty=(int64_t)native_call(222,window_id,HEIGHT)<0;
}
#ifndef NATIVE_HOST_TEST
extern "C" void _start() {
    window_id=native_call(200,(uint64_t)"File Explorer",130,100,WIDTH,HEIGHT);
    if(!window_id){native_call(60,1);for(;;){}}
    surface={(uint32_t*)native_call(203,window_id),WIDTH,HEIGHT};
    if(!surface.pixels){native_call(60,1);for(;;){}}
    native_enable_resize(window_id,600,360,surface);layout(WIDTH,HEIGHT);
    char initial[256]{};file_info initial_info{};
    if((int64_t)native_call(215,(uint64_t)initial,sizeof(initial))>0&&sys_stat(initial,&initial_info)==0){
        if(initial_info.type==2){if(!navigate(initial))navigate("/home");}
        else {char parent[256];tool_parent(initial,parent);if(!navigate(parent))navigate("/home");
            const char* leaf=initial;for(const char* p=initial;*p;++p)if(*p=='/')leaf=p+1;
            for(int i=0;i<entry_count;++i)if(tool_equal(entries[i].name,leaf)){select_row(i,0);break;}}}
    else if(!navigate("/home"))navigate("/");
    for(;;){NativeEvent event{};unsigned processed=0;
        while(processed++<64&&native_call(205,window_id,(uint64_t)&event)){
            if(event.type==7){if(transfer.active)cancel_transfer();zip_writer.cancel();explorer_search.cancel();properties_totals.cancel();native_call(60,0);for(;;){}}handle_event(event);}
        poll_storage_changes();advance_search();advance_properties();render_frame();advance_transfer();advance_zip();++frame;native_call(35,(batch.active&&dialog==TRANSFER)||explorer_search.active||zip_writer.active()||properties_totals.active?1:16);
    }
}
#endif
