// Native, freestanding file manager. Host tests exercise the same filesystem
// and input code through NATIVE_HOST_TEST; no host GUI toolkit is involved.
#include "user/native_ui.h"
#include "user/native_audio.h"
#include "user/native_tools.h"
#include "user/native_dialog.h"
#include "user/explorer_listing.h"
#include "user/native_list.h"
#include "user/explorer_preferences.h"
#include "src/core/file_exchange_protocol.h"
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
static bool icon_view=false,view_menu=false;
static unsigned icon_size=1;
static int view_choice=4;
static int artwork_size(){const int sizes[]={24,44,64,96};return sizes[icon_size];}
static int cell_width(){const int widths[]={96,120,156,192};return widths[icon_size];}
static int columns(){int n=(WIDTH-SIDE-24)/cell_width();return icon_view?(n>0?n:1):1;}
static int item_height(){return icon_view?artwork_size()+60:ROW;}
static int list_height(){return VISIBLE/columns()*item_height();}
static int max_scroll(){int n=(entry_count+columns()-1)/columns()-VISIBLE/columns();return n>0?n*columns():0;}
struct EntryRect {int x,y,w,h;};
static EntryRect entry_rect(int index){int c=columns();return {SIDE+7+(index%c)*((WIDTH-SIDE-24)/c),LIST_TOP+(index/c-scroll_row/c)*item_height(),icon_view?(WIDTH-SIDE-24)/c:WIDTH-SIDE-20,item_height()};}
static int entry_at(int x,int y){
    if(x<SIDE+7||x>=WIDTH-17||y<LIST_TOP||y>=LIST_TOP+list_height())return -1;
    int c=columns(),col=icon_view?(x-SIDE-7)/((WIDTH-SIDE-24)/c):0;
    if(col>=c)return -1;int at=scroll_row+(y-LIST_TOP)/item_height()*c+col;return at<entry_count?at:-1;
}
static void clamp_scroll(){int c=columns();scroll_row=scroll_row/c*c;if(scroll_row>max_scroll())scroll_row=max_scroll();if(scroll_row<0)scroll_row=0;}

enum SortColumn { SORT_NAME, SORT_TYPE, SORT_SIZE, SORT_MODIFIED };
static SortColumn sort_column=SORT_NAME;
static bool sort_descending=false;
static ExplorerPreferences preferences;
static void load_preferences(bool apply_view);static bool save_view_preferences();
static bool save_association(const char* extension,const char* application);
static NativeFileDialog application_picker;
static char open_extension[32],open_custom[256],open_message[160];
static int open_choice=0,open_hover=-1,open_focus=0,open_first=0;static bool open_remember=false;
static void reveal_open_choice();
static int open_last_choice=-1;static uint64_t open_last_frame=0;
static void sort_entries();
static bool join_path(const char* dir,const char* name,char* out);
static bool show_hidden=false, listing_truncated=false, listing_error=false, dirty=true;
static char history[32][256]; static int history_count=0, history_at=-1;
static bool selection[512];
static struct {bool armed=false,active=false,file=false,candidate=false,base[512]{};int deferred=-1,x=0,y=0,px=0,py=0;uint32_t mods=0;} drag;
static void end_drag(){drag.armed=drag.active=drag.file=false;drag.deferred=-1;dirty=true;}
static bool synced_selection[512];
static NativeList<ExplorerEntry> chosen_entries;
static int chosen_count=0;
static bool selection_limit_hit=false;
static int selection_anchor=-1;
static void sync_selection();
static int selection_count(){sync_selection();return chosen_count;}
static void clear_chosen();
static void clear_selection(){clear_chosen();selected=-1;selection_anchor=-1;}
static ExplorerEntry& primary_entry(){sync_selection();if(selected>=0&&selected<entry_count&&selection[selected])return entries[selected];if(chosen_count)return chosen_entries[0];static ExplorerEntry empty;return empty;}
static NativeList<NativePath> clipboard_paths;
static int clipboard_count=0;
static struct { bool active, apply_all, deleting, scanning, trashing, restoring, purging, ready, error, skip_errors;NativeList<bool> omit; int index, count, policy;
    uint64_t mount_generation;
    NativeList<NativePath> paths,records;char directory[256],root_directory[256]; } batch;
