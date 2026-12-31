#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>
#include "../src/gui/resources.h"

static int live=0;
static int allocations_before_failure=-1;
static unsigned checkpoints=0;
static void checkpoint(){++checkpoints;}
void* image_allocate(uint64_t size) {
    if(allocations_before_failure==0)return nullptr;
    if(allocations_before_failure>0)--allocations_before_failure;
    void* p=std::malloc(size); if(p) ++live; return p;
}
void image_deallocate(void* p) { if(p) { --live; std::free(p); } }
static std::map<std::string,std::vector<uint8_t>> files;
static std::map<std::string,std::vector<std::pair<std::string,bool>>> directories;
static std::vector<std::string> reads;
static uint8_t* read_file(const char* path,uint64_t limit,uint64_t* size) {
    reads.emplace_back(path);
    auto it=files.find(path); if(it==files.end() || it->second.empty() || it->second.size()>limit) return nullptr;
    *size=it->second.size(); auto* out=(uint8_t*)image_allocate(*size);
    std::memcpy(out,it->second.data(),*size); return out;
}
static int list(const char* path,uint64_t index,char* name,bool* directory) {
    const auto& entries=directories[path]; if(index>=entries.size()) return 0;
    std::strcpy(name,entries[index].first.c_str()); *directory=entries[index].second; return 1;
}
static void text(const char* path,const char* value) { files[path]=std::vector<uint8_t>(value,value+std::strlen(value)); }
static std::vector<uint8_t> read(const std::string& path) {
    std::ifstream file(path,std::ios::binary); assert(file.good());
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(file)),{});
}
int main(int argc,char** argv) {
    assert(argc==3);
    resources::Store store{{read_file,list,nullptr,checkpoint}};
    auto alpha=read(std::string(argv[1])+"/alpha.png"),blue=read(std::string(argv[1])+"/blue.png");
    resources::App app{};
    const char* good="name = Picture App\r\nexec=/apps/pictures/main.wiz\nicon=pictures\nfuture=okay\n";
    assert(resources::manifest((const uint8_t*)good,std::strlen(good),"pictures",&app));
    assert(resources::equal(app.name,"Picture App"));
    for(const char* bad:{"name=x\nexec=relative", "name=x\nexec=/bin/a\nname=duplicate",
                         "exec=/bin/a", "name=x\nexec=/bin/a\nicon=../bad",
                         "name=x\nexec=/bin/a\nicon=", "broken"}) {
        auto previous=app;
        assert(!resources::manifest((const uint8_t*)bad,std::strlen(bad),"pictures",&app));
        assert(std::memcmp(&previous,&app,sizeof(app))==0);
    }
    assert(!resources::manifest((const uint8_t*)good,std::strlen(good),"..",&app));
    text("/etc/icons.cfg","custom\n");
    files["/share/icons/hicolor/32x32/apps/pictures.png"]=alpha;
    // A theme's larger supplied image wins over a fallback theme's exact size.
    files["/share/icons/custom/48x48/apps/pictures.png"]=blue;
    files["/share/icons/hicolor/32x32/apps/application-default.png"]=alpha;
    const Image* found=store.lookup("custom","pictures",32); assert(found && found->pixels[0]==0xff0000ff);
    Image scaled{}; assert(store.icon("custom","pictures",32,&scaled));
    assert(scaled.width==32 && scaled.height==16); image_free(&scaled);
    auto decodes=store.decodes;
    assert(store.lookup("custom","pictures",32)); assert(store.decodes==decodes && store.hits>0);
    // Same path, same dimensions, changed bytes: update without a reboot/build.
    files["/share/icons/custom/48x48/apps/pictures.png"]=alpha;
    found=store.lookup("custom","pictures",32); assert(found && found->pixels[0]==0x80800000);
    assert(store.decodes==decodes+1);
    files["/share/icons/custom/48x48/apps/pictures.png"]={0,1,2};
    assert(store.icon("custom","pictures",32,&scaled)); assert(scaled.pixels[0]==0x80800000); image_free(&scaled);
    files["/home/.local/share/icons/custom/32x32/apps/pictures.png"]=blue;
    found=store.lookup("custom","pictures",32); assert(found && found->pixels[0]==0xff0000ff);
    files["/apps/pictures/icon.png"]=alpha;
    assert(store.icon("custom","/apps/pictures/icon.png",24,&scaled)); image_free(&scaled);
    files["/apps/pictures/fake.png"]=read(argv[2]);
    assert(!store.load("/apps/pictures/fake.png")); // JPEG is supported for images, PNG is the icon contract.

    directories["/apps"]={{"pictures",true},{"invalid",true},{"..",true}};
    text("/apps/pictures/app.manifest",good);
    text("/apps/invalid/app.manifest","name=bad\nexec=relative");
    directories["/bin"]={{"counter.wiz",false},{"init.elf",false},{"README",false},{"folder.elf",true}};
    reads.clear(); decodes=store.decodes;
    auto* catalog=resources::build(store,24,16,24);
    assert(catalog && catalog->count==3);
    assert(resources::equal(catalog->apps[2].app.name,"Terminal"));
    assert(resources::equal(catalog->apps[2].app.exec,"/bin/init.elf"));
    assert(resources::equal(catalog->apps[0].app.id,"pictures"));
    assert(!catalog->apps[0].icons.menu.pixels && !catalog->apps[1].icons.menu.pixels);
    assert(!catalog->apps[0].icons.title.pixels && !catalog->apps[0].icons.task.pixels);
    assert(!catalog->apps[0].icons.popup.pixels);
    assert(store.decodes==decodes);
    for(const auto& path:reads) assert(path.find(".png")==std::string::npos);
    assert(resources::equal(catalog->apps[1].app.exec,"/bin/counter.wiz"));
    resources::Demand demand{}; demand.menu_rows=1; demand.system[0]=true;
    auto* shown=resources::build(store,24,16,24,demand,catalog);
    assert(shown && shown->apps[0].icons.menu.pixels && !shown->apps[1].icons.menu.pixels);
    assert(!shown->apps[0].icons.title.pixels && !shown->apps[0].icons.task.pixels);
    assert(shown->system[0].title.pixels && shown->system[0].task.pixels && !shown->system[0].menu.pixels);
    // Changing visibility alone reuses metadata/pixels without disk reads.
    reads.clear(); decodes=store.decodes;
    demand.menu_rows=0;
    auto* hidden=resources::build(store,24,16,24,demand,shown);
    assert(hidden && hidden->apps[0].icons.menu.pixels==shown->apps[0].icons.menu.pixels);
    assert(hidden->system[0].title.pixels && reads.empty() && store.decodes==decodes);
    // Closing and reopening keeps shared pixels alive after the old snapshot
    // is freed, with no reads, decode, resize or new pixel allocation.
    resources::release(shown);
    demand.menu_rows=1;reads.clear();
    auto* reopened=resources::build(store,24,16,24,demand,hidden);
    assert(reopened&&reads.empty()&&reopened->apps[0].icons.menu.pixels==hidden->apps[0].icons.menu.pixels);
    resources::release(hidden);
    assert(reopened->apps[0].icons.menu.pixels[0]);
    resources::release(reopened);
    demand={}; demand.window_count=1;
    resources::copy(demand.executables[0],256,"/bin/counter.wiz");
    auto* running=resources::build(store,24,16,24,demand,catalog);
    assert(running && running->apps[1].icons.title.pixels && running->apps[1].icons.task.pixels);
    assert(running->apps[1].icons.popup.width==24&&running->apps[1].icons.popup.height==12);
    assert(running->apps[1].icons.popup.pixels==running->apps[1].icons.task.pixels);
    assert(!running->apps[1].icons.menu.pixels && !running->apps[0].icons.title.pixels);
    resources::release(running);
    // High-resolution taskbars use larger icons; fixed-height popup rows must
    // retain their own aspect-preserving size, shared across catalog refreshes.
    demand={};demand.window_count=1;resources::copy(demand.executables[0],256,"/apps/pictures/main.wiz");
    demand.system[0]=true;
    auto* large=resources::build(store,48,32,64,demand,catalog);
    assert(large&&large->apps[0].icons.task.width==64&&large->apps[0].icons.task.height==32);
    assert(large->apps[0].icons.popup.width==24&&large->apps[0].icons.popup.height==12);
    assert(large->system[0].popup.width==24&&large->system[0].popup.height==12);
    reads.clear();decodes=store.decodes;
    auto* large_again=resources::build(store,48,32,64,demand,large);
    assert(large_again&&reads.empty()&&store.decodes==decodes);
    assert(large_again->apps[0].icons.popup.pixels==large->apps[0].icons.popup.pixels);
    resources::release(large);assert(large_again->apps[0].icons.popup.pixels[0]);
    resources::release(large_again);
    resources::release(catalog);
    // Manifest registration takes precedence over the compatibility bin scan.
    text("/apps/pictures/app.manifest","name=Counter\nexec=/bin/counter.wiz\nicon=pictures\n");
    catalog=resources::build(store,24,16,24); assert(catalog && catalog->count==2); resources::release(catalog);
    files.erase("/apps/pictures/app.manifest");
    catalog=resources::build(store,24,16,24); assert(catalog && catalog->count==2);
    assert(resources::equal(catalog->apps[0].app.id,"counter")); resources::release(catalog);
    for(int i=0;i<80;++i) {
        auto path="/home/icon-"+std::to_string(i)+".png";
        files[path]=blue; assert(store.load(path.c_str())); assert(store.bytes<=store.capacity);
    }
    text("/etc/icons.cfg","../../bad\n");
    demand={}; demand.system[0]=true;
    catalog=resources::build(store,24,16,24,demand); assert(catalog && catalog->system[0].title.pixels); resources::release(catalog);
    // Common dialogs use the Explorer theme icon without depending on the
    // calling app or an installed /bin/explorer.wiz executable.
    files["/share/icons/hicolor/32x32/apps/explorer.png"]=blue;
    demand={};demand.system[resources::file_dialog_icon]=true;
    catalog=resources::build(store,24,16,24,demand);
    assert(catalog&&catalog->system[resources::file_dialog_icon].title.pixels);
    assert(catalog->system[resources::file_dialog_icon].title.pixels[0]==0xff0000ff);
    assert(catalog->system[resources::file_dialog_icon].task.pixels[0]==0xff0000ff);
    reads.clear();decodes=store.decodes;
    auto* dialog_again=resources::build(store,24,16,24,demand,catalog);
    assert(dialog_again&&reads.empty()&&store.decodes==decodes);
    resources::release(dialog_again);resources::release(catalog);
    // Discovery grows through several allocations and spans all scan roots.
    directories.clear();files.erase("/etc/icons.cfg");
    for(int i=0;i<150;++i){
        auto id="app"+std::to_string(i);
        directories["/apps"].push_back({id,true});
        auto manifest="name=App "+std::to_string(i)+"\nexec=/apps/"+id+"/main.elf\nicon=pictures\n";
        text(("/apps/"+id+"/app.manifest").c_str(),manifest.c_str());
    }
    directories["/bin"]={{"extra.elf",false},{"init.elf",false}};
    directories["/home/Applications"]={{"personal.elf",false}};
    demand={};demand.menu_first=148;demand.menu_rows=5;
    catalog=resources::build(store,24,16,24,demand);
    assert(catalog&&catalog->count==153);
    assert(!catalog->apps[147].icons.menu.pixels&&catalog->apps[148].icons.menu.pixels);
    assert(resources::equal(catalog->apps[152].app.exec,"/home/Applications/personal.elf"));
    demand.menu_first=0;demand.menu_rows=3;demand.menu_ahead=3;
    auto* first_page=resources::build(store,24,16,24,demand,catalog);
    assert(first_page&&first_page->count==153&&first_page->apps[0].icons.menu.pixels);
    assert(first_page->apps[148].icons.menu.pixels==catalog->apps[148].icons.menu.pixels);
    assert(first_page->apps[5].icons.menu.pixels&&!first_page->apps[6].icons.menu.pixels);
    resources::release(first_page);
    int before=live;
    // Fail initial metadata allocation and each subsequent growth allocation.
    for(int allowed=1;allowed<=4;++allowed){
        allocations_before_failure=allowed;
        assert(!resources::build(store,24,16,24,{},catalog));
        allocations_before_failure=-1;
        assert(live==before&&catalog->count==153&&catalog->apps[148].icons.menu.pixels[0]);
    }
    resources::release(catalog);
    demand={}; demand.menu_rows=1;
    resources::copy(demand.menu_query,sizeof(demand.menu_query),"APP 149");
    catalog=resources::build(store,24,16,24,demand);
    assert(catalog&&catalog->apps[149].icons.menu.pixels&&!catalog->apps[0].icons.menu.pixels);
    assert(resources::menu_matches(catalog->apps[152].app,"PERSONAL"));
    assert(!resources::menu_matches(catalog->apps[149].app,"App 149x"));
    resources::release(catalog);
    // Home is real user pins first, then curated system favorites, while
    // All Apps and search use alphabetical indices without changing identities.
    resources::Entry example[5]{};
    const char* ids[]={"settings","pin-z","explorer","pin-a","custom"};
    const char* names[]={"Settings","Zebra","File Explorer","Alpha","Custom"};
    const char* paths[]={"/bin/settings.wiz","/home/z.wiz","/bin/explorer.wiz","/home/a.wiz","/home/custom.elf"};
    for(int i=0;i<5;++i){
        resources::copy(example[i].app.id,sizeof(example[i].app.id),ids[i]);
        resources::copy(example[i].app.name,sizeof(example[i].app.name),names[i]);
        resources::copy(example[i].app.exec,sizeof(example[i].app.exec),paths[i]);
        if(i==1||i==3)resources::copy(example[i].app.kind,sizeof(example[i].app.kind),"pinned");
    }
    example[1].app.available=false; // unavailable real pin must remain visible
    resources::Catalog home{};home.apps=example;home.count=5;
    assert(resources::build_menu_order(&home));
    assert(resources::start_home_count(&home)==4);
    assert(resources::start_home_index(&home,0)==3&&resources::start_home_index(&home,1)==1);
    assert(resources::start_home_index(&home,2)==2&&resources::start_home_index(&home,3)==0);
    assert(resources::start_home_index(&home,4)==-1);
    assert(resources::start_list_index(&home,0,"")==3&&resources::start_list_index(&home,1,"")==4);
    assert(resources::start_list_index(&home,0,"sEtTiNgS")==0&&resources::start_list_index(&home,1,"sEtTiNgS")==-1);
    image_deallocate(home.menu_order);
    store.clear(); assert(live==0 && checkpoints>0);
}
