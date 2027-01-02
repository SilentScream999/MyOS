// Native ZIP browser and bounded extraction into a newly created folder.
#include "native_file_dialog.h"
#include "zip_archive.h"
#include "archive_stream.h"
#include "native_document.h"
#include "native_dialog.h"
#include "src/core/process_info.h"
struct ZipExtraction {
    enum Stage { IDLE, ENTRY, READ, DECODE, CHECK, WRITE } stage=IDLE;
    ZipArchive* archive=nullptr;
    uint8_t compressed[32768]{};
    ArchiveInflater inflater;
    const uint8_t* pending=nullptr;
    unsigned input_at=0,input_count=0,pending_bytes=0,pending_written=0;
    bool stream_done=false;
    char root[256]{},target[256]{},temporary[256]{};
    unsigned index=0,completed=0,nonce=0,checked=0;
    uint64_t read_bytes=0,written=0,consumed=0,decoded=0;
    uint32_t checksum=~0u;
    uint64_t done=0;int64_t fd=-1;bool cancelled=false,success=false,testing=false;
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
    void cancel(){if(active()){cancelled=true;finish(testing?"Archive test cancelled. No files were written.":"Cancelled. Completed files remain in the new folder.");}}
    bool begin_test(ZipArchive& zip){
        if(active()||!zip.ready)return false;
        if(!zip.unchanged()){message="Archive changed or became unavailable. Reopen it before testing.";return false;}
        archive=&zip;testing=true;total=zip.total;member_count=zip.count;
        for(unsigned i=0;i<zip.count;++i)members[i]=true;
        index=completed=0;read_bytes=written=consumed=decoded=done=0;
        root[0]=target[0]=temporary[0]=0;fd=-1;cancelled=success=false;stage=ENTRY;
        message="Testing every member's data and CRC. No files will be written.";return true;
    }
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
        testing=false;
        total=0;member_count=0;
        for(unsigned i=0;i<zip.count;++i){members[i]=!chosen||chosen[i];if(members[i]){total+=zip.entries[i].size;++member_count;}}
        if(chosen&&!member_count){message="Select archive items to extract first.";return false;}
        file_info info{};char parent[256];
        if(!destination[0]||destination[0]!='/'||native_length(destination)>=256||sys_stat(destination,&info)!=0||info.type!=2){message="Choose an existing absolute destination folder.";return false;}
        fs_info capacity{};
        if((int64_t)native_call(137,(uint64_t)destination,(uint64_t)&capacity)==0&&tool_equal(capacity.fs_type,"FAT32")){
            for(unsigned i=0;i<zip.count;++i)if(members[i]&&zip.entries[i].size>0xffffffffull){
                message="FAT32 cannot hold a member this large. Choose ext4 or exFAT.";return false;
            }
        }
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
        if(index==archive->count){success=true;finish(testing?"Archive test passed. All member sizes and CRCs verified.":"Extraction complete.");return;}
        if(!members[index]){++index;return;}
        auto& entry=archive->entries[index];
        if(stage==ENTRY){
            if(!testing&&(!tool_join(root,entry.name,target)||!directories(target))){finish("Cannot create an extracted parent folder.");return;}
            if(entry.directory&&!testing){unsigned n=native_length(target);if(n&&target[n-1]=='/')target[n-1]=0;
                file_info info{};if(sys_stat(target,&info)==0){if(info.type!=2){finish("Destination conflicts with a file.");return;}}
                else if(sys_mkdir(target,0)!=0){finish("Could not create an extracted folder.");return;}
                ++index;++completed;return;}
            read_bytes=written=input_at=input_count=consumed=decoded=pending_bytes=pending_written=0;
            checksum=~0u;stream_done=false;inflater.reset();
            if(testing||create_temporary())stage=READ;return;
        }
        if(stage==READ){
            uint64_t remaining=entry.compressed-read_bytes;unsigned bytes=remaining>sizeof(compressed)?sizeof(compressed):(unsigned)remaining;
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
            uint64_t n=testing?bytes:sys_write(fd,(const char*)pending+pending_written,bytes);
            if(!n||n>bytes){finish("Write failed. Completed files remain; unfinished file removed.");return;}
            pending_written+=(unsigned)n;written+=n;done+=n;
            if(pending_written==pending_bytes)stage=stream_done?CHECK:entry.method==0?READ:
                input_at==input_count&&read_bytes<entry.compressed?READ:DECODE;
            return;
        }
        if(stage==CHECK){
            if(written!=entry.size||~checksum!=entry.crc){finish(testing?"Archive test failed: member size or CRC mismatch.":"Checksum failed. The damaged file was not extracted.");return;}
            if(testing){++index;++completed;stage=ENTRY;return;}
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
static NativeBuffer<ArchiveRow,ZipArchive::max_entries> rows;
static unsigned row_count=0;
static bool row_selection[ZipArchive::max_entries],extract_members[ZipArchive::max_entries],rows_ready=false;
static int selection_anchor=-1,last_click=-1;static unsigned last_click_frame=0;
static char archive_folder[256];
static uint64_t extraction_window=0;
static NativeSurface extraction_surface;
static bool popup_dispatch=false,close_extract_prompt=false,prompt_selection=false;
static bool picking_destination=false;
static bool more_options=false,details_panel=false,test_panel=false;
static NativeDialogRows archive_panel_rows;
static int panel_scroll=0;
struct ArchiveDetails {uint64_t packed=0,unpacked=0;unsigned files=0,folders=0;bool overflow=false;int member=-1;};
static ArchiveDetails details;
static char remembered_destination[256];
struct ArchivePreview {
    char base[256],file[256];FileSnapshot snapshot;
    uint64_t child=0,bytes=0;bool occupied=false,retained=false;
};
static ArchivePreview previews[16];
static int opening_preview=-1;
static unsigned preview_nonce=0;
static void open_archive_member();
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
    if(!rows[selected].directory){open_archive_member();return;}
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
static bool preview_text(const char* path){
    const char* extensions[]={".txt",".md",".log",".cfg",".ini",".json",".csv",".c",".cpp",".h",".xml",".yaml",".yml",".html",".css",".js",".py"};
    for(const char* extension:extensions)if(tool_extension(path,extension))return true;return false;
}
static bool cleanup_preview(const ArchivePreview& preview){
    unsigned base=native_length(preview.base);
    if(!native_archive_copy(preview.base)||!prefix(preview.file,preview.base)||preview.file[base]!='/')return false;
    file_info info{};
    if(sys_stat(preview.file,&info)==0&&(info.type!=1||sys_unlink(preview.file)!=0))return false;
    char folder[256];tool_parent(preview.file,folder);
    while(prefix(folder,preview.base)&&native_length(folder)>=base){
        file_info directory{};
        if((tool_equal(folder,preview.base)||sys_stat(folder,&directory)==0)&&sys_rmdir(folder)!=0)return false;
        if(tool_equal(folder,preview.base))return true;
        char parent[256];tool_parent(folder,parent);native_copy(folder,256,parent);
    }
    return false;
}
static void poll_previews(bool force=false){
    if(!force&&frame%16)return;
    bool watching=false;for(auto& preview:previews)if(preview.occupied&&!preview.retained&&preview.child)watching=true;
    if(!watching)return;
    // GUI viewers launch detached. TRYWAIT only covers children, so observe
    // their PID in a coherent process snapshot instead. A truncated snapshot
    // cannot prove a missing viewer exited: keep its copy in that case.
    static ProcessInfo processes[256];ProcessTotals totals{};
    int64_t count=(int64_t)native_call(218,(uint64_t)processes,256,(uint64_t)&totals);
    if(count<0)return;
    unsigned listed=count<256?(unsigned)count:256;
    for(auto& preview:previews){
        if(!preview.occupied||preview.retained||!preview.child)continue;
        bool found=false,running=false;
        for(unsigned i=0;i<listed;++i)if(processes[i].pid==preview.child){found=true;running=processes[i].state!=3;break;}
        if(running||(!found&&count>256))continue;
        preview.child=0;FileSnapshot current{};int64_t fd=(int64_t)sys_open(preview.file,0);
        bool unchanged=fd>=0&&sys_snapshot(fd,preview.file,&current)==0&&current.identity==preview.snapshot.identity&&
            current.revision==preview.snapshot.revision&&current.size==preview.snapshot.size;
        if(fd>=0)sys_close(fd);
        if(unchanged&&cleanup_preview(preview)){preview={};continue;}
        preview.retained=true;note("Temporary copy changed or is still in use. Kept until reboot; copy edits to /home.");
    }
}
static void open_archive_member(){
    if(compact_mode||extraction.active()||extraction_window||!archive.ready)return;
    char member[256];unsigned base=native_length(archive_folder),leaf=native_length(rows[selected].name);
    if(base+leaf>=256)return;memcpy(member,archive_folder,base);memcpy(member+base,rows[selected].name,leaf+1);
    int index=-1;for(unsigned i=0;i<archive.count;++i)if(!archive.entries[i].directory&&tool_equal(archive.entries[i].name,member)){index=(int)i;break;}
    if(index<0)return;
    bool text=preview_text(member);
    if(!text&&!native_image_file(member)&&!native_music_file(member)&&!tool_extension(member,".zip")){
        note("No document viewer for this type. Use Extract selected to save it.");return;
    }
    uint64_t size=archive.entries[index].size,used=0;int slot=-1;
    for(int i=0;i<16;++i){if(previews[i].occupied)used+=previews[i].bytes;else if(slot<0)slot=i;}
    if((text&&size>native_text_document_limit)||size>32u*1024*1024||size>64u*1024*1024-used||slot<0){
        note("Temporary-copy limit reached. Use Extract selected to open this file.");return;
    }
    file_info info{};if(sys_stat("/tmp",&info)!=0||info.type!=2){note("Temporary storage is unavailable. Use Extract selected.");return;}
    ArchivePreview preview{};bool reserved=false;
    for(unsigned tries=0;tries<128;++tries){
        char number[24];native_copy(preview.base,256,"/tmp/.wyzar-archive-");native_number(native_call(39),number);
        unsigned n=native_length(preview.base);native_copy(preview.base+n,256-n,number);n=native_length(preview.base);preview.base[n++]='-';preview.base[n]=0;
        native_number(++preview_nonce,number);native_copy(preview.base+n,256-n,number);
        if(sys_mkdir(preview.base,0)==0){reserved=true;break;}
    }
    if(!reserved){note("Could not reserve temporary storage.");return;}
    for(unsigned i=0;i<archive.count;++i)extract_members[i]=(int)i==index;
    if(!extraction.begin(archive,preview.base,extract_members)){
        sys_rmdir(preview.base);note(archive.unchanged()?extraction.message:"Archive changed. Reopen the ZIP before opening a member.");return;
    }
    tool_join(extraction.root,member,preview.file);preview.occupied=true;preview.bytes=size;
    previews[slot]=preview;opening_preview=slot;note("Opening a verified temporary copy... Escape cancels.");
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
static void show_details(){
    if(!archive.ready||extraction.active()||extraction_window)return;
    details={};more_options=false;details_panel=true;destination_focus=false;panel_scroll=0;
    bool selected_items=chosen_rows()!=0;if(selected_items)choose_members();
    unsigned count=0;
    for(unsigned i=0;i<archive.count;++i)if(!selected_items||extract_members[i]){const auto& entry=archive.entries[i];
        if(entry.directory)++details.folders;else ++details.files;
        if(entry.compressed>UINT64_MAX-details.packed)details.overflow=true;else details.packed+=entry.compressed;
        details.unpacked+=entry.size;details.member=(int)i;++count;
    }
    if(count!=1)details.member=-1;dirty=true;
}
static void begin_archive_test(){
    if(extraction_window||extraction.active()||!archive.ready)return;
    more_options=details_panel=false;destination_focus=false;
    if(!extraction.begin_test(archive)){note(extraction.message);return;}
    test_panel=true;panel_scroll=0;note(extraction.message);
}
static void archive_date(uint16_t date,uint16_t time,char* out){
    unsigned year=1980+(date>>9),month=(date>>5)&15,day=date&31,hour=time>>11,minute=(time>>5)&63,second=(time&31)*2;
    unsigned days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    if(year%4==0&&(year%100!=0||year%400==0))days[1]=29;
    if(!month||month>12||!day||day>days[month-1]||hour>23||minute>59||second>59){native_copy(out,64,"Unknown");return;}
    native_number(year,out);out[4]='-';out[5]='0'+month/10;out[6]='0'+month%10;out[7]='-';out[8]='0'+day/10;out[9]='0'+day%10;
    out[10]=' ';out[11]='0'+hour/10;out[12]='0'+hour%10;out[13]=':';out[14]='0'+minute/10;out[15]='0'+minute%10;out[16]=':';out[17]='0'+second/10;out[18]='0'+second%10;out[19]=0;
}
static void archive_ratio(uint64_t packed,uint64_t unpacked,bool overflow,char* out){
    if(!unpacked||overflow){native_copy(out,80,"N/A");return;}
    uint64_t whole=packed/unpacked;if(whole>99){native_copy(out,80,">9999%");return;}
    unsigned value=(unsigned)(whole*10000+tool_progress(packed%unpacked,unpacked,10000));
    native_number(value/100,out);unsigned n=native_length(out);out[n++]='.';out[n++]='0'+value/10%10;out[n++]='0'+value%10;
    native_copy(out+n,80-n,"% of original");
}
static NativeDialogLayout archive_panel_layout(){
    char value[80];archive_panel_rows.clear();
    archive_panel_rows.add("",details_panel&&details.member>=0?archive.entries[details.member].name:archive.path,NativeDialogStyle::accent);
    if(test_panel){
        archive_panel_rows.add("",extraction.message);
        if(extraction.index<archive.count)archive_panel_rows.add("Member",archive.entries[extraction.index].name);
        native_number(extraction.completed,value);unsigned n=native_length(value);native_copy(value+n,sizeof(value)-n," / ");n+=3;native_number(archive.count,value+n);
        archive_panel_rows.add("Verified entries",value);
        native_number(extraction.done,value);archive_panel_rows.add("Bytes checked",value);
    }else{
        native_number(details.files,value);archive_panel_rows.add("Files",value);
        native_number(details.folders,value);archive_panel_rows.add("Folder records",value);
        native_number(details.packed,value);archive_panel_rows.add("Packed bytes",details.overflow?"Overflow":value);
        native_number(details.unpacked,value);archive_panel_rows.add("Unpacked bytes",value);
        archive_ratio(details.packed,details.unpacked,details.overflow,value);
        archive_panel_rows.add("Packed ratio",value);
        if(details.member>=0){archive_date(archive.entries[details.member].date,archive.entries[details.member].time,value);
            archive_panel_rows.add("Modified (ZIP local)",value);archive_panel_rows.add("Method",archive.entries[details.member].method==8?"Deflate":"Stored");}
        else archive_panel_rows.add("Format",archive.is_zip64?"ZIP64":"ZIP32");
    }
    int width=NativeDialogLayout::width(surface.w)-NativeDialogStyle::padding*2;
    return NativeDialogLayout::fit(surface.w,surface.h,archive_panel_rows.lines(width),test_panel?26:0);
}
static void render_archive_panel(){
    auto panel=archive_panel_layout();panel.draw(surface,test_panel?"Test archive":"Archive details");archive_panel_rows.draw(surface,panel,panel_scroll);
    if(test_panel)native_dialog_progress(surface,panel.content_x(),panel.content_y()+panel.visible*NativeDialogStyle::line+4,panel.content_width(),
        extraction.success?panel.content_width():tool_progress(extraction.done,extraction.total,panel.content_width()));
    native_dialog_button(surface,panel.button(),test_panel&&extraction.active()?"Cancel":"Close");
}
static void open_archive(const char* path){
    if(extraction.active()||extraction_window)return;rows_ready=false;archive_folder[0]=0;row_count=0;selected=-1;scroll=0;extraction.root[0]=0;extraction.done=0;extraction.success=false;
    more_options=details_panel=test_panel=false;archive.open(path);
    if(archive.indexing&&!rows.ensure(archive.expected))archive.fail("Not enough memory for archive rows.");
    native_copy(archive_path_field,256,path);tool_parent(path,destination);
    file_info info{};if(remembered_destination[0]&&sys_stat(remembered_destination,&info)==0&&info.type==2)native_copy(destination,256,remembered_destination);
    note(archive.error);
}
static void read_destination_preference(){
    char value[256]{};file_info stored{};
    if(sys_stat("/home/.archive.cfg",&stored)!=0||stored.type!=1||!stored.size||stored.size>=256)return;
    int64_t fd=(int64_t)sys_open("/home/.archive.cfg",0);if(fd<0)return;
    unsigned n=0;bool read=true;
    while(n<stored.size){uint64_t amount=sys_read(fd,value+n,stored.size-n);if(!amount||amount>stored.size-n){read=false;break;}n+=(unsigned)amount;}
    sys_close(fd);if(!read)return;
    for(unsigned i=0;i<n;++i)if((unsigned char)value[i]<32){if(value[i]=='\n'&&i==n-1)value[i]=0;else return;}
    char normalized[256];file_info info{};
    if(value[0]=='/'&&NativeFileDialog::absolute("/",value,normalized)&&sys_stat(normalized,&info)==0&&info.type==2)native_copy(remembered_destination,256,normalized);
}
static void open_destination_picker(){
    if(extraction.active()||picker.window)return;
    picking_destination=true;destination_focus=false;
    if(!picker.show_folder(destination)){picking_destination=false;note("Could not open the folder browser.");}
}
static void open_picker(){if(extraction.active()||archive.indexing)return;
    picking_destination=false;
    if(!picker.show(false,archive.path[0]?archive.path:"/home/"))note("Could not open the file browser.");}
static void picker_event(const NativeEvent& event){
    auto result=picker.event(event,frame);
    if(result==NativeFileDialog::CANCEL){picker.hide();picking_destination=false;dirty=true;}
    else if(result==NativeFileDialog::ACCEPT){char path[256];native_copy(path,256,picker.result);picker.hide();
        if(picking_destination){native_copy(destination,256,path);destination_input={};replace_field=true;note("Destination selected. Choose Extract to continue.");}
        else open_archive(path);
        picking_destination=false;dirty=true;
    }
}
static void begin_extract(){
    if(extraction.active()||!archive.ready)return;
    if(!dialog_mode()){
        if((int64_t)native_call(216,(uint64_t)"/share/system/extract.wiz",(uint64_t)archive.path,0)<=0)note("Could not open the extraction dialog. Check /share/system/extract.wiz.");
        return;
    }
    if(!extraction.begin(archive,destination,prompt_selection?extract_members:nullptr)){note(extraction.message);return;}
    NativeFileDialog::absolute("/",destination,remembered_destination);native_copy(destination,256,remembered_destination);
    sys_replace("/home/.archive.cfg",destination,native_length(destination));
    destination_focus=false;note(extraction.message);
}
static void completed_extraction(){
    note(extraction.message);
    if(extraction.testing)return;
    if(opening_preview>=0){
        int index=opening_preview;opening_preview=-1;auto& preview=previews[index];
        if(extraction.success){
            int64_t fd=(int64_t)sys_open(preview.file,0);
            bool identified=fd>=0&&sys_snapshot(fd,preview.file,&preview.snapshot)==0;
            if(fd>=0)sys_close(fd);
            if(identified){int64_t child=tool_open(preview.file);if(child>0){preview.child=(uint64_t)child;note("Opened temporary copy. Use Save As to keep edits; the ZIP stays unchanged.");return;}}
            note("Could not open the verified copy in its document app.");
        }
        if(cleanup_preview(preview))preview={};else preview.retained=true;
        return;
    }
    if(!extraction.success)return;
    bool opened=!open_when_done||tool_open(extraction.root,true)>0;
    if(!opened){note("Extracted successfully, but the folder could not be opened.");return;}
    if(compact_mode)exiting=true;else if(extraction_window)close_extract_prompt=true;
}
static void advance_extraction(){
    if(!extraction.active())return;
    unsigned previous=extraction.index;
    extraction.step();if(!extraction.active())completed_extraction();else if(frame%12==0||(test_panel&&previous!=extraction.index))dirty=true;
}
static void draw_open_option(int y){
    surface.rect(17,y+1,16,16,NativeDialogStyle::edge);surface.rect(18,y+2,14,14,NativeDialogStyle::track);
    if(open_when_done)surface.centered_text(17,y+1,16,16,"x",0xffeeebf8,12);
    surface.text(43,y+2,"Open folder when finished",0xffc9b5ff,surface.w-16,12);
}
static int archive_focus=-1,option_focus=0;
static NativeDialogRect archive_button(int i){
    if(dialog_mode()){
        NativeDialogRect dialog[]={{surface.w-106,64,90,30},{16,104,surface.w-32,28},
            {surface.w-220,surface.h-46,94,30},{surface.w-116,surface.h-46,100,30}};
        return dialog[i];
    }
    NativeDialogRect bar[]={{16,12,90,30},{116,12,110,30},{236,12,132,30},{378,12,64,30},{452,12,90,30}};
    return bar[i];
}
static bool archive_enabled(int i){
    if(dialog_mode())return i==3||(!extraction.active()&&(i!=2||archive.ready));
    if(i==0)return !archive.indexing;
    if(i==1)return archive.ready;
    if(i==2)return archive.ready&&chosen_rows();
    if(i==3)return archive_folder[0];
    return archive.indexing||opening_preview>=0||(archive.ready&&!extraction_window);
}
static void archive_ring(){
    if(archive_focus<0||archive_focus>=(dialog_mode()?4:5))return;
    auto r=archive_button(archive_focus);
    native_focus_ring(surface,r.x,r.y,r.w,r.h);
}
static void render_extract_dialog(){
    surface.rect(0,0,surface.w,surface.h,NativeDialogStyle::fill);
    surface.text(16,14,archive.path[0]?archive.path:"Choose Extract all on a ZIP in Explorer",NativeDialogStyle::accent,surface.w-16,12);
    surface.text(16,44,"Extract to a new folder inside:",NativeDialogStyle::muted,surface.w-16,12);
    tool_field(surface,destination_input,destination,64,destination_focus,replace_field,100);
    native_dialog_button(surface,{surface.w-106,64,90,30},"Browse...",!extraction.active());
    draw_open_option(108);
    native_dialog_wrap(message,surface.w-32,&surface,16,140,0,extraction.active()?1:2,NativeDialogStyle::muted);
    if(extraction.active()&&extraction.index<archive.count)surface.text(16,163,archive.entries[extraction.index].name,0xffeeebf8,surface.w-16,12);
    uint64_t total=extraction.total?extraction.total:1;int width=(int)tool_progress(extraction.done,total,(unsigned)(surface.w-32));
    native_dialog_progress(surface,16,190,surface.w-32,width);surface.rect(16,surface.h-60,surface.w-32,1,NativeDialogStyle::edge);
    native_dialog_button(surface,{surface.w-220,surface.h-46,94,30},"Extract",archive.ready&&!extraction.active());
    native_dialog_button(surface,{surface.w-116,surface.h-46,100,30},extraction.active()?"Cancel":"Close");
    archive_ring();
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
    if(archive.indexing||opening_preview>=0)tool_button(surface,452,12,90,"Cancel");
    else tool_button(surface,452,12,90,"...",archive.ready&&!extraction_window);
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
    if(opening_preview>=0){surface.rect(16,surface.h-36,surface.w-32,5,0xff2b273b);
        uint64_t total=extraction.total?extraction.total:1;surface.rect(16,surface.h-36,(int)tool_progress(extraction.done,total,(unsigned)(surface.w-32)),5,0xffb69ddd);}
    surface.rect(0,surface.h-28,surface.w,28,0xff222131);surface.text(16,surface.h-21,message,0xffb9aecb,surface.w-16,12);
    archive_ring();
    if(more_options){int x=surface.w-244;surface.rounded(x,44,228,76,5,0xff332a42);
        native_focus_ring(surface,x+2,46+option_focus*36,224,35);
        surface.text(x+12,56,"i",0xffc9b5ff,0,14);surface.text(x+40,56,"Details       Alt+Enter",0xffeeebf8,x+220,12);
        surface.text(x+12,90,"?",0xffc9b5ff,0,14);surface.text(x+40,90,"Test archive   Ctrl+T",0xffeeebf8,x+220,12);}
    if(details_panel||test_panel)render_archive_panel();
    dirty=(int64_t)native_call(222,window_id,0)<0;
}
static void cancel_work(){
    if(extraction.active()){extraction.cancel();completed_extraction();}
    else if(archive.indexing){archive.close();archive.count=0;note("Reading cancelled. No files were extracted.");}
}
static void handle_event(const NativeEvent& event){
    if(event.type==7){picker.hide();picking_destination=false;cancel_work();if(popup_dispatch)close_extract_prompt=true;else exiting=true;return;}
    if(event.type==8){if(native_accept_resize(window_id,surface)){bound();dirty=true;}return;}
    if(picker.window)return;
    if(!dialog_mode()&&(details_panel||test_panel)){
        auto panel=archive_panel_layout();if(native_dialog_scroll(event,panel,panel_scroll))dirty=true;
        bool close_key=event.type==5&&(event.key==27||event.key=='\n'||event.key=='\r');
        bool close_click=event.type==1&&event.key==1&&panel.button().contains(event.x,event.y);
        if(close_key||close_click){if(test_panel&&extraction.active())cancel_work();else details_panel=test_panel=false;dirty=true;}return;
    }
    if(event.type==1)archive_focus=-1;
    if(!dialog_mode()&&more_options){
        if(event.type==5){if(event.key==27){more_options=false;dirty=true;return;}
            if(event.key==9||event.key==0x1041||event.key==0x1042){option_focus^=1;dirty=true;return;}
            if(event.key==10||event.key==13||event.key==' '){
                more_options=false;if(option_focus)begin_archive_test();else show_details();return;
            }
            more_options=false;dirty=true;}
        if(event.type==1&&event.key==1){int x=surface.w-244;more_options=false;dirty=true;
            if(tool_hit(event.x,event.y,x,44,228,36))show_details();
            else if(tool_hit(event.x,event.y,x,80,228,40))begin_archive_test();return;}
    }
    if(event.type==4){scroll-=event.delta*3;bound();dirty=true;return;}
    if(event.type==5){
        if(event.key==0x203f||(archive_focus>=0&&!(event.mods&5))){
            int n=dialog_mode()?4:5;
            if(event.key==27||(event.key==0x203f&&archive_focus>=0)){archive_focus=-1;dirty=true;return;}
            if(event.key==0x203f||event.key==9||(event.key>=0x1041&&event.key<=0x1044)){
                int step=(event.mods&2)||event.key==0x1041||event.key==0x1044?-1:1;
                if(archive_focus<0&&step<0)archive_focus=0;
                do{archive_focus=(archive_focus+n+step)%n;}while(!archive_enabled(archive_focus));
                destination_focus=false;dirty=true;return;
            }
            if(event.key==10||event.key==13||event.key==' '){
                int i=archive_focus;archive_focus=-1;dirty=true;
                if(i<n&&archive_enabled(i)){
                    auto r=archive_button(i);option_focus=0;
                    handle_event({1,r.x+r.w/2,r.y+r.h/2,1,0,0});
                }
            }
            return;
        }
        archive_focus=-1;
        if(event.key==27){bool working=extraction.active();cancel_work();if(popup_dispatch)close_extract_prompt=true;else if(compact_mode)exiting=true;else if(!working&&archive_folder[0])archive_up();return;}
        if(dialog_mode()&&event.key==' '&&!destination_focus){open_when_done=!open_when_done;dirty=true;return;}
        if(!dialog_mode()&&(event.mods&1)&&(event.key=='o'||event.key=='O')){open_picker();return;}
        if(event.key=='\t'){destination_focus=!destination_focus;replace_field=true;dirty=true;return;}
        if(!dialog_mode()&&(event.mods&1)&&(event.key=='l'||event.key=='L')){destination_focus=true;replace_field=true;dirty=true;return;}
        if(!dialog_mode()&&(event.mods&1)&&(event.key=='t'||event.key=='T')){begin_archive_test();return;}
        if(!dialog_mode()&&(event.mods&4)&&(event.key=='\n'||event.key=='\r')){show_details();return;}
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
        if(tool_hit(event.x,event.y,16,64,surface.w-132,30)&&!extraction.active()){
            bool focused=destination_focus;destination_focus=true;destination_input.click(destination,replace_field,event.x-24,12,frame,focused,event.mods);dirty=true;}
        else if(tool_hit(event.x,event.y,surface.w-106,64,90,30))open_destination_picker();
        else if(tool_hit(event.x,event.y,16,104,surface.w-32,28)){open_when_done=!open_when_done;dirty=true;}
        else if(tool_hit(event.x,event.y,surface.w-220,surface.h-46,94,30))begin_extract();
        else if(tool_hit(event.x,event.y,surface.w-116,surface.h-46,100,30)){cancel_work();if(popup_dispatch)close_extract_prompt=true;else exiting=true;}
        return;
    }

    if(tool_hit(event.x,event.y,16,12,90,30))open_picker();
    else if(tool_hit(event.x,event.y,116,12,110,30))begin_extract();
    else if(tool_hit(event.x,event.y,236,12,132,30))begin_selected_extract();
    else if(tool_hit(event.x,event.y,378,12,64,30))archive_up();
    else if(tool_hit(event.x,event.y,452,12,90,30)&&(archive.indexing||opening_preview>=0))cancel_work();
    else if(tool_hit(event.x,event.y,452,12,90,30)&&archive.ready&&!extraction_window){more_options=!more_options;dirty=true;}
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
    read_destination_preference();
    char initial[256]{};if((int64_t)native_call(215,(uint64_t)initial,sizeof(initial))>0)open_archive(initial);
    while(!exiting){NativeEvent event{};unsigned budget=0;
        while(budget++<64&&native_call(205,window_id,(uint64_t)&event)){
            if(!extraction_window||event.type==7||event.type==8)handle_event(event);
        }
        if(extraction_window){
            uint64_t browser_window=window_id;NativeSurface browser_surface=surface;
            window_id=extraction_window;surface=extraction_surface;popup_dispatch=true;budget=0;
            while(budget++<64&&native_call(205,window_id,(uint64_t)&event))handle_event(event);
            dirty|=destination_input.cursor.animate(surface,window_id,frame,destination_focus&&!extraction.active()&&!picker.window,dirty);
            if(dirty)render_extract_dialog();
            popup_dispatch=false;window_id=browser_window;surface=browser_surface;
            if(close_extract_prompt){native_call(202,extraction_window);extraction_window=0;prompt_selection=false;dirty=true;}
        }
        if(picker.window){budget=0;while(budget++<64&&picker.window&&native_call(205,picker.window,(uint64_t)&event))picker_event(event);picker.tick(frame);if(picker.window&&picker.dirty)picker.render();}
        if(archive.indexing){archive.step();note(archive.error);if(archive.ready&&!compact_mode)rebuild_rows();}
        advance_extraction();poll_previews();
        if(!extraction_window)dirty|=destination_input.cursor.animate(surface,window_id,frame,destination_focus&&!extraction.active()&&!picker.window,dirty);
        if(dirty){render();if(extraction_window){NativeSurface saved=surface;uint64_t id=window_id;surface=extraction_surface;window_id=extraction_window;render_extract_dialog();surface=saved;window_id=id;}}++frame;native_call(35,archive.indexing||extraction.active()?1:16);
    }
    picker.hide();cancel_work();poll_previews(true);if(extraction_window)native_call(202,extraction_window);archive.close();native_call(202,window_id);native_call(60,0);for(;;){}
}
#endif