struct OperationCount {uint64_t bytes,files,folders;};
static struct {
    OperationCount total,done;NativeList<OperationCount> roots;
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
enum Dialog { NONE, NEW_FOLDER, RENAME, DELETE_ITEM, PREVIEW, PACKAGE_RESULT, NEW_FILE, OPEN_WITH, TRANSFER, CONFLICT, DELETE_FOREVER, EMPTY_TRASH, ERROR_ITEM, ZIP_NAME, ZIP_PROGRESS, PROPERTIES, SELECTION_PROGRESS };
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
static NativeList<NativePath> zip_paths;
static unsigned zip_count=0;
static NativeFileSearch<1> explorer_search;
static ExplorerPage<ExplorerEntry,512> listing_page;
static struct {bool active=false,search=false,trash=false,has_previous=false,has_next=false,error=false,cancelled=false,reveal=false;
    unsigned root=0,roots_count=0;uint64_t index=0,generation=0;char roots[32][256]{},focus[256]{};
    NativeList<bool> seen;uint64_t total=0;char view_path[256]{};file_info initial{};
    SortColumn published_column=SORT_NAME;bool published_descending=false;
    bool keep_scroll=false,read_metadata=false;
    int previous_scroll=0;
} listing;
static void advance_listing();
static void start_listing(const ExplorerEntry* boundary=nullptr,bool backwards=false,bool inclusive=false,bool preserve_scroll=false);
static void change_page(bool backwards);
static void cancel_listing();
static void reset_batch(){batch.paths.clear();batch.records.clear();batch.omit.clear();batch={};}
static void reset_progress(){progress.roots.clear();progress={};}
enum SelectionAction { SELECT_COPY,SELECT_CUT,SELECT_ZIP,SELECT_DELETE,SELECT_TRASH,SELECT_RESTORE,SELECT_PASTE,SELECT_PROPERTIES,SELECT_DRAG };
static struct {bool active=false;SelectionAction action;unsigned index=0,count=0,written=0,uploaded=0;uint64_t generation=0,token=0;
    NativeList<NativePath> paths,records;NativeFileTotals totals;
} selection_job;
static struct {bool active=false;unsigned count=0;NativeList<ExplorerEntry> items;} bulk_selection;
static void abort_bulk_selection(){bulk_selection.items.clear();bulk_selection.count=0;bulk_selection.active=false;if(dialog==SELECTION_PROGRESS)dialog=NONE;}
static void begin_selection_job(SelectionAction action);
static void advance_selection_job();
static void cancel_selection_job();
static void begin_select_all();
static void fail_listing(const char* reason);
static char search_query[128];
static NativeTextInput search_input;
static bool search_view=false,search_edit=false,search_replace=true;
static int search_width(){return WIDTH>=760?220:160;}
static int search_x(){return WIDTH-18-search_width();}
static int address_right(){return search_x()-8;}
static bool navigate(const char* path,bool remember=true);
static void render_frame();
static void begin_zip();
static void advance_zip();
static void clear_search();
static void begin_search();
static void advance_search();
static uint64_t window_id=0, frame=0, last_click_frame=0;
static FileExchangeRequest file_request;
static FileExchangeInfo shared_files;
static uint64_t file_read_token=0,file_seen_changes=0;
static unsigned shared_file_count=0;static bool shared_file_busy=false;
static struct {bool active=false,drop=false;uint64_t token=0,generation=0;unsigned index=0,count=0;bool move=false;NativeList<NativePath> paths;} file_import;
static uint64_t hover_offer=0,hover_since=0;static char hover_folder[256];static bool hover_opened=false;
static bool drop_hover=false,drop_move=false;static int drop_row=-1;static char drop_path[256],drop_message[128];
static int64_t exchange_call(unsigned action){return (int64_t)native_call(FILE_EXCHANGE_SYSCALL,window_id,action,(uint64_t)&file_request);}
static void release_file_read(){if(file_read_token){exchange_call(FX_RELEASE);file_read_token=0;}}
static void files_changed(){exchange_call(FX_CHANGED);}
static void poll_file_exchange();static void advance_file_import();static void begin_file_import(bool drop=false);
static void cancel_file_import();static void paste_local_selection();static void cancel_file_drag();
static void consume_file_root(const char* path){
    for(int i=0;i<clipboard_count;++i)if(wiz_str_equal(clipboard_paths[i],path)){
        if(file_read_token){file_request.token=file_read_token;file_request.index=i;exchange_call(FX_CONSUME);}
        clipboard_paths[i][0]=0;
    }
}
static int last_click=-1;
static int hovered_button=-1,painted_hovered_button=-1;
static NativeSurface surface{};
static bool context_open=false,toolbar_more=false;
static int more_item=0,more_start=0;
static char favourites[32][256];static unsigned favourite_count=0;
static bool favourite_available[32];static int sidebar_scroll=0,favourite_context=-1;
static constexpr const char* favourites_file="/home/.explorer-favourites";
static void read_favourites();static void toggle_favourite();
struct ExplorerDrive { char name[256], path[256]; };
static ExplorerDrive drives[8];
static int drive_count=0;
static bool devices_expanded=true;
static bool current_external=false;
static uint64_t storage_generation=0,last_storage_poll=0;
constexpr int DRIVE_ROW=30,DRIVE_ICON_X=38,DRIVE_TEXT_X=66,DRIVE_LEFT=32;
static int sidebar_max_scroll();
static int place_height(){return place_step<36?place_step:36;}
static void layout_sidebar(){
    int reserve=drive_count?36:0;
    place_step=(HEIGHT-72-101-reserve)/6;
    if(place_step>43)place_step=43;
    if(favourite_count)place_step=30;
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
constexpr int CONTEXT_ITEMS=12;
static int CONTEXT_ROW=31,CONTEXT_HEIGHT=CONTEXT_ITEMS*31+14;

static void status(const char* text) { native_copy(status_line,sizeof(status_line),text); dirty=true; }
static void load_preferences(bool apply_view){
    if(!preferences.load())return;
    if(apply_view){sort_column=(SortColumn)preferences.sort;sort_descending=preferences.descending;show_hidden=preferences.hidden;icon_view=preferences.icons;icon_size=preferences.icon_size;}
}
static bool save_view_preferences(){
    ExplorerPreferences next;
    if(!next.load()){status("View changed for this window; saved settings could not be read.");return false;}
    next.sort=(unsigned)sort_column;next.descending=sort_descending;next.hidden=show_hidden;next.icons=icon_view;next.icon_size=icon_size;
    if(!next.save()){status("View changed for this window; settings could not be saved.");return false;}
    preferences=next;return true;
}
static bool save_association(const char* extension,const char* application){
    ExplorerPreferences next;
    if(!next.load()||!next.set(extension,application)||!next.save())return false;
    preferences=next;return true;
}
static bool same_entry(const ExplorerEntry& a,const ExplorerEntry& b){return tool_equal(a.name,b.name)&&tool_equal(a.trash_box,b.trash_box);}
static uint32_t choice_slots[65536];static unsigned choice_tombstones=0;
static uint32_t choice_hash(const ExplorerEntry& entry){uint32_t h=2166136261u;for(unsigned part=0;part<2;++part){const char* value=part?entry.trash_box:entry.name;while(*value){h=(h^(unsigned char)*value++)*16777619u;}h=(h^255u)*16777619u;}return h;}
static unsigned choice_slot(const ExplorerEntry& entry,bool insert=false){
    unsigned at=choice_hash(entry)&65535u,empty=65536;
    for(unsigned n=0;n<65536;++n,at=(at+1)&65535u){uint32_t value=choice_slots[at];
        if(!value)return insert&&empty!=65536?empty:at;
        if(value==UINT32_MAX){if(empty==65536)empty=at;}
        else if(same_entry(entry,chosen_entries[value-1]))return at;
    }return empty;
}
static int find_choice(const ExplorerEntry& entry){unsigned slot=choice_slot(entry);return slot<65536&&choice_slots[slot]&&choice_slots[slot]!=UINT32_MAX?(int)choice_slots[slot]-1:-1;}
static void rehash_choices(){memset(choice_slots,0,sizeof(choice_slots));choice_tombstones=0;for(int i=0;i<chosen_count;++i)choice_slots[choice_slot(chosen_entries[i],true)]=i+1;}
static void clear_chosen(){chosen_count=0;chosen_entries.clear();listing.seen.clear();memset(choice_slots,0,sizeof(choice_slots));choice_tombstones=0;
    for(int i=0;i<512;++i)selection[i]=synced_selection[i]=false;}
static bool add_choice(const ExplorerEntry& entry){
    int old=find_choice(entry);if(old>=0){chosen_entries[old]=entry;return true;}
    if(!chosen_entries.ensure(chosen_count+1)||!listing.seen.ensure(chosen_count+1))return false;
    unsigned slot=choice_slot(entry,true);if(slot==65536)return false;if(choice_slots[slot]==UINT32_MAX)--choice_tombstones;
    chosen_entries[chosen_count]=entry;listing.seen[chosen_count]=true;choice_slots[slot]=++chosen_count;return true;
}
static void remove_choice(int at){
    unsigned slot=choice_slot(chosen_entries[at]);choice_slots[slot]=UINT32_MAX;++choice_tombstones;
    --chosen_count;if(at!=chosen_count){unsigned moved=choice_slot(chosen_entries[chosen_count]);
        chosen_entries[at]=chosen_entries[chosen_count];listing.seen[at]=listing.seen[chosen_count];choice_slots[moved]=at+1;}
    if(choice_tombstones>8192)rehash_choices();
}
static void sync_selection(){
    for(int i=0;i<entry_count;++i)if(selection[i]!=synced_selection[i]){
        int found=find_choice(entries[i]);
        if(selection[i]&&found<0){if(!add_choice(entries[i])){selection[i]=false;selection_limit_hit=true;status("Selection workspace is full. Clear some selections or finish another operation.");}}
        else if(!selection[i]&&found>=0)remove_choice(found);
        synced_selection[i]=selection[i];
    }
}
static void project_selection(const char* focus=nullptr){
    selected=selection_anchor=-1;for(int i=0;i<512;++i){selection[i]=synced_selection[i]=false;
        if(i<entry_count&&find_choice(entries[i])>=0){selection[i]=synced_selection[i]=true;
            if(selected<0||(focus&&tool_equal(entries[i].name,focus)))selected=selection_anchor=i;}}
    last_click=-1;
}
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
    if(!result){const char* x=a.name;const char* y=b.name;while(*x&&*x==*y){++x;++y;}result=(unsigned char)*x<(unsigned char)*y?-1:(unsigned char)*x>(unsigned char)*y?1:0;}
    if(!result)result=compare(a.trash_box,b.trash_box);
    if(!result){const char* x=a.trash_box;const char* y=b.trash_box;while(*x&&*x==*y){++x;++y;}result=(unsigned char)*x<(unsigned char)*y?-1:(unsigned char)*x>(unsigned char)*y?1:0;}
    return sort_descending?-result:result;
}
static void sort_entries(){
    sync_selection();char focus[256]{};if(selected>=0)native_copy(focus,256,entries[selected].name);
    for(int i=1;i<entry_count;++i)for(int j=i;j>0&&entry_compare(entries[j],entries[j-1])<0;--j){
        auto value=entries[j];entries[j]=entries[j-1];entries[j-1]=value;
        bool chosen=selection[j];selection[j]=selection[j-1];selection[j-1]=chosen;
        if(selected==j)selected=j-1;else if(selected==j-1)selected=j;
    }
    project_selection(focus);
}
static void choose_sort(SortColumn column){
    sync_selection();ExplorerEntry anchor{};bool keep=chosen_count>0;if(keep)anchor=primary_entry();
    sort_descending=sort_column==column?!sort_descending:false;sort_column=column;
    if(keep){char path[256];file_info info{};
        if((anchor.trash_box[0]?join_path(anchor.trash_box,"item",path):join_path(current_dir,anchor.name,path))&&sys_stat(path,&info)==0){anchor.size=info.size;anchor.type=info.type;anchor.modified=info.modified;}}
    start_listing(keep?&anchor:nullptr,false,keep);scroll_row=0;save_view_preferences();dirty=true;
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
    if(!selection_count())return false;const auto& entry=primary_entry();
    if(wiz_str_equal(current_dir,"trash:"))return join_path(entry.trash_box,"item",path);
    return join_path(current_dir,entry.name,path);
}
static bool valid_filename(const char* name);
#include "user/explorer_trash.h"
static bool trash_view(){return wiz_str_equal(current_dir,"trash:");}
static bool trash_has_items=false;
static struct {char roots[32][256];int count=0,root=0;uint64_t index=0;bool active=false;} trash_icon_scan;
static void advance_trash_icon(){
    if(!trash_icon_scan.active||batch.active)return;
    for(unsigned budget=0;budget<16&&trash_icon_scan.active;++budget){
        if(trash_icon_scan.root==trash_icon_scan.count){trash_icon_scan.active=false;if(trash_has_items){trash_has_items=false;dirty=true;}return;}
        char name[256],box[256],payload[256],metadata[256];uint64_t size=0,type=0;
        int64_t result=sys_readdir(trash_icon_scan.roots[trash_icon_scan.root],trash_icon_scan.index++,name,&size,&type);
        if(result<=0){++trash_icon_scan.root;trash_icon_scan.index=0;continue;}
        if(type!=2||!valid_filename(name)||!join_path(trash_icon_scan.roots[trash_icon_scan.root],name,box)||!trash_box_paths(box,payload,metadata))continue;
        file_info info{};if(sys_stat(payload,&info)==0&&(info.type==1||info.type==2)){
            trash_icon_scan.active=false;if(!trash_has_items){trash_has_items=true;dirty=true;}return;}
    }
}
static void refresh_trash_icon(){
    trash_icon_scan.root=0;trash_icon_scan.index=0;
    trash_icon_scan.active=trash_roots(trash_icon_scan.roots,trash_icon_scan.count);advance_trash_icon();
}
static void layout(int width,int height);
static void restore_selection();
static void refresh_drives() {
    uint64_t generation=native_call(221,0);
    drive_count=0;
    for(uint64_t i=0;i<32;++i){
        ExplorerDrive drive{};int64_t result=(int64_t)native_call(221,3,i,(uint64_t)drive.path,256);
        if(result<=0)break;if((int64_t)native_call(221,1,(uint64_t)drive.path)!=1)continue;
        const char* leaf=drive.path;for(const char* p=leaf;*p;++p)if(*p=='/'&&p[1])leaf=p+1;
        native_copy(drive.name,sizeof(drive.name),leaf);if(drive_count==8)break;
        int at=drive_count++;while(at>0&&compare(drive.name,drives[at-1].name)<0){drives[at]=drives[at-1];--at;}drives[at]=drive;
    }
    storage_generation=generation;
    layout_sidebar();
}
static void offer_listing_entry(const ExplorerEntry& value){
    if(bulk_selection.active){if(!bulk_selection.items.ensure(bulk_selection.count+1)){fail_listing("Not enough workspace to select everything. Previous selection kept.");return;}
        bulk_selection.items[bulk_selection.count++]=value;}
    else {int j=find_choice(value);if(j>=0){chosen_entries[j]=value;listing.seen[j]=true;}}
    listing_page.offer(value);
}
static void search_listing_entry(const SearchResult& result){
    ExplorerEntry value{};native_copy(value.name,256,result.path);value.size=result.size;value.type=result.type;
    file_info info{};if(sys_stat(result.path,&info)!=0){listing.error=true;return;}value.modified=info.modified;offer_listing_entry(value);
}
static bool paged_listing(){return listing.active||listing.has_previous||listing.has_next;}
static void listing_status(){
    char line[192],number[24];native_number(entry_count,number);native_copy(line,sizeof(line),number);wz_append(line,sizeof(line)," shown / ");
    native_number(listing.total,number);wz_append(line,sizeof(line),number);wz_append(line,sizeof(line),search_view?" matches.":" items.");
    if(chosen_count){native_number(chosen_count,number);wz_append(line,sizeof(line)," ");wz_append(line,sizeof(line),number);wz_append(line,sizeof(line)," selected across pages.");}
    if(listing_error)wz_append(line,sizeof(line)," Some items were skipped.");
    if(listing.has_previous||listing.has_next)wz_append(line,sizeof(line)," Ctrl+Page Up/Down changes page.");
    status(line);
}
static void fail_listing(const char* reason){
    if(bulk_selection.active)abort_bulk_selection();
    listing.active=false;explorer_search.cancel();listing_error=true;sort_column=listing.published_column;sort_descending=listing.published_descending;status(reason);layout(WIDTH,HEIGHT);
}
static void cancel_listing(){
    if(bulk_selection.active)abort_bulk_selection();
    if(!listing.active)return;listing.active=false;listing.cancelled=true;explorer_search.cancel();
    sort_column=listing.published_column;sort_descending=listing.published_descending;
    status("Loading cancelled. The last complete page was kept; Refresh to reload.");layout(WIDTH,HEIGHT);
}
static void sort_bulk_selection(){
    auto& items=bulk_selection.items;unsigned n=bulk_selection.count;
    auto sift=[&](unsigned root,unsigned count){for(;;){unsigned child=root*2+1;if(child>=count)return;
        if(child+1<count&&entry_compare(items[child],items[child+1])<0)++child;
        if(entry_compare(items[root],items[child])>=0)return;ExplorerEntry tmp=items[root];items[root]=items[child];items[child]=tmp;root=child;}};
    for(unsigned i=n/2;i;--i)sift(i-1,n);
    for(unsigned i=n;i>1;--i){ExplorerEntry tmp=items[0];items[0]=items[i-1];items[i-1]=tmp;sift(0,i-1);}
}
static void finish_listing(){
    end_drag();
    if(native_call(221,0)!=listing.generation){fail_listing("Storage changed while loading. Refresh to reload the folder.");return;}
    sync_selection();
    if(!listing.trash&&!listing.search){file_info now{};
        if(sys_stat(current_dir,&now)!=0||now.type!=2){fail_listing("Folder disappeared. The last page was kept. Refresh or choose another folder.");return;}
        if(listing.initial.modified.year&&date_key(now.modified)!=date_key(listing.initial.modified)){
            fail_listing("Folder changed while loading. The last page was kept. Refresh to reload.");return;}}
    if(bulk_selection.active&&listing.error){fail_listing("Some items could not be read. Previous selection kept; refresh before selecting all.");return;}
    listing_page.finish();
    if(bulk_selection.active){
        if(!listing.seen.ensure(bulk_selection.count)){fail_listing("Not enough workspace to select everything. Previous selection kept.");return;}
        sort_bulk_selection();chosen_entries.swap(bulk_selection.items);chosen_count=(int)bulk_selection.count;rehash_choices();
        for(int i=0;i<chosen_count;++i)listing.seen[i]=true;
        abort_bulk_selection();
    }
    for(int j=0;j<chosen_count;)if(!listing.seen[j]&&!listing.error)remove_choice(j);else ++j;
    entry_count=(int)listing_page.count;for(int i=0;i<entry_count;++i)entries[i]=listing_page.items[i];
    listing.total=listing_page.total;listing.has_previous=listing_page.reverse?listing_page.after>0:listing_page.before>0;
    listing.has_next=listing_page.reverse?listing_page.before>0:listing_page.after>0;
    listing.active=false;listing_error=listing.error;listing_truncated=false;
    listing.published_column=sort_column;listing.published_descending=sort_descending;
    project_selection(listing.focus);scroll_row=listing.keep_scroll?listing.previous_scroll:selected>=VISIBLE?(selected/columns()-VISIBLE/columns()+1)*columns():0;
    if(listing.reveal){listing.reveal=false;if(selected<0&&chosen_count==1){ExplorerEntry anchor=chosen_entries[0];start_listing(&anchor,false,true);return;}}
    if(listing.trash)trash_has_items=listing.total!=0;
    listing_status();layout(WIDTH,HEIGHT);
}
static void advance_listing(){
    if(!listing.active||batch.active||zip_writer.active())return;
    if(native_call(221,0)!=listing.generation){fail_listing("Storage changed while loading. Refresh to reload the folder.");return;}
    if(listing.search){explorer_search.step(32);listing.error|=explorer_search.skipped!=0;
        if(listing.active&&!explorer_search.active)finish_listing();
    }else for(unsigned budget=0;budget<(current_external&&!listing.trash?8u:32u)&&listing.active;++budget){
        if(listing.root==listing.roots_count){finish_listing();break;}
        DirectoryEntryInfo entry{};
        auto& name=entry.name;
        auto& info=entry.info;
        uint64_t index=listing.index++;
        const char* root=listing.roots[listing.root];
        int64_t result=-2;
        if(listing.read_metadata)
            result=(int64_t)native_call(236,(uint64_t)root,index,(uint64_t)&entry);
        if(result==-2){
            listing.read_metadata=false;
            result=sys_readdir(root,index,name,&info.size,&info.type);
        }
        uint64_t size=info.size,type=info.type;
        if(result<0){fail_listing("Folder read failed. The last complete page was kept. Reconnect storage, then Refresh.");break;}
        if(!result){++listing.root;listing.index=0;continue;}
        if(!name[0]||tool_equal(name,".")||tool_equal(name,".."))continue;
        ExplorerEntry value{};
        if(listing.trash){
            char box[256],payload[256],metadata[256];
            if(type!=2||!valid_filename(name)||!join_path(listing.roots[listing.root],name,box)||!trash_box_paths(box,payload,metadata))continue;
            file_info info{};if(sys_stat(payload,&info)!=0)continue;if(info.type!=1&&info.type!=2){listing.error=true;continue;}
            value.type=info.type;value.size=info.size;value.modified=info.modified;native_copy(value.trash_box,256,box);TrashRecord record{};
            if(trash_read(box,record)&&record.type==info.type){const char* leaf=record.original;for(const char* p=leaf;*p;++p)if(*p=='/')leaf=p+1;
                native_copy(value.name,256,leaf);native_copy(value.original,256,record.original);}
            else wz_join(value.name,256,"Recovered item ",name,"");
        }else {
            if(compare(name,TRASH_STORE)==0||(!show_hidden&&name[0]=='.'))continue;
            native_copy(value.name,256,name);value.size=size;value.type=type;
            char path[256];
            if(!join_path(current_dir,name,path)){listing.error=true;continue;}
            if(!listing.read_metadata&&sys_stat(path,&info)!=0){listing.error=true;continue;}
            value.modified=info.modified;
            if(tool_equal(current_dir,"/mnt")&&type==2)value.external_drive=(int64_t)native_call(221,1,(uint64_t)path)==1;
        }
        offer_listing_entry(value);
    }
    if(listing.active&&frame%15==0){char text[128]="Loading page... ",number[24];native_number(listing_page.total,number);
        wz_append(text,sizeof(text),number);wz_append(text,sizeof(text),listing.search?" matches scanned. Escape cancels.":" items scanned. Escape cancels.");status(text);}
}
static void start_listing(const ExplorerEntry* boundary,bool backwards,bool inclusive,bool preserve_scroll){
    sync_selection();if(selected>=0)native_copy(listing.focus,256,primary_entry().name);else listing.focus[0]=0;
    listing.keep_scroll=preserve_scroll;listing.previous_scroll=scroll_row;
    explorer_search.cancel();listing.active=true;listing.cancelled=listing.error=false;listing.search=search_view;listing.trash=trash_view();
    listing.read_metadata=current_external&&!listing.search&&!listing.trash&&native_call(236,0)==1;
    listing.root=0;listing.index=0;listing.generation=native_call(221,0);for(int j=0;j<chosen_count;++j)listing.seen[j]=false;
    listing_page.begin(entry_compare,boundary,backwards,inclusive);listing.initial={};
    if(listing.search){explorer_search.sink=search_listing_entry;
        if(!explorer_search.begin(current_dir,search_query)){fail_listing("Cannot search this folder.");return;}}
    else if(listing.trash){int roots=0;if(!trash_roots(listing.roots,roots)){fail_listing("Some Trash locations could not be read. Reconnect storage, then Refresh.");return;}listing.roots_count=(unsigned)roots;}
    else {native_copy(listing.roots[0],256,current_dir);listing.roots_count=1;
        if(sys_stat(current_dir,&listing.initial)!=0){fail_listing("Cannot read this folder.");return;}}
    status("Loading page... Escape cancels; the last complete page stays visible.");layout(WIDTH,HEIGHT);advance_listing();
}
static void change_page(bool backwards){
    if(listing.active||dialog!=NONE||!entry_count||batch.active||zip_writer.active()||(backwards?!listing.has_previous:!listing.has_next))return;
    ExplorerEntry boundary=entries[backwards?0:entry_count-1];start_listing(&boundary,backwards,false);
}
static void load_directory() {
    sync_selection();bool keep=tool_equal(listing.view_path,current_dir)&&!listing.search&&entry_count>0;
    ExplorerEntry boundary{};if(keep)boundary=entries[0];else {clear_selection();entry_count=0;listing.has_previous=listing.has_next=false;listing.total=0;listing.reveal=false;}
    explorer_search.cancel();search_view=search_edit=false;search_query[0]=0;refresh_drives();
    current_external=!trash_view()&&(int64_t)native_call(221,1,(uint64_t)current_dir)==1;
    context_open=toolbar_more=false;if(!keep)scroll_row=0;last_click=-1;listing_truncated=listing_error=false;
    native_copy(listing.view_path,256,current_dir);native_copy(address,256,current_dir);
    listing.published_column=sort_column;listing.published_descending=sort_descending;
    refresh_trash_icon();start_listing(keep?&boundary:nullptr,false,keep,keep);
}
static void clear_search(){explorer_search.cancel();search_view=search_edit=false;search_query[0]=0;load_directory();}
static void begin_search(){
    if(trash_view()){status("Search is available in ordinary folders.");return;}
    if(!search_query[0]){clear_search();return;}
    explorer_search.cancel();search_view=true;search_edit=false;address_edit=context_open=false;clear_selection();entry_count=0;scroll_row=0;
    listing.has_previous=listing.has_next=false;listing.total=0;listing_error=listing_truncated=false;start_listing();
}
static void advance_search(){if(search_view)advance_listing();}
static void begin_select_all(){
    if(dialog!=NONE||selection_job.active||batch.active||zip_writer.active())return;
    sync_selection();ExplorerEntry boundary{};bool keep=entry_count>0;if(keep)boundary=entries[0];
    if(listing.active)cancel_listing();bulk_selection.items.clear();bulk_selection.count=0;bulk_selection.active=true;listing.reveal=false;
    dialog=SELECTION_PROGRESS;start_listing(keep?&boundary:nullptr,false,keep,true);dirty=true;
}
static void reveal_file(const char* name){
    char path[256];file_info info{};if(!join_path(current_dir,name,path)||sys_stat(path,&info)!=0)return;
    ExplorerEntry value{};native_copy(value.name,256,name);value.size=info.size;value.type=info.type;value.modified=info.modified;
    clear_selection();if(!add_choice(value)){status("Not enough workspace to select this item.");return;}project_selection(name);listing.reveal=true;listing.keep_scroll=false;
    native_copy(listing.focus,256,name);
    if(!listing.active)start_listing();
}
static void open_containing_folder(){
    char path[256],parent[256];if(!selected_path(path))return;
    const char* leaf=path;for(const char* p=path;*p;++p)if(*p=='/')leaf=p+1;
    char name[256];native_copy(name,256,leaf);tool_parent(path,parent);
    if(navigate(parent))reveal_file(name);
}
static bool navigate(const char* path,bool remember) {
    end_drag();read_favourites();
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
static void open_drive(const char* path){
    char requested[256];
    native_copy(requested,sizeof(requested),path);
    status("Opening drive...");
    render_frame();
    // Give the compositor a turn with the published status before the
    // first operation that may need to wait for the device.
    native_call(35,1);
    navigate(requested);
}
static void refresh_favourites(){for(unsigned i=0;i<favourite_count;++i){file_info info{};bool available=sys_stat(favourites[i],&info)==0&&info.type==2;if(available!=favourite_available[i])dirty=true;favourite_available[i]=available;}}
static void read_favourites(){
    file_info info{};if(sys_stat(favourites_file,&info)!=0){favourite_count=0;return;}
    if(info.size>8240)return;
    char text[8241];uint64_t fd=sys_open(favourites_file,0);if(fd==(uint64_t)-1)return;
    unsigned used=0;while(used<info.size){uint64_t n=sys_read(fd,text+used,info.size-used);if(!n||n>info.size-used){sys_close(fd);return;}used+=(unsigned)n;}sys_close(fd);text[used]=0;
    const char* header="WYZAR-FAVOURITES-1\n";unsigned h=native_length(header);if(used<h)return;for(unsigned i=0;i<h;++i)if(text[i]!=header[i])return;
    char parsed[32][256];unsigned count=0,at=h;
    while(at<used){char path[256];unsigned n=0;while(at<used&&text[at]!='\n'){unsigned char c=text[at++];if(c<32||c==127||n==255)return;path[n++]=c;}if(at==used||!n||count==32)return;++at;path[n]=0;
        if(path[0]!='/'||!NativeFileDialog::absolute("/",path,parsed[count])||!tool_equal(path,parsed[count])||trash_internal(path))return;
        for(unsigned j=0;j<count;++j)if(tool_equal(parsed[j],path))return;++count;
    }
    favourite_count=count;for(unsigned i=0;i<count;++i)native_copy(favourites[i],256,parsed[i]);refresh_favourites();
}
static bool save_favourites(const char paths[][256],unsigned count){
    char text[8241];native_copy(text,sizeof(text),"WYZAR-FAVOURITES-1\n");
    for(unsigned i=0;i<count;++i){if(!wz_append(text,sizeof(text),paths[i])||!wz_append(text,sizeof(text),"\n"))return false;}
    if(sys_replace(favourites_file,text,native_length(text))!=0){status("Could not save folder favourites. Previous pins kept.");return false;}
    favourite_count=count;for(unsigned i=0;i<count;++i)native_copy(favourites[i],256,paths[i]);refresh_favourites();layout_sidebar();if(sidebar_scroll>sidebar_max_scroll())sidebar_scroll=sidebar_max_scroll();dirty=true;return true;
}
static bool favourite_target(char* path){
    if(trash_view())return false;
    if(selection_count()==1&&primary_entry().type==2)return selected_path(path);
    return native_copy(path,256,current_dir);
}
static int favourite_index(const char* path){for(unsigned i=0;i<favourite_count;++i)if(tool_equal(path,favourites[i]))return (int)i;return -1;}
static void remove_favourite(unsigned at){
    if(at>=favourite_count)return;char removed[256];native_copy(removed,256,favourites[at]);read_favourites();int now=favourite_index(removed);if(now<0)return;at=(unsigned)now;
    char paths[32][256];unsigned count=0;for(unsigned i=0;i<favourite_count;++i)if(i!=at)native_copy(paths[count++],256,favourites[i]);
    if(save_favourites(paths,count))status("Folder removed from favourites.");
}
static void toggle_favourite(){
    char path[256];if(!favourite_target(path))return;
    read_favourites();int found=favourite_index(path);if(found>=0){remove_favourite(found);return;}
    if(favourite_count==32){status("Favourites holds 32 folders. Unpin one before adding another.");return;}
    char paths[32][256];for(unsigned i=0;i<favourite_count;++i)native_copy(paths[i],256,favourites[i]);native_copy(paths[favourite_count],256,path);
    if(save_favourites(paths,favourite_count+1))status("Folder pinned to favourites.");
}
static void poll_storage_changes() {
    if(frame-last_storage_poll<30||dialog!=NONE||address_edit||search_edit||context_open||search_view)return;
    last_storage_poll=frame;refresh_favourites();
    uint64_t generation=native_call(221,0);
    if((int64_t)generation<0||generation==storage_generation)return;
    file_info info{};
    if(current_external&&sys_stat(current_dir,&info)!=0){navigate("/mnt",false);return;}
    load_directory();
}
static void history_step(int direction) {
    int next=history_at+direction;
    if(next>=0&&next<history_count&&navigate(history[next],false))history_at=next;
}
static void select_row(int index,uint32_t mods=0) {
    if(index<0||index>=entry_count)return;
    if((mods&WIN_MOD_SHIFT)&&selection_anchor>=0){
        if(!(mods&WIN_MOD_CTRL))clear_chosen();
        int first=index<selection_anchor?index:selection_anchor,last=index>selection_anchor?index:selection_anchor;
        for(int i=first;i<=last;++i)selection[i]=true;
    }else if(mods&WIN_MOD_CTRL){selection[index]=!selection[index];selection_anchor=index;}
    else {clear_chosen();selection[index]=true;selection_anchor=index;}
    selected=index;if(selected<scroll_row)scroll_row=selected/columns()*columns();
    if(selected>=scroll_row+VISIBLE)scroll_row=(selected/columns()-VISIBLE/columns()+1)*columns();
    last_click=-1;dirty=true;
    if(trash_view()&&selection_count()==1)status(primary_entry().original[0]?primary_entry().original:"Original location unavailable. This item remains in Trash.");
    else if(selection_count()>1){char n[24],line[80];native_number(selection_count(),n);wz_join(line,sizeof(line),n," items selected","");status(line);}
    else if(wiz_name_is_package(primary_entry().name))status("Double-click runs this app. Install adds it to Start; Pin keeps it in this location.");
    if(selection_limit_hit){selection_limit_hit=false;status("Selection workspace is full. Clear some selections or finish another operation.");}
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
    if(primary_entry().type==2) {
        if(primary_entry().external_drive)open_drive(path);
        else navigate(path);
        return;
    }
    if(app_name_supported(path)) {
        int64_t pid=native_call(213,(uint64_t)path,1);
        if(pid<=0){status("Could not launch this app. Its package may be invalid or unsupported.");return;}
        status("App opened independently. Console apps use their own terminal.");return;
    }
    load_preferences(false);
    if(const char* app=preferences.application(path)){
        if((int64_t)native_call(216,(uint64_t)app,(uint64_t)path)<=0)status("The default app could not open this file. Use Open with to choose another app.");
        else status("File opened in your default app.");return;
    }
    if(tool_extension(path,".md")||tool_extension(path,".csv")||tool_extension(path,".docx")||tool_extension(path,".xlsx")){if(tool_open(path)<=0)status("Could not open document.");return;}
    if(text_document(path)){open_with_notepad();return;}
    if(image_document(path)){open_with_viewer();return;}
    if(native_music_file(path)){open_with_music();return;}
    if(tool_extension(path,".mp4")){if(tool_open(path)<=0)status("Could not open Video Player.");return;}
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
    native_copy(dialog_target,sizeof(dialog_target),primary_entry().name);dialog=PREVIEW;dirty=true;
}
static constexpr const char* open_apps[]={"/bin/notepad.wiz","/bin/image_viewer.wiz","/bin/music_player.wiz","/bin/archive_manager.wiz","/bin/video_player.wiz","/bin/quill.wiz","/bin/ledger.wiz"};
static constexpr const char* open_names[]={"Notepad","Image Viewer","Music Player","Archive Manager","Video Player","Wyzar Quill","Wyzar Ledger"};
static constexpr int builtin_open_count=sizeof(open_apps)/sizeof(open_apps[0]);
static const char* open_application(int choice){return choice<builtin_open_count?open_apps[choice]:open_custom;}
static int open_choice_count(){return builtin_open_count+bool(open_custom[0]);}
static int recommended_open_choice(){return image_document(primary_entry().name)?1:native_music_file(primary_entry().name)?2:tool_extension(primary_entry().name,".zip")?3:tool_extension(primary_entry().name,".mp4")?4:
    (tool_extension(primary_entry().name,".md")||tool_extension(primary_entry().name,".docx"))?5:
    (tool_extension(primary_entry().name,".csv")||tool_extension(primary_entry().name,".xlsx"))?6:0;}
static bool launch_open_application(const char* app,bool remember=false){
    char path[256];if(!selected_path(path)||primary_entry().type!=1)return false;
    if((int64_t)native_call(216,(uint64_t)app,(uint64_t)path)<=0){
        native_copy(open_message,sizeof(open_message),"Could not open this app. Check that it is available.");status(open_message);return false;}
    bool saved=!remember||!open_extension[0]||save_association(open_extension,app);
    dialog=NONE;status(saved?"File opened.":"File opened, but the default app could not be saved.");return true;
}
static void open_with_notepad(){launch_open_application(open_apps[0],dialog==OPEN_WITH&&open_remember);}
static void activate_open_choice(){launch_open_application(open_application(open_choice),open_remember);}
static void browse_open_application(){
    if(!application_picker.show(false,open_custom[0]?open_custom:"/bin/")){native_copy(open_message,sizeof(open_message),"Could not open the app picker.");dirty=true;}
}
static void advance_application_picker(){
    if(!application_picker.window)return;
    NativeEvent event{};unsigned budget=0;
    while(budget++<32&&native_call(205,application_picker.window,(uint64_t)&event)){
        auto result=application_picker.event(event,(unsigned)frame);
        if(result==NativeFileDialog::CANCEL){application_picker.hide();dirty=true;break;}
        if(result==NativeFileDialog::ACCEPT){
            if(!app_name_supported(application_picker.result)){application_picker.tell("Choose a Wyzar app (.wiz) or an executable (.elf).");continue;}
            native_copy(open_custom,256,application_picker.result);open_choice=builtin_open_count;open_focus=0;open_message[0]=0;reveal_open_choice();application_picker.hide();dirty=true;break;
        }
    }
    if(application_picker.window){application_picker.tick((unsigned)frame);if(application_picker.dirty)application_picker.render();}
}
static void extract_selected(){
    char path[256];if(selection_count()!=1||!selected_path(path)||primary_entry().type!=1||!tool_extension(path,".zip"))return;
    if((int64_t)native_call(216,(uint64_t)"/share/system/extract.wiz",(uint64_t)path,0)<=0)
        status("Could not open the extraction dialog. Check /share/system/extract.wiz.");
}
static void choose_open_with() {
    if(selected<0||primary_entry().type!=1)return;
    load_preferences(false);open_custom[0]=open_extension[0]=open_message[0]=0;open_choice=recommended_open_choice();
    if(!ExplorerPreferences::extension(primary_entry().name,open_extension))open_extension[0]=0;
    if(const char* app=preferences.application(primary_entry().name)){int found=-1;for(int i=0;i<builtin_open_count;++i)if(tool_equal(app,open_apps[i]))found=i;
        if(found>=0)open_choice=found;else {native_copy(open_custom,256,app);open_choice=builtin_open_count;}}
    open_remember=false;open_hover=-1;open_focus=open_first=0;open_last_choice=-1;
    dialog=OPEN_WITH;context_open=toolbar_more=address_edit=search_edit=false;reveal_open_choice();dirty=true;
}
static void open_with_viewer(){launch_open_application(open_apps[1],dialog==OPEN_WITH&&open_remember);}
static void open_with_music(){launch_open_application(open_apps[2],dialog==OPEN_WITH&&open_remember);}
static void begin_dialog(Dialog kind) {
    if(search_view){status("Open the containing folder before changing this item.");return;}
    if(trash_view()&&kind==DELETE_ITEM)kind=DELETE_FOREVER;
    if(kind==RENAME&&selection_count()!=1){status("Select one item to rename.");return;}
    if(trash_view()&&(kind==RENAME||kind==NEW_FILE||kind==NEW_FOLDER))return;
    if(kind==RENAME&&!selected_path(dialog_target))return;
    if(kind==DELETE_ITEM||kind==DELETE_FOREVER){
        if(!selection_count())return;
        for(int i=0;i<chosen_count;++i){
            if(trash_view())native_copy(dialog_target,256,chosen_entries[i].name);
            else if(!join_path(current_dir,chosen_entries[i].name,dialog_target))return;break;}
    }
    if((kind==DELETE_ITEM||kind==DELETE_FOREVER)&&selection_count()>1){char n[24];native_number(selection_count(),n);wz_join(dialog_target,sizeof(dialog_target),n," selected items","");}
    if(kind==EMPTY_TRASH){if(!trash_view())return;native_copy(dialog_target,256,"All Trash contents on connected drives.");}
    edit_text[0]=0;
    if(kind==RENAME)native_copy(edit_text,sizeof(edit_text),primary_entry().name);
    if(kind==NEW_FOLDER)native_copy(edit_text,sizeof(edit_text),"New folder");
    if(kind==NEW_FILE)native_copy(edit_text,sizeof(edit_text),"New file.txt");
    dialog_input.first=0;dialog_input.cursor.reset((unsigned)frame);
    edit_replace=true;address_edit=false;dialog=kind;dirty=true;
}
static void begin_zip(){
    if(trash_view()||batch.active||zip_writer.active()||!selection_count())return;
    if(chosen_count>(int)ZipArchive::max_entries){status("ZIP creation supports at most 4,096 archive entries. Choose fewer items.");return;}
    if(chosen_count>32){begin_selection_job(SELECT_ZIP);return;}
    zip_paths.clear();if(!zip_paths.ensure(chosen_count)){status("Not enough selection workspace to prepare ZIP sources.");return;}
    explorer_search.cancel();zip_count=0;
    for(int i=0;i<chosen_count;++i){
        if(!join_path(current_dir,chosen_entries[i].name,zip_paths[zip_count])){status("A selected path is too long.");return;}++zip_count;}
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
        if(zip_writer.success){const char* leaf=zip_writer.target;for(const char* p=leaf;*p;++p)if(*p=='/')leaf=p+1;reveal_file(leaf);}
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
        static const char* chosen[ZipArchive::max_entries];for(unsigned i=0;i<zip_count;++i)chosen[i]=zip_paths[i];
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
    files_changed();dialog=NONE;load_directory();reveal_file(edit_text);status("Done.");
}
static void copy_selection(bool cut) {
    if(search_view&&cut){status("Open the containing folder before moving this item.");return;}
    if(trash_view())return;
    if(!selection_count())return;
    begin_selection_job(cut?SELECT_CUT:SELECT_COPY);return;
}
static void copy_as_path(){
    if(!selection_count())return;
    static char paths[65537];paths[0]=0;
    for(int i=0;i<chosen_count;++i){
        char path[256];if(!(trash_view()?join_path(chosen_entries[i].trash_box,"item",path):join_path(current_dir,chosen_entries[i].name,path))){status("A selected path is too long.");return;}
        if((paths[0]&&!wz_append(paths,sizeof(paths),"\n"))||!wz_append(paths,sizeof(paths),path)){status("Selected paths exceed the text clipboard limit. Use Copy to copy the files.");return;}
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
    files_changed();++batch.index;start_next_transfer();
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
    batch.active=false;batch.error=false;files_changed();release_file_read();
    if(transfer.active)finish_transfer("Transfer cancelled. The source file was kept.");
    else {dialog=NONE;load_directory();status(scanning?"Cancelled before any changes.":
        deleting?"Deletion stopped. Items already deleted cannot be restored.":"Transfer cancelled. Completed items were kept.");}
    batch.paths.clear();batch.records.clear();batch.omit.clear();progress.roots.clear();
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
        consume_file_root(transfer.source);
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
        consume_file_root(clipboard);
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
            if(!batch.deleting)consume_file_root(level.source);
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
        batch.active=false;release_file_read();
        transfer.success=progress.skipped==0;
        if(clipboard_cut&&!batch.deleting&&!batch.trashing&&!batch.restoring){int n=0;for(int i=0;i<clipboard_count;++i)if(clipboard_paths[i][0])native_copy(clipboard_paths[n++],256,clipboard_paths[i]);clipboard_count=n;}
        if(clipboard_count)native_copy(clipboard,256,clipboard_paths[0]);else clipboard[0]=0;
        batch.paths.clear();batch.records.clear();batch.omit.clear();progress.roots.clear();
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
    if(choice==3){cancel_transfer();return;}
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
    reset_progress();tree={};transfer={};transfer.input=transfer.output=(uint64_t)-1;
    if(!progress.roots.ensure(batch.count)||!batch.omit.ensure(batch.count)){batch.active=false;dialog=NONE;batch.paths.clear();batch.records.clear();batch.omit.clear();progress.roots.clear();release_file_read();status("Not enough workspace to plan this operation. No files changed.");return;}
    batch.mount_generation=native_call(221,0);
    batch.ready=true;batch.scanning=true;context_open=false;address_edit=false;dialog=TRANSFER;dirty=true;
    status("Calculating totals. Cancel to stop before any changes.");
    // File-only selections can be counted without a directory walk. Folder
    // scans yield after every entry and remain cancellable before any changes.
    if(batch.count>32)return;
    for(int i=0;i<batch.count;++i){file_info info{};
        if(sys_stat(batch.paths[i],&info)!=0||info.type==2)return;
    }
    while(batch.active&&batch.scanning&&!batch.error)scan_operation();
}
static void delete_selection(bool empty){
    if(batch.active||(!empty&&!selection_count()))return;
    if(!empty&&chosen_count>32){begin_selection_job(SELECT_DELETE);return;}
    reset_batch();batch.active=true;batch.deleting=true;
    if(!batch.paths.ensure(empty?32:chosen_count)){batch.active=false;status("Not enough workspace to prepare deletion. Nothing changed.");return;}
    batch.purging=trash_view();
    native_copy(batch.directory,256,current_dir);native_copy(batch.root_directory,256,current_dir);
    if(empty){
        static char roots[32][256];int count=0;
        if(!trash_roots(roots,count)){transfer_problem("Could not read every connected Trash location. Nothing was deleted.");return;}
        for(int i=0;i<count;++i)native_copy(batch.paths[batch.count++],256,roots[i]);
        prepare_operation();return;
    }
    for(int i=0;i<chosen_count;++i){
        if(trash_view())native_copy(batch.paths[batch.count],256,chosen_entries[i].trash_box);
        else if(!join_path(current_dir,chosen_entries[i].name,batch.paths[batch.count])){
            transfer_problem("A selected path is too long. Nothing was deleted.");return;
        }
        ++batch.count;
    }
    prepare_operation();
}
static void trash_selection(){
    if(batch.active||trash_view()||!selection_count())return;
    if(chosen_count>32){begin_selection_job(SELECT_TRASH);return;}
    reset_batch();batch.active=true;batch.trashing=true;
    if(!batch.paths.ensure(chosen_count)){batch.active=false;status("Not enough workspace to prepare Trash. Nothing changed.");return;}
    native_copy(batch.directory,256,current_dir);native_copy(batch.root_directory,256,current_dir);
    for(int i=0;i<chosen_count;++i){
        if(!join_path(current_dir,chosen_entries[i].name,batch.paths[batch.count])){transfer_problem("A selected path is too long. Nothing changed.");return;}
        ++batch.count;
    }
    prepare_operation();
}
static void restore_selection(){
    if(batch.active||!trash_view()||!selection_count())return;
    if(chosen_count>32){begin_selection_job(SELECT_RESTORE);return;}
    reset_batch();batch.active=true;batch.restoring=true;
    if(!batch.paths.ensure(chosen_count)||!batch.records.ensure(chosen_count)){batch.active=false;status("Not enough workspace to prepare Restore. Nothing changed.");return;}
    native_copy(batch.directory,256,current_dir);native_copy(batch.root_directory,256,current_dir);
    for(int i=0;i<chosen_count;++i){
        if(!join_path(chosen_entries[i].trash_box,"item",batch.paths[batch.count])){transfer_problem("Trash path is too long.");return;}
        native_copy(batch.records[batch.count],256,chosen_entries[i].trash_box);++batch.count;
    }
    prepare_operation();
}
static void paste_selection(){
    if(search_view){status("Clear search before pasting into this folder.");return;}
    if(trash_view()||dialog!=NONE||batch.active||selection_job.active||file_import.active)return;
    begin_file_import();
}
static void paste_local_selection(){
    if(search_view){status("Clear search before pasting into this folder.");return;}
    if(trash_view())return;
    if(transfer.active||batch.active)return;
    if(clipboard_count>32){begin_selection_job(SELECT_PASTE);return;}
    reset_batch();reset_progress();tree={};
    if(!clipboard_count){transfer_problem("Copy or cut items first.");return;}
    if(!batch.paths.ensure(clipboard_count)){status("Not enough workspace to prepare Paste. No files changed.");return;}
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
    if(selection_count()>1){begin_selection_job(SELECT_PROPERTIES);return;}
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
        else if(info.type==2&&(!trash_view()||chosen)){if(!properties_totals.add(path)){status("Not enough workspace for Properties.");return;}properties_recursive=true;}
        date_text(info.modified,number);wz_append(properties_base,sizeof(properties_base),"\nModified: ");wz_append(properties_base,sizeof(properties_base),number);
    }else {
        native_copy(path,256,current_dir);native_copy(properties_base,sizeof(properties_base),"Selected: ");native_number(chosen,number);
        wz_append(properties_base,sizeof(properties_base),number);wz_append(properties_base,sizeof(properties_base)," items");
        for(int i=0;i<chosen_count;++i){char item[256];
            bool valid=trash_view()?join_path(chosen_entries[i].trash_box,"item",item):join_path(current_dir,chosen_entries[i].name,item);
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
static void cancel_selection_job(){
    if(selection_job.token){exchange_call(FX_ABORT);selection_job.token=0;}
    if(selection_job.action==SELECT_PASTE)release_file_read();
    selection_job.active=false;selection_job.paths.clear();selection_job.records.clear();selection_job.totals.reset();
    if(dialog==SELECTION_PROGRESS)dialog=NONE;status("Selection preparation cancelled. No files changed.");
}
static void selection_job_error(const char* reason){cancel_selection_job();status(reason);}
static void finish_selection_job(){
    auto action=selection_job.action;selection_job.active=false;dialog=NONE;
    if(action==SELECT_DRAG){
        selection_job.paths.clear();status("Dragging files. Ctrl copies; Shift moves. Escape cancels.");
    }else if(action==SELECT_COPY||action==SELECT_CUT){
        clipboard_paths.swap(selection_job.paths);clipboard_count=selection_job.written;selection_job.paths.clear();
        if(clipboard_count)native_copy(clipboard,256,clipboard_paths[0]);clipboard_cut=action==SELECT_CUT;
        shared_file_count=clipboard_count;shared_file_busy=false;
        status(clipboard_cut?"Ready to move. Open a destination folder, then Paste.":"Ready to copy. Open a destination folder, then Paste.");
    }else if(action==SELECT_ZIP){
        zip_paths.swap(selection_job.paths);selection_job.paths.clear();zip_count=selection_job.written;
        native_copy(edit_text,sizeof(edit_text),"Archive.zip");dialog=ZIP_NAME;edit_replace=true;dialog_input={};
        status("Choose a new ZIP filename. Selected sources will be kept.");
    }else if(action==SELECT_PROPERTIES){
        properties_totals.reset();properties_totals.roots.swap(selection_job.totals.roots);properties_totals.root_count=selection_job.totals.root_count;
        selection_job.totals.root_count=0;properties_recursive=true;properties_scroll=properties_max_scroll=0;
        char number[32];native_number(chosen_count,number);native_copy(properties_base,sizeof(properties_base),"Selected: ");wz_append(properties_base,sizeof(properties_base),number);wz_append(properties_base,sizeof(properties_base)," items");
        fs_info volume{};if(!search_view&&!trash_view()&&(int64_t)native_call(137,(uint64_t)current_dir,(uint64_t)&volume)==0){
            wz_append(properties_base,sizeof(properties_base),"\nFilesystem: ");wz_append(properties_base,sizeof(properties_base),volume.fs_type);
            file_size(volume.free_bytes,number);wz_append(properties_base,sizeof(properties_base),"\nVolume free: ");wz_append(properties_base,sizeof(properties_base),number);
            file_size(volume.total_bytes,number);wz_append(properties_base,sizeof(properties_base)," / ");wz_append(properties_base,sizeof(properties_base),number);}
        properties_totals.begin();dialog=PROPERTIES;update_properties_text();advance_properties();
    }else {
        reset_batch();batch.paths.swap(selection_job.paths);batch.records.swap(selection_job.records);batch.count=selection_job.written;
        batch.active=true;batch.deleting=action==SELECT_DELETE;batch.purging=batch.deleting&&trash_view();
        batch.trashing=action==SELECT_TRASH;batch.restoring=action==SELECT_RESTORE;
        native_copy(batch.directory,256,current_dir);native_copy(batch.root_directory,256,current_dir);prepare_operation();
    }
    dirty=true;
}
static void upload_selection_offer(){
    if(!selection_job.token){
        file_request.count=selection_job.written;file_request.move=selection_job.action==SELECT_CUT;
        if(exchange_call(FX_BEGIN)!=0){selection_job_error("Cannot reserve the shared file clipboard. Previous clipboard kept.");return;}
        selection_job.token=file_request.token;selection_job.uploaded=0;
    }
    unsigned left=selection_job.written-selection_job.uploaded,n=left<FILE_EXCHANGE_CHUNK?left:FILE_EXCHANGE_CHUNK;
    file_request.token=selection_job.token;file_request.index=selection_job.uploaded;file_request.count=n;
    for(unsigned i=0;i<n;++i)native_copy(file_request.paths[i],256,selection_job.paths[selection_job.uploaded+i]);
    if(exchange_call(FX_WRITE)!=0){selection_job_error("Shared file selection upload failed. Previous clipboard kept.");return;}
    selection_job.uploaded+=n;
    if(selection_job.uploaded==selection_job.written){
        file_request.token=selection_job.token;
        if(exchange_call(selection_job.action==SELECT_DRAG?FX_DRAG:FX_PUBLISH)!=0){selection_job_error("File selection could not be published. No files changed.");return;}
        selection_job.token=0;finish_selection_job();
    }
}
static void advance_selection_job(){
    if(!selection_job.active)return;
    if(native_call(221,0)!=selection_job.generation){selection_job_error("Storage changed. Selection preparation stopped; no files changed.");return;}
    if(selection_job.token){upload_selection_offer();return;}
    for(unsigned budget=0;budget<32&&selection_job.index<selection_job.count;++budget){
        unsigned at=selection_job.index++;char path[256];
        if(selection_job.action==SELECT_PASTE){
            if(!clipboard_paths[at][0])continue;native_copy(path,256,clipboard_paths[at]);file_info info{};
            if(sys_stat(path,&info)==0&&info.type==2&&inside_folder(current_dir,path)){
                selection_job_error("Cannot copy or move a folder into itself or a subfolder.");return;}
        }else {const auto& item=chosen_entries[at];
            bool ok=selection_job.action==SELECT_DELETE&&trash_view()?native_copy(path,256,item.trash_box):
                selection_job.action==SELECT_RESTORE?join_path(item.trash_box,"item",path):
                selection_job.action==SELECT_PROPERTIES&&trash_view()?join_path(item.trash_box,"item",path):join_path(current_dir,item.name,path);
            if(!ok){selection_job_error("A selected path is too long. Nothing changed.");return;}
        }
        if(selection_job.action==SELECT_PROPERTIES){if(!selection_job.totals.add(path)){selection_job_error("Not enough workspace for all selected Properties roots. No files changed.");return;}}
        else {
            if(!selection_job.paths.ensure(selection_job.written+1)){selection_job_error("Selection workspace is full. No files changed; previous clipboard kept.");return;}
            native_copy(selection_job.paths[selection_job.written],256,path);
            if(selection_job.action==SELECT_RESTORE){if(!selection_job.records.ensure(selection_job.written+1)){selection_job_error("Not enough workspace to prepare Restore. No files changed.");return;}
                native_copy(selection_job.records[selection_job.written],256,chosen_entries[at].trash_box);}
            ++selection_job.written;
        }
    }
    if(selection_job.index==selection_job.count){
        if(selection_job.action==SELECT_COPY||selection_job.action==SELECT_CUT||selection_job.action==SELECT_DRAG)upload_selection_offer();
        else finish_selection_job();
    }else if(frame%4==0)dirty=true;
}
static void begin_selection_job(SelectionAction action){
    if(selection_job.active||bulk_selection.active||batch.active||zip_writer.active())return;
    sync_selection();if(listing.active)cancel_listing();selection_job.paths.clear();selection_job.records.clear();selection_job.totals.reset();
    reset_batch();reset_progress();properties_totals.reset();zip_paths.clear();zip_count=0;
    selection_job.action=action;selection_job.index=selection_job.written=selection_job.uploaded=0;selection_job.token=0;selection_job.count=action==SELECT_PASTE?clipboard_count:chosen_count;
    selection_job.generation=native_call(221,0);selection_job.active=true;dialog=SELECTION_PROGRESS;
    context_open=toolbar_more=address_edit=search_edit=false;advance_selection_job();dirty=true;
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
    {0,62,74,30,"Eject"},{0,62,90,30,"Restore"},{0,62,112,30,"Empty Trash"},{0,62,32,30,"Compress to ZIP"},{0,62,32,30,"Extract all..."},{0,62,32,30,"Properties"},{0,62,32,30,"Sort by date"},{0,62,32,30,"Pin folder"},{0,62,32,30,"Select all"}
};
constexpr int BUTTON_COUNT=sizeof(buttons)/sizeof(buttons[0]);
static bool toolbar_inline[BUTTON_COUNT];
static bool button_available(int id){
    if(id<4)return true;
    if(trash_view())return id==10||id==15||id==16||id==22;
    if(id==14)return current_external||wiz_str_equal(current_dir,"/mnt");
    if(id==11||id==12)return selected>=0&&primary_entry().type==1&&wiz_name_is_package(primary_entry().name);
    if(id==18)return selected>=0&&primary_entry().type==1&&tool_extension(primary_entry().name,".zip");
    if(search_view&&(id==4||id==5||id==6||id==8||id==9||id==10||id==13))return false;
    return id!=15&&id!=16;
}
static bool button_visible(int id){return id>=0&&id<BUTTON_COUNT&&button_available(id)&&(id<4||toolbar_inline[id]);}
static int overflow_count(){int n=0;for(int id=4;id<BUTTON_COUNT;++id)if(button_available(id)&&!toolbar_inline[id])++n;return n;}
static int overflow_id(int index){for(int id=4;id<BUTTON_COUNT;++id)if(button_available(id)&&!toolbar_inline[id]){if(!index--)return id;}return -1;}
static int more_x(){return WIDTH-48;}
static int more_menu_x(){return WIDTH-236;}
static int more_row_height(){return 30;}
static int more_visible_rows(){int rows=(HEIGHT-148)/30;if(rows<1)rows=1;return overflow_count()<rows?overflow_count():rows;}
static void reveal_more_item(){int rows=more_visible_rows();if(more_item<more_start)more_start=more_item;if(more_item>=more_start+rows)more_start=more_item-rows+1;}
static int more_menu_y(){int y=HEIGHT-36-(more_visible_rows()*more_row_height()+12);return y<100?y:100;}

static bool icon_only(int id){return (id>=5&&id<=10)||id==13||id==17||id==18||id==19||id==20;}
static int drive_sidebar_top(){return 101+5*place_step+place_height()+6-sidebar_scroll;}
static int favourites_top(){return drive_sidebar_top()+(devices_expanded?drive_count*DRIVE_ROW:0)+8;}
static int sidebar_max_scroll(){int end=favourites_top()+sidebar_scroll+28+(favourite_count?(int)favourite_count*30:24);int excess=end-(HEIGHT-78);return excess>0?excess:0;}
static bool sidebar_visible(int y,int height){return y>=101&&y+height<=HEIGHT-76;}
static int visible_drives(){
    if(!devices_expanded)return 0;
    if(favourite_count)return drive_count;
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
    toolbar_more=view_menu=false;more_item=more_start=0;favourite_context=-1;
    buttons[10].label=trash_view()?"Delete forever":"Delete";
    for(bool& value:toolbar_inline)value=false;
    int limit=WIDTH-148;
    if(button_available(14)){toolbar_inline[14]=true;buttons[14].x=WIDTH-234;buttons[14].y=y;limit=buttons[14].x-6;}
    const int normal[]={4,8,7,9,6,10,17,18};const int trashed[]={15,10};
    const int* primary=trash_view()?trashed:normal;unsigned count=trash_view()?2:8;
    for(unsigned i=0;i<count;++i){int id=primary[i];
        if((id!=18&&!button_available(id))||x+buttons[id].w>limit)continue;
        toolbar_inline[id]=true;buttons[id].x=x;buttons[id].y=y;x+=buttons[id].w+6;}
    LIST_TOP=138;VISIBLE=(HEIGHT-36-(paged_listing()?32:0)-LIST_TOP)/item_height();if(VISIBLE<1)VISIBLE=1;VISIBLE*=columns();
    layout_sidebar();if(sidebar_scroll>sidebar_max_scroll())sidebar_scroll=sidebar_max_scroll();
    int maximum=max_scroll();
    clamp_scroll();hovered_button=-1;dirty=true;
}
static void set_view(bool value,unsigned size){
    if(size>3)size=3;view_menu=false;
    if(icon_view==value&&icon_size==size){dirty=true;return;}end_drag();icon_view=value;icon_size=size;layout(WIDTH,HEIGHT);
    if(selected>=0){if(selected<scroll_row)scroll_row=selected/columns()*columns();
        if(selected>=scroll_row+VISIBLE)scroll_row=(selected/columns()-VISIBLE/columns()+1)*columns();}
    clamp_scroll();last_click=-1;save_view_preferences();dirty=true;
}
static void set_icon_view(bool value){set_view(value,icon_size);}
static void open_view_menu(){
    end_drag();view_menu=true;view_choice=icon_view?3-(int)icon_size:4;
    context_open=toolbar_more=address_edit=search_edit=false;favourite_context=-1;hovered_button=-1;dirty=true;
}
static void choose_view(int choice){set_view(choice!=4,choice==4?icon_size:3-choice);}
static int view_menu_x(){return WIDTH-282;}
static bool hit(int x,int y,int rx,int ry,int w,int h){return x>=rx&&x<rx+w&&y>=ry&&y<ry+h;}
static bool button_enabled(int id) {
    if(id==22)return !listing.active||entry_count>0;
    if(id==17)return !trash_view()&&selection_count()>0;
    if(id==18)return !trash_view()&&selection_count()==1&&primary_entry().type==1&&tool_extension(primary_entry().name,".zip");
    if(search_view&&(id==4||id==5||id==6||id==8||id==9||id==10||id==11||id==12||id==13||id==15||id==16))return false;
    if(trash_view()){
        if(id==15||id==10)return selection_count()>0;
        if(id==16)return true;
        if(id==2||id==4||id==5||id==6||id==7||id==8||id==9||id==11||id==12||id==13||id==14)return false;
    }
    if(id==14)return current_external||(wiz_str_equal(current_dir,"/mnt")&&selected>=0&&primary_entry().external_drive);
    if(id==0)return history_at>0;if(id==1)return history_at+1<history_count;
    if(id==2)return !wiz_str_equal(current_dir,"/");if(id==9)return shared_file_count>0&&!shared_file_busy;
    if(id==6)return selection_count()==1;
    if(id==7||id==8||id==10)return selection_count()>0;
    if(id==11||id==12)return selected>=0&&primary_entry().type==1&&wiz_name_is_package(primary_entry().name);
    return true;
}
static void button_symbol(int id,int x,int y,uint32_t color) {
    static constexpr NativeIcon icons[]={
        NativeIcon::Back,NativeIcon::Forward,NativeIcon::Up,NativeIcon::Refresh,
        NativeIcon::NewFolder,NativeIcon::NewFile,NativeIcon::Rename,NativeIcon::Copy,
        NativeIcon::Cut,NativeIcon::Paste,NativeIcon::Delete,NativeIcon::Install,
        NativeIcon::Pin,NativeIcon::ShowHidden,NativeIcon::Eject,NativeIcon::Back,NativeIcon::Delete,NativeIcon::Archive,NativeIcon::Install,NativeIcon::Properties,NativeIcon::SortDate,NativeIcon::Favourite,NativeIcon::ActualSize
    };
    native_draw_icon(surface,icons[id],x,y,20,color);
}
static void draw_view_icon(int choice,int x,int y,uint32_t color){
    if(choice==4){
        for(int row=0;row<3;++row){
            surface.rounded(x+1,y+2+row*6,4,4,1,color);
            surface.rect(x+8,y+3+row*6,6,2,color);
            surface.rect(x+16,y+3+row*6,3,2,color);
        }
        return;
    }
    // Denser grids distinguish smaller file icons at a glance.
    const int counts[]={2,2,3,4},sizes[]={8,6,4,3};
    int count=counts[choice],size=sizes[choice],gap=2;
    int offset=(20-(count*size+(count-1)*gap))/2;
    for(int row=0;row<count;++row)for(int col=0;col<count;++col)
        surface.rounded(x+offset+col*(size+gap),y+offset+row*(size+gap),size,size,1,color);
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
    if(search_edit){search_input.draw(surface,x+10,19,x+width-28,search_query,search_replace,12,INK,fill);}
    else surface.text(x+10,19,search_query[0]?search_query:"Search this folder",search_query[0]?INK:MUTED,x+width-28,12);
    if(search_view||search_query[0])surface.centered_text(x+width-26,ADDRESS_Y,24,ADDRESS_H,"x",INK,14);
}
static void draw_dialog_field(uint64_t present=0){
    int left=(WIDTH-480)/2,top=(HEIGHT-202)/2;
    dialog_input.draw(surface,left+DIALOG_TEXT_INSET,top+65,left+450,edit_text,edit_replace,14,BLUE,0xff111925,present);
}
static void draw_status(){
    surface.rect(0,HEIGHT-36,WIDTH,36,PANEL);
    surface.text(14,HEIGHT-25,drop_hover?drop_message:hovered_button>=0&&hovered_button<4?buttons[hovered_button].label:status_line,
                 MUTED,WIDTH-12,12);
    if(paged_listing()){
        int y=HEIGHT-66;surface.rect(SIDE,y-2,WIDTH-SIDE,32,BG);
        char text[80],number[24];native_number(entry_count,text);wz_append(text,sizeof(text)," shown / ");native_number(listing.total,number);wz_append(text,sizeof(text),number);
        surface.text(SIDE+14,y+9,listing.active?"Loading page...":text,MUTED,WIDTH-218,12);
        native_dialog_button(surface,{WIDTH-208,y,90,28},"Previous",!listing.active&&listing.has_previous);
        native_dialog_button(surface,{WIDTH-108,y,90,28},listing.active?"Stop":"Next",listing.active||listing.has_next);
    }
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
static bool file_drop_destination(int x,int y,char* out,int& row){
    row=-1;if(trash_view()||search_view||x<8||x>=WIDTH-12)return false;
    if(x<SIDE){
        const char* places[]={"/home","/home/Applications","/share/samples","/apps","/"};
        for(int i=0;i<5;++i){int top=101+i*place_step-sidebar_scroll;
            if(sidebar_visible(top,place_height())&&hit(x,y,8,top,148,place_height())){row=-100-i;native_copy(out,256,places[i]);file_info info{};return sys_stat(out,&info)==0&&info.type==2;}}
        int top=drive_sidebar_top();for(int i=0;i<visible_drives();++i){int dy=top+i*DRIVE_ROW;
            if(sidebar_visible(dy,DRIVE_ROW)&&hit(x,y,DRIVE_LEFT,dy,SIDE-DRIVE_LEFT-8,DRIVE_ROW)){row=-200-i;native_copy(out,256,drives[i].path);file_info info{};return sys_stat(out,&info)==0&&info.type==2;}}
        for(unsigned i=0;i<favourite_count;++i){int fy=favourites_top()+28+(int)i*30;
            if(sidebar_visible(fy,30)&&hit(x,y,8,fy,148,30)){row=-300-(int)i;native_copy(out,256,favourites[i]);file_info info{};return sys_stat(out,&info)==0&&info.type==2;}}
        return false;
    }
    if(y<LIST_TOP||y>=LIST_TOP+list_height())return false;
    int at=entry_at(x,y);
    if(at>=0&&entries[at].type==2){row=at;return join_path(current_dir,entries[at].name,out);}
    return native_copy(out,256,current_dir);
}
static bool advance_drop_hover(const FileExchangeInfo& info){
    bool scrolled=false;
    if(frame%5==0){
        if(info.x<SIDE&&info.y>=101&&info.y<HEIGHT-76){int old=sidebar_scroll;
            if(info.y<117)sidebar_scroll-=24;else if(info.y>HEIGHT-94)sidebar_scroll+=24;
            if(sidebar_scroll<0)sidebar_scroll=0;if(sidebar_scroll>sidebar_max_scroll())sidebar_scroll=sidebar_max_scroll();scrolled=old!=sidebar_scroll;
        }else if(info.x>=SIDE&&info.y>=LIST_TOP&&info.y<LIST_TOP+list_height()){int old=scroll_row,maximum=max_scroll();
            if(info.y<LIST_TOP+18&&scroll_row>0)scroll_row-=columns();else if(info.y>LIST_TOP+list_height()-18&&scroll_row<maximum)scroll_row+=columns();
            scrolled=old!=scroll_row;
        }
        if(scrolled)dirty=true;
    }
    return scrolled;
}
static bool file_drop_moves(const char* source,const char* destination,unsigned mods){
    if(mods&WIN_MOD_CTRL)return false;if(mods&WIN_MOD_SHIFT)return true;
    char a[256],b[256];return (int64_t)native_call(221,2,(uint64_t)source,(uint64_t)a,256)==0&&
        (int64_t)native_call(221,2,(uint64_t)destination,(uint64_t)b,256)==0&&tool_equal(a,b);
}
static void cancel_file_import(){
    file_import.active=false;file_import.paths.clear();release_file_read();if(dialog==SELECTION_PROGRESS)dialog=NONE;status("Paste cancelled. No files changed.");
}
static void advance_file_import(){
    if(!file_import.active)return;
    if(native_call(221,0)!=file_import.generation){cancel_file_import();status("Storage changed. Paste stopped before making changes.");return;}
    unsigned left=file_import.count-file_import.index,n=left<FILE_EXCHANGE_CHUNK?left:FILE_EXCHANGE_CHUNK;
    if(!file_import.paths.ensure(file_import.index+n)){cancel_file_import();status("Not enough workspace to import all files. No files changed.");return;}
    file_request.token=file_import.token;file_request.index=file_import.index;file_request.count=n;
    if(exchange_call(FX_READ)!=0){cancel_file_import();status("The shared file selection could not be read. No files changed.");return;}
    for(unsigned i=0;i<n;++i)native_copy(file_import.paths[file_import.index+i],256,file_request.paths[i]);
    file_import.index+=n;
    if(file_import.index==file_import.count){
        clipboard_paths.swap(file_import.paths);file_import.paths.clear();clipboard_count=file_import.count;clipboard_cut=file_import.move;
        file_import.active=false;dialog=NONE;paste_local_selection();
        if(!batch.active&&!selection_job.active)release_file_read();
    }else if(frame%4==0)dirty=true;
}
static void begin_file_import(bool drop){
    if(file_import.active||selection_job.active||batch.active)return;
    if(exchange_call(drop?FX_TAKE_DROP:FX_ACQUIRE)!=0){status("No files available to paste, or a cut selection is already being moved.");return;}
    auto info=file_request.info;file_read_token=file_request.token;char destination[256];int row=-1;
    bool move=info.move;
    if(drop){
        if(!file_drop_destination(info.x,info.y,destination,row)){release_file_read();status("Drop onto a folder or the file list. No files changed.");return;}
        move=file_drop_moves(info.first,destination,info.mods);
        if(!tool_equal(destination,current_dir)&&!navigate(destination)){release_file_read();return;}
    }
    file_import.paths.clear();file_import.active=true;file_import.drop=drop;file_import.token=file_read_token;
    file_import.count=info.count;file_import.index=0;file_import.move=move;file_import.generation=native_call(221,0);
    dialog=SELECTION_PROGRESS;context_open=toolbar_more=address_edit=search_edit=false;advance_file_import();dirty=true;
}
static void cancel_file_drag(){
    exchange_call(FX_CANCEL_DRAG);if(selection_job.active&&selection_job.action==SELECT_DRAG)cancel_selection_job();end_drag();status("File drag cancelled. No files changed.");
}
static void poll_file_exchange(){
    bool idle=dialog==NONE&&!batch.active&&!selection_job.active&&!file_import.active&&!zip_writer.active()&&!bulk_selection.active;
    file_request.enabled=idle&&!trash_view()&&!search_view;exchange_call(FX_TARGET);
    if(exchange_call(FX_INFO)!=0)return;auto info=file_request.info;shared_files=info;
    if(shared_file_count!=info.remaining||shared_file_busy!=(bool)info.busy){shared_file_count=info.remaining;shared_file_busy=info.busy;dirty=true;}
    if(drag.file&&!selection_job.active&&!info.drag_id)end_drag();
    bool in_window=idle&&info.drag_id&&info.target==(int)window_id;
    bool scrolling=in_window&&advance_drop_hover(info);bool hover=in_window;char path[256];int row=-1;
    hover=hover&&file_drop_destination(info.x,info.y,path,row);
    if(hover){file_info source{};if(sys_stat(info.first,&source)!=0||(source.type==2&&inside_folder(path,info.first)))hover=false;}
    bool move=hover&&file_drop_moves(info.first,path,info.mods);
    if(hover!=drop_hover||(hover&&(row!=drop_row||move!=drop_move))){dirty=true;drop_hover=hover;drop_row=row;drop_move=move;}
    if(in_window){file_request.token=info.drag_id;file_request.enabled=hover;file_request.move=move;exchange_call(FX_FEEDBACK);}
    if(hover){
        native_number(info.drag_count,drop_message);wz_append(drop_message,sizeof(drop_message),info.drag_count==1?" item: ":" items: ");wz_append(drop_message,sizeof(drop_message),move?"release to move into ":"release to copy into ");wz_append(drop_message,sizeof(drop_message),path);native_copy(drop_path,256,path);
        if(hover_offer!=info.drag_id||!tool_equal(hover_folder,path)||scrolling){hover_offer=info.drag_id;native_copy(hover_folder,256,path);hover_since=transfer_clock();hover_opened=false;}
        if(!hover_opened&&!scrolling&&row!=-1&&!tool_equal(path,current_dir)&&transfer_clock()-hover_since>=800){
            hover_opened=true;bool own_drag=drag.file;
            if(navigate(path)){if(own_drag){drag.armed=drag.active=drag.file=true;drag.deferred=-1;}
                status("Folder opened. Release to drop here, or keep dragging.");drop_hover=false;dirty=true;}
        }
    }else {hover_offer=0;hover_folder[0]=0;hover_opened=false;}
    if(info.drop){if(idle)begin_file_import(true);else exchange_call(FX_REJECT_DROP);return;}
    if(info.changes!=file_seen_changes&&idle&&!drag.armed&&!address_edit&&!search_edit&&!context_open&&!toolbar_more&&!view_menu&&!listing.active){
        file_seen_changes=info.changes;char previous[192];native_copy(previous,sizeof(previous),status_line);
        if(search_view)begin_search();else load_directory();status(previous);
    }
}
struct OpenWithLayout {
    NativeDialogLayout panel;int row_height,rows;
    NativeDialogRect row(int index)const{return {panel.content_x(),panel.content_y()+22+(index-open_first)*row_height,panel.content_width(),row_height-4};}
    NativeDialogRect remember()const{return {panel.content_x(),panel.content_y()+28+rows*row_height,panel.content_width()-82,24};}
    NativeDialogRect reset()const{auto r=remember();return {panel.x+panel.w-96,r.y,76,24};}
};
static OpenWithLayout open_with_layout(){
    auto panel=NativeDialogLayout::fit(WIDTH,HEIGHT,open_choice_count()*2+3);int rh=panel.visible>=11?44:32;
    int rows=(panel.visible*22-66)/rh;if(rows<1)rows=1;if(rows>open_choice_count())rows=open_choice_count();
    if(open_first>open_choice_count()-rows)open_first=open_choice_count()-rows;if(open_first<0)open_first=0;
    return {panel,rh,rows};
}
static void reveal_open_choice(){auto layout=open_with_layout();if(open_choice<open_first)open_first=open_choice;
    if(open_choice>=open_first+layout.rows)open_first=open_choice-layout.rows+1;dirty=true;}
static void reset_open_default(){
    if(!open_extension[0])return;
    if(save_association(open_extension,nullptr)){open_remember=false;open_choice=recommended_open_choice();native_copy(open_message,sizeof(open_message),"System default restored.");}
    else native_copy(open_message,sizeof(open_message),"Could not save the default app setting.");
    reveal_open_choice();
}
static void draw_open_with(){
    auto layout=open_with_layout();auto panel=layout.panel;panel.draw(surface,"Open with");
    const char* leaf=primary_entry().name;for(const char* p=leaf;*p;++p)if(*p=='/')leaf=p+1;
    surface.text(panel.content_x(),panel.content_y(),leaf,MUTED,panel.x+panel.w-20,12);
    for(int at=open_first;at<open_first+layout.rows;++at){auto r=layout.row(at);bool selected_app=at==open_choice,hover=at==open_hover;
        surface.rounded(r.x,r.y,r.w,r.h,5,selected_app?0xff80669e:hover?0xff554260:NativeDialogStyle::edge);
        surface.rounded(r.x+1,r.y+1,r.w-2,r.h-2,4,selected_app?0xff49385b:hover?0xff3a3048:0xff332c40);
        int icon_y=r.y+(r.h-24)/2;
        if(at==0)surface.document(r.x+10,icon_y,0xffc9b5ff);else if(at==1)surface.image_file(r.x+10,icon_y);
        else if(at==2)native_draw_icon(surface,NativeIcon::Music,r.x+10,icon_y,24,BLUE);
        else if(at==3)native_draw_icon(surface,NativeIcon::Archive,r.x+10,icon_y,24,BLUE);
        else if(at==5||at==6)surface.file_icon(at==5?"file.docx":"file.xlsx",r.x+10,icon_y,24);
        else surface.wizard(r.x+10,icon_y,24);
        const char* name=at<builtin_open_count?open_names[at]:open_custom;if(at==builtin_open_count)for(const char* p=name;*p;++p)if(*p=='/')name=p+1;
        const char* descriptions[]={"Text documents","PNG and JPEG images","MP3 audio","ZIP archives","H.264/AAC MP4 video","Word and Markdown","Excel and CSV","Your chosen application"};
        surface.text(r.x+46,r.y+(layout.row_height>=40?5:(r.h-14)/2),name,INK,r.x+r.w-28,14);
        if(layout.row_height>=40)surface.text(r.x+46,r.y+23,descriptions[at],MUTED,r.x+r.w-28,10);
        if(selected_app)native_draw_icon(surface,NativeIcon::Forward,r.x+r.w-23,r.y+(r.h-14)/2,14,BLUE);
    }
    if(layout.rows<open_choice_count()){int y=layout.row(open_first).y,track=layout.rows*layout.row_height;
        surface.rect(panel.x+panel.w-12,y,2,track,LINE);surface.rect(panel.x+panel.w-12,y+track*open_first/open_choice_count(),2,track*layout.rows/open_choice_count(),BLUE);}
    auto remember=layout.remember();uint32_t ink=open_extension[0]?INK:MUTED;
    surface.rounded(remember.x,remember.y+2,18,18,3,open_focus==1?BLUE:LINE);surface.rounded(remember.x+1,remember.y+3,16,16,2,NativeDialogStyle::track);
    if(open_remember)native_draw_icon(surface,NativeIcon::Check,remember.x+2,remember.y+4,14,BLUE);
    char label[96];native_copy(label,sizeof(label),open_extension[0]?"Always use for ":"No extension to remember");if(open_extension[0])wz_append(label,sizeof(label),open_extension);
    surface.text(remember.x+26,remember.y+5,label,ink,remember.x+remember.w-2,12);
    if(open_extension[0]&&preferences.find(open_extension)>=0)native_dialog_button(surface,layout.reset(),"Reset (R)");
    surface.text(panel.content_x(),remember.y+28,open_message,MUTED,panel.x+panel.w-20,10);
    native_dialog_button(surface,{panel.content_x(),panel.button().y,136,30},"Choose app...");
    native_dialog_button(surface,panel.button(90,100),"Open");native_dialog_button(surface,panel.button(),"Cancel");
    if(open_focus>=2){auto focus=open_focus==2?NativeDialogRect{panel.content_x(),panel.button().y,136,30}:open_focus==3?panel.button(90,100):panel.button();
        surface.rect(focus.x+6,focus.y+focus.h-3,focus.w-12,1,BLUE);}
}
static void handle_open_with(const NativeEvent& event){
    auto layout=open_with_layout();auto panel=layout.panel;
    if(event.type==3){int hover=-1;for(int i=open_first;i<open_first+layout.rows;++i)if(layout.row(i).contains(event.x,event.y))hover=i;
        if(hover!=open_hover){open_hover=hover;dirty=true;}return;}
    if(event.type==4){
        auto first=layout.row(open_first);
        int list_height=(layout.rows-1)*layout.row_height+first.h;
        if(!hit(event.x,event.y,first.x,first.y,first.w,list_height))return;
        int maximum=open_choice_count()-layout.rows;
        int64_t requested=(int64_t)open_first-event.delta;
        int next=requested<0?0:requested>maximum?maximum:(int)requested;
        if(next!=open_first){
            open_first=next;
            int offset=event.y-first.y;
            open_hover=offset%layout.row_height<first.h?next+offset/layout.row_height:-1;
            open_last_choice=-1;
            dirty=true;
        }
        return;
    }
    if(event.type==5){auto key=event.key;
        if(key==27){dialog=NONE;dirty=true;return;}
        if(key==9){open_focus=(open_focus+((event.mods&WIN_MOD_SHIFT)?4:1))%5;dirty=true;return;}
        if(key==0x1041||key==0x1042){open_choice=(open_choice+open_choice_count()+(key==0x1042?1:-1))%open_choice_count();open_focus=0;reveal_open_choice();return;}
        if(key==' '&&open_focus==1&&open_extension[0]){open_remember=!open_remember;dirty=true;return;}
        if((key=='r'||key=='R')&&open_extension[0]){reset_open_default();return;}
        int shortcut=key=='n'||key=='N'?0:key=='i'||key=='I'?1:key=='m'||key=='M'?2:key=='a'||key=='A'?3:-1;
        if(shortcut>=0){open_choice=shortcut;activate_open_choice();return;}
        if(key=='\n'||key=='\r'){if(open_focus==1){if(open_extension[0])open_remember=!open_remember;dirty=true;}
            else if(open_focus==2)browse_open_application();else if(open_focus==4){dialog=NONE;dirty=true;}else activate_open_choice();}return;
    }
    if(event.type==1&&event.key==1){
        for(int i=open_first;i<open_first+layout.rows;++i)if(layout.row(i).contains(event.x,event.y)){
            bool twice=open_last_choice==i&&frame-open_last_frame<=30;open_choice=i;open_focus=0;open_last_choice=i;open_last_frame=frame;dirty=true;if(twice)activate_open_choice();return;}
        if(layout.remember().contains(event.x,event.y)){open_focus=1;if(open_extension[0])open_remember=!open_remember;dirty=true;return;}
        if(open_extension[0]&&preferences.find(open_extension)>=0&&layout.reset().contains(event.x,event.y)){reset_open_default();return;}
        if(NativeDialogRect{panel.content_x(),panel.button().y,136,30}.contains(event.x,event.y)){open_focus=2;browse_open_application();}
        else if(panel.button(90,100).contains(event.x,event.y))activate_open_choice();else if(panel.button().contains(event.x,event.y)){dialog=NONE;dirty=true;}
    }
}
static NativeDialogLayout selection_progress_layout(){return NativeDialogLayout::fit(WIDTH,HEIGHT,3,16);}
static void sort_header(const char* text,int x,int right,int y,SortColumn column){
    bool active=sort_column==column;surface.text(x,y+7,text,active?BLUE:MUTED,right-(active?16:0),12);
    if(active){int end=x+ui_text_width(ui_font_for_pixels(12),text)+6;if(end+10>right)end=right-10;
        native_draw_icon(surface,sort_descending?NativeIcon::SortDescending:NativeIcon::SortAscending,end,y+10,10,BLUE);}
}
static void update_drag(){
    if(!drag.armed||drag.file)return;
    int dx=drag.px-drag.x,dy=drag.py-LIST_TOP+scroll_row/columns()*item_height()-drag.y;
    if(!drag.active&&dx*dx+dy*dy<16)return;
    if(drag.candidate){drag.file=true;drag.active=true;drag.deferred=-1;last_click=-1;begin_selection_job(SELECT_DRAG);return;}
    if(!drag.active){drag.active=true;last_click=-1;if(!(drag.mods&3))clear_chosen();}
    int current=drag.py-LIST_TOP+scroll_row/columns()*item_height(),top=current<drag.y?current:drag.y,bottom=current>drag.y?current:drag.y;
    int left=drag.px<drag.x?drag.px:drag.x,right=drag.px>drag.x?drag.px:drag.x;
    for(int i=0;i<entry_count;++i){auto r=entry_rect(i);int content_y=i/columns()*item_height();bool inside=right>r.x&&left<r.x+r.w&&bottom>=content_y&&top<content_y+r.h;
        selection[i]=(drag.mods&WIN_MOD_CTRL)?drag.base[i]!=inside:(drag.mods&WIN_MOD_SHIFT)?drag.base[i]||inside:inside;}
    sync_selection();selected=-1;for(int i=0;i<entry_count;++i)if(selection[i]){selected=i;break;}dirty=true;
}
static void advance_drag(){
    if(!drag.active||drag.file||frame%3)return;int old=scroll_row;
    if(drag.py<LIST_TOP+18&&scroll_row>0)scroll_row-=columns();
    if(drag.py>LIST_TOP+list_height()-18&&scroll_row<max_scroll())scroll_row+=columns();
    if(old!=scroll_row)update_drag();
}
static void draw_drag(){
    if(!drag.active||drag.file)return;int x=drag.x<drag.px?drag.x:drag.px,r=drag.x>drag.px?drag.x:drag.px;
    int origin=LIST_TOP+drag.y-scroll_row/columns()*item_height(),y=origin<drag.py?origin:drag.py,b=origin>drag.py?origin:drag.py;
    if(x<SIDE+1)x=SIDE+1;if(r>WIDTH-12)r=WIDTH-12;if(y<LIST_TOP)y=LIST_TOP;if(b>LIST_TOP+list_height())b=LIST_TOP+list_height();
    if(r<=x||b<=y)return;
    // Blend the marquee over rows without hiding names or selection state.
    for(int py=y;py<b;++py)for(int px=x;px<r;++px){uint32_t& pixel=surface.pixels[py*WIDTH+px];
        pixel=0xff000000|((((pixel&0x00fefefe)>>1)+((0xff7b64a0&0x00fefefe)>>1))&0x00ffffff);}
    surface.rect(x,y,r-x,1,BLUE);surface.rect(x,b-1,r-x,1,BLUE);surface.rect(x,y,1,b-y,BLUE);surface.rect(r-1,y,1,b-y,BLUE);
}
static int side_key=-1,tool_key=-1,context_key=-1;
static int side_pins(){return 6+(devices_expanded?drive_count:0);}
static int side_trash(){return side_pins()+favourite_count;}
static int side_y(int i){
    if(i<6)return 101+i*place_step-sidebar_scroll;
    if(i<side_pins())return drive_sidebar_top()+(i-6)*DRIVE_ROW;
    return i<side_trash()?favourites_top()+28+(i-side_pins())*30:HEIGHT-71;
}
static int side_h(int i){return i<6?place_height():i<side_pins()?DRIVE_ROW:30;}
static void side_reveal(){
    if(side_key<0)return;
    if(side_key>side_trash())side_key=side_trash();
    if(side_key==side_trash())return;
    int y=side_y(side_key),bottom=y+side_h(side_key);
    if(y<101)sidebar_scroll+=y-101;
    else if(bottom>HEIGHT-76)sidebar_scroll+=bottom-(HEIGHT-76);
}
static void side_activate(){
    const char* paths[]={"/home","/home/Applications","/share/samples","/apps","/","/mnt"};
    int i=side_key;side_key=-1;
    if(i<6)navigate(paths[i]);
    else if(i<side_pins())open_drive(drives[i-6].path);
    else if(i==side_trash())navigate("trash:");
    else if(i<side_trash()){
        char path[256];native_copy(path,256,favourites[i-side_pins()]);
        if(!navigate(path))status("Pinned folder is unavailable.");
    }
}
static void tool_step(int step){
    // Include View and More even when no standard action is enabled.
    if(tool_key<0&&step<0)tool_key=0;
    do{tool_key=(tool_key+BUTTON_COUNT+2+step)%(BUTTON_COUNT+2);}
    while(tool_key<BUTTON_COUNT&&(!button_visible(tool_key)||!button_enabled(tool_key)));
}
static bool context_enabled(int i){
    return !((i==1&&primary_entry().type!=1)||(trash_view()&&(i==2||i==3||i==5||i==7||i==8||i==11))||(search_view&&(i==3||i==5||i==6))||(i==9&&!button_enabled(18))||(i==11&&(selection_count()!=1||!image_document(primary_entry().name))));
}
static void render() {
    surface.rect(0,0,WIDTH,HEIGHT,BG);surface.rect(0,0,WIDTH,52,PANEL);
    surface.rect(0,52,SIDE,HEIGHT-52,PANEL);surface.rect(SIDE,52,1,HEIGHT-52,LINE);
    for(int i=0;i<BUTTON_COUNT;++i)if(button_visible(i))draw_button(buttons[i],i==13&&show_hidden,i);
    draw_button({more_x(),62,32,30,"..."},toolbar_more);
    draw_button({WIDTH-140,62,86,30,"View"},view_menu);
    draw_view_icon(icon_view?3-(int)icon_size:4,WIDTH-135,67,view_menu?BLUE:INK);
    native_draw_icon(surface,NativeIcon::DisclosureDown,WIDTH-72,72,10,INK);
    draw_address(true);draw_search();
    surface.text(16,72,"PLACES",MUTED,150,12);
    const char* labels[]={"Home","Applications","App samples","Installed apps","System","Devices"};
    const char* paths[]={"/home","/home/Applications","/share/samples","/apps","/","/mnt"};
    int place_h=place_height();
    for(int i=0;i<6;++i){int y=101+i*place_step-sidebar_scroll;if(!sidebar_visible(y,place_h))continue;
        bool selected_place=wiz_str_equal(current_dir,paths[i])||(i==5&&!devices_expanded&&current_external);
        if(drop_hover&&drop_row==-100-i)surface.rounded(8,y,148,place_h,5,0xff57406c);
        else if(selected_place)surface.rounded(8,y,148,place_h,5,0xff3b2d50);
        if(i==5)native_draw_icon(surface,devices_expanded?NativeIcon::DisclosureDown:NativeIcon::Forward,
            19,y+(place_h-16)/2,16,INK);
        else surface.folder(17,y+(place_h-20)/2,20);
        surface.text(46,y+(place_h-ui_font_for_pixels(14)->height)/2,labels[i],INK,155);
    }
    int shown=visible_drives(),drive_top=drive_sidebar_top();
    int child_rows=devices_expanded?shown+(shown<drive_count?1:0):0;
    if(child_rows&&sidebar_visible(drive_top,child_rows*DRIVE_ROW))surface.rect(27,drive_top-6,1,(child_rows-1)*DRIVE_ROW+DRIVE_ROW/2+6,LINE);
    for(int i=0;i<shown;++i){int y=drive_top+i*DRIVE_ROW;if(!sidebar_visible(y,DRIVE_ROW))continue;
        if(drop_hover&&drop_row==-200-i)surface.rounded(DRIVE_LEFT,y+1,SIDE-DRIVE_LEFT-8,DRIVE_ROW-2,5,0xff57406c);
        else if(wiz_str_equal(current_dir,drives[i].path))surface.rounded(DRIVE_LEFT,y+1,SIDE-DRIVE_LEFT-8,DRIVE_ROW-2,5,0xff3b2d50);
        surface.rect(27,y+DRIVE_ROW/2,7,1,LINE);
        surface.external_disk(DRIVE_ICON_X,y+(DRIVE_ROW-20)/2,20);
        surface.text(DRIVE_TEXT_X,y+(DRIVE_ROW-ui_font_for_pixels(12)->height)/2,drives[i].name,INK,155,12);
    }
    if(devices_expanded&&shown<drive_count){int y=drive_top+shown*DRIVE_ROW;
        surface.rect(27,y+DRIVE_ROW/2,7,1,LINE);
        surface.text(DRIVE_ICON_X,y+(DRIVE_ROW-ui_font_for_pixels(12)->height)/2,"All drives...",MUTED,155,12);
    }
    int fav_top=favourites_top();
    if(sidebar_visible(fav_top,24))surface.text(16,fav_top+4,"FAVOURITES",MUTED,155,12);
    for(unsigned i=0;i<favourite_count;++i){int y=fav_top+28+(int)i*30;if(!sidebar_visible(y,30))continue;
        bool active=tool_equal(current_dir,favourites[i]);if(drop_hover&&drop_row==-300-(int)i)surface.rounded(8,y,148,28,5,0xff57406c);else if(active)surface.rounded(8,y,148,28,5,0xff3b2d50);
        native_draw_icon(surface,NativeIcon::Favourite,17,y+5,18,favourite_available[i]?BLUE:MUTED);
        const char* leaf=favourites[i];for(const char* q=leaf;*q;++q)if(*q=='/'&&q[1])leaf=q+1;
        surface.text(43,y+7,leaf,favourite_available[i]?INK:0xff766c85,151,12);
    }
    if(!favourite_count&&sidebar_visible(fav_top+28,24))surface.text(16,fav_top+32,"Pin folders with ...",MUTED,155,10);
    int max_side=sidebar_max_scroll();if(max_side){int track=HEIGHT-177,thumb=track*track/(track+max_side);if(thumb<16)thumb=16;
        surface.rect(SIDE-5,101,2,track,LINE);surface.rect(SIDE-5,101+(track-thumb)*sidebar_scroll/max_side,2,thumb,MUTED);}
    if(trash_view())surface.rounded(8,HEIGHT-71,148,30,5,0xff3b2d50);
    surface.trash(16,HEIGHT-69,24,trash_has_items);
    surface.text(46,HEIGHT-65,"Trash",INK,155);
    int type_x=WIDTH-233,size_x=WIDTH-90,header=LIST_TOP-33,name_right=WIDTH>=1000?WIDTH-407:type_x-17;
    surface.rect(SIDE+1,header,WIDTH-SIDE-1,32,0xff2b273b);
    surface.rect(SIDE,header,1,33,LINE);
    surface.rect(SIDE+1,header+32,WIDTH-SIDE-1,1,LINE);
    if(icon_view)surface.text(SIDE+14,header+7,"Name",MUTED,WIDTH-20,12);
    else {sort_header(search_view?"Name / location":"Name",216,name_right,header,SORT_NAME);
    if(WIDTH>=1000)sort_header("Modified",WIDTH-390,type_x-17,header,SORT_MODIFIED);
    sort_header("Type",type_x,size_x-20,header,SORT_TYPE);sort_header("Size",size_x,WIDTH-20,header,SORT_SIZE);}
    for(int row=0;row<VISIBLE;++row) {
        int index=scroll_row+row;if(index<0||index>=entry_count)break;
        if(icon_view){auto r=entry_rect(index);auto& e=entries[index];
            if(selection[index]){surface.rounded(r.x+2,r.y+2,r.w-4,r.h-4,7,0xff3c2f51);surface.rect(r.x+8,r.y+r.h-5,r.w-16,2,BLUE);}
            int size=artwork_size(),ix=r.x+(r.w-size)/2,iy=r.y+8;
            if(e.external_drive)surface.external_disk(ix,iy,size);else if(e.type==2)surface.folder(ix,iy,size);else surface.file_icon(e.name,ix,iy,size);
            const char* leaf=e.name;for(const char* p=e.name;*p;++p)if(*p=='/')leaf=p+1;
            char label[256];native_copy(label,sizeof(label),leaf);
            if(ui_text_width(ui_font_for_pixels(12),label)>r.w-12){
                unsigned length=native_length(label);if(length>252)length=252;
                do {if(length)--length;label[length]=0;wz_append(label,sizeof(label),"...");}
                while(length&&ui_text_width(ui_font_for_pixels(12),label)>r.w-12);
            }
            surface.centered_text(r.x+6,r.y+size+14,r.w-12,20,label,INK,12);
            surface.centered_text(r.x+6,r.y+size+36,r.w-12,16,e.external_drive?"External disk":e.type==2?"Folder":native_file_type(e.name),MUTED,10);
            continue;
        }
        int y=LIST_TOP+row*ROW;
        auto& e=entries[index];if(selection[index]){surface.rounded(SIDE+7,y,WIDTH-SIDE-20,ROW,5,0xff3c2f51);surface.rect(SIDE+8,y+6,2,ROW-12,0xffc8a4ed);}
        else if(row%2)surface.rect(SIDE+7,y,WIDTH-SIDE-20,ROW,0xff201d2d);
        if(e.external_drive)surface.external_disk(180,y+(ROW-28)/2,28);
        else if(e.type==2)surface.folder(180,y+8+(ui_font_for_pixels(14)->height-28)/2,28);
        else surface.file_icon(e.name,180,y+2);
        if(search_view){const char* leaf=e.name;for(const char* p=leaf;*p;++p)if(*p=='/')leaf=p+1;
            char parent[256];tool_parent(e.name,parent);surface.text(216,y+1,leaf,INK,name_right,14);
            surface.text(216,y+18,parent,MUTED,name_right,10);}
        else surface.text(216,y+8,e.name,INK,name_right);
        const char* type=e.external_drive?"External disk":e.type==2?"Folder":native_file_type(e.name);
        surface.text(type_x,y+8,type,MUTED,size_x-20,12);
        if(WIDTH>=1000){char date[32];date_text(e.modified,date);surface.text(WIDTH-390,y+8,date,MUTED,type_x-17,12);}
        if(e.type!=2){char size[32];file_size(e.size,size);surface.text(size_x,y+8,size,MUTED,WIDTH-18,12);}
    }
    if(entry_count==0)surface.centered_text(SIDE,LIST_TOP,WIDTH-SIDE,HEIGHT-36-LIST_TOP,
            listing.active?"Loading page...":listing.cancelled?"Loading cancelled. Refresh to reload.":search_view?"No matching files or folders.":listing_error?"This folder could not be read.":trash_view()?"Trash is empty.":"This folder is empty.",MUTED,16);
    if(entry_count>VISIBLE){int track=list_height(),thumb=track*VISIBLE/entry_count;if(thumb<20)thumb=20;
        surface.rect(WIDTH-10,LIST_TOP,4,track,LINE);surface.rect(WIDTH-10,LIST_TOP+(track-thumb)*scroll_row/max_scroll(),4,thumb,0xff6486b2);}
    draw_drag();
    if(drop_hover&&drop_row>=-1){
        if(drop_row>=scroll_row&&drop_row<scroll_row+VISIBLE){auto r=entry_rect(drop_row);surface.rect(r.x,r.y,r.w,2,BLUE);surface.rect(r.x,r.y+r.h-2,r.w,2,BLUE);}
        else {surface.rect(SIDE+3,LIST_TOP,WIDTH-SIDE-15,2,BLUE);surface.rect(SIDE+3,LIST_TOP,2,list_height(),BLUE);}
    }
    draw_status();
    if(dialog==NONE&&side_key>=0){
        side_reveal();
        native_focus_ring(surface,8,side_y(side_key),148,side_h(side_key));
    }
    if(dialog==NONE&&tool_key>=0){
        if(tool_key==BUTTON_COUNT)native_focus_ring(surface,WIDTH-140,62,86,30);
        else if(tool_key==BUTTON_COUNT+1)native_focus_ring(surface,more_x(),62,32,30);
        else {auto r=buttons[tool_key];native_focus_ring(surface,r.x,r.y,r.w,r.h);}
    }
    if(context_open) {
        const char* labels[]={trash_view()?"Restore":"Open","Open with...","Copy","Cut",trash_view()?"Copy stored path":"Copy as path","Rename",trash_view()?"Delete forever":"Delete","Compress to ZIP...","Open folder location","Extract all...","Properties","Set as wallpaper..."};
        surface.rounded(context_x+3,context_y+3,180,CONTEXT_HEIGHT,6,0xff0c1019);
        surface.rounded(context_x,context_y,180,CONTEXT_HEIGHT,6,0xff332a42);
        if(context_key>=0)native_focus_ring(surface,context_x+2,context_y+6+context_key*CONTEXT_ROW,176,CONTEXT_ROW);
        for(int i=0;i<CONTEXT_ITEMS;++i)surface.text(context_x+14,context_y+10+i*CONTEXT_ROW,labels[i],
            context_enabled(i)?INK:MUTED,context_x+172);
    }
    if(favourite_context>=0){surface.rounded(context_x,context_y,180,72,5,0xff332a42);
        native_draw_icon(surface,NativeIcon::Open,context_x+10,context_y+8,18,INK);surface.text(context_x+38,context_y+10,"Open folder",INK,context_x+172,12);
        native_draw_icon(surface,NativeIcon::Favourite,context_x+10,context_y+40,18,INK);surface.text(context_x+38,context_y+42,"Unpin folder",INK,context_x+172,12);}
    if(toolbar_more&&dialog==NONE){
        int left=more_menu_x(),top=more_menu_y(),count=more_visible_rows(),rh=more_row_height();
        surface.rounded(left+3,top+3,220,count*rh+12,5,0xff0c1019);
        surface.rounded(left,top,220,count*rh+12,5,0xff332a42);
        for(int row=0;row<count;++row){int id=overflow_id(row+more_start);bool enabled=button_enabled(id);
            if(row+more_start==more_item&&enabled)surface.rounded(left+4,top+6+row*rh,212,rh,4,0xff514063);
            button_symbol(id,left+12,top+6+row*rh+(rh-20)/2,enabled?INK:MUTED);
            if(id==13&&show_hidden)surface.rect(left+5,top+6+row*rh+(rh-14)/2,2,16,BLUE);
            const char* label=buttons[id].label;char target[256];
            if(id==21&&favourite_target(target))label=favourite_index(target)>=0?"Unpin folder":selection_count()==1&&primary_entry().type==2?"Pin selected folder":"Pin current folder";
            surface.text(left+42,top+6+row*rh+(rh-14)/2,label,enabled?INK:MUTED,left+208,12);
        }
        if(overflow_count()>count){int h=count*rh;surface.rect(left+216,top+6,2,h,LINE);surface.rect(left+216,top+6+h*more_start/overflow_count(),2,h*count/overflow_count(),MUTED);}
    }
    if(dialog==NONE&&!context_open&&!toolbar_more&&!view_menu&&icon_only(hovered_button)){
        const Button& b=buttons[hovered_button];int width=ui_text_width(ui_font_for_pixels(12),b.label)+20;
        int x=b.x;if(x+width>WIDTH-8)x=WIDTH-8-width;
        surface.rounded(x,b.y+b.h+5,width,26,4,0xff100e19);
        surface.text(x+10,b.y+b.h+11,b.label,INK,x+width-6,12);
    }
    if(view_menu&&dialog==NONE){
        int x=view_menu_x(),y=100;
        surface.rounded(x+3,y+3,228,172,6,0xff0c1019);
        surface.rounded(x,y,228,172,6,0xff332a42);
        const char* labels[]={"Extra large icons","Large icons","Medium icons","Small icons","Details"};
        int current=icon_view?3-(int)icon_size:4;
        for(int i=0;i<5;++i){int row_y=y+6+i*32;
            if(i==view_choice)surface.rounded(x+4,row_y,220,32,4,0xff514063);
            draw_view_icon(i,x+12,row_y+6,i==current?BLUE:INK);
            if(i==current)native_draw_icon(surface,NativeIcon::Check,x+200,row_y+8,16,BLUE);
            surface.text(x+42,row_y+9,labels[i],i==current?BLUE:INK,x+192,12);
        }
    }
    if(dialog==SELECTION_PROGRESS){
        auto panel=selection_progress_layout();panel.draw(surface,bulk_selection.active?"Selecting all items":"Preparing selected items");
        char line[96],number[24];native_number(bulk_selection.active?bulk_selection.count:file_import.active?file_import.index:selection_job.index,line);
        wz_append(line,sizeof(line),bulk_selection.active?" items found":" / ");
        if(!bulk_selection.active){native_number(file_import.active?file_import.count:selection_job.count,number);wz_append(line,sizeof(line),number);wz_append(line,sizeof(line)," items prepared");}
        surface.text(panel.content_x(),panel.content_y(),line,INK,panel.x+panel.w-20,12);
        surface.text(panel.content_x(),panel.content_y()+22,"Escape cancels. No files changed during preparation.",MUTED,panel.x+panel.w-20,12);
        unsigned filled=bulk_selection.active?(unsigned)((frame%60)*panel.content_width()/60):tool_progress(file_import.active?file_import.index:selection_job.index,file_import.active?file_import.count:selection_job.count,panel.content_width());
        native_dialog_progress(surface,panel.content_x(),panel.content_y()+52,panel.content_width(),filled);
        native_dialog_button(surface,panel.button(),"Cancel");
    }else if(dialog==ZIP_PROGRESS){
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
        draw_open_with();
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
    case 3:read_favourites();load_preferences(true);if(search_view)begin_search();else load_directory();break;case 4:begin_dialog(NEW_FOLDER);break;case 5:begin_dialog(NEW_FILE);break;
    case 6:begin_dialog(RENAME);break;case 7:copy_selection(false);break;case 8:copy_selection(true);break;
    case 9:paste_selection();break;case 10:begin_dialog(DELETE_ITEM);break;case 11:package_action(true);break;
    case 12:package_action(false);break;case 13:show_hidden=!show_hidden;load_directory();save_view_preferences();break;
    case 14:eject_drive();break;case 15:restore_selection();break;case 16:begin_dialog(EMPTY_TRASH);break;case 17:begin_zip();break;case 18:extract_selected();break;case 19:show_properties();break;case 20:choose_sort(SORT_MODIFIED);break;case 21:toggle_favourite();break;case 22:begin_select_all();break;}dirty=true;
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
static void run_context(int action){
                if(action==0)open_selected();else if(action==1)choose_open_with();else if(action==2)copy_selection(false);
                else if(action==3)copy_selection(true);else if(action==4)copy_as_path();else if(action==5)begin_dialog(RENAME);else if(action==6)begin_dialog(DELETE_ITEM);else if(action==7)begin_zip();else if(action==8)open_containing_folder();else if(action==9)extract_selected();else if(action==10)show_properties();
                else if(action==11&&!trash_view()&&selection_count()==1&&image_document(primary_entry().name)){
                    char path[256];if(selected_path(path)){
                        if((int64_t)native_call(216,(uint64_t)"/bin/settings.wiz",(uint64_t)path,0)<0)status("Could not open wallpaper settings.");
                    }}
}
static void handle_event(const NativeEvent& event) {
    if(event.type==1||event.type==8||event.type==4)side_key=tool_key=context_key=-1;
    if(event.type==5&&event.key==27&&shared_files.drag_id&&shared_files.source==(int)window_id){cancel_file_drag();return;}
    if(event.type==8){if(drag.file)cancel_file_drag();end_drag();context_open=toolbar_more=view_menu=false;if(native_accept_resize(window_id,surface))layout(surface.w,surface.h);return;}
    if(view_menu&&dialog!=NONE){view_menu=false;dirty=true;}
    if(view_menu){
        if(event.type==5){
            if(event.key==27){view_menu=false;dirty=true;}
            else if(event.key==9||event.key==0x1041||event.key==0x1042){view_choice=(view_choice+5+((event.key==0x1042||(event.key==9&&!(event.mods&2)))?1:-1))%5;dirty=true;}
            else if((event.key=='\r'||event.key=='\n'||event.key==' ')&&view_choice>=0)choose_view(view_choice);
        }else if(event.type==3){
            int next=hit(event.x,event.y,view_menu_x()+4,106,220,160)?(event.y-106)/32:-1;
            if(next!=view_choice){view_choice=next;dirty=true;}
        }else if(event.type==1){
            int at=event.key==1&&hit(event.x,event.y,view_menu_x()+4,106,220,160)?(event.y-106)/32:-1;
            view_menu=false;dirty=true;if(at>=0)choose_view(at);
        }
        return;
    }
    if(favourite_context>=0){
        if(event.type==5){favourite_context=-1;dirty=true;return;}
        if(event.type==1){int at=favourite_context;favourite_context=-1;dirty=true;
            if(event.key==1&&hit(event.x,event.y,context_x,context_y,180,72)){
                if(event.y<context_y+36){char path[256];native_copy(path,256,favourites[at]);if(!navigate(path))status("Pinned folder is unavailable.");}
                else remove_favourite(at);}return;}
    }
    if(dialog==NONE&&event.type==1&&event.key==2&&event.x<SIDE){
        for(unsigned i=0;i<favourite_count;++i){int y=favourites_top()+28+(int)i*30;if(sidebar_visible(y,30)&&hit(event.x,event.y,8,y,148,30)){
            favourite_context=i;context_open=toolbar_more=false;context_x=event.x;context_y=event.y;if(context_y+72>HEIGHT-36)context_y=HEIGHT-108;dirty=true;return;}}
    }
    if(drag.armed){
        if(event.type==2&&event.key==1){
            if(drag.file){if(selection_job.active&&selection_job.action==SELECT_DRAG)cancel_file_drag();}
            else if(!drag.active&&drag.deferred>=0){int at=drag.deferred;select_row(at,drag.mods);last_click=(drag.mods&3)?-1:at;last_click_frame=frame;}
            end_drag();return;
        }
        if(event.type==3){drag.px=event.x;drag.py=event.y;update_drag();return;}
        if(event.type==5&&event.key==27){if(drag.file)cancel_file_drag();else end_drag();return;}
        if(event.type==1||dialog!=NONE)end_drag();
    }
    if(dialog==SELECTION_PROGRESS){
        if((event.type==5&&event.key==27)||(event.type==1&&event.key==1&&selection_progress_layout().button().contains(event.x,event.y))){
            if(bulk_selection.active){cancel_listing();status("Selecting all cancelled. Previous selection kept.");}else if(file_import.active)cancel_file_import();else cancel_selection_job();}
        return;
    }
    if(dialog==OPEN_WITH){handle_open_with(event);return;}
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
            else if(event.key==9){conflict_choice=(conflict_choice+((event.mods&2)?2:1))%3;dirty=true;}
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
        else if(event.key==9||event.key==0x1041||event.key==0x1042){more_item=(more_item+count+((event.key==0x1042||(event.key==9&&!(event.mods&2)))?1:-1))%count;reveal_more_item();dirty=true;}
        else if(event.key=='\r'||event.key=='\n'||event.key==' '){int id=overflow_id(more_item);toolbar_more=false;
            if(id>=0&&button_enabled(id))button_action(id);dirty=true;}
        return;
    }
    if(toolbar_more&&dialog==NONE&&event.type==4){
        more_start-=event.delta;int maximum=overflow_count()-more_visible_rows();if(more_start<0)more_start=0;if(more_start>maximum)more_start=maximum;more_item=more_start;dirty=true;return;
    }
    if(toolbar_more&&dialog==NONE&&event.type==3){
        if(hit(event.x,event.y,more_menu_x(),more_menu_y()+6,220,more_visible_rows()*more_row_height())){
            int next=more_start+(event.y-more_menu_y()-6)/more_row_height();if(next!=more_item){more_item=next;dirty=true;}}
        return;
    }
    if(event.type==3){int next=-1;if(dialog==NONE)for(int i=0;i<BUTTON_COUNT;++i)
            if(button_visible(i)&&hit(event.x,event.y,buttons[i].x,buttons[i].y,buttons[i].w,buttons[i].h)){next=i;break;}
        if(next!=hovered_button){if(icon_only(next)||icon_only(hovered_button)||dialog!=NONE||context_open)dirty=true;
            hovered_button=next;}return;}
    if(event.type==5) {
        uint32_t key=event.key;
        bool activate=key==10||key==13||key==' ';
        bool arrow=key>=0x1041&&key<=0x1044;
        int step=(key==9?(event.mods&2):key==0x1041||key==0x1044)?-1:1;
        if(context_open){
            dirty=true;
            if(key==27)context_open=false;
            else if(key==9||arrow){
                if(context_key<0&&step<0)context_key=0;
                do{context_key=(context_key+CONTEXT_ITEMS+step)%CONTEXT_ITEMS;}while(!context_enabled(context_key));
            }else if(activate&&context_key>=0&&context_enabled(context_key)){
                context_open=false;run_context(context_key);
            }
            return;
        }
        if(dialog==NONE&&((event.mods==4&&(key|32)=='c')||(key==0x2043&&event.mods==2))&&selected>=0&&!address_edit&&!search_edit){
            side_key=tool_key=-1;context_key=0;context_open=true;dirty=true;
            context_x=SIDE+40;context_y=(HEIGHT-CONTEXT_HEIGHT)/2;return;
        }
        if(dialog==NONE&&key==0x203f){
            if(address_edit)native_copy(address,sizeof(address),current_dir);
            address_edit=search_edit=false;
            int pane=side_key>=0?1:tool_key>=0?2:0;
            pane=(pane+((event.mods&2)?2:1))%3;
            side_key=tool_key=-1;
            if(pane==1){side_key=0;side_reveal();}
            else if(pane==2)tool_step(1);
            else if(selected<0&&entry_count)select_row(0);
            dirty=true;return;
        }
        if(dialog==NONE&&(side_key>=0||tool_key>=0)){
            dirty=true;
            if((event.mods&5)||key==27){side_key=tool_key=-1;if(key==27)return;}
            else if(tool_key>=0){
                if(key==9||arrow)tool_step(step);
                else if(activate){
                    int id=tool_key;tool_key=-1;
                    if(id==BUTTON_COUNT)open_view_menu();
                    else if(id==BUTTON_COUNT+1){toolbar_more=true;more_item=more_start=0;}
                    else if(button_visible(id)&&button_enabled(id))button_action(id);
                }
                return;
            }else{
                if((key==0x1043||key==0x1044)&&side_key==5)devices_expanded=key==0x1043;
                else if(key==9||arrow)side_key=(side_key+side_trash()+1+step)%(side_trash()+1);
                else if(key==0x1100)side_key=0;
                else if(key==0x1101)side_key=side_trash();
                else if(activate)side_activate();
                side_reveal();return;
            }
        }
        if(dialog==NONE&&(event.mods&4)&&(key=='v'||key=='V')){open_view_menu();return;}
        if((event.mods&4)&&(key=='m'||key=='M')){toolbar_more=true;more_item=more_start=0;address_edit=search_edit=false;dirty=true;return;}

        if(dialog!=NONE){if(key==27){dialog=NONE;dirty=true;}else if(key=='\n'||key=='\r')commit_dialog();
            else if(editing_dialog()){
                if((event.mods&1)&&(key=='v'||key=='V'))paste_text(edit_text,sizeof(edit_text));else edit_key(edit_text,sizeof(edit_text),key,event.mods);}return;}
        if(key==9&&!(event.mods&5)){
            int section=address_edit?1:search_edit?2:0;
            section=(section+((event.mods&2)?2:1))%3;
            if(address_edit)native_copy(address,sizeof(address),current_dir);
            address_edit=section==1;search_edit=section==2;
            if(address_edit){edit_replace=true;address_input.cursor.reset((unsigned)frame);}
            if(search_edit){search_replace=true;search_input.cursor.reset((unsigned)frame);}
            if(!section&&selected<0&&entry_count)select_row(0,0);
            dirty=true;return;
        }
        if((event.mods&3)==3&&(key=='1'||key=='2')&&!address_edit&&!search_edit){set_icon_view(key=='2');return;}
        if((event.mods&1)&&(key=='f'||key=='F')){address_edit=false;search_edit=true;search_replace=true;dirty=true;return;}
        if(search_edit){
            if(key==27){search_edit=false;if(listing.active)cancel_listing();else clear_search();dirty=true;}
            else if(key=='\n'||key=='\r')begin_search();
            else if(tool_input_key(search_input,search_query,sizeof(search_query),key,event.mods,search_replace,(unsigned)frame))dirty=true;
            return;
        }
        if(address_edit){if(key==27){address_edit=false;native_copy(address,sizeof(address),current_dir);field_dirty=true;}
            else if(key=='\n'||key=='\r')navigate(address);else if((event.mods&1)&&(key=='v'||key=='V'))paste_text(address,sizeof(address));
            else edit_key(address,sizeof(address),key,event.mods);return;}
        if((event.mods&WIN_MOD_CTRL)&&(key=='a'||key=='A')){
            if(!(event.mods&WIN_MOD_SHIFT)){begin_select_all();return;}
            clear_chosen();
            for(int i=0;i<entry_count;++i)selection[i]=true;
            if(entry_count){selected=0;selection_anchor=0;}dirty=true;
        }
        else if((event.mods&WIN_MOD_CTRL)&&(key==WIN_KEY_PAGE_UP||key==WIN_KEY_PAGE_DOWN))change_page(key==WIN_KEY_PAGE_UP);
        else if(key==27){if(listing.active)cancel_listing();else if(search_view)clear_search();else clear_selection();dirty=true;}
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
        else if(key==0x1041)select_row(selected<0?0:selected-columns(),event.mods);
        else if(key==0x1042)select_row(selected<0?0:(selected+columns()<entry_count?selected+columns():entry_count-1),event.mods);
        else if(icon_view&&key==0x1044)select_row(selected<0?0:selected-1,event.mods);
        else if(icon_view&&key==0x1043)select_row(selected<0?0:selected+1,event.mods);
        else if(key=='\n'||key=='\r'||key==' ')open_selected();
        else if(key==8||key==127){if(trash_view())history_step(-1);else navigate("..");}
    } else if(event.type==1&&event.key==2&&dialog==NONE){
        context_open=toolbar_more=false;address_edit=false;last_click=-1;
        if(hit(event.x,event.y,SIDE,LIST_TOP,WIDTH-SIDE,list_height())){
            int index=entry_at(event.x,event.y);
            if(index>=0){if(!selection[index])select_row(index);else selected=index;context_open=true;context_x=event.x;context_y=event.y;
                if(context_x+180>WIDTH)context_x=WIDTH-180;if(context_y+CONTEXT_HEIGHT>HEIGHT-36)context_y=HEIGHT-36-CONTEXT_HEIGHT;}}
        dirty=true;return;
    } else if(event.type==4&&dialog==NONE){context_open=false;favourite_context=-1;
        if(event.x<SIDE){sidebar_scroll-=event.delta*30;if(sidebar_scroll<0)sidebar_scroll=0;int maximum=sidebar_max_scroll();if(sidebar_scroll>maximum)sidebar_scroll=maximum;dirty=true;return;}
        if((event.mods&WIN_MOD_CTRL)&&event.delta){
            int size=(int)icon_size+(event.delta>0?1:-1);if(size<0)size=0;if(size>3)size=3;
            set_view(true,(unsigned)size);return;
        }
        scroll_row-=event.delta*3*columns();if(scroll_row<0)scroll_row=0;
        clamp_scroll();dirty=true;}
    else if(event.type==1&&event.key==1){int x=event.x,y=event.y;
        if(dialog==NONE&&toolbar_more){
            toolbar_more=false;dirty=true;
            if(hit(x,y,more_menu_x(),more_menu_y()+6,220,more_visible_rows()*more_row_height())){
                int id=overflow_id(more_start+(y-more_menu_y()-6)/more_row_height());if(id>=0&&button_enabled(id))button_action(id);}
            return;
        }
        if(dialog==NONE&&hit(x,y,more_x(),62,32,30)){
            toolbar_more=true;more_item=more_start=0;context_open=address_edit=search_edit=false;dirty=true;return;}

        if(dialog==NONE&&hit(x,y,search_x(),ADDRESS_Y,search_width(),ADDRESS_H)){
            if(x>=search_x()+search_width()-26&&(search_view||search_query[0])){clear_search();return;}
            bool focused=search_edit;search_edit=true;address_edit=false;context_open=false;
            search_input.click(search_query,search_replace,x-search_x()-10,12,(unsigned)frame,focused,event.mods);dirty=true;return;
        }
        if(search_edit){search_edit=false;dirty=true;}

        if(context_open){context_open=false;dirty=true;
            if(hit(x,y,context_x,context_y+6,180,CONTEXT_ITEMS*CONTEXT_ROW)){int action=(y-context_y-6)/CONTEXT_ROW;
                if(context_enabled(action))run_context(action);
            }
            return;}
        if(dialog!=NONE){bool reading=dialog==PREVIEW||dialog==PACKAGE_RESULT;int h=reading?380:202;if(h>HEIGHT-40)h=HEIGHT-40;
            int top=(HEIGHT-h)/2,left=(WIDTH-480)/2;
            if(editing_dialog()&&hit(x,y,left+20,top+57,438,34)){
                int offset=(x<left+450?x:left+449)-left-DIALOG_TEXT_INSET;
                dialog_input.click(edit_text,edit_replace,offset,14,(unsigned)frame,true,event.mods);field_dirty=true;return;}
            if(hit(x,y,left+(reading?372:266),top+h-44,90,30)){dialog=NONE;dirty=true;}
            else if(!reading&&hit(x,y,left+366,top+h-44,92,30))commit_dialog();return;}
        if(dialog==NONE&&paged_listing()&&y>=HEIGHT-66&&y<HEIGHT-38){
            if(x>=WIDTH-108){if(listing.active)cancel_listing();else change_page(false);}
            else if(x>=WIDTH-208)change_page(true);return;
        }
        if(dialog==NONE&&hit(x,y,WIDTH-140,62,86,30)){open_view_menu();return;}
        if(hit(x,y,SIDE,LIST_TOP-33,WIDTH-SIDE,33)){
            choose_sort(icon_view?SORT_NAME:x>=WIDTH-90?SORT_SIZE:x>=WIDTH-233?SORT_TYPE:WIDTH>=1000&&x>=WIDTH-390?SORT_MODIFIED:SORT_NAME);return;}
        if(hit(x,y,ADDRESS_X,ADDRESS_Y,address_right()-ADDRESS_X,ADDRESS_H)){
            int offset=(x<address_right()-12?x:address_right()-13)-ADDRESS_TEXT_X;
            address_input.click(address,edit_replace,offset,14,(unsigned)frame,address_edit,event.mods);
            address_edit=true;field_dirty=true;return;}
        for(int i=0;i<BUTTON_COUNT;++i)if(button_visible(i)&&hit(x,y,buttons[i].x,buttons[i].y,buttons[i].w,buttons[i].h)){if(button_enabled(i))button_action(i);return;}
        if(hit(x,y,8,HEIGHT-71,148,30)){navigate("trash:");return;}
        const char* paths[]={"/home","/home/Applications","/share/samples","/apps","/","/mnt"};
        if(hit(x,y,8,101+5*place_step-sidebar_scroll,30,place_height())){
            devices_expanded=!devices_expanded;dirty=true;return;
        }
        for(int i=0;i<6;++i)if(sidebar_visible(101+i*place_step-sidebar_scroll,place_height())&&hit(x,y,8,101+i*place_step-sidebar_scroll,148,place_height())){navigate(paths[i]);return;}
        int shown=visible_drives(),drive_top=drive_sidebar_top();
        for(int i=0;i<shown;++i)if(sidebar_visible(drive_top+i*DRIVE_ROW,DRIVE_ROW)&&hit(x,y,DRIVE_LEFT,drive_top+i*DRIVE_ROW,SIDE-DRIVE_LEFT-8,DRIVE_ROW)){open_drive(drives[i].path);return;}
        if(devices_expanded&&shown<drive_count&&hit(x,y,DRIVE_LEFT,drive_top+shown*DRIVE_ROW,SIDE-DRIVE_LEFT-8,DRIVE_ROW)){navigate("/mnt");return;}
        for(unsigned i=0;i<favourite_count;++i){int fy=favourites_top()+28+(int)i*30;
            if(sidebar_visible(fy,30)&&hit(x,y,8,fy,148,30)){char pin_path[256];native_copy(pin_path,256,favourites[i]);if(!navigate(pin_path))status("Pinned folder is unavailable. Reconnect its drive or right-click to unpin.");return;}}
        if(address_edit){address_edit=false;field_dirty=true;}
        if(hit(x,y,SIDE,LIST_TOP,WIDTH-SIDE,list_height())){int index=entry_at(x,y);
            drag.armed=true;drag.active=drag.file=false;drag.deferred=-1;drag.candidate=!trash_view()&&index>=0&&(icon_view||x<(WIDTH>=1000?WIDTH-407:WIDTH-250));drag.x=drag.px=x;drag.py=y;drag.y=y-LIST_TOP+scroll_row/columns()*item_height();drag.mods=event.mods;
            for(int i=0;i<entry_count;++i)drag.base[i]=selection[i];
            if(index>=0&&index<entry_count){bool twice=!(event.mods&3)&&last_click==index&&frame-last_click_frame<=30;
                if(drag.candidate&&selection[index]){drag.deferred=index;selected=index;}else select_row(index,event.mods);
                last_click=(event.mods&3)?-1:index;last_click_frame=frame;dirty=true;
                if(twice){end_drag();last_click=-1;open_selected();}}
            else {if(!(event.mods&3))clear_selection();dirty=true;}}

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
    load_preferences(true);
    char initial[256]{};file_info initial_info{};
    if((int64_t)native_call(215,(uint64_t)initial,sizeof(initial))>0&&sys_stat(initial,&initial_info)==0){
        if(initial_info.type==2){if(!navigate(initial))navigate("/home");}
        else {char parent[256];tool_parent(initial,parent);if(!navigate(parent))navigate("/home");
            const char* leaf=initial;for(const char* p=initial;*p;++p)if(*p=='/')leaf=p+1;
            reveal_file(leaf);}}
    else if(!navigate("/home"))navigate("/");
    for(;;){NativeEvent event{};unsigned processed=0;
        while(processed++<64&&native_call(205,window_id,(uint64_t)&event)){
            if(event.type==7){application_picker.hide();if(transfer.active)cancel_transfer();zip_writer.cancel();explorer_search.cancel();properties_totals.cancel();native_call(60,0);for(;;){}}if(!application_picker.window||event.type==8)handle_event(event);}
        advance_application_picker();advance_drag();poll_storage_changes();poll_file_exchange();advance_file_import();advance_selection_job();advance_trash_icon();if(search_view)advance_search();else advance_listing();advance_properties();render_frame();advance_transfer();advance_zip();++frame;native_call(35,(batch.active&&dialog==TRANSFER)||listing.active||selection_job.active||file_import.active||zip_writer.active()||properties_totals.active?1:16);
    }
}
#endif
