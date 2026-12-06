// Native ZIP browser and bounded extraction into a newly created folder.
#include "native_file_dialog.h"
#include "zip_archive.h"
#include "archive_stream.h"
struct ZipExtraction {
    enum Stage { IDLE, ENTRY, READ, DECODE, CHECK, WRITE } stage=IDLE;
    ZipArchive* archive=nullptr;
    uint8_t compressed[32768]{};
    ArchiveInflater inflater;
    const uint8_t* pending=nullptr;
    unsigned input_at=0,input_count=0,consumed=0,decoded=0,pending_bytes=0,pending_written=0;
    bool stream_done=false;
    char root[256]{},target[256]{},temporary[256]{};
    unsigned index=0,read_bytes=0,written=0,completed=0,nonce=0,checked=0;
    uint32_t checksum=~0u;
    uint64_t done=0;int64_t fd=-1;bool cancelled=false,success=false;
    bool members[ZipArchive::max_entries]{};
    uint64_t total=0;
    unsigned member_count=0;
    const char* message="Choose a ZIP file to browse.";
    bool active()const{return stage!=IDLE;}
    void finish(const char* reason){
        if(fd>=0)sys_close(fd);fd=-1;
        if(temporary[0])sys_unlink(temporary);temporary[0]=0;
        stage=IDLE;message=reason;
    }
    void cancel(){if(active()){cancelled=true;finish("Cancelled. Completed files remain in the new folder.");}}
    bool directories(const char* value){
        char parent[256];tool_parent(value,parent);unsigned length=native_length(parent),base=native_length(root);
        for(unsigned i=base+1;i<=length;++i)if(parent[i]=='/'||!parent[i]){
            char c=parent[i];parent[i]=0;file_info info{};
            if(sys_stat(parent,&info)!=0){if(sys_mkdir(parent,0)!=0)return false;}
            else if(info.type!=2)return false;parent[i]=c;
        }
        return true;
    }
    bool begin(ZipArchive& zip,const char* destination,const bool* chosen=nullptr){
        if(active()||!zip.ready||!zip.unchanged())return false;
        total=0;member_count=0;
        for(unsigned i=0;i<zip.count;++i){members[i]=!chosen||chosen[i];if(members[i]){total+=zip.entries[i].size;++member_count;}}
        if(chosen&&!member_count){message="Select archive items to extract first.";return false;}
        file_info info{};char parent[256];
        if(!destination[0]||destination[0]!='/'||native_length(destination)>=256||sys_stat(destination,&info)!=0||info.type!=2){message="Choose an existing absolute destination folder.";return false;}
        // Normalize the parent before composing child paths; selected ZIP paths
        // themselves are never normalized, so traversal attempts are rejected.
        if(!NativeFileDialog::absolute("/",destination,parent)){message="Destination path is invalid.";return false;}
        const char* leaf=zip.path;for(const char* p=zip.path;*p;++p)if(*p=='/')leaf=p+1;
        char base[160]{};unsigned n=native_length(leaf);if(n>4&&tool_extension(leaf,".zip"))n-=4;
        if(!n||n>=sizeof(base))native_copy(base,sizeof(base),"Extracted archive");else {memcpy(base,leaf,n);base[n]=0;}
        if(!zip_path(base,false))native_copy(base,sizeof(base),"Extracted archive");
        bool created=false;
        for(unsigned attempt=0;attempt<100;++attempt){char name[192];native_copy(name,sizeof(name),base);
            if(attempt){unsigned at=native_length(name);name[at++]=' ';name[at++]='(';char number[24];native_number(attempt,number);
                native_copy(name+at,sizeof(name)-at,number);at=native_length(name);name[at++]=')';name[at]=0;}
            if(!tool_join(parent,name,root)){message="Destination path is too long.";return false;}
            // Preflight every final path before creating anything.
            for(unsigned i=0;i<zip.count;++i)if(members[i]&&!tool_join(root,zip.entries[i].name,target)){
                message="An extracted path would exceed 255 bytes.";root[0]=0;return false;}
            if(sys_stat(root,&info)==0)continue;
            if(sys_mkdir(root,0)==0){created=true;break;}
            message="Could not create the extraction folder.";root[0]=0;return false;
        }
        if(!created){message="No unused extraction folder name is available.";root[0]=0;return false;}
        archive=&zip;index=completed=read_bytes=written=0;done=0;cancelled=success=false;temporary[0]=0;stage=ENTRY;
        message="Extracting into a new folder...";return true;
    }
    bool create_temporary(){
        for(unsigned tries=0;tries<128;++tries){char name[80]=".wyzar-extract-",number[24];native_number(++nonce,number);
            unsigned n=native_length(name);native_copy(name+n,sizeof(name)-n,number);
            if(!tool_join(root,name,temporary)){finish("Temporary path is too long.");return false;}
            fd=(int64_t)sys_open(temporary,0xc1);if(fd>=0)return true;temporary[0]=0;
        }
        finish("Could not create an extraction temporary file.");return false;
    }
    void step(){
        if(!active())return;
        if(!archive->unchanged()){finish("Archive changed or storage was removed. Completed files remain.");return;}
        if(index==archive->count){success=true;finish("Extraction complete.");return;}
        if(!members[index]){++index;return;}
        auto& entry=archive->entries[index];
        if(stage==ENTRY){
            if(!tool_join(root,entry.name,target)||!directories(target)){finish("Cannot create an extracted parent folder.");return;}
            if(entry.directory){unsigned n=native_length(target);if(n&&target[n-1]=='/')target[n-1]=0;
                file_info info{};if(sys_stat(target,&info)==0){if(info.type!=2){finish("Destination conflicts with a file.");return;}}
                else if(sys_mkdir(target,0)!=0){finish("Could not create an extracted folder.");return;}
                ++index;++completed;return;}
            read_bytes=written=input_at=input_count=consumed=decoded=pending_bytes=pending_written=0;
            checksum=~0u;stream_done=false;inflater.reset();
            if(create_temporary())stage=READ;return;
        }
        if(stage==READ){
            unsigned bytes=entry.compressed-read_bytes;if(bytes>sizeof(compressed))bytes=sizeof(compressed);
            if(bytes&&!archive->read((uint64_t)entry.data_offset+read_bytes,compressed,bytes)){finish("Could not read compressed file data.");return;}
            read_bytes+=bytes;input_at=0;input_count=bytes;
            if(entry.method==0){pending=compressed;pending_bytes=bytes;pending_written=0;decoded+=bytes;
                checksum=zip_crc_update(checksum,pending,bytes);stream_done=read_bytes==entry.compressed;
                stage=bytes?WRITE:CHECK;
            }else stage=DECODE;
            return;
        }
        if(stage==DECODE){
            unsigned available=input_count-input_at,used=available,produced=0;
            int status=inflater.process(compressed+input_at,used,read_bytes<entry.compressed,pending,produced);
            input_at+=used;consumed+=used;
            if(status<0||produced>entry.size-decoded){finish("Invalid Deflate data or unpacked size exceeds its declaration.");return;}
            decoded+=produced;checksum=zip_crc_update(checksum,pending,produced);
            if(status==0){
                if(decoded!=entry.size||consumed!=entry.compressed){finish("ZIP stream length does not match its directory.");return;}
                stream_done=true;
            }else if(status==1&&input_at==input_count&&read_bytes==entry.compressed){finish("Deflate stream is truncated.");return;}
            else if(!used&&!produced&&input_at<input_count){finish("Deflate decoder could not make progress.");return;}
            pending_bytes=produced;pending_written=0;
            stage=produced?WRITE:stream_done?CHECK:input_at==input_count&&read_bytes<entry.compressed?READ:DECODE;
            return;
        }
        if(stage==WRITE){
            unsigned bytes=pending_bytes-pending_written;
            uint64_t n=sys_write(fd,(const char*)pending+pending_written,bytes);
            if(!n||n>bytes){finish("Write failed. Completed files remain; unfinished file removed.");return;}
            pending_written+=(unsigned)n;written+=(unsigned)n;done+=n;
            if(pending_written==pending_bytes)stage=stream_done?CHECK:entry.method==0?READ:
                input_at==input_count&&read_bytes<entry.compressed?READ:DECODE;
            return;
        }
        if(stage==CHECK){
            if(written!=entry.size||~checksum!=entry.crc){finish("Checksum failed. The damaged file was not extracted.");return;}
            if(native_call(74,fd)!=0){finish("Could not flush extracted file. Unfinished file removed.");return;}
            sys_close(fd);fd=-1;file_info existing{};
            if(!archive->unchanged()||sys_stat(target,&existing)==0||sys_rename(temporary,target)!=0){finish("Could not publish the extracted file. Completed files remain.");return;}
            temporary[0]=0;++index;++completed;stage=ENTRY;
        }
    }
};
#ifdef ARCHIVE_EXTRACT_DIALOG
static constexpr bool compact_mode=true;
#else
static constexpr bool compact_mode=false;
#endif
static ZipArchive archive;
static ZipExtraction extraction;
static NativeFileDialog picker;
static NativeSurface surface;
static uint64_t window_id;
static NativeTextInput destination_input;
static char archive_path_field[256];
static char destination[256]="/home",message[192]="Open a ZIP archive to browse its contents.";
static bool dirty=true,exiting=false,destination_focus=false,replace_field=true,open_when_done=true;
static unsigned frame=0;
static int selected=-1,scroll=0;
static void note(const char* text);
struct ArchiveRow {char name[256];bool directory;uint64_t size;};
static ArchiveRow rows[ZipArchive::max_entries];
static unsigned row_count=0;
static bool row_selection[ZipArchive::max_entries],extract_members[ZipArchive::max_entries],rows_ready=false;
static int selection_anchor=-1,last_click=-1;static unsigned last_click_frame=0;
static char archive_folder[256];
static uint64_t extraction_window=0;
static NativeSurface extraction_surface;
static bool popup_dispatch=false,close_extract_prompt=false,prompt_selection=false;
static bool dialog_mode(){return compact_mode||popup_dispatch;}
static unsigned chosen_rows(){unsigned count=0;for(unsigned i=0;i<row_count;++i)if(row_selection[i])++count;return count;}
static bool prefix(const char* value,const char* part){while(*part){if(*value++!=*part++)return false;}return true;}
static void rebuild_rows(){
    row_count=0;selected=selection_anchor=-1;scroll=0;last_click=-1;
    for(bool& selected:row_selection)selected=false;
    unsigned base=native_length(archive_folder);
    for(unsigned i=0;i<archive.count;++i){auto& entry=archive.entries[i];if(!prefix(entry.name,archive_folder)||!entry.name[base])continue;
        const char* leaf=entry.name+base;unsigned n=0;while(leaf[n]&&leaf[n]!='/')++n;
        bool directory=leaf[n]=='/';char name[256];memcpy(name,leaf,n);name[n]=0;
        bool exists=false;for(unsigned j=0;j<row_count;++j)if(tool_equal(rows[j].name,name)){exists=true;break;}if(exists)continue;
        ArchiveRow value{};native_copy(value.name,256,name);value.directory=directory;value.size=directory?0:entry.size;
        unsigned at=row_count++;
        while(at&&((directory&&!rows[at-1].directory)||(directory==rows[at-1].directory&&NativeFileDialog::compare(name,rows[at-1].name)<0))){rows[at]=rows[at-1];--at;}
        rows[at]=value;
    }
    rows_ready=true;dirty=true;
}
static void select_archive_row(int at,uint32_t mods){
    if(at<0||at>=(int)row_count)return;
    if((mods&2)&&selection_anchor>=0){if(!(mods&1))for(bool& chosen:row_selection)chosen=false;
        int first=at<selection_anchor?at:selection_anchor,last=at>selection_anchor?at:selection_anchor;
        for(int i=first;i<=last;++i)row_selection[i]=true;
    }else if(mods&1){row_selection[at]=!row_selection[at];selection_anchor=at;}
    else {for(bool& chosen:row_selection)chosen=false;row_selection[at]=true;selection_anchor=at;}
    selected=at;destination_focus=false;dirty=true;
}
static void enter_archive_row(){
    if(selected<0||selected>=(int)row_count)return;
    if(!rows[selected].directory){note("Use Extract selected to save this file outside the archive.");return;}
    unsigned base=native_length(archive_folder),n=native_length(rows[selected].name);
    if(base+n+1>=256)return;memcpy(archive_folder+base,rows[selected].name,n);archive_folder[base+n]='/';archive_folder[base+n+1]=0;
    rebuild_rows();
}
static void archive_up(){
    unsigned n=native_length(archive_folder);if(!n)return;
    archive_folder[--n]=0;while(n&&archive_folder[n-1]!='/')archive_folder[--n]=0;rebuild_rows();
}
static void choose_members(){
    for(bool& chosen:extract_members)chosen=false;
    unsigned base=native_length(archive_folder);
    for(unsigned i=0;i<archive.count;++i){const char* name=archive.entries[i].name;if(!prefix(name,archive_folder))continue;
        for(unsigned j=0;j<row_count;++j)if(row_selection[j]){unsigned n=native_length(rows[j].name);
            if(prefix(name+base,rows[j].name)&&(!name[base+n]||(rows[j].directory&&name[base+n]=='/'))){extract_members[i]=true;break;}}
    }
}
static void begin_selected_extract(){
    if(!archive.ready||!chosen_rows()||extraction_window||extraction.active())return;
    choose_members();extraction_window=native_call(200,(uint64_t)"Extract selected ZIP items",180,140,540,280);
    if(!extraction_window||extraction_window==(uint64_t)-1){extraction_window=0;note("Could not open the extraction dialog.");return;}
    extraction_surface={(uint32_t*)native_call(203,extraction_window),540,280};
    if(!extraction_surface.pixels||extraction_surface.pixels==(uint32_t*)-1){native_call(202,extraction_window);extraction_window=0;return;}
    prompt_selection=true;close_extract_prompt=false;destination_focus=false;extraction.done=0;extraction.total=0;
    note("Extract selected items, preserving their archive paths.");
}
static int visible(){int n=(surface.h-180)/28;return n>0?n:1;}
static void note(const char* text){native_copy(message,sizeof(message),text);dirty=true;}
static void bound(){int max=(int)row_count-visible();if(max<0)max=0;if(scroll<0)scroll=0;if(scroll>max)scroll=max;}
static void open_archive(const char* path){
    if(extraction.active()||extraction_window)return;rows_ready=false;archive_folder[0]=0;row_count=0;selected=-1;scroll=0;extraction.root[0]=0;extraction.done=0;extraction.success=false;
    archive.open(path);native_copy(archive_path_field,256,path);tool_parent(path,destination);note(archive.error);
}
static void open_picker(){if(extraction.active()||archive.indexing)return;
    if(!picker.show(false,archive.path[0]?archive.path:"/home/"))note("Could not open the file browser.");}
