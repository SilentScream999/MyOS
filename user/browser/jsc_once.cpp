// Match the libstdc++ 14 call_once ABI with compiler-emulated TLS.
// A host libstdc++ built for ELF TLS has a different storage model.
#include <mutex>
namespace std {
__thread void* __once_callable;
__thread void (*__once_call)();
extern "C" void __once_proxy() { __once_call(); }
}
