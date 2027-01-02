// Native text editor. Files stay in memory until an atomic VFS replacement succeeds.
#include "user/native_ui.h"
#include "user/native_save_dialog.h"
#include "user/native_text.h"
#include "office_format.h"
#include "user/native_document.h"
#include "src/gui/window_input.h"
#include "user/native_memory.h"
constexpr unsigned CAP=native_text_document_limit;
static char text[CAP+1], staging[CAP+1], clip[CAP+1];
static unsigned length=0,caret=0,anchor=0;
#include "quill_rich.h"
static bool modified=false,dirty=true,exiting=false;
// One shared ring holds undo and redo states, including Quill run IDs.
// Traversal swaps states in the same slots; storage grows only when a snapshot
// needs more room. Oldest states are evicted only on new edits.
static constexpr unsigned HISTORY_LIMIT=32;
struct EditState {NativeBuffer<char,CAP+1> text;NativeBuffer<uint16_t,CAP+1> formats;unsigned length,caret,anchor;uint64_t revision;};
static EditState history[HISTORY_LIMIT];
static unsigned history_start=0,history_count=0,history_at=0;
static uint64_t revision=0,next_revision=0,saved_revision=0;
enum EditKind { SEPARATE, TYPING, BACKSPACE_EDIT, DELETE_EDIT };
static EditKind edit_group=SEPARATE;
static unsigned group_frame=0,group_caret=0,group_anchor=0;
static char path[256], field[256], message[192]="Ready";
static NativeSurface surface{};
static uint64_t window_id;
static int top_line=0;
enum Modal { NORMAL, OPEN_PATH, SAVE_PATH, UNSAVED, OVERWRITE, ABOUT, FIND_TEXT, REPLACE_TEXT, GOTO_LINE };
enum Action { NO_ACTION, NEW_DOCUMENT, OPEN_DOCUMENT, CLOSE_DOCUMENT };
static Modal modal=NORMAL;
static Action pending=NO_ACTION;
static NativeFileDialog picker;
static int menu=-1,menu_item=0;
static bool show_status=true,show_line_numbers=false;
static char find_text[256],replace_text[256],line_field[16];
static NativeTextInput find_input,replace_input,line_input;
static bool dialog_replace=true,match_case=false;
static int search_focus=0;
static unsigned frame=0;
static NativeTextCursor text_cursor;
#ifdef WYZAR_QUILL
constexpr bool quill=true;
#else
constexpr bool quill=false;
#endif
static int edit_top(){return quill?paper::bottom(surface.w)+72:44;}
static bool preview=false;
constexpr int EDIT_LEFT=20, EDIT_SIZE=16, LINE_HEIGHT=quill?30:24;
static void note(const char* s){native_copy(message,sizeof(message),s);dirty=true;}
static unsigned low(){return caret<anchor?caret:anchor;}
static unsigned high(){return caret>anchor?caret:anchor;}
static unsigned line_start(unsigned at){while(at&&text[at-1]!='\n')--at;return at;}
static unsigned line_end(unsigned at){while(at<length&&text[at]!='\n')++at;return at;}
#include "quill_view.h"
static int rows(){int n=(surface.h-edit_top()-(show_status?28:0))/LINE_HEIGHT;return n>0?n:1;}
static int edit_left(){return quill?page::side()+page::inset():show_line_numbers?76:EDIT_LEFT;}
static int text_width(){int n=surface.w-(quill?edit_left():EDIT_LEFT)-edit_left()-2;return n>0?n:1;}
static int advance(unsigned at,int x){
    if(quill&&(page::style[at]&page::Hidden))return 0;
    const UiFont* font=quill?page::font_at(at):ui_font_for_pixels(EDIT_SIZE);
    if(text[at]=='\t'){int tab=4*ui_font_glyph(font,' ')->advance;return tab-x%tab;}
    if(text[at]=='\r')return 0;
    return ui_font_glyph(font,(uint8_t)text[at])->advance;
}
// Visual rows only affect layout. Wrapping never inserts or removes file bytes.
struct TextRow {unsigned start,end,next,number;};
static TextRow text_row(unsigned start){
    unsigned end=start,space=start;int x=0;
    while(end<length&&text[end]!='\n'){
        int width=advance(end,x);
        if(end>start&&x+width>text_width()){if(quill&&space>start)end=space;break;}
        if(text[end]==' ')space=end+1;
        x+=width;++end;
    }
    return {start,end,end<length&&text[end]=='\n'?end+1:end};
}
static NativeBuffer<TextRow,CAP+1> layout;
static unsigned layout_count=0;
static int layout_width=0;
static bool layout_complete=false;
static void invalidate_layout(unsigned at=0){
    if(quill)at=0;
    // Keep rows strictly before the edit, including the preceding soft boundary.
    unsigned first=0,last=layout_count;
    while(first<last){unsigned mid=(first+last)/2;if(layout[mid].end<at)first=mid+1;else last=mid;}
    layout_count=first;layout_complete=false;
}
static void ensure_layout(){
    if(layout_width!=text_width()){layout_count=0;layout_complete=false;layout_width=text_width();}
    if(layout_complete)return;
    if(quill)page::parse();
    unsigned start=layout_count?layout[layout_count-1].next:0;
    do{
        if(layout_count==layout.capacity){
            unsigned capacity=layout.capacity?layout.capacity*2:64;if(capacity>CAP+1)capacity=CAP+1;
            if(!layout.ensure(capacity)){note("Not enough memory for text layout.");layout_complete=true;return;}
        }
        TextRow line=text_row(start);
        line.number=layout_count?layout[layout_count-1].number+(start&&text[start-1]=='\n'):1;
        layout[layout_count++]=line;start=line.next;
        if(line.end==length){layout_complete=true;break;}}while(layout_count<=CAP);
}
static TextRow row_at(int row){
    ensure_layout();if(!layout_count)return text_row(0);if(row<0)row=0;if((unsigned)row>=layout_count)row=layout_count-1;
    return layout[row];
}
static int caret_row(){
    ensure_layout();unsigned first=0,last=layout_count;
    while(first+1<last){unsigned mid=(first+last)/2;if(layout[mid].start<=caret)first=mid;else last=mid;}
    return (int)first;
}
static int row_indent(TextRow line){
    if(!quill||page::source)return 0;
    int align=rich::pool->runs[rich::ids[line.start]].style.align;
    if(align<2)return 0;
    int used=0;
    for(unsigned i=line.start;i<line.end;++i)used+=advance(i,used);
    int space=text_width()-used;
    return space<0?0:align==2?space/2:space;
}
static int row_x(TextRow line,unsigned at){int x=0;for(unsigned i=line.start;i<at;++i)x+=advance(i,x);return x+row_indent(line);}
static unsigned row_position(TextRow line,int x){
    x-=row_indent(line);
    int offset=0;unsigned at=line.start;
    while(at<line.end){int width=advance(at,offset);if(width&&x<offset+(width+1)/2)break;offset+=width;++at;}
    // A soft boundary belongs to the following row; keep clicks on this row here.
    if(at==line.end&&line.next==line.end&&line.end<length&&at>line.start)--at;
    return quill?page::skip_close(at):at;
}
static void reveal(){
    int row=caret_row();
    if(row<top_line)top_line=row;if(row>=top_line+rows())top_line=row-rows()+1;
    dirty=true;
}
static void clear_history(){fmt::picker.close();fmt::open=false;history_start=history_count=history_at=0;edit_group=SEPARATE;revision=saved_revision=++next_revision;modified=false;}
static bool snapshot(EditKind kind=SEPARATE){
    bool join=kind!=SEPARATE&&kind==edit_group&&history_at==history_count&&history_at&&
        caret==anchor&&caret==group_caret&&anchor==group_anchor&&frame-group_frame<=45;
    if(!join){
        auto& next=history[(history_start+history_at)%HISTORY_LIMIT];
        if(!next.text.ensure(length+1)||(quill&&!next.formats.ensure(length+1))){note("Not enough undo memory. Document kept.");return false;}
        history_count=history_at;
        if(history_count==HISTORY_LIMIT){history_start=(history_start+1)%HISTORY_LIMIT;--history_count;--history_at;}
        auto& state=history[(history_start+history_at)%HISTORY_LIMIT];
        if(quill)memcpy(state.formats,rich::ids,2*(length+1));
        memcpy(state.text,text,length+1);state.length=length;state.caret=caret;state.anchor=anchor;state.revision=revision;
        ++history_at;history_count=history_at;
    }
    edit_group=kind;
    return true;
}
static void finish_edit(){revision=++next_revision;modified=revision!=saved_revision;group_frame=frame;group_caret=caret;group_anchor=anchor;reveal();}
static void restore_history(bool redo){
    edit_group=SEPARATE;
    if(redo?history_at==history_count:!history_at)return;
    auto& state=history[(history_start+(redo?history_at:history_at-1))%HISTORY_LIMIT];
    if(!state.text.ensure(length+1)||(quill&&!state.formats.ensure(length+1))){note("Not enough undo memory. Document kept.");return;}
    if(quill){
        rich::pending=CAP+1;
        memcpy(rich::temp,rich::ids,2*(length+1));
        memcpy(rich::ids,state.formats,2*(state.length+1));
        memcpy(state.formats,rich::temp,2*(length+1));
    }
    memcpy(staging,text,length+1);unsigned old_length=length,old_caret=caret,old_anchor=anchor;uint64_t old_revision=revision;
    invalidate_layout();memcpy(text,state.text,state.length+1);length=state.length;caret=state.caret;anchor=state.anchor;revision=state.revision;
    memcpy(state.text,staging,old_length+1);state.length=old_length;state.caret=old_caret;state.anchor=old_anchor;state.revision=old_revision;
    if(redo)++history_at;else --history_at;modified=revision!=saved_revision;reveal();note(redo?"Redo.":"Undo.");
}
static bool same_bytes(const char* a,const char* b,unsigned count){for(unsigned i=0;i<count;++i)if(a[i]!=b[i])return false;return true;}
static void replace_range(unsigned first,unsigned last,const char* value,unsigned count,EditKind kind=SEPARATE){
    if(length-(last-first)+count>CAP){note("Document limit is 64 KiB.");return;}
    if(count==last-first&&same_bytes(text+first,value,count))return;
    if(!snapshot(kind))return;
    invalidate_layout(first);
    if(quill)rich::shift(first,last,count);
    if(count>last-first){for(unsigned i=length+1;i>last;--i)text[i-1-(last-first)+count]=text[i-1];}
    else {for(unsigned i=last;i<=length;++i)text[first+count+i-last]=text[i];}
    for(unsigned i=0;i<count;++i)text[first+i]=value[i];
    length=length-(last-first)+count;caret=anchor=first+count;finish_edit();
}
static void insert(const char* value,unsigned count,EditKind kind=SEPARATE){replace_range(low(),high(),value,count,kind);}
static bool search_modal(){return modal==FIND_TEXT||modal==REPLACE_TEXT||modal==GOTO_LINE;}
static unsigned folded(unsigned char c){return !match_case&&c>='A'&&c<='Z'?c+32:c;}
static bool match_at(unsigned at){
    unsigned n=native_length(find_text);if(!n||at>length||n>length-at)return false;
    for(unsigned i=0;i<n;++i)if(folded(text[at+i])!=folded(find_text[i]))return false;return true;
}
static bool find_next(bool backwards=false){
    edit_group=SEPARATE;
    unsigned n=native_length(find_text);if(!n){note("Enter text to find.");return false;}
    unsigned start=backwards?low():high();
    for(unsigned step=0;step<=length;++step){
        unsigned at=backwards?(start+length-step)%(length+1):(start+step)%(length+1);
        if(match_at(at)){anchor=at;caret=at+n;reveal();note("Match selected.");return true;}
    }
    note("Text not found.");return false;
}
static void replace_once(){
    if(high()-low()==native_length(find_text)&&match_at(low())){
        unsigned old_length=length,first=low(),last=high(),n=native_length(replace_text);
        if(old_length-(last-first)+n>CAP){note("Replacement exceeds the 64 KiB limit.");return;}
        insert(replace_text,n);
    }
    find_next();
}
static void replace_all(){
    unsigned n=native_length(find_text),replacement=native_length(replace_text),out=0,count=0;
    if(!n){note("Enter text to find.");return;}
    for(unsigned at=0;at<length;){bool matches=match_at(at);unsigned bytes=matches?replacement:1;
        if(bytes>CAP-out){note("Replacement exceeds the 64 KiB limit. Document kept.");return;}
        if(quill)for(unsigned j=0;j<bytes;++j)rich::temp[out+j]=rich::ids[at];
        if(matches){memcpy(staging+out,replace_text,bytes);at+=n;++count;}
        else staging[out]=text[at++];out+=bytes;
    }
    if(!count){note("Text not found.");return;}
    staging[out]=0;if(out==length&&same_bytes(staging,text,out)){note("Replacement made no changes.");return;}
    if(!snapshot())return;invalidate_layout();memcpy(text,staging,out+1);length=out;
    if(quill){rich::temp[out]=0;memcpy(rich::ids,rich::temp,2*(out+1));rich::pending=CAP+1;}
    caret=anchor=0;finish_edit();char number[24],summary[80]="Replaced ";native_number(count,number);
    unsigned at=native_length(summary);native_copy(summary+at,sizeof(summary)-at,number);
    at=native_length(summary);native_copy(summary+at,sizeof(summary)-at," occurrence(s).");note(summary);
}
static void go_to_line(){
    unsigned target=0;
    for(const char* p=line_field;*p;++p){if(*p<'0'||*p>'9'||target>CAP){note("Enter a valid line number.");return;}target=target*10+*p-'0';}
    if(!target){note("Line numbers start at 1.");return;}
    unsigned at=0,line=1;while(at<length&&line<target)if(text[at++]=='\n')++line;
    if(line!=target){note("That line does not exist.");return;}
    caret=anchor=at;modal=NORMAL;reveal();note("Moved to line.");
}
static void open_search(Modal kind){
    menu=-1;modal=kind;search_focus=0;dialog_replace=true;
    if(kind==GOTO_LINE){native_number(row_at(caret_row()).number,line_field);line_input={};}
    else if(high()>low()&&high()-low()<sizeof(find_text)){
        bool single=true;for(unsigned i=low();i<high();++i)if(text[i]=='\n'||text[i]=='\r')single=false;
        if(single){memcpy(find_text,text+low(),high()-low());find_text[high()-low()]=0;}
    }
    find_input={};replace_input={};dirty=true;
}
#ifdef WYZAR_QUILL
#include "quill_docx.h"
#endif
static bool load(const char* candidate){
#ifdef WYZAR_QUILL
    if(tool_extension(candidate,".docx")){
        unsigned size=0;
        if(!word::open(candidate,staging,size)){
            note("Cannot read DOCX. Check file, ASCII text and size limits.");return false;
        }
        invalidate_layout();memcpy(text,staging,size+1);length=size;caret=anchor=0;
        native_copy(path,sizeof(path),candidate);top_line=0;clear_history();
        note(word::protected_path[0]?"Complex DOCX. Save As exports text and basic styles only.":"Word document opened.");
        return true;
    }
#endif
    if(candidate[0]!='/'){note("Enter an absolute file path, such as /home/notes.txt.");return false;}
    file_info info{};
    if(sys_stat(candidate,&info)!=0||info.type!=1){note("Cannot open that file.");return false;}
    if(info.size>CAP){note("File exceeds the 64 KiB document limit.");return false;}
    uint64_t fd=sys_open(candidate,0);if(fd==(uint64_t)-1){note("Cannot read that file.");return false;}
    unsigned done=0;bool ok=true;
    while(done<info.size){uint64_t n=sys_read(fd,staging+done,info.size-done);if(!n||n>info.size-done){ok=false;break;}done+=(unsigned)n;}
    sys_close(fd);
    if(!ok){note("Read failed. Current document was kept.");return false;}
    for(unsigned i=0;i<done;++i){unsigned char c=staging[i];
        if((c<32&&c!='\n'&&c!='\r'&&c!='\t')||c>126){note("Only ASCII text is supported; this file was left unchanged.");return false;}}
#ifdef WYZAR_QUILL
    word::reset();
#endif
    invalidate_layout();staging[done]=0;memcpy(text,staging,done+1);length=done;caret=anchor=0;
    native_copy(path,sizeof(path),candidate);top_line=0;clear_history();
    note(native_archive_copy(path)?"Archive copy: Save opens Save As; the ZIP stays unchanged.":"File opened.");return true;
}
static NativeSaveColors save_colors(){
    return quill?NativeSaveColors{paper::violet,paper::white}:NativeSaveColors{};
}
static void start_picker(bool saving,const char* initial){
    menu=-1;modal=saving?SAVE_PATH:OPEN_PATH;
    bool opened=saving?native_save_as(picker,initial,quill?".docx":nullptr,quill?".md":nullptr,save_colors()):picker.show(false,initial);
    if(!opened){modal=NORMAL;pending=NO_ACTION;note("Could not create the file browser window.");}
    dirty=true;
}
static void perform_pending(){
    Action action=pending;pending=NO_ACTION;modal=NORMAL;
    if(action==CLOSE_DOCUMENT)exiting=true;
    else if(action==NEW_DOCUMENT){
#ifdef WYZAR_QUILL
        word::reset();
#endif
        invalidate_layout();length=caret=anchor=0;text[0]=path[0]=0;clear_history();top_line=0;note("New document.");}
    else if(action==OPEN_DOCUMENT)start_picker(false,path[0]?path:"/home/");
    dirty=true;
}
static void request(Action action){picker.hide();menu=-1;pending=action;if(modified){modal=UNSAVED;message[0]=0;dirty=true;}else perform_pending();}
static bool save_to(const char* candidate){
    edit_group=SEPARATE;
    if(native_archive_copy(candidate)){note("Choose a permanent location for this archive copy.");if(picker.window)picker.tell(message);return false;}
    if(candidate[0]!='/'){note("Enter an absolute file path, such as /home/notes.txt.");return false;}
#ifdef WYZAR_QUILL
    if(!tool_extension(candidate,".docx")&&!tool_extension(candidate,".md")&&!tool_extension(candidate,".txt")){
        note("Choose .docx, .md or .txt.");if(picker.window)picker.tell(message);else {modal=NORMAL;pending=NO_ACTION;}
        return false;
    }
    if(word::protected_path[0]&&tool_equal(candidate,word::protected_path)){
        modal=NORMAL;pending=NO_ACTION;note("Choose another name to protect the original Word file.");return false;
    }
    bool written=tool_extension(candidate,".docx")?word::save(candidate,text,length):sys_replace(candidate,text,length)==0;
#else
    bool written=sys_replace(candidate,text,length)==0;
#endif
    if(!written){
        note("Save failed. Your edits are still in memory.");
        if(picker.window)picker.tell(message);
        else if(quill){modal=NORMAL;pending=NO_ACTION;}
        return false;
    }
    native_copy(path,sizeof(path),candidate);saved_revision=revision;modified=false;picker.hide();modal=NORMAL;note("Saved.");
    if(pending!=NO_ACTION)perform_pending();return true;
}
static void save(bool as=false){
#ifdef WYZAR_QUILL
    if(word::protected_path[0]&&tool_equal(path,word::protected_path)){
        start_picker(true,"/home/Export.docx");
        if(picker.window)picker.tell("Basic text and styles only. Choose another file.");
        return;
    }
#endif
    if(native_archive_copy(path)){
        const char* leaf=path;for(const char* p=path;*p;++p)if(*p=='/')leaf=p+1;
        native_copy(field,sizeof(field),"/home/");native_copy(field+6,sizeof(field)-6,leaf);start_picker(true,field);return;
    }
    if(!as&&path[0]){save_to(path);return;}
    native_copy(field,sizeof(field),path[0]?path:(quill?"/home/Untitled.docx":"/home/Untitled.txt"));start_picker(true,field);
}
static void submit_path(){
    if(modal==OPEN_PATH){if(load(field)){picker.hide();modal=NORMAL;pending=NO_ACTION;}else if(picker.window)picker.tell(message);}
    else if(modal==SAVE_PATH){file_info existing{};
        if(sys_stat(field,&existing)==0){if(existing.type!=1){note("That path is a folder.");if(picker.window)picker.tell(message);return;}picker.hide();modal=OVERWRITE;message[0]=0;dirty=true;}
        else save_to(field);}
}
static bool hit(int x,int y,int rx,int ry,int w,int h){return x>=rx&&x<rx+w&&y>=ry&&y<ry+h;}
static void button(int x,int y,int w,const char* label){surface.rounded(x,y,w,30,5,quill?paper::violet:0xff403451);surface.centered_text(x,y,w,30,label,0xffeeebf8,12);}
struct MenuItem {const char* label;const char* shortcut;uint32_t key;};
static const MenuItem file_menu[]={{"New","Ctrl+N",'n'},{"Open...","Ctrl+O",'o'},{"Save","Ctrl+S",'s'},
    {"Save As...","Ctrl+Shift+S",'S'},{"Exit","",0}};