static void picker_event(const NativeEvent& event){
    auto result=picker.event(event,frame);
    if(result==NativeFileDialog::CANCEL){picker.hide();dirty=true;}
    else if(result==NativeFileDialog::ACCEPT){char path[256];native_copy(path,256,picker.result);picker.hide();open_archive(path);}
}
static void begin_extract(){
    if(extraction.active()||!archive.ready)return;
    if(!dialog_mode()){
        if((int64_t)native_call(216,(uint64_t)"/share/system/extract.wiz",(uint64_t)archive.path,0)<=0)note("Could not open the extraction dialog. Check /share/system/extract.wiz.");
        return;
    }
    if(!extraction.begin(archive,destination,prompt_selection?extract_members:nullptr)){note(extraction.message);return;}
    destination_focus=false;note(extraction.message);
}
static void completed_extraction(){
    note(extraction.message);
    if(!extraction.success)return;
    bool opened=!open_when_done||tool_open(extraction.root,true)>0;
    if(!opened){note("Extracted successfully, but the folder could not be opened.");return;}
    if(compact_mode)exiting=true;else if(extraction_window)close_extract_prompt=true;
}
static void advance_extraction(){
    if(!extraction.active())return;
    extraction.step();if(!extraction.active())completed_extraction();else if(frame%12==0)dirty=true;
}
static void draw_open_option(int y){
    surface.rect(17,y+1,16,16,0xff655774);surface.rect(18,y+2,14,14,0xff15131e);
    if(open_when_done)surface.centered_text(17,y+1,16,16,"x",0xffeeebf8,12);
    surface.text(43,y+2,"Open folder when finished",0xffc9b5ff,surface.w-16,12);
}
static void render_extract_dialog(){
    surface.rect(0,0,surface.w,surface.h,0xff1a1925);
    surface.text(16,14,archive.path[0]?archive.path:"Choose Extract all on a ZIP in Explorer",0xffc9b5ff,surface.w-16,12);
    surface.text(16,44,"Extract to a new folder inside:",0xffb9aecb,surface.w-16,12);
    tool_field(surface,destination_input,destination,64,destination_focus,replace_field);
    draw_open_option(108);
    surface.text(16,140,message,0xffb9aecb,surface.w-16,12);
    if(extraction.active()&&extraction.index<archive.count)surface.text(16,163,archive.entries[extraction.index].name,0xffeeebf8,surface.w-16,12);
    surface.rect(16,190,surface.w-32,6,0xff2b273b);
    uint64_t total=extraction.total?extraction.total:1;int width=(int)((uint64_t)(surface.w-32)*extraction.done/total);
    if(width>surface.w-32)width=surface.w-32;surface.rect(16,190,width,6,0xffb69ddd);
    tool_button(surface,surface.w-220,surface.h-46,94,"Extract",archive.ready&&!extraction.active());
    tool_button(surface,surface.w-116,surface.h-46,100,extraction.active()?"Cancel":"Close");
    dirty=(int64_t)native_call(222,window_id,0)<0;
}
static void render(){
    if(dialog_mode()){render_extract_dialog();return;}
    if(archive.ready&&!rows_ready)rebuild_rows();
    surface.rect(0,0,surface.w,surface.h,0xff1a1925);
    tool_button(surface,16,12,90,"Open ZIP",!archive.indexing);
    tool_button(surface,116,12,110,"Extract all...",archive.ready);
    tool_button(surface,236,12,132,"Extract selected",archive.ready&&chosen_rows());
    tool_button(surface,378,12,64,"Up",archive_folder[0]);
    if(archive.indexing)tool_button(surface,452,12,90,"Cancel");
    surface.text(16,44,"Archive path:",0xffb9aecb,0,12);
    tool_field(surface,destination_input,archive_path_field,64,destination_focus,replace_field);
    surface.rect(16,112,surface.w-32,24,0xff222131);
    surface.text(24,117,archive_folder[0]?archive_folder:"Archive contents /",0xffb9aecb,surface.w-180,12);
    surface.text(surface.w-160,117,"Unpacked bytes",0xffb9aecb,0,12);
    for(int row=0;row<visible()&&scroll+row<(int)row_count;++row){int index=scroll+row,y=136+row*28;auto& entry=rows[index];
        if(row_selection[index])surface.rect(16,y,surface.w-32,28,0xff443454);
        surface.text(24,y+6,entry.name,entry.directory?0xffe9bd70:0xffeeebf8,surface.w-180,12);
        char number[24];native_number(entry.size,number);surface.text(surface.w-160,y+6,number,0xffb9aecb,surface.w-24,12);
    }
    surface.rect(0,surface.h-28,surface.w,28,0xff222131);surface.text(16,surface.h-21,message,0xffb9aecb,surface.w-16,12);
    dirty=(int64_t)native_call(222,window_id,0)<0;
}
static void cancel_work(){
    if(extraction.active()){extraction.cancel();note(extraction.message);}
    else if(archive.indexing){archive.close();archive.count=0;note("Reading cancelled. No files were extracted.");}
}
static void handle_event(const NativeEvent& event){
    if(event.type==7){cancel_work();if(popup_dispatch)close_extract_prompt=true;else exiting=true;return;}
    if(event.type==8){if(native_accept_resize(window_id,surface)){bound();dirty=true;}return;}
    if(event.type==4){scroll-=event.delta*3;bound();dirty=true;return;}
    if(event.type==5){
        if(event.key==27){cancel_work();if(popup_dispatch)close_extract_prompt=true;else if(compact_mode)exiting=true;else if(archive_folder[0])archive_up();return;}
        if(dialog_mode()&&event.key==' '&&!destination_focus){open_when_done=!open_when_done;dirty=true;return;}
        if(!dialog_mode()&&(event.mods&1)&&(event.key=='o'||event.key=='O')){open_picker();return;}
        if(event.key=='\t'){destination_focus=!destination_focus;replace_field=true;dirty=true;return;}
        if(!dialog_mode()&&(event.mods&1)&&(event.key=='l'||event.key=='L')){destination_focus=true;replace_field=true;dirty=true;return;}
        if((event.key=='\n'||event.key=='\r')&&(destination_focus||dialog_mode())){if(dialog_mode())begin_extract();else open_archive(archive_path_field);return;}
        if(destination_focus&&!extraction.active()){
            if(tool_input_key(destination_input,dialog_mode()?destination:archive_path_field,sizeof(destination),event.key,event.mods,replace_field,frame))dirty=true;return;}
        if(!dialog_mode()){
            if((event.mods&1)&&(event.key=='a'||event.key=='A')){for(unsigned i=0;i<row_count;++i)row_selection[i]=true;dirty=true;return;}
            if(event.key=='\n'||event.key=='\r'){enter_archive_row();return;}
            if(event.key==8||event.key==127){archive_up();return;}
            if(event.key==0x1041&&selected>0)select_archive_row(selected-1,event.mods);
            if(event.key==0x1042&&selected+1<(int)row_count)select_archive_row(selected+1,event.mods);
        }
        if(selected<scroll)scroll=selected;if(selected>=scroll+visible())scroll=selected-visible()+1;bound();dirty=true;return;
    }
    if(event.type!=1||event.key!=1)return;
    if(dialog_mode()){
        if(tool_hit(event.x,event.y,16,64,surface.w-32,30)&&!extraction.active()){
            bool focused=destination_focus;destination_focus=true;destination_input.click(destination,replace_field,event.x-24,12,frame,focused,event.mods);dirty=true;}
        else if(tool_hit(event.x,event.y,16,104,surface.w-32,28)){open_when_done=!open_when_done;dirty=true;}
        else if(tool_hit(event.x,event.y,surface.w-220,surface.h-46,94,30))begin_extract();
        else if(tool_hit(event.x,event.y,surface.w-116,surface.h-46,100,30)){cancel_work();if(popup_dispatch)close_extract_prompt=true;else exiting=true;}
        return;
    }

    if(tool_hit(event.x,event.y,16,12,90,30))open_picker();
    else if(tool_hit(event.x,event.y,116,12,110,30))begin_extract();
    else if(tool_hit(event.x,event.y,236,12,132,30))begin_selected_extract();
    else if(tool_hit(event.x,event.y,378,12,64,30))archive_up();
    else if(tool_hit(event.x,event.y,452,12,90,30)&&archive.indexing)cancel_work();
    else if(tool_hit(event.x,event.y,16,64,surface.w-32,30)&&!extraction.active()){
        bool focused=destination_focus;destination_focus=true;
        destination_input.click(archive_path_field,replace_field,event.x-24,12,frame,focused,event.mods);dirty=true;}
    else if(tool_hit(event.x,event.y,16,136,surface.w-32,visible()*28)){
        int at=scroll+(event.y-136)/28;if(at<(int)row_count){bool twice=!(event.mods&3)&&last_click==at&&frame-last_click_frame<=30;
            select_archive_row(at,event.mods);last_click=at;last_click_frame=frame;if(twice){last_click=-1;enter_archive_row();}}}
}
#ifndef NATIVE_HOST_TEST
extern "C" void _start(){
    int width=compact_mode?540:820,height=compact_mode?280:560;
    window_id=native_call(200,(uint64_t)(compact_mode?"Extract ZIP":"Archive Manager"),150,110,width,height);
    if(!window_id){native_call(60,1);for(;;){}}
    surface={(uint32_t*)native_call(203,window_id),width,height};if(!surface.pixels){native_call(60,1);for(;;){}}
    if(!compact_mode)native_enable_resize(window_id,560,400,surface);
    char initial[256]{};if((int64_t)native_call(215,(uint64_t)initial,sizeof(initial))>0)open_archive(initial);
    while(!exiting){NativeEvent event{};unsigned budget=0;
        while(budget++<64&&native_call(205,window_id,(uint64_t)&event)){
            if(!extraction_window||event.type==7||event.type==8)handle_event(event);
        }
        if(extraction_window){
            uint64_t browser_window=window_id;NativeSurface browser_surface=surface;
            window_id=extraction_window;surface=extraction_surface;popup_dispatch=true;budget=0;
            while(budget++<64&&native_call(205,window_id,(uint64_t)&event))handle_event(event);
            if(dirty)render_extract_dialog();
            popup_dispatch=false;window_id=browser_window;surface=browser_surface;
            if(close_extract_prompt){native_call(202,extraction_window);extraction_window=0;prompt_selection=false;dirty=true;}
        }
        if(picker.window){budget=0;while(budget++<64&&picker.window&&native_call(205,picker.window,(uint64_t)&event))picker_event(event);picker.tick(frame);}
        if(archive.indexing){archive.step();note(archive.error);if(archive.ready&&!compact_mode)rebuild_rows();}
        advance_extraction();
        if(dirty){render();if(extraction_window){NativeSurface saved=surface;uint64_t id=window_id;surface=extraction_surface;window_id=extraction_window;render_extract_dialog();surface=saved;window_id=id;}}++frame;native_call(35,archive.indexing||extraction.active()?1:16);
    }
    picker.hide();extraction.cancel();if(extraction_window)native_call(202,extraction_window);archive.close();native_call(202,window_id);native_call(60,0);for(;;){}
}
#endif
