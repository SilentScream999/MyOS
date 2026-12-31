#include <cstring>
#define NATIVE_HOST_TEST
#include "user/file_search.cpp"
#include "native_tools_fs.h"
int main(int argc,char** argv){
    files["/home/Notes.TXT"]={"notes"};files["/home/projects/notes.md"]={"nested"};
    files["/home/.hidden notes"]={"hidden"};files["/home/other"]={"x"};
    assert(!search.begin("relative","notes"));assert(!search.begin("/home",""));
    assert(search.begin("/home","NOTES"));search.step(1);assert(search.active);
    for(unsigned i=0;search.active&&i<100;++i)search.step(1);
    assert(!search.active&&search.count==3&&!search.skipped);
    tool_open("/home/projects/notes.md");assert(opened_app=="/bin/quill.wiz");
    tool_open("/home/sample.DOCX");assert(opened_app=="/bin/quill.wiz");
    tool_open("/home/test.XLSX");assert(opened_app=="/bin/ledger.wiz");
    tool_open("/home/data.CSV");assert(opened_app=="/bin/ledger.wiz");
    selected=0;open_selected();assert(opened_app=="/bin/notepad.wiz");
    open_selected(true);assert(opened_app=="/bin/explorer.wiz"&&opened_document=="/home");
    assert(search.begin("/home","notes"));search.step(1);search.cancel();unsigned count=search.count;
    search.step(100);assert(search.cancelled&&!search.active&&search.count==count);
    unreadable.insert("/home/projects");assert(search.begin("/home","notes"));
    for(unsigned i=0;search.active&&i<100;++i)search.step(1);assert(search.skipped==1&&search.count==2);unreadable.clear();
    for(unsigned i=0;i<1100;++i)files["/home/match-"+std::to_string(i)]={""};
    assert(search.begin("/home","match"));for(unsigned i=0;search.active&&i<2000;++i)search.step();
    assert(search.truncated&&search.count==1024);assert(search.begin("/home","NOTES"));
    while(search.active)search.step();
    // Depth and path limits produce partial results rather than escaping the root.
    std::string deep="/home";for(unsigned i=0;i<130;++i){deep+="/a";folders.insert(deep);}
    assert(search.begin("/home","a"));while(search.active)search.step();assert(search.skipped>0);
    // A second search retains neither results nor limits from the previous run.
    assert(search.begin("/home","notes"));while(search.active)search.step();assert(search.count==3);
    std::vector<uint32_t> pixels;
    for(auto [w,h]:{std::pair{560,360},std::pair{820,540},std::pair{1200,720}}){pixels.assign(w*h,0);surface={pixels.data(),w,h};scroll=0;selected=0;render();}
    pixels.assign(820*540,0);surface={pixels.data(),820,540};render();if(argc>1)capture(argv[1],surface);
    handle_event({5,0,0,27,0,0});assert(search.cancelled==false); // Finished result stays usable.
    puts("PASS: incremental search, case folding, nested/hidden items, cancel, errors, limits, open and layouts");
}
