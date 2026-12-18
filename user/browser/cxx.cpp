// Out-of-line hooks for the GNU libstdc++ headers used by the WSL toolchain.
// Link exclusively to Wyzar runtime symbols. No system libstdc++ or libpthread.
#include <new>
#include <thread>
#include <condition_variable>
#include <cstdlib>
#include "user/native_platform.h"

void* operator new(size_t n,std::align_val_t a){
    if(auto p=aligned_alloc(static_cast<size_t>(a),n))return p;
    abort();
}
void* operator new[](size_t n,std::align_val_t a){return ::operator new(n,a);}
void operator delete(void* p,std::align_val_t) noexcept{free(p);}
void operator delete[](void* p,std::align_val_t) noexcept{free(p);}
void operator delete(void* p,size_t,std::align_val_t) noexcept{free(p);}
void operator delete[](void* p,size_t,std::align_val_t) noexcept{free(p);}
void* operator new(size_t n,const std::nothrow_t&) noexcept{return malloc(n?n:1);}
void* operator new[](size_t n,const std::nothrow_t&) noexcept{return malloc(n?n:1);}
void* operator new(size_t n,std::align_val_t a,const std::nothrow_t&) noexcept{
    return aligned_alloc(static_cast<size_t>(a),n);
}
void* operator new[](size_t n,std::align_val_t a,const std::nothrow_t& tag) noexcept{
    return ::operator new(n,a,tag);
}
const std::nothrow_t std::nothrow{};

static_assert(sizeof(pthread_t)==8 && sizeof(pthread_mutex_t)>=16 &&
              alignof(pthread_mutex_t)>=8 && sizeof(pthread_cond_t)>=4);
namespace std {
void terminate() noexcept {abort();}
void __throw_system_error(int){abort();}
thread::_State::~_State()=default;
void thread::_M_start_thread(_State_ptr state,void(*)()){
    pthread_t handle;
    auto entry=[](void* raw)->void*{
        _State_ptr owned(static_cast<_State*>(raw));
        owned->_M_run();
        return nullptr;
    };
    // pthread_create only enqueues. Transfer ownership before the next yield.
    if(pthread_create(&handle,nullptr,entry,state.get()))abort();
    state.release();
    _M_id=id(handle);
}
void thread::join(){
    if(!joinable()||pthread_join(native_handle(),nullptr))abort();
    _M_id=id();
}
unsigned thread::hardware_concurrency() noexcept{return 1;}
void thread::detach(){
    if(!joinable()||pthread_detach(native_handle()))abort();
    _M_id=id();
}
condition_variable::condition_variable() noexcept=default;
condition_variable::~condition_variable() noexcept=default;
void condition_variable::notify_one() noexcept{_M_cond.notify_one();}
void condition_variable::notify_all() noexcept{_M_cond.notify_all();}
void condition_variable::wait(unique_lock<mutex>& lock) noexcept{
    if(!lock.owns_lock()||pthread_cond_wait(native_handle(),lock.mutex()->native_handle()))abort();
}
chrono::steady_clock::time_point chrono::steady_clock::now() noexcept{
    return time_point(chrono::milliseconds(native_monotonic_ms()));
}
}