static const MenuItem edit_menu[]={{"Undo","Ctrl+Z",'z'},{"Redo","Ctrl+Y",'y'},{"Cut","Ctrl+X",'x'},{"Copy","Ctrl+C",'c'},
    {"Paste","Ctrl+V",'v'},{"Delete","Del",0x1102},{"Select All","Ctrl+A",'a'},
    {"Find...","Ctrl+F",'f'},{"Find Next","F3",0x203d},{"Replace...","Ctrl+H",'h'},{"Go to Line...","Ctrl+G",'g'}};
static const MenuItem view_menu[]={{"Status Bar","",0},{"Line Numbers","",1},{"Show markup","",2},{"Format text...","",3}};
static const MenuItem help_menu[]={{(quill?"About Wyzar Quill":"About Notepad"),"",0}};
static int menu_count(){return menu==0?5:menu==1?11:menu==2?(quill?4:2):1;}
static int menu_row_height(){int h=(surface.h-(quill?paper::drop_y()+10:48))/menu_count();return h<18?18:h>30?30:h;}
static const MenuItem* menu_entries(){return menu==0?file_menu:menu==1?edit_menu:menu==2?view_menu:help_menu;}
static bool menu_enabled(int item){
    if(menu!=1)return true;if(item==0)return history_at>0;if(item==1)return history_at<history_count;
    if(item==2||item==3)return caret!=anchor;if(item==4)return native_clipboard_get(clip,sizeof(clip))>0;
    if(item==5)return caret!=anchor||caret<length;if(item==6)return length>0;return true;
}
static void key_event(uint32_t key,uint32_t mods);
static void menu_execute(){
    if(menu<0||!menu_enabled(menu_item))return;
    int current=menu;MenuItem command=menu_entries()[menu_item];menu=-1;dirty=true;
    if(current==0&&command.key==0)request(CLOSE_DOCUMENT);
    else if(current==2){if(command.key==3){fmt::open=true;return;}if(command.key==2){page::source=!page::source;invalidate_layout();}else if(command.key==1)show_line_numbers=!show_line_numbers;else show_status=!show_status;reveal();}
    else if(current==3){modal=ABOUT;dirty=true;}
    else if(command.key==0x1102)key_event(command.key,0);
    else key_event(command.key,command.key=='S'?3:1);
}
static int menu_x(){return quill?paper::menu_x+menu*paper::menu_w:4+menu*56;}
static int menu_y(){return quill?paper::drop_y():38;}
static int menu_at(int x,int y){
    if(quill)return paper::menu_at(x,y);
    return y>=2&&y<30&&x>=4&&x<228?(x-4)/56:-1;
}
static void render_menu(){
    const char* labels[]={"File","Edit","View","Help"};
    if(!quill)for(int i=0;i<4;++i){if(menu==i)surface.rect(4+i*56,2,56,28,0xff443454);surface.centered_text(4+i*56,2,56,28,labels[i],0xffeeebf8,14);}
    if(menu<0)return;
    int step=menu_row_height(),x=menu_x(),y=menu_y(),h=menu_count()*step+12;
    if(quill)paper::popup(surface,x,y-6,270,h);
    else {surface.rounded(x+3,35,270,h,5,0xff0d0b14);surface.rounded(x,32,270,h,5,0xff332a42);}
    for(int i=0;i<menu_count();++i){bool enabled=menu_enabled(i);
        if(i==menu_item&&enabled)surface.rounded(x+4,y+i*step,262,step,4,quill?paper::wash:0xff514063);
        uint32_t ink=enabled?(quill?paper::ink:0xffeeebf8):0xff82788f;
        const auto& item=menu_entries()[i];
        surface.text(x+24,y+i*step+(step-12)/2,item.label,ink,x+164,12);
        int shortcut=ui_text_width(ui_font_for_pixels(12),item.shortcut);
        surface.text(x+256-shortcut,y+i*step+(step-12)/2,item.shortcut,ink,x+262,12);
        if(menu==2&&i<3&&(i==0?show_status:i==1?show_line_numbers:page::source))surface.text(x+8,y+i*step+(step-12)/2,"*",quill?paper::violet:0xffc9b5ff,x+23,12);
    }
}
static void fit_tail(const char* value,char* output,int width){
    const UiFont* font=ui_font_for_pixels(12);
    if(ui_text_width(font,value)<=width){native_copy(output,260,value);return;}
    int dots=ui_text_width(font,"...");while(*value&&ui_text_width(font,value)+dots>width)++value;
    output[0]=output[1]=output[2]='.';native_copy(output+3,257,value);
}
// Retain visible bytes and selection bounds so moving the caret only repaints
// its old/new rows. Compare bytes directly, without relying on text hashes.
constexpr unsigned PAINT_ROWS=256;
struct PaintedRow {unsigned offset,count,selection_start,selection_end,cursor,number;};
static PaintedRow painted_rows[PAINT_ROWS];
static char painted_text[CAP+1],painted_path[256],painted_message[192];
static unsigned painted_count=0;
static uint32_t* painted_pixels=nullptr;
static int painted_width=0,painted_height=0;
static bool paint_valid=false,painted_status=false,painted_modified=false,painted_numbers=false;
static unsigned painted_caret=CAP+1,painted_line=0,painted_column=0;
static bool same_text(const char* a,const char* b){while(*a&&*a==*b){++a;++b;}return *a==*b;}
static unsigned row_selection(unsigned position,TextRow line){
    if(position<line.start)return 0;if(position>line.next)return line.next-line.start;return position-line.start;
}
static void render_position(int cursor_row){
    painted_line=row_at(cursor_row).number;painted_column=caret-line_start(caret)+1;
        char position[80]="Ln ",number[24];native_number(row_at(cursor_row).number,number);
        unsigned at=native_length(position);native_copy(position+at,sizeof(position)-at,number);
        at=native_length(position);native_copy(position+at,sizeof(position)-at,", Col ");
        native_number(caret-line_start(caret)+1,number);at=native_length(position);native_copy(position+at,sizeof(position)-at,number);
        int width=ui_text_width(ui_font_for_pixels(12),position);
        surface.rect(surface.w-180,surface.h-28,180,28,0xff222131);
        surface.text(surface.w-width-12,surface.h-22,position,0xffc9b5ff,surface.w-12,12);
}
#include "quill.h"
static void render_dialog(){
    if(modal==UNSAVED||modal==OVERWRITE){
        NativeSavePrompt(surface,save_colors(),modal==OVERWRITE).draw(surface,modal==OVERWRITE?field:path,message);
        return;
    }
    if(modal==ABOUT){int x=(surface.w-440)/2,y=(surface.h-174)/2;
        if(quill)paper::popup(surface,x,y,440,174);else surface.rounded(x,y,440,174,8,0xff393047);
        const char* title=quill?"About Wyzar Quill":"About Notepad";
        surface.text(x+18,y+16,title,quill?paper::ink:0xffeeebf8,x+422,18);
        surface.text(x+18,y+58,quill?"Wyzar Quill | Word and Markdown documents":"Notepad for WyzarOS",quill?paper::violet:0xffc9b5ff,x+422,12);
        surface.text(x+18,y+92,"ASCII text editor | 64 KiB documents",quill?paper::muted:0xffb9aecb,x+422,12);
        button(x+328,y+126,94,"OK");
    }
    if(search_modal()){
        int x=(surface.w-440)/2,y=(surface.h-224)/2;
        if(quill)paper::popup(surface,x,y,440,224);else surface.rounded(x,y,440,224,8,0xff393047);
        surface.text(x+18,y+14,modal==GOTO_LINE?"Go to line":modal==REPLACE_TEXT?"Find and replace":"Find",quill?paper::ink:0xffeeebf8,x+420,18);
        surface.text(x+18,y+52,modal==GOTO_LINE?"Line":"Find",quill?paper::muted:0xffb9aecb,x+85,12);
        surface.rect(x+90,y+48,332,26,quill?paper::wash:0xff14121e);
        if(modal==GOTO_LINE)line_input.draw(surface,x+96,y+52,x+416,line_field,dialog_replace,12,quill?paper::ink:0xffeeebf8,quill?paper::wash:0xff14121e,0,quill);
        else {find_input.draw(surface,x+96,y+52,x+416,find_text,dialog_replace&&search_focus==0,12,quill?paper::ink:0xffeeebf8,quill?paper::wash:0xff14121e,0,quill);}
        if(modal==REPLACE_TEXT){surface.text(x+18,y+92,"Replace",quill?paper::muted:0xffb9aecb,x+85,12);
            surface.rect(x+90,y+88,332,26,quill?paper::wash:0xff14121e);
            replace_input.draw(surface,x+96,y+92,x+416,replace_text,dialog_replace&&search_focus==1,12,quill?paper::ink:0xffeeebf8,quill?paper::wash:0xff14121e,0,quill);}
        if(modal!=GOTO_LINE)surface.text(x+18,y+128,match_case?"[x] Match case (Alt+C)":"[ ] Match case (Alt+C)",quill?paper::violet:0xffc9b5ff,x+420,12);
        surface.text(x+18,y+153,message,quill?paper::muted:0xffb9aecb,x+420,12);
        button(x+18,y+182,76,"Close");
        if(modal==REPLACE_TEXT){button(x+104,y+182,96,"Replace");button(x+210,y+182,100,"Replace all");}
        button(x+320,y+182,102,modal==GOTO_LINE?"Go":"Find next");
    }
}
static void render(){
    if(preview){render_preview();return;}
    if(quill){
        // Pointer damage can expose the mapped canvas at any point during
        // layout. Only copy finished pixels, never the intermediate page clear.
        static NativeBuffer<uint32_t,4096ull*4096> page_pixels;
        auto* canvas=surface.pixels;
        uint64_t count=(uint64_t)surface.w*surface.h;
        if(page_pixels.ensure(count,false))surface.pixels=page_pixels.data;
        draw_page();render_dialog();
        if(surface.pixels!=canvas){
            memcpy(canvas,surface.pixels,count*sizeof(*canvas));
            surface.pixels=canvas;
        }
        native_call(201,window_id);dirty=false;return;
    }
    bool full=!paint_valid||painted_pixels!=surface.pixels||painted_width!=surface.w||painted_height!=surface.h||
        painted_status!=show_status||painted_numbers!=show_line_numbers||modal!=NORMAL||menu>=0||(unsigned)rows()>PAINT_ROWS;
    bool chrome=full||painted_modified!=modified||!same_text(painted_path,path)||!same_text(painted_message,message);
    if(full)surface.rect(0,0,surface.w,surface.h,0xff1a1925);
    if(chrome){surface.rect(0,0,surface.w,34,0xff222131);
        const char* name=path[0]?path:"Untitled";for(const char* p=name;*p;++p)if(*p=='/')name=p+1;
        char caption[260];fit_tail(name,caption,surface.w-280);
        int caption_width=ui_text_width(ui_font_for_pixels(12),caption);
        surface.text(surface.w-16-caption_width,9,caption,0xffb9aecb,surface.w-16,12);
        if(modified)surface.text(surface.w-30-caption_width,9,"*",0xffe9bd70,surface.w-16,12);
    }
    TextRow line=row_at(top_line);unsigned visible_start=line.start,visible_end=visible_start;
    int cursor_row=caret_row();unsigned new_count=0;
    for(int r=0;r<rows();++r){int x=0,y=edit_top()+r*LINE_HEIGHT;
        bool exists=(unsigned)(top_line+r)<layout_count;
        PaintedRow next={line.start-visible_start,exists?line.next-line.start:0,
            row_selection(low(),line),row_selection(high(),line),
            exists&&cursor_row==top_line+r&&modal==NORMAL&&menu<0?caret-line.start:CAP+1,line.number};
        bool changed=full||(unsigned)r>=painted_count;
        if(!changed){const PaintedRow& old=painted_rows[r];
            changed=old.number!=next.number||old.count!=next.count||old.selection_start!=next.selection_start||old.selection_end!=next.selection_end||
                old.cursor!=next.cursor||next.cursor!=CAP+1;
            for(unsigned i=0;!changed&&i<next.count;++i)changed=painted_text[old.offset+i]!=text[line.start+i];
        }
        if((unsigned)r<PAINT_ROWS)painted_rows[r]=next;
        ++new_count;if(exists)visible_end=line.next;
        if(changed){
            surface.rect(0,y,surface.w,LINE_HEIGHT,0xff1a1925);
            if(exists){
                if(show_line_numbers){surface.rect(0,y,64,LINE_HEIGHT,0xff222131);
                    if(line.start==0||text[line.start-1]=='\n'){char number[24];native_number(line.number,number);
                        surface.text(60-ui_text_width(ui_font_for_pixels(12),number),y+5,number,0xff968ba8,62,12);}}
                for(unsigned i=line.start;i<=line.end;++i){int width=i<line.end?advance(i,x):4;
                    if(i>=low()&&i<high()&&(i<line.end||line.next>line.end))surface.rect(edit_left()+x,y,width,LINE_HEIGHT,0xff574274);
                    if(i<line.end&&text[i]!='\t'&&text[i]!='\r'){char glyph[2]={text[i],0};
                        surface.text(edit_left()+x,y+2,glyph,0xffeeebf8,surface.w-EDIT_LEFT,EDIT_SIZE);}
                    x+=width;
                }
                if(cursor_row==top_line+r&&modal==NORMAL&&menu<0)
                    text_cursor.draw(surface,edit_left()+row_x(line,caret),y+2,ui_font_for_pixels(EDIT_SIZE)->height);
            }
            if(!full)native_call(204,window_id,0,y,surface.w,LINE_HEIGHT);
        }
        if(line.end<length)line=row_at(top_line+r+1);else line={length,length,length};
    }
    if(chrome){if(show_status){surface.rect(0,surface.h-28,surface.w,28,0xff222131);
        surface.text(12,surface.h-22,message,0xffb9aecb,surface.w-184,12);
        render_position(cursor_row);}
        render_menu();
        if(!full){native_call(204,window_id,0,0,surface.w,34);
            if(show_status)native_call(204,window_id,0,surface.h-28,surface.w,28);}
    }
    if(!chrome&&show_status&&(painted_line!=row_at(cursor_row).number||painted_column!=caret-line_start(caret)+1)){render_position(cursor_row);
        native_call(204,window_id,surface.w-180,surface.h-28,180,28);}
    render_dialog();
    if(full)native_call(201,window_id);
    painted_count=new_count;memcpy(painted_text,text+visible_start,visible_end-visible_start);
    native_copy(painted_path,sizeof(painted_path),path);native_copy(painted_message,sizeof(painted_message),message);
    painted_pixels=surface.pixels;painted_width=surface.w;painted_height=surface.h;
    painted_status=show_status;painted_modified=modified;painted_numbers=show_line_numbers;painted_caret=caret;
    paint_valid=modal==NORMAL&&menu<0&&(unsigned)rows()<=PAINT_ROWS;dirty=false;
}
static void cancel(){
    if(modal==OVERWRITE){start_picker(true,field);return;}
    picker.hide();modal=NORMAL;pending=NO_ACTION;dirty=true;
}
static void picker_event(const NativeEvent& event){
    auto result=picker.event(event,frame);
    if(result==NativeFileDialog::CANCEL)cancel();
    else if(result==NativeFileDialog::ACCEPT){native_copy(field,sizeof(field),picker.result);submit_path();}
}
static void save_choice(NativeSavePrompt::Choice choice){
    if(choice==NativeSavePrompt::Save){if(modal==OVERWRITE)save_to(field);else save();}
    else if(choice==NativeSavePrompt::Discard)perform_pending();
    else if(choice==NativeSavePrompt::Cancel)cancel();
}
static void key_event(uint32_t key,uint32_t mods){
    text_cursor.reset(frame);dirty=true;
    bool ctrl=mods&1,shift=mods&2;
    if(preview){
        if(key==0x1041||key==WIN_KEY_PAGE_UP)scroll_preview(key==0x1041?-1:-rows());
        else if(key==0x1042||key==WIN_KEY_PAGE_DOWN)scroll_preview(key==0x1042?1:rows());
        else if(key==27||(ctrl&&(key=='p'||key=='P')))toggle_preview();
        else if(ctrl&&(key=='s'||key=='S')){toggle_preview();save(shift);}
        return;
    }
    if(quill&&ctrl&&modal==NORMAL&&menu<0){
        if(key=='b'||key=='B'){format_text(2);return;}
        if(key=='i'||key=='I'){format_text(5);return;}
        if(key=='u'||key=='U'){format_text(6);return;}
        if(key=='p'||key=='P'){toggle_preview();return;}
    }
    bool grouped_key=!ctrl&&modal==NORMAL&&menu<0&&(key==8||key==127||key==0x1102||(key>=32&&key<=126));
    if(!grouped_key)edit_group=SEPARATE;
    if(modal==NORMAL&&(mods&4)){
        if(key=='f'||key=='F')menu=0;else if(key=='e'||key=='E')menu=1;else if(key=='v'||key=='V')menu=2;else if(key=='h'||key=='H')menu=3;
        else return;menu_item=0;dirty=true;return;
    }
    if(modal==NORMAL&&menu>=0){
        if(key==27)menu=-1;
        else if(key==0x1042||(key==9&&!shift))menu_item=(menu_item+1)%menu_count();
        else if(key==0x1041||(key==9&&shift))menu_item=(menu_item+menu_count()-1)%menu_count();
        else if(key==0x1043||key==0x1044){menu=(menu+(key==0x1043?1:3))%4;menu_item=0;}
        else if(key=='\n'||key=='\r'||key==' ')menu_execute();
        else if(ctrl){menu=-1;key_event(key,mods);}dirty=true;return;
    }
    if(modal==OPEN_PATH||modal==SAVE_PATH){picker_event({5,0,0,key,mods,0});return;}
    if(search_modal()){
        if(key==27){cancel();return;}
        if(modal!=GOTO_LINE&&(mods&4)&&(key=='c'||key=='C')){match_case=!match_case;return;}
        if(key=='\t'&&modal==REPLACE_TEXT){search_focus^=1;dialog_replace=true;return;}
        if(key=='\r'||key=='\n'){if(modal==GOTO_LINE)go_to_line();else find_next(shift);return;}
        if(ctrl&&(key=='v'||key=='V')){int64_t n=native_clipboard_get(clip,sizeof(clip));
            if(n>0&&n<256){bool valid=true;for(int64_t i=0;i<n;++i)if((unsigned char)clip[i]<32||(unsigned char)clip[i]>126)valid=false;
                if(valid){if(modal==GOTO_LINE)line_input.insert(line_field,sizeof(line_field),clip,n,dialog_replace,frame);
                    else if(search_focus)replace_input.insert(replace_text,sizeof(replace_text),clip,n,dialog_replace,frame);
                    else find_input.insert(find_text,sizeof(find_text),clip,n,dialog_replace,frame);}}return;}
        if(modal==GOTO_LINE)line_input.key(line_field,sizeof(line_field),key,dialog_replace,frame,mods);
        else if(search_focus)replace_input.key(replace_text,sizeof(replace_text),key,dialog_replace,frame,mods);
        else find_input.key(find_text,sizeof(find_text),key,dialog_replace,frame,mods);
        return;
    }
    if(modal==UNSAVED||modal==OVERWRITE){dirty=true;save_choice(NativeSavePrompt::navigate(key,mods,modal==OVERWRITE));return;}
    if(modal!=NORMAL){if(key==27){cancel();return;}
        if(modal==ABOUT){if(key=='\n'||key=='\r')cancel();return;}
        if(key=='\n'||key=='\r'){submit_path();return;}
        return;}
    if(key==0x203d){if(find_text[0])find_next(shift);else open_search(FIND_TEXT);return;}
    if(ctrl&&(key=='f'||key=='F')){open_search(FIND_TEXT);return;}
    if(ctrl&&(key=='h'||key=='H')){open_search(REPLACE_TEXT);return;}
    if(ctrl&&(key=='g'||key=='G')){open_search(GOTO_LINE);return;}
    if(key==WIN_KEY_PAGE_UP||key==WIN_KEY_PAGE_DOWN){int row=caret_row(),x=row_x(row_at(row),caret);
        int target=row+(key==WIN_KEY_PAGE_UP?-rows():rows());caret=row_position(row_at(target),x);if(!shift)anchor=caret;reveal();return;}
    if(ctrl&&key==0x1100){caret=0;if(!shift)anchor=caret;reveal();return;}
    if(ctrl&&key==0x1101){caret=length;if(!shift)anchor=caret;reveal();return;}
    if(ctrl&&(key==0x1043||key==0x1044)){
        caret=native_word_edge(text,length,caret,key==0x1043);
        if(!shift)anchor=caret;
        reveal();return;
    }
    if(ctrl){
        if(key=='s'||key=='S')save(shift);
        else if(key=='o'||key=='O')request(OPEN_DOCUMENT);
        else if(key=='n'||key=='N')request(NEW_DOCUMENT);
        else if(key=='a'||key=='A'){anchor=0;caret=length;reveal();}
        else if(key=='c'||key=='C'||key=='x'||key=='X'){unsigned n=high()-low();if(n){
            if(!native_clipboard_set(text+low(),n)){note("Could not copy text.");return;}if(key=='x'||key=='X')insert("",0);}}
        else if(key=='v'||key=='V'){int64_t n=native_clipboard_get(clip,sizeof(clip));if(n<0){note("Could not read clipboard text.");return;}
            for(int64_t i=0;i<n;++i){unsigned char c=clip[i];if((c<32&&c!='\n'&&c!='\r'&&c!='\t')||c>126){note("Clipboard contains unsupported text.");return;}}
            if(n)insert(clip,(unsigned)n);}
        else if(key=='z'||key=='Z')restore_history(shift);
        else if(key=='y'||key=='Y')restore_history(true);
        return;
    }
    unsigned target=caret;bool move=true;
    if(key==0x1044){if(!shift&&caret!=anchor)target=low();else if(target)--target;}
    else if(key==0x1043){if(!shift&&caret!=anchor)target=high();else if(target<length)++target;}
    else if(key==0x1041||key==0x1042){int row=caret_row();TextRow line=row_at(row);int x=row_x(line,caret);
        if(key==0x1041&&row)target=row_position(row_at(row-1),x);
        else if(key==0x1042&&line.end<length)target=row_position(row_at(row+1),x);}
    else if(key==0x1100)target=line_start(caret);
    else if(key==0x1101)target=line_end(caret);
    else move=false;
    if(move&&quill&&!page::source){
        // Travel one visible glyph at a time without stopping inside markup.
        ensure_layout();
        if(key==0x1043&&!shift&&caret!=anchor){
            while(target<length&&(page::style[target]&page::Closing))++target;
        }else if(key==0x1044&&!shift&&caret!=anchor){
            target=page::skip_open(target);
        }else if(key==0x1043&&target==caret+1){
            target=caret;
            while(target<length&&(page::style[target]&page::Hidden))++target;
            if(target<length)++target;
            target=page::skip_open(target);
        }else if(key==0x1044&&caret&&target==caret-1){
            target=caret;
            while(target&&(page::style[target-1]&page::Hidden))--target;
            if(target)--target;
            target=page::skip_close(target);
        }else if(key==0x1100)target=page::skip_open(target);
    }
    if(move){caret=target;if(!shift)anchor=caret;reveal();return;}
    if(quill&&!page::source&&caret==anchor&&(key=='\r'||key=='\n')){
        ensure_layout();
        while(caret<length&&(page::style[caret]&page::Closing))++caret;
        anchor=caret;
    }
    if(quill&&!page::source&&caret==anchor&&(key==8||key==127||key==0x1102)){
        ensure_layout();
        bool forward=key==0x1102;
        unsigned i=caret;
        if(!forward&&i&&page::style[i-1]&page::Hidden){
            unsigned start=line_start(i);
            if(i==page::skip_open(start)&&start<i&&(page::style[start]&(page::Title|page::Heading|page::Quote))){
                unsigned n=text[start+1]=='#'?3:2;
                replace_range(start,start+n,"",0);return;
            }
        }
        while(forward?i<length:i>0){
            unsigned at=forward?i:i-1;
            if(!(page::style[at]&page::Hidden)){
                replace_range(at,at+1,"",0,forward?DELETE_EDIT:BACKSPACE_EDIT);return;
            }
            if(forward)++i;else --i;
        }
        return;
    }
    if(key==8||key==127){if(caret!=anchor)insert("",0);else if(caret)replace_range(caret-1,caret,"",0,BACKSPACE_EDIT);}
    else if(key==0x1102){if(caret!=anchor)insert("",0);else if(caret<length)replace_range(caret,caret+1,"",0,DELETE_EDIT);}
    else if(key=='\r'||key=='\n')insert("\n",1);
    else if(key=='\t'||(key>=32&&key<=126)){char c=(char)key;insert(&c,1,key=='\t'||caret!=anchor?SEPARATE:TYPING);}
}
static void handle_event(const NativeEvent& e){
    if(e.type==1||e.type==4||e.type==8)edit_group=SEPARATE;
    if(e.type==7){preview=false;request(CLOSE_DOCUMENT);return;}
    if(e.type==8){if(native_accept_resize(window_id,surface)){paint_valid=false;reveal();}return;}
    if(quill&&modal==NORMAL&&menu<0&&!preview){
        if(fmt::keyboard(surface,quill_bar,e,rich_style(),[](fmt::Choice c){apply_rich(c);},
            [](unsigned k){if(k<7)format_text(k);else key_event(k,k=='S'?3:1);})){
            dirty=true;paint_valid=false;reveal();return;
        }
        if(fmt::picker.field>=0||e.type==1){
            fmt::Choice choice;
            if(fmt::picker.event(surface,e,rich_style(),false,choice)){
                if(choice.field>=0)apply_rich(choice);
                dirty=true;return;
            }
        }
        if(e.type==1&&e.key==1&&fmt::button(surface.w,e.x,e.y)){fmt::open=!fmt::open;dirty=true;return;}
        if(fmt::open){
            if(e.type==1&&e.key==1){
                auto c=fmt::panel(surface,false,rich_style(),e.x,e.y);
                if(c.field>=0)apply_rich(c);
                dirty=true;return;
            }
            if(e.type==5||e.type==7){fmt::open=false;dirty=true;if(e.key==27)return;}
        }
    }
    if(e.type==5){key_event(e.key,e.mods);return;}
    if(preview){
        if(e.type==4)scroll_preview(-3*e.delta);
        if(e.type==1&&e.key==1&&hit(e.x,e.y,12,6,110,30))toggle_preview();
        return;
    }
    if(e.type==2)selecting=false;
    if(quill&&e.type==3&&modal==NORMAL&&menu<0){
        if(selecting){
            int r=(e.y-edit_top())/LINE_HEIGHT;
            if(r<0)r=0;if(r>=rows())r=rows()-1;
            caret=row_position(row_at(top_line+r),e.x-edit_left());text_cursor.reset(frame);reveal();
        }else{
            int next=quill_bar.hit(surface,surface.w,e.x,e.y);
            if(next!=quill_bar.hover){quill_bar.hover=next;paint_valid=false;dirty=true;}
        }
        return;
    }
    if(e.type==3&&modal==NORMAL&&menu>=0){
        if(menu_at(e.x,e.y)>=0){int next=menu_at(e.x,e.y);if(menu!=next){menu=next;menu_item=0;dirty=true;}}
        else if(hit(e.x,e.y,menu_x(),menu_y(),270,menu_count()*menu_row_height())){int next=(e.y-menu_y())/menu_row_height();if(next!=menu_item){menu_item=next;dirty=true;}}return;}
    if(e.type==4&&modal==NORMAL){top_line-=e.delta*3;if(top_line<0)top_line=0;
        ensure_layout();int lines=(int)layout_count-1;
        if(top_line>lines)top_line=lines;dirty=true;return;}
    if(e.type!=1||e.key!=1)return;
    if(modal==OPEN_PATH||modal==SAVE_PATH)return;
    if(search_modal()){
        int x=(surface.w-440)/2,y=(surface.h-224)/2;
        if(hit(e.x,e.y,x+18,y+182,76,30))cancel();
        else if(hit(e.x,e.y,x+320,y+182,102,30)){if(modal==GOTO_LINE)go_to_line();else find_next();}
        else if(modal==REPLACE_TEXT&&hit(e.x,e.y,x+104,y+182,96,30))replace_once();
        else if(modal==REPLACE_TEXT&&hit(e.x,e.y,x+210,y+182,100,30))replace_all();
        else if(modal!=GOTO_LINE&&hit(e.x,e.y,x+18,y+122,280,24))match_case=!match_case;
        else if(hit(e.x,e.y,x+90,y+48,332,26)){
            if(modal==GOTO_LINE)line_input.click(line_field,dialog_replace,e.x-x-96,12,frame,true,e.mods);
            else {bool focused=search_focus==0;search_focus=0;find_input.click(find_text,dialog_replace,e.x-x-96,12,frame,focused,e.mods);}}
        else if(modal==REPLACE_TEXT&&hit(e.x,e.y,x+90,y+88,332,26)){bool focused=search_focus==1;search_focus=1;
            replace_input.click(replace_text,dialog_replace,e.x-x-96,12,frame,focused,e.mods);}
        dirty=true;return;
    }
    if(modal==UNSAVED||modal==OVERWRITE){
        save_choice(NativeSavePrompt(surface,save_colors(),modal==OVERWRITE).click(e.x,e.y));return;
    }
    if(modal!=NORMAL){int x=(surface.w-440)/2,y=(surface.h-174)/2;
        if(hit(e.x,e.y,x+328,y+126,94,30))cancel();
        return;}
    if(menu_at(e.x,e.y)>=0){int next=menu_at(e.x,e.y);menu=menu==next?-1:next;menu_item=0;dirty=true;return;}
    if(menu>=0){int x=menu_x();if(hit(e.x,e.y,x,menu_y(),270,menu_count()*menu_row_height())){menu_item=(e.y-menu_y())/menu_row_height();menu_execute();}
        else {menu=-1;dirty=true;}return;}
    if(quill&&show_status&&e.y>=surface.h-28&&e.x>=surface.w-152){
        int d=e.x-surface.w;
        page::zoom=d<-105?(page::zoom?page::zoom-1:0):d>=-45?(page::zoom<2?page::zoom+1:2):1;
        invalidate_layout();reveal();return;
    }
    if(quill&&e.y<edit_top()){
        int item=quill_bar.hit(surface,surface.w,e.x,e.y);
        if(item==OfficeBar::toggle){
            paper::compact=!paper::compact;quill_bar.hover=-1;
            paint_valid=false;dirty=true;reveal();return;
        }
        if(item>=0){
            unsigned key=writing[item].key;
            if(key<7)format_text(key);else key_event(key,key=='S'?3:1);
        }
        return;
    }
    if(e.y>=edit_top()&&e.y<edit_top()+rows()*LINE_HEIGHT){int row=top_line+(e.y-edit_top())/LINE_HEIGHT;
        selecting=quill;caret=row_position(row_at(row),e.x-edit_left());if(!(e.mods&2))anchor=caret;text_cursor.reset(frame);reveal();}
}
#ifndef NATIVE_HOST_TEST
extern "C" void _start(){
    window_id=native_call(200,(uint64_t)(quill?"Wyzar Quill":"Notepad"),170,120,760,520);
    if(!window_id){native_call(60,1);for(;;){}}
    surface={(uint32_t*)native_call(203,window_id),760,520};
    if(!surface.pixels){native_call(60,1);for(;;){}}
    native_enable_resize(window_id,480,300,surface,quill);
    char document[256]{};if((int64_t)native_call(215,(uint64_t)document,sizeof(document))>0)load(document);
    while(!exiting){NativeEvent e{};unsigned n=0;while(n++<64&&native_call(205,window_id,(uint64_t)&e))handle_event(e);
        if(picker.window){n=0;while(n++<64&&picker.window&&native_call(205,picker.window,(uint64_t)&e))picker_event(e);}
        if(text_cursor.animate(surface,window_id,frame,!preview&&modal==NORMAL&&menu<0,dirty))dirty=true;
        if(search_modal()){
            dirty|=find_input.cursor.animate(surface,window_id,frame,modal!=GOTO_LINE&&!search_focus,dirty);
            dirty|=replace_input.cursor.animate(surface,window_id,frame,modal==REPLACE_TEXT&&search_focus,dirty);
            dirty|=line_input.cursor.animate(surface,window_id,frame,modal==GOTO_LINE,dirty);
        }
        if(picker.window)picker.tick(frame);
        if(dirty)render();if(picker.window&&picker.dirty)picker.render();++frame;native_call(35,16);}
    native_call(60,0);for(;;){}
}
#endif
