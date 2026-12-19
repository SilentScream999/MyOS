#include "config.h"
#include "SharedMemory.h"
#include "user/native_platform.h"
#include "src/core/vm_abi.h"
#include <cerrno>

// Immutable snapshots only. The guest has a single WebCore event thread.
// The local packet transport duplicates snapshots. Numeric handles never
// cross the kernel channel between the parent and worker.
extern "C" int (*browser_page_descriptor)(int);
namespace {
struct Snapshot {
    void* data;
    size_t bytes;
};
Snapshot slots[32];
Snapshot* lookup(int fd)
{
    if (fd >= 64 && fd < 96 && slots[fd-64].data)
        return &slots[fd-64];
    errno = EBADF;
    return nullptr;
}
void release(void* data, size_t size)
{
    native_platform_call(SYS_PRIVATE_VM, reinterpret_cast<uintptr_t>(data), size, VM_RELEASE);
}
void* allocatePages(size_t size)
{
    if (!size || size > VM_BYTES)
        return nullptr;
    auto result = native_platform_call(SYS_PRIVATE_VM, 0, size, VM_READ | VM_WRITE);
    return result > 0 ? reinterpret_cast<void*>(result) : nullptr;
}
int snapshot(const void* data, size_t bytes)
{
    browser_page_descriptor = [](int fd) -> int {
        return fd >= 64 && fd < 96 && slots[fd-64].data;
    };
    for (int i = 0; i < 32; ++i) {
        if (slots[i].data)
            continue;
        if (auto copy = allocatePages(bytes)) {
            memcpy(copy, data, bytes);
            if (!native_platform_call(SYS_PRIVATE_VM, reinterpret_cast<uintptr_t>(copy), bytes, VM_READ)) {
                slots[i] = {copy, bytes};
                return 64 + i;
            }
            release(copy, bytes);
        }
        errno = ENOMEM;
        return -1;
    }
    errno = EMFILE;
    return -1;
}
}

extern "C" int wyzar_page_dup(int fd)
{
    auto slot = lookup(fd);
    return slot ? snapshot(slot->data, slot->bytes) : -1;
}
extern "C" int wyzar_page_close(int fd)
{
    auto slot = lookup(fd);
    if (!slot)
        return -1;
    release(slot->data, slot->bytes);
    *slot = {};
    return 0;
}

namespace WebCore {
SharedMemoryHandle::SharedMemoryHandle(const SharedMemoryHandle& other)
    : m_handle(other.m_handle.duplicate()), m_size(other.m_size) { }

UnixFileDescriptor SharedMemoryHandle::releaseHandle()
{
    return WTF::move(m_handle);
}

RefPtr<SharedMemory> SharedMemory::allocate(size_t size)
{
    auto data = allocatePages(size);
    if (!data)
        return nullptr;
    auto memory = adoptRef(*new SharedMemory());
    memory->m_size = size;
    memory->m_data = data;
    return memory;
}

SharedMemory::~SharedMemory()
{
    release(m_data, m_size);
}

std::optional<SharedMemory::Handle> SharedMemory::createHandle(Protection protection)
{
    if (protection != Protection::ReadOnly)
        return std::nullopt;
    UnixFileDescriptor fd { snapshot(m_data, m_size), UnixFileDescriptor::Adopt };
    if (!fd)
        return std::nullopt;
    return Handle(WTF::move(fd), m_size);
}

RefPtr<SharedMemory> SharedMemory::map(Handle&& handle, Protection protection, CopyOnWrite cow)
{
    if (protection != Protection::ReadOnly || cow != CopyOnWrite::No || !handle.m_handle)
        return nullptr;
    auto slot = lookup(handle.m_handle.value());
    if (!slot || slot->bytes != handle.size())
        return nullptr;
    auto memory = adoptRef(*new SharedMemory());
    memory->m_data = slot->data;
    memory->m_size = slot->bytes;
    (void)handle.m_handle.release();
    *slot = {};
    return memory;
}
}
