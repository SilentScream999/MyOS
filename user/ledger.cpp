#include "native_save_dialog.h"
#include "native_document.h"
#include "ledger.h"
#include "native_memory.h"
#include "office_format.h"

using namespace ledger;
static Sheet sheet,spare;
static Calculator calc;
static char csv[csv_limit],path[256],candidate[256];
static NativeSurface canvas;
static NativeFileDialog picker;
static NativeTextInput input;
static Cell draft;
static uint64_t window;
static unsigned frame;
static int selected,first_row,first_col;
static bool editing,replace_input,dirty=true,modified,done;
struct Delta { int index; uint16_t style; Cell value; };
struct Change { int index,tab,length; NativeBuffer<Delta,count> deltas; };
static int range_end=-1;
static bool dragging=false;
static constexpr OfficeCommand commands[]={
    {NativeIcon::NewFile,"New","New workbook (Ctrl+N)",'n'},
    {NativeIcon::Open,"Open","Open workbook (Ctrl+O)",'o'},
    {NativeIcon::Save,"Save","Save (Ctrl+S)",'s'},
    {NativeIcon::SaveAs,"Save as","Save As (Ctrl+Shift+S)",'S'},
    {NativeIcon::Undo,"Undo","Undo (Ctrl+Z)",'z',true},
    {NativeIcon::Redo,"Redo","Redo (Ctrl+Y)",'y'},
    {NativeIcon::Cut,"Cut","Cut cells (Ctrl+X)",'x',true},
    {NativeIcon::Copy,"Copy","Copy cells (Ctrl+C)",'c'},
    {NativeIcon::Paste,"Paste","Paste cells (Ctrl+V)",'v'},
    {NativeIcon::Sum,"Sum","Sum selected range or cells above",0,true},
    {NativeIcon::NarrowColumns,"Narrow","Narrower columns",1,true},
    {NativeIcon::WideColumns,"Widen","Wider columns",2}
};
static OfficeBar bar{commands,sizeof(commands)/sizeof(*commands),true};
static Change history[64];
static int history_start,history_size,history_pos,saved_pos;
static const char* message="Enter to edit   |   Tab to move   |   Try =SUM(A1:A5)";
enum Action { None,NewSheet,Open,Close };
enum Mode { Grid,Opening,Saving,Discard,Overwrite };
static Action pending;
static Mode mode;
constexpr int left=48,rh=26;
static int sheet_top(){return paper::bottom(canvas.w)+34+rh;}
static int cw=104;
constexpr uint32_t ink=paper::ink,muted=paper::muted,accent=paper::teal;

