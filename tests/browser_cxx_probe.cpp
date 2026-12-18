#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>
#include <string>
#include <atomic>
#include <thread>
#include <condition_variable>
#include <cstdint>

// Link template instantiations without a Linux runtime or startup objects.
alignas(64) static thread_local int local_number=73;
static int constructed,destroyed;
struct Marker {
    Marker(){++constructed;}
    ~Marker(){++destroyed;}
};
static Marker startup;
static void detached(){
    static Marker once;
    static thread_local Marker local;
}
extern "C" int cxx_thread_probe(){
    if(constructed!=1)return 0;
    struct alignas(128) Wide { unsigned char data[128]; };
    auto wide=new(std::nothrow) Wide[2];
    if(!wide||reinterpret_cast<uintptr_t>(wide)%128)return 0;
    delete[] wide;
    void* p=nullptr;
    if(posix_memalign(&p,24,32)!=22||p)return 0;
    if(posix_memalign(&p,4096,45)||reinterpret_cast<uintptr_t>(p)%4096)return 0;
    memset(p,33,45);
    p=realloc(p,8192);
    if(!p||static_cast<unsigned char*>(p)[44]!=33)return 0;
    free(p);
    for(int i=0;i<40;++i){
        std::thread(detached).detach();
        std::this_thread::yield();
    }
    if(constructed!=42||destroyed!=40)return 0;
    auto start=std::chrono::steady_clock::now();
    std::mutex mutex;
    std::condition_variable changed;
    int phase=0;
    auto main=std::this_thread::get_id();
    std::thread worker([&]{
        std::unique_lock lock(mutex);
        changed.wait(lock,[&]{return phase==1;});
        phase=main==std::this_thread::get_id()?-1:2;
        changed.notify_one();
    });
    std::this_thread::yield();
    {
        std::unique_lock lock(mutex);
        phase=1;
        changed.notify_all();
        changed.wait(lock,[&]{return phase!=1;});
    }
    worker.join();
    std::unique_lock lock(mutex);
    auto delay=std::chrono::milliseconds(6);
    if(changed.wait_for(lock,delay)!=std::cv_status::timeout)return 0;
    std::this_thread::sleep_for(delay);
    return phase==2&&!worker.joinable()&&std::chrono::steady_clock::now()>=start+delay*2;
}
extern "C" int cxx_probe(int value,void (*handoff)()){
    if(reinterpret_cast<uintptr_t>(&local_number)%64||local_number!=73)return 0;
    local_number=value;
    std::atomic<int> counter{0};
    std::vector<std::string> strings;
    for(int i=0;i<40;++i){
        strings.emplace_back("Wyzar native browser worker");
        strings.back().push_back('A'+value);
        ++counter;
    }
    handoff();
    return local_number==value&&counter.load()==40&&strings.size()==40&&
        strings[20].back()=='A'+value&&strings[1].find("browser")==13;
}
