#include <cstring>
#define NATIVE_HOST_TEST
#include "user/archive_manager.cpp"
#include "native_tools_fs.h"
static std::string host_file(const std::string& path){std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
static bool index_zip(const std::string& data){
    files["/home/test.zip"]={data};assert(archive.open("/home/test.zip")||!archive.indexing);
    if(archive.indexing)assert(rows.ensure(archive.expected));
    for(unsigned i=0;archive.indexing&&i<2048;++i)archive.step(1);assert(!archive.indexing);return archive.ready;
}
static void finish_extract(){for(unsigned i=0;extraction.active()&&i<200000;++i)extraction.step();assert(!extraction.active());}
static unsigned temps(){unsigned count=0;for(auto& [path,value]:files)if(path.find("/.wyzar-extract-")!=std::string::npos)++count;return count;}
int main(int argc,char** argv){
    assert(argc>=2);std::string dir=argv[1];
    for(const char* name:{"../escape","/absolute","a/../../escape","C:/drive","a\\b","a//b","a/./b","a/../b",".. /escape","a./file","a /file",".","..","bad\nname"})assert(!zip_path(name,false));
    assert(zip_path("dir/file name.txt",false)&&zip_path("dir/",true));
    auto good=host_file(dir+"/good.zip");assert(index_zip(good));assert(archive.count==5);
    assert(extraction.begin(archive,"/home"));std::string root=extraction.root;finish_extract();
    assert(extraction.success&&extraction.completed==5&&extraction.done==archive.total&&temps()==0);
    assert(files[root+"/hello.txt"].data=="Hello from a stored file.\n");
    assert(files[root+"/nested/notes.txt"].data==std::string(100000,'N'));
    assert(files[root+"/empty.txt"].data.empty()&&folders.count(root+"/empty"));
    assert(extraction.begin(archive,"/home"));std::string second=extraction.root;assert(root!=second);finish_extract();assert(extraction.success);
    assert(files[root+"/hello.txt"].data=="Hello from a stored file.\n");
    // Cancel a partially written file: remove its staging file, retain completed entries.
    assert(extraction.begin(archive,"/home"));
    while(extraction.index<2||extraction.stage!=ZipExtraction::WRITE)extraction.step();
    extraction.step();assert(extraction.written>0&&extraction.written<100000);extraction.cancel();assert(extraction.cancelled&&!temps());
    // Failed write/flush and archive mutation must never publish an unfinished file.
    assert(extraction.begin(archive,"/home"));fail_after=writes;finish_extract();fail_after=~0u;assert(!extraction.success&&!temps());
    assert(extraction.begin(archive,"/home"));fail_flush=true;finish_extract();fail_flush=false;assert(!extraction.success&&!temps());
    assert(extraction.begin(archive,"/home"));++files["/home/test.zip"].revision;finish_extract();assert(!extraction.success&&!temps());
    assert(index_zip(good));assert(!extraction.begin(archive,"/missing"));
    for(const char* name:{"traversal","absolute","backslash","nul","unicode","symlink","duplicate","conflict","encrypted","unsupported","zip64","split","too-many","oversized","truncated","local-name","local-size","bad-end"}){
        bool ok=index_zip(host_file(dir+"/"+name+".zip"));if(ok)fprintf(stderr,"Accepted invalid fixture %s\n",name);assert(!ok);}
    assert(index_zip(host_file(dir+"/bad-crc.zip")));assert(extraction.begin(archive,"/home"));finish_extract();assert(!extraction.success&&!temps());
    assert(index_zip(host_file(dir+"/bad-deflate.zip")));assert(extraction.begin(archive,"/home"));finish_extract();assert(!extraction.success&&!temps());
    assert(index_zip(host_file(dir+"/empty.zip")));assert(archive.count==0&&extraction.begin(archive,"/home"));finish_extract();assert(extraction.success);
    assert(index_zip(host_file(dir+"/descriptor.zip")));assert(extraction.begin(archive,"/home"));finish_extract();assert(extraction.success);
    io_limit=32768;
    for(auto item:{std::pair{"large-deflate",'Z'},std::pair{"large-stored",'Y'}}){
        assert(index_zip(host_file(dir+"/"+item.first+".zip")));assert(extraction.begin(archive,"/home"));
        std::string root=extraction.root;finish_extract();assert(extraction.success&&!temps());
        assert(files[root+"/large.bin"].data==std::string(item.second=='Z'?32*1024*1024:20*1024*1024,item.second));
    }
    for(const char* name:{"full","streamed","local-only","local-streamed","no-signature","signature-crc","signature-crc-no-signature","empty"}){
        bool valid=index_zip(host_file(dir+"/zip64-"+name+".zip"));if(!valid||!archive.is_zip64)fprintf(stderr,"ZIP64 fixture %s: %s (wide=%d)\n",name,archive.error,archive.is_zip64);assert(valid&&archive.is_zip64);
        assert(extraction.begin(archive,"/home"));std::string root=extraction.root;finish_extract();assert(extraction.success&&!temps());
        if(archive.count==3)assert(files[root+"/nested/notes.txt"].data==std::string(100000,'N'));
    }
    for(const char* name:{"locator-offset","locator-disks","record-size","record-short","record-signature","record-version","record-disks","record-count","record-central-range","classic-mismatch","entry-size","entry-disk","missing-central","short-central","missing-local","short-local","local-mismatch","too-many","duplicate-central","duplicate-local","missing-locator","descriptor-crc","descriptor-size"}){
        bool valid=index_zip(host_file(dir+"/zip64-bad-"+name+".zip"));if(valid)fprintf(stderr,"Accepted invalid ZIP64 fixture %s\n",name);assert(!valid);
    }
    // FAT32 rejects an unrepresentable output member before making a folder.
    assert(index_zip(good));auto size=archive.entries[0].size;archive.entries[0].size=0x100000001ull;
    auto before_fat=folders.size();mock_fs_type="FAT32";assert(!extraction.begin(archive,"/home")&&folders.size()==before_fat&&strstr(extraction.message,"FAT32"));mock_fs_type=nullptr;archive.entries[0].size=size;
    assert(tool_progress(12,24,100)==50&&tool_progress(INT64_MAX,INT64_MAX,100)==100);
    assert(tool_progress(INT64_MAX-1,INT64_MAX,508)>=507&&tool_progress(INT64_MAX-1,INT64_MAX,508)<=508);
    // Opening a ZIP browses it; extracting is an explicit helper launch.
    assert(index_zip(good));opened_app.clear();begin_extract();assert(!extraction.active()&&opened_app=="/share/system/extract.wiz");
    assert(index_zip(good));std::vector<uint32_t> pixels;
    // Testing runs the production decoder/CRC sink without creating files,
    // folders, settings or launching a viewer, including directory streams.
    auto test_files=files.size(),test_folders=folders.size();unsigned test_writes=writes;opened_app.clear();
    begin_archive_test();assert(test_panel&&extraction.testing&&extraction.active());
    while(extraction.active())advance_extraction();
    assert(extraction.success&&extraction.completed==archive.count&&extraction.done==archive.total);
    assert(files.size()==test_files&&folders.size()==test_folders&&writes==test_writes&&opened_app.empty());
    handle_event({5,0,0,27,0,0});assert(!test_panel);
    for(const char* fixture:{"bad-crc","bad-deflate"}){
        assert(index_zip(host_file(dir+"/"+fixture+".zip")));assert(extraction.begin_test(archive));finish_extract();
        assert(!extraction.success&&writes==test_writes&&folders.size()==test_folders);
    }
    assert(index_zip(good));auto damaged_directory=good;
    for(unsigned i=0;i<archive.count;++i)if(archive.entries[i].directory&&archive.entries[i].method==8)damaged_directory[archive.entries[i].data_offset]=(char)0xff;
    assert(index_zip(damaged_directory));assert(extraction.begin_test(archive));finish_extract();assert(!extraction.success&&writes==test_writes);
    assert(index_zip(good));assert(extraction.begin_test(archive));
    extraction.step();extraction.step();extraction.cancel();assert(extraction.cancelled&&!extraction.success&&writes==test_writes);
    assert(extraction.begin_test(archive));++files["/home/test.zip"].revision;finish_extract();assert(!extraction.success);
    for(const char* fixture:{"empty","zip64-full","zip64-streamed"}){
        assert(index_zip(host_file(dir+"/"+fixture+".zip")));assert(extraction.begin_test(archive));finish_extract();assert(extraction.success&&writes==test_writes);
    }
    assert(index_zip(good));archive_folder[0]=0;rebuild_rows();show_details();
    assert(details_panel&&details.files==3&&details.folders==2&&details.unpacked==archive.total&&details.member==-1);
    uint64_t packed=0;for(unsigned i=0;i<archive.count;++i)packed+=archive.entries[i].compressed;assert(details.packed==packed);
    handle_event({5,0,0,27,0,0});
    for(unsigned i=0;i<row_count;++i)if(tool_equal(rows[i].name,"nested"))select_archive_row(i,0);
    show_details();assert(details.files==1&&details.folders==1&&details.unpacked==100000);details_panel=false;
    for(unsigned i=0;i<row_count;++i)if(tool_equal(rows[i].name,"hello.txt"))select_archive_row(i,0);
    handle_event({5,0,0,'\n',4,0});assert(details_panel&&details.member==0);
    char date[64];archive_date((44<<9)|(2<<5)|29,(23<<11)|(59<<5)|29,date);assert(!strcmp(date,"2024-02-29 23:59:58"));
    archive_date((43<<9)|(2<<5)|29,0,date);assert(!strcmp(date,"Unknown"));archive_date(0,0,date);assert(!strcmp(date,"Unknown"));
    char ratio[80];archive_ratio(1,3,false,ratio);assert(!strcmp(ratio,"33.33% of original"));
    archive_ratio(20448,20971581,false,ratio);assert(!strcmp(ratio,"0.09% of original"));
    archive_ratio(2,1,false,ratio);assert(!strcmp(ratio,"200.00% of original"));
    archive_ratio(0,0,false,ratio);assert(!strcmp(ratio,"N/A"));archive_ratio(0,1,true,ratio);assert(!strcmp(ratio,"N/A"));
    for(auto [w,h]:{std::pair{560,400},std::pair{820,560}}){pixels.assign(w*h,0);surface={pixels.data(),w,h};render();}
    if(argc>2)capture((std::string(argv[2])+"-details.ppm").c_str(),surface);
    handle_event({5,0,0,27,0,0});handle_event({5,0,0,'t',1,0});assert(test_panel&&extraction.active());
    handle_event({5,0,0,27,0,0});assert(test_panel&&extraction.cancelled&&!extraction.active());
    render();if(argc>2)capture((std::string(argv[2])+"-test.ppm").c_str(),surface);
    handle_event({5,0,0,27,0,0});
    // Information panels share Properties' geometry and preserve long values
    // with scrolling; completion drops the current-member row and unused space.
    assert(index_zip(good));rebuild_rows();show_details();
    std::string original_name=archive.entries[0].name;memset(archive.entries[0].name,'W',250);archive.entries[0].name[250]=0;
    details.member=0;pixels.assign(560*400,0);surface={pixels.data(),560,400};auto long_details=archive_panel_layout();
    assert(long_details.max_scroll()>0&&long_details.y>=16&&long_details.y+long_details.h<=surface.h-16);
    handle_event({5,0,0,0x1101,0,0});assert(panel_scroll==long_details.max_scroll());render();
    if(argc>2)capture((std::string(argv[2])+"-long-details.ppm").c_str(),surface);
    native_copy(archive.entries[0].name,256,original_name.c_str());
    auto close=archive_panel_layout().button();handle_event({1,close.x+45,close.y+15,1,0,0});assert(!details_panel);
    begin_archive_test();auto running_test=archive_panel_layout();while(extraction.active())advance_extraction();
    auto complete_test=archive_panel_layout();assert(extraction.success&&complete_test.h<running_test.h);
    close=complete_test.button();handle_event({1,close.x+45,close.y+15,1,0,0});assert(!test_panel);
    for(auto [w,h]:{std::pair{560,400},std::pair{820,560},std::pair{1200,720}}){pixels.assign(w*h,0);surface={pixels.data(),w,h};render();}
    pixels.assign(820*560,0);surface={pixels.data(),820,560};render();if(argc>2)capture(argv[2],surface);
    // Folder browsing synthesizes missing directory records, and selection is
    // translated into whole-member paths without selecting similarly named peers.
    open_archive("/home/test.zip");while(archive.indexing)archive.step();
    assert(index_zip(host_file(dir+"/implicit.zip")));archive_folder[0]=0;rebuild_rows();
    assert(row_count==4&&rows[0].directory&&tool_equal(rows[0].name,"deep"));
    select_archive_row(0,0);choose_members();assert(extract_members[0]&&extract_members[1]&&!extract_members[2]&&!extract_members[3]);
    assert(extraction.begin(archive,"/home",extract_members));root=extraction.root;finish_extract();
    assert(extraction.success&&extraction.completed==2&&extraction.total==2&&extraction.done==2);
    assert(files.count(root+"/deep/inner/a.txt")&&files.count(root+"/deep/b.txt")&&!files.count(root+"/deep-other/c.txt"));
    enter_archive_row();assert(tool_equal(archive_folder,"deep/")&&row_count==2);
    select_archive_row(0,0);enter_archive_row();assert(tool_equal(archive_folder,"deep/inner/")&&row_count==1);
    select_archive_row(0,0);choose_members();assert(extract_members[0]&&!extract_members[1]);
    archive_up();archive_up();assert(!archive_folder[0]&&row_count==4);
    select_archive_row(0,0);select_archive_row(3,1);assert(chosen_rows()==2);
    select_archive_row(2,2);assert(chosen_rows()==2); // shift range replaces selection
    select_archive_row(0,0);begin_selected_extract();assert(extraction_window&&!extraction.active());
    auto browser_surface=surface;surface=extraction_surface;popup_dispatch=true;
    begin_extract();assert(extraction.active()&&extraction.member_count==2);
    surface=browser_surface;popup_dispatch=false;open_when_done=false;
    while(extraction.active())advance_extraction();assert(extraction.success&&close_extract_prompt&&!exiting);
    native_call(202,extraction_window);extraction_window=0;prompt_selection=false;open_when_done=true;
    // Empty selections must not create a destination folder.
    for(bool& chosen:extract_members)chosen=false;
    auto folder_count=folders.size();assert(!extraction.begin(archive,"/home",extract_members)&&folders.size()==folder_count);
    // Opening a member uses a separate verified copy, never executable launch.
    folders.insert("/tmp");assert(index_zip(good));archive_folder[0]=0;rebuild_rows();
    auto choose_member=[](const char* name){for(unsigned i=0;i<row_count;++i)if(tool_equal(rows[i].name,name)){select_archive_row(i,0);return;}assert(false);};
    choose_member("hello.txt");opened_app.clear();enter_archive_row();assert(opening_preview>=0&&extraction.active());
    while(extraction.active())advance_extraction();
    assert(opened_app=="/bin/notepad.wiz"&&native_archive_copy(opened_document.c_str())&&files[opened_document].data=="Hello from a stored file.\n");
    assert(files["/home/test.zip"].data==good);std::string preview_path=opened_document;
    int slot=-1;for(int i=0;i<16;++i)if(previews[i].occupied)slot=i;assert(slot>=0);
    auto child=previews[slot].child;assert(child&&files.count(preview_path));
    finished_children.insert(child);mock_process_overflow=true;poll_previews();assert(files.count(preview_path)&&previews[slot].child);
    mock_process_overflow=false;for(int i=0;i<16;++i)poll_previews();assert(!files.count(preview_path)&&!previews[slot].occupied);
    // Changed copies are retained; unchanged copies cannot be removed while in use.
    enter_archive_row();while(extraction.active())advance_extraction();slot=0;preview_path=previews[slot].file;
    files[preview_path].data="user edits";++files[preview_path].revision;
    finished_children.insert(previews[slot].child);for(int i=0;i<16;++i)poll_previews();assert(previews[slot].retained&&files[preview_path].data=="user edits");
    enter_archive_row();while(extraction.active())advance_extraction();slot=1;preview_path=previews[slot].file;busy_paths.insert(preview_path);
    finished_children.insert(previews[slot].child);for(int i=0;i<16;++i)poll_previews();assert(previews[slot].retained&&files.count(preview_path));busy_paths.clear();
    auto before_folders=folders.size();enter_archive_row();assert(extraction.active());cancel_work();assert(opening_preview<0&&folders.size()==before_folders&&!temps());
    fail_launch=true;enter_archive_row();while(extraction.active())advance_extraction();fail_launch=false;assert(folders.size()==before_folders&&strstr(message,"Could not open"));
    assert(index_zip(host_file(dir+"/bad-crc.zip")));rebuild_rows();choose_member("notes.txt");opened_app.clear();enter_archive_row();while(extraction.active())advance_extraction();
    assert(opened_app.empty()&&opening_preview<0&&!extraction.success&&folders.size()==before_folders);
    assert(index_zip(host_file(dir+"/program.zip")));rebuild_rows();choose_member("program.wiz");opened_app.clear();enter_archive_row();assert(opened_app.empty()&&!extraction.active());
    assert(index_zip(good));rebuild_rows();choose_member("nested");enter_archive_row();choose_member("notes.txt");enter_archive_row();assert(!extraction.active()&&strstr(message,"limit"));
    archive_up();choose_member("hello.txt");for(auto& preview:previews)preview.occupied=true;
    before_folders=folders.size();enter_archive_row();assert(!extraction.active()&&folders.size()==before_folders);
    archive.close();assert(descriptors.empty());
    puts("PASS: ZIP stored/Deflate/descriptor extraction, folder navigation, selective extraction, safe member opening/lifetime, CRC, cancellation, failures, mutation and limits");
}