static int clamp(int n,int limit){return n<0?0:n>limit?limit:n;}
static int visible_rows(){return clamp((canvas.h-sheet_top()-34)/rh,rows);}
static int visible_cols(){return clamp((canvas.w-left)/cw,columns);}
static void note(const char* s){message=s;dirty=true;}
static void address(int index,char* out){
    out[0]='A'+index%columns;
    native_number(index/columns+1,out+1);
}
#include "ledger_xlsx.h"
static void reveal(){
    int r=selected/columns,c=selected%columns;
    if(first_row>r)first_row=r;
    if(first_col>c)first_col=c;
    if(first_row+visible_rows()<=r)first_row=r-visible_rows()+1;
    if(first_col+visible_cols()<=c)first_col=c-visible_cols()+1;
    first_row=clamp(first_row,rows-visible_rows());
    first_col=clamp(first_col,columns-visible_cols());
    dirty=true;
}
static void begin(bool replace=false){
    range_end=-1;native_copy(draft,capacity,sheet.cells[selected]);
    editing=true;replace_input=replace;input={};
    input.position=input.anchor=native_length(draft);
    input.cursor.reset(frame);
    reveal();
}
// Stage an entire rectangular edit before publishing it. Each undo entry
// stores only the cells that actually changed, swapped in place on redo.
static bool apply_cells(int start,int width,int height,const Sheet* data,const char* single=nullptr,bool format=false){
    int changed=0;
    for(int y=0;y<height;++y)for(int x=0;x<width;++x){
        int i=start+y*columns+x;
        auto value=format?sheet.cells[i]:single?single:data->cells[y*columns+x];
        auto style=format?data->styles[y*columns+x]:sheet.styles[i];
        if(style!=sheet.styles[i]||!tool_equal(sheet.cells[i],value))++changed;
    }
    if(!changed)return true;
    Change& change=history[(history_start+history_pos)%64];
    if(!change.deltas.ensure(changed,false)){note("Insufficient memory for undo. No cells changed.");return false;}
    if(saved_pos>history_pos)saved_pos=-1;
    if(history_pos==64){
        history_start=(history_start+1)%64;--history_pos;
        if(saved_pos>=0)--saved_pos;
    }
    change.index=start;change.tab=excel::tab;change.length=0;
    for(int y=0;y<height;++y)for(int x=0;x<width;++x){
        int i=start+y*columns+x;
        auto value=format?sheet.cells[i]:single?single:data->cells[y*columns+x];
        auto style=format?data->styles[y*columns+x]:sheet.styles[i];
        if(style==sheet.styles[i]&&tool_equal(sheet.cells[i],value))continue;
        Delta& delta=change.deltas[change.length++];
        delta.index=i;native_copy(delta.value,capacity,sheet.cells[i]);
        delta.style=sheet.styles[i];sheet.styles[i]=style;
        if(!format)native_copy(sheet.cells[i],capacity,value);
    }
    if(excel::book().size)excel::book().pages[excel::tab].changed=true;
    history_size=++history_pos;
    calc.reset(sheet);modified=history_pos!=saved_pos;
    note("Edited   |   Ctrl+S to save");return true;
}
static void commit(){
    if(!editing)return;
    editing=false;dirty=true;
    // A draft is kept even when the heap cannot grow the undo history.
    if(!apply_cells(selected,1,1,nullptr,draft)){
        native_copy(sheet.cells[selected],capacity,draft);
        history_pos=history_size=0;saved_pos=-1;modified=true;calc.reset(sheet);
        if(excel::book().size)excel::book().pages[excel::tab].changed=true;
        note("Cell edited. Not enough memory to keep undo history.");
    }
}
static void undo(bool redo){
    if(editing){editing=false;dirty=true;return;}
    if(redo?history_pos==history_size:history_pos==0)return;
    if(!redo)--history_pos;
    Change& change=history[(history_start+history_pos)%64];
    excel::select(change.tab);selected=change.index;
    if(excel::book().size)excel::book().pages[change.tab].changed=true;
    range_end=-1;
    for(int j=0;j<change.length;++j){
        auto& delta=change.deltas[j];
        auto old=sheet.styles[delta.index];sheet.styles[delta.index]=delta.style;delta.style=old;
        Cell tmp;
        native_copy(tmp,capacity,sheet.cells[delta.index]);
        native_copy(sheet.cells[delta.index],capacity,delta.value);
        native_copy(delta.value,capacity,tmp);
    }
    if(redo)++history_pos;
    modified=history_pos!=saved_pos;
    calc.reset(sheet);reveal();note(redo?"Redone.":"Undone.");
}
static void move(int dr,int dc){
    commit();
    range_end=-1;selected=clamp(selected/columns+dr,rows-1)*columns+clamp(selected%columns+dc,columns-1);
    reveal();
}
static void reset_sheet(){
    if(!excel::styles->size)excel::styles->reset();
    fmt::picker.close();fmt::open=false;
    range_end=-1;dragging=false;history_start=history_size=history_pos=saved_pos=0;
    selected=first_row=first_col=0;
    calc.reset(sheet);
    modified=editing=false;
    mode=Grid;dirty=true;
}
static bool load(const char* name){
    if(tool_extension(name,".xlsx")){
        if(!excel::open(name)){
            note("Cannot read XLSX. Check size, sheet limits, formulas and ASCII text.");return false;
        }
        native_copy(path,sizeof(path),name);reset_sheet();note("Excel workbook opened.");return true;
    }
    file_info info{};
    if(sys_stat(name,&info)||info.type!=1||info.size>csv_limit){
        note("Choose a CSV file up to 26 columns by 100 rows.");return false;
    }
    uint64_t fd=sys_open(name,0);
    if(fd==(uint64_t)-1){note("Cannot open file.");return false;}
    unsigned n=0;
    while(n<info.size){
        uint64_t got=sys_read(fd,csv+n,info.size-n);
        if(!got||got>info.size-n)break;
        n+=got;
    }
    sys_close(fd);
    if(n!=info.size||!spare.read(csv,n)){
        note("Invalid CSV. Use 100 x 26 or smaller, single-line ASCII, 63 bytes per cell.");return false;
    }
    excel::reset();memcpy(&sheet,&spare,sizeof(sheet));
    native_copy(path,sizeof(path),name);
    reset_sheet();note("Opened CSV.");
    return true;
}
static constexpr NativeSaveColors save_colors{paper::teal,paper::white};
static void browse(bool saving){
    mode=saving?Saving:Opening;
    const char* initial=path[0]&&!native_archive_copy(path)?path:saving?"/home/Workbook.xlsx":"/home/";
    bool opened=saving?native_save_as(picker,initial,".xlsx",".csv",save_colors):picker.show(false,initial);
    if(!opened){mode=Grid;pending=None;note("Cannot open file picker.");}
    dirty=true;
}
static void perform(){
    Action action=pending;pending=None;mode=Grid;dirty=true;
    if(action==Close)done=true;
    if(action==Open)browse(false);
    if(action==NewSheet){
        excel::reset();sheet.read("",0);path[0]=0;reset_sheet();note("New sheet.");
    }
}
static void request(Action action){
    commit();picker.hide();pending=action;
    if(modified){mode=Discard;dirty=true;}else perform();
}
static void write_file(const char* name){
    bool xlsx=tool_extension(name,".xlsx");
    if(!xlsx&&(!tool_extension(name,".csv")||excel::book().size>1)){
        note("Use .xlsx for workbooks or .csv for a single sheet.");
        if(picker.window)picker.tell(message);else {pending=None;mode=Grid;}
        return;
    }
    if(native_archive_copy(name)||!(xlsx?excel::save(name):sys_replace(name,csv,sheet.write(csv))==0)){
        note("Save failed. Edits kept. Choose another location.");
        if(picker.window)picker.tell(message);
        else {pending=None;mode=Grid;}
        return;
    }
    if(name!=path)native_copy(path,sizeof(path),name);
    picker.hide();saved_pos=history_pos;modified=false;note(xlsx?"Saved Excel workbook.":"Saved CSV.");perform();
}
static void save(bool as=false){
    commit();
    if(excel::book().size>1&&!tool_extension(path,".xlsx")){
        browse(true);
        if(picker.window&&tool_extension(picker.filename,".csv"))picker.change_format();
    }else if(as||!path[0]||native_archive_copy(path))browse(true);
    else write_file(path);
}
static void cancel(){
    picker.hide();mode=Grid;pending=None;editing=false;dirty=true;
}
static void picker_event(NativeEvent e){
    auto result=picker.event(e,frame);
    if(result==NativeFileDialog::CANCEL){cancel();return;}
    if(result!=NativeFileDialog::ACCEPT)return;
    native_copy(candidate,sizeof(candidate),picker.result);
    if(mode==Opening){
        if(load(candidate))picker.hide();else picker.tell(message);
    }else{
        file_info info{};
        if(sys_stat(candidate,&info)!=0)write_file(candidate);
        else if(info.type!=1)picker.tell("Choose a file name.");
        else {picker.hide();mode=Overwrite;dirty=true;}
    }
}
static void number(double v,char* out){
    uint64_t units=uint64_t((v<0?-v:v)*1000000+0.5);
    if(v<0&&units)*out++='-';
    native_number(units/1000000,out);
    if(units%1000000){
        out+=native_length(out);*out++='.';
        for(unsigned place=100000;place;place/=10)*out++='0'+units/place%10;
        while(out[-1]=='0')--out;
        *out=0;
    }
}
#include "ledger_range.h"
static fmt::Style cell_style(int i){return excel::styles->formats[sheet.styles[i]].style;}
static void format_range(fmt::Choice c){
    auto r=selection();
    for(int y=0;y<r.height;++y)for(int x=0;x<r.width;++x){
        int off=y*columns+x;
        int id=excel::styles->derive(sheet.styles[r.start+off],c);
        if(id<0){note("Too many different cell styles.");return;}
        spare.styles[off]=id;
    }
    if(apply_cells(r.start,r.width,r.height,&spare,nullptr,true))note("Formatted. Save as XLSX to keep styles.");
}
#include "ledger_view.h"
static void render(){
    int w=canvas.w,h=canvas.h;
    canvas.rect(0,0,w,h,paper::white);
    paper::header(canvas,path,modified,true,grid::menu);
    bar.layout(canvas,w,true);
    grid::formula();grid::table();grid::footer();fmt::picker.draw(canvas,cell_style(selected),true);grid::dropdown();
    fmt::focus_ring(canvas,bar);
    if(fmt::open)fmt::panel(canvas,true,cell_style(selected));
    if(mode==Discard||mode==Overwrite){
        NativeSavePrompt(canvas,save_colors,mode==Overwrite).draw(canvas,mode==Discard?path:candidate);
    }
    native_call(201,window);dirty=false;
}
static void key_event(uint32_t k,uint32_t mods){
    bool ctrl=mods&1,shift=mods&2;
    if(k==27){range_end=-1;cancel();return;}
    if(shift&&!editing&&k>=0x1041&&k<=0x1044){
        int i=range_end<0?selected:range_end;
        range_end=clamp(i/columns+(k==0x1041?-1:k==0x1042?1:0),rows-1)*columns+
                  clamp(i%columns+(k==0x1044?-1:k==0x1043?1:0),columns-1);
        int old=selected;selected=range_end;reveal();selected=old;return;
    }
    if(ctrl){
        if((k|32)=='b'||(k|32)=='i'||(k|32)=='u'){
            commit();
            int field=(k|32)=='b'?fmt::Weight:(k|32)=='i'?fmt::Slant:fmt::Under;
            format_range({field,!cell_style(selected).value(field)});return;
        }
        if(k=='z'||k=='Z'){undo(shift);return;}
        if(k=='y'||k=='Y'){undo(true);return;}
        if(k=='s'||k=='S'){save(shift);return;}
        if(k=='o'||k=='O'){request(Open);return;}
        if(k=='n'||k=='N'){request(NewSheet);return;}
        if(!editing&&(k=='c'||k=='C'||k=='x'||k=='X')){
            copy_range(k=='x'||k=='X');
            return;
        }
        if(k=='v'||k=='V'){
            if(!editing){
                int64_t size=native_clipboard_get(clipboard,sizeof(clipboard));
                if(size<=0||size>65536||!paste_range(clipboard,size))note("Paste a rectangular range that fits the sheet.");
                return;
            }
            char paste[capacity+1];
            int64_t n=native_clipboard_get(paste,sizeof(paste));
            if(n<=0||n>=capacity){note("Paste one cell of up to 63 characters.");return;}
            for(int i=0;i<n;++i)if(paste[i]<32||paste[i]>126){note("Paste single-line ASCII text.");return;}
            if(!editing)begin(true);
            if(!input.insert(draft,capacity,paste,n,replace_input,frame))note("Cell full.");
            return;
        }
    }
    if(k=='\r'||k=='\n'){if(editing)move(shift?-1:1,0);else begin();return;}
    if(k=='\t'){move(0,shift?-1:1);return;}
    if(k==0x1041||k==0x1042){move(k==0x1041?-1:1,0);return;}
    if(!editing){
        if(k==0x1043||k==0x1044){move(0,k==0x1043?1:-1);return;}
        if(k==8||k==127||k==0x1102){clear_range();return;}
        if(ctrl||k<32||k>126)return;
        begin(true);
    }
    if(!input.key(draft,capacity,k,replace_input,frame,mods)&&!ctrl&&k>=32&&k<=126)note("Cell full.");
}
static void command(unsigned key){
    grid::menu=grid::hot=bar.hover=-1;dirty=true;
    if(!grid::enabled(key))return;
    if(key==grid::FormatCells){commit();fmt::open=true;return;}
    if(key==grid::Add){
        commit();
        if(!excel::add_sheet()){note("Could not add a worksheet. Limit is 12.");return;}
        selected=0;range_end=-1;modified=true;saved_pos=-1;reveal();note("Added worksheet.");
    }else if(key==grid::Previous||key==grid::Next){
        commit();excel::select(excel::tab+(key==grid::Previous?-1:1));
        range_end=-1;selected=0;reveal();note("Worksheet selected.");
    }else if(key==grid::Gridlines)grid::lines=!grid::lines;
    else if(key==grid::Clear)key_event(0x1102,0);
    else if(!key)auto_sum();
    else if(key<=2||key==grid::ResetWidth){
        cw=key==grid::ResetWidth?104:cw+(key==1?-16:16);
        if(cw<72)cw=72;if(cw>232)cw=232;
        reveal();
    }else key_event(key,key=='S'?3:1);
}
static bool menu_event(const NativeEvent& e,bool click){
    int tab=paper::menu_at(e.x,e.y);
    if(click&&tab>=0){
        grid::menu=grid::menu==tab?-1:tab;
        bar.hover=grid::hot=-1;dirty=true;return true;
    }
    if(e.type==5&&e.mods==4){
        unsigned key=e.key|32;
        int next=key=='f'?0:key=='e'?1:key=='v'?2:key=='h'?3:-1;
        if(next>=0){grid::menu=next;grid::hot=0;dirty=true;return true;}
    }
    if(grid::menu<0)return false;
    int item=grid::item_at(e.x,e.y);
    if(e.type==3){
        if(tab>=0&&grid::menu!=tab){grid::menu=tab;dirty=true;}
        if(grid::hot!=item){grid::hot=item;dirty=true;}
    }else if(click){
        if(item>=0)command(grid::menus[grid::menu][item].command);
        else {grid::menu=-1;dirty=true;}
    }else if(e.type==5){
        int n=grid::sizes[grid::menu];dirty=true;
        if(e.key==27)grid::menu=-1;
        else if(e.key==0x1041||(e.key==9&&(e.mods&2)))grid::hot=grid::hot<=0?n-1:grid::hot-1;
        else if(e.key==0x1042||e.key==9)grid::hot=(grid::hot+1)%n;
        else if(e.key==0x1043||e.key==0x1044){
            grid::menu=(grid::menu+(e.key==0x1043?1:3))%4;grid::hot=0;
        }else if((e.key=='\n'||e.key=='\r'||e.key==' ')&&grid::hot>=0)command(grid::menus[grid::menu][grid::hot].command);
    }
    return true;
}
static void event(NativeEvent e){
    if(e.type==7){request(Close);return;}
    if(e.type==8){if(native_accept_resize(window,canvas))reveal();return;}
    if(picker.window)return;
    bool click=e.type==1&&e.key==1;
    if(mode!=Grid){
        NativeSavePrompt prompt(canvas,save_colors,mode==Overwrite);
        if(e.type==5)dirty=true;
        auto choice=click?prompt.click(e.x,e.y):e.type==5?prompt.navigate(e.key,e.mods,prompt.replacing):NativeSavePrompt::Wait;
        if(choice==NativeSavePrompt::Cancel)cancel();
        else if(choice==NativeSavePrompt::Discard)perform();
        else if(choice==NativeSavePrompt::Save){
            if(mode==Discard)save();else write_file(candidate);
        }
        return;
    }
    if(e.type==2)dragging=false;
    if(grid::menu<0){
        if(e.type==5&&e.key==0x203f)commit();
        if(fmt::keyboard(canvas,bar,e,cell_style(selected),[](fmt::Choice c){commit();format_range(c);},command)){
            dirty=true;reveal();return;
        }
    }
    if(grid::menu<0&&(fmt::picker.field>=0||click)){
        fmt::Choice choice;
        if(fmt::picker.event(canvas,e,cell_style(selected),true,choice)){
            commit();
            if(choice.field>=0)format_range(choice);
            dirty=true;return;
        }
    }
    if(grid::menu<0&&click&&fmt::button(canvas.w,e.x,e.y)){
        commit();fmt::open=!fmt::open;dirty=true;return;
    }
    if(fmt::open){
        if(click){
            auto c=fmt::panel(canvas,true,cell_style(selected),e.x,e.y);
            if(c.field>=0)format_range(c);
            dirty=true;return;
        }
        if(e.type==5){fmt::open=false;dirty=true;if(e.key==27)return;}
    }
    if(menu_event(e,click))return;
    const int top=sheet_top();
    if(e.type==3){
        int item=bar.hit(canvas,canvas.w,e.x,e.y);
        if(item!=bar.hover){bar.hover=item;dirty=true;}
        if(dragging&&e.x>=left&&e.y>=top&&(e.x-left)/cw<visible_cols()&&(e.y-top)/rh<visible_rows()){
            int next=(first_row+(e.y-top)/rh)*columns+first_col+(e.x-left)/cw;
            if(range_end!=next){range_end=next;dirty=true;}
        }
        return;
    }
    if(e.type==5){dirty=true;key_event(e.key,e.mods);return;}
    if(e.type==4){
        first_row=clamp(first_row-3*e.delta,rows-visible_rows());
        dirty=true;return;
    }
    if(!click)return;
    if(e.y>=canvas.h-34){
        if(e.x>=182&&e.x<282)command(grid::Add);
        else if(e.x>=8&&e.x<38)command(grid::Previous);
        else if(e.x>=148&&e.x<178)command(grid::Next);
        return;
    }
    if(e.y<paper::bottom(canvas.w)){
        int item=bar.hit(canvas,canvas.w,e.x,e.y);
        if(item==OfficeBar::toggle){
            paper::compact=!paper::compact;bar.hover=-1;reveal();
        }else if(item>=0)command(commands[item].key);
    }else if(e.y<top-rh&&e.x>=135){
        if(!editing)begin();
        input.click(draft,replace_input,e.x-143,14,frame,true,e.mods);dirty=true;
    }else if(e.x>=left&&e.y>=top&&first_col+(e.x-left)/cw<columns&&first_row+(e.y-top)/rh<rows){
        int next=(first_row+(e.y-top)/rh)*columns+first_col+(e.x-left)/cw;
        commit();
        if(e.mods&2){range_end=next;dirty=true;}
        else if(selected==next&&range_end<0)begin();
        else {range_end=-1;dragging=true;selected=next;reveal();}
    }
}
#ifndef NATIVE_HOST_TEST
extern "C" void _start(){
    window=native_call(200,(uint64_t)"Wyzar Ledger",110,90,792,540);
    canvas={(uint32_t*)native_call(203,window),792,540};
    if(!window||!canvas.pixels){native_call(60,1);for(;;){}}
    native_enable_resize(window,540,320,canvas,true);
    reset_sheet();
    if((int64_t)native_call(215,(uint64_t)candidate,sizeof(candidate))>0)load(candidate);
    while(!done){
        NativeEvent e{};
        for(int i=0;i<64&&native_call(205,window,(uint64_t)&e);++i)event(e);
        for(int i=0;i<64&&picker.window&&native_call(205,picker.window,(uint64_t)&e);++i)picker_event(e);
        dirty|=input.cursor.animate(canvas,window,frame,editing&&mode==Grid&&grid::menu<0,dirty);
        if(dirty)render();
        if(picker.window){picker.tick(frame);if(picker.dirty)picker.render();}
        ++frame;native_call(35,16);
    }
    native_call(60,0);for(;;){}
}
#endif
