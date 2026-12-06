#include <cstring>
#define NATIVE_HOST_TEST
#define ARCHIVE_EXTRACT_DIALOG
#include "user/archive_manager.cpp"
#include "native_tools_fs.h"
static std::string host_file(const char* path){std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
int main(int argc,char** argv){
    assert(argc>=2);files["/home/demo.zip"]={host_file((std::string(argv[1])+"/good.zip").c_str())};
    std::vector<uint32_t> pixels(540*280);surface={pixels.data(),540,280};
    open_archive("/home/demo.zip");while(archive.indexing)archive.step();assert(archive.ready&&!extraction.active());
    // A one-pixel outline surrounds a uniformly filled 30px input, rather than
    // a thick rectangular border around just the font's baseline band.
    render();assert(pixels[64*540+16]==0xff494151&&pixels[65*540+17]==0xff15131e);
    assert(pixels[92*540+17]==0xff15131e&&pixels[93*540+16]==0xff494151);
    if(argc>2)capture(argv[2],surface);
    // Browsing a destination never starts extraction, and cancellation retains it.
    handle_event({1,480,77,1,0,0});assert(picker.window&&picker.folder_only&&!extraction.active());
    picker.focus=NativeFileDialog::ADDRESS;native_copy(picker.address,256,"/home/projects");
    picker_event({5,0,0,'\n',1,0});assert(!picker.window&&!strcmp(destination,"/home/projects")&&!extraction.active());
    open_destination_picker();picker_event({7,0,0,0,0,0});assert(!strcmp(destination,"/home/projects"));
    native_copy(destination,256,"/home");
    assert(open_when_done);handle_event({1,30,116,1,0,0});assert(!open_when_done);
    opened_app.clear();begin_extract();assert(extraction.active());
    for(unsigned i=0;extraction.active()&&i<20000;++i)advance_extraction();
    assert(extraction.success&&exiting&&opened_app.empty());
    exiting=false;open_when_done=true;open_archive("/home/demo.zip");while(archive.indexing)archive.step();
    begin_extract();for(unsigned i=0;extraction.active()&&i<20000;++i)advance_extraction();
    assert(extraction.success&&exiting&&opened_app=="/bin/explorer.wiz"&&opened_document==extraction.root);
    exiting=false;open_archive("/home/demo.zip");while(archive.indexing)archive.step();begin_extract();
    handle_event({5,0,0,27,0,0});assert(exiting&&extraction.cancelled&&!extraction.active());
    files["/home/.archive.cfg"]={"/home/projects"};remembered_destination[0]=0;io_limit=2;
    read_destination_preference();assert(!strcmp(remembered_destination,"/home/projects"));
    open_archive("/home/demo.zip");assert(!strcmp(destination,"/home/projects"));
    files["/home/.archive.cfg"]={"/missing"};remembered_destination[0]=0;read_destination_preference();assert(!remembered_destination[0]);
    archive.close();puts("PASS: compact extraction, thin field borders, explicit start, open-folder option and cancellation");
}
