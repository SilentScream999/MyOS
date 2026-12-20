#ifndef exec_h
#define exec_h
#include "../drivers/gpu_launch_trace.h"

// ── exec.h ────────────────────────────────────────────────────────────────────
//
// Phase 6 — ELF Loader & Userspace
//
// ──────────────────────────────────────────────────────────────────────────────

#include "elf.h"
#include "vm_abi.h"
#include "pagingstuff.h"
#include "task.h"
#include "helpers.h"
#include "syscall.h" // For enter_usermode
#include "wiz.h"

#include "frame_gap_trace.h"

// ── exec_trampoline ───────────────────────────────────────────────────────────
// This is the kernel-level stub that the scheduler jumps to when it first
// schedules our new user task. It drops privileges and enters ring 3.
static void exec_trampoline() {
    if (!g_current_task || !g_current_task->user_entry) hcf();
    enter_usermode(g_current_task->user_entry, g_current_task->user_stack);
}
// Yield only outside allocator/page-table/filesystem critical sections. Each
// loader owns its file and unpublished address space until the task is ready.
// A yield with no runnable peer sleeps until the next interrupt. Throttle
// voluntary yields by elapsed time, keeping the small filesystem lock holds.
static void exec_load_checkpoint(uint64_t& last){
    if(g_tick_count-last<2)return;
    last=g_tick_count;
    uint64_t flags;__asm__ volatile("pushfq; popq %0":"=r"(flags)::"memory");
    if(g_scheduler_ready&&(flags&(1u<<9)))yield();
}

// ── execve_memory ─────────────────────────────────────────────────────────────
// Load an ELF executable from a memory buffer, create a new process around it,
// and return the ready Task*.

static Task* execve_memory(const uint8_t* elf_data,WifiServiceLaunch** wifi_start=nullptr) {
    if (!elf_data) return nullptr;

    const Elf64_Ehdr* ehdr = (const Elf64_Ehdr*)elf_data;
    if (!elf_check_magic(ehdr)) {
        print((char*)"execve: Invalid ELF magic bytes!");
        return nullptr;
    }
    
    // Populate the unpublished address space through HHDM so large BSS segments
    // can be cleared with preemption enabled, without switching the caller's CR3.
    uint64_t new_cr3;
    { TtyIrqGuard guard; new_cr3=create_user_page_table(); }
    
    uint64_t checkpoint=g_tick_count;
    // Iterate over Program Headers to map segments
    const Elf64_Phdr* phdr = (const Elf64_Phdr*)(elf_data + ehdr->e_phoff);
    for (int i = 0; i < ehdr->e_phnum; i++) {
        if (phdr[i].p_type == PT_LOAD) {
            uint64_t vaddr  = phdr[i].p_vaddr;
            uint64_t memsz  = phdr[i].p_memsz;
            uint64_t filesz = phdr[i].p_filesz;
            uint64_t offset = phdr[i].p_offset;
            
            // Align start and end to 4 KiB pages
            uint64_t start_page = vaddr & ~(PAGE_SIZE - 1);
            uint64_t end_page   = (vaddr + memsz + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
            
            // Allocate and map physical pages for this segment
            for (uint64_t p = start_page; p < end_page; p += PAGE_SIZE) {
                uint64_t phys;
                {
                    TtyIrqGuard guard;
                    phys=alloc_phys_page();
                    map_page_in(new_cr3,p,phys,0x04|0x02|USER_PAGE_OWNED);
                }
                auto* destination=(uint8_t*)(HHDM+phys);
                // alloc_phys_page already zeroes the entire page, including BSS.
                uint64_t begin=p>vaddr?p:vaddr;
                uint64_t end=p+PAGE_SIZE;
                if(end>vaddr+filesz)end=vaddr+filesz;
                if(end>begin)memcpy(destination+(begin-p),elf_data+offset+(begin-vaddr),end-begin);
                if(((p-start_page)/PAGE_SIZE+1)%64==0)exec_load_checkpoint(checkpoint);
            }
        }
    }
    
    // ── Allocate User Stack ───────────────────────────────────────────────────
    // We place the user stack near the top of the 128 TiB canonical user space.
    static_assert(ELF_STACK_BYTES % PAGE_SIZE == 0);
    uint64_t user_stack_top    = ELF_STACK_TOP;
    uint64_t user_stack_bottom = user_stack_top - ELF_STACK_BYTES;
    
    for (uint64_t p = user_stack_bottom; p < user_stack_top; p += PAGE_SIZE) {
        uint64_t phys;
        {
            TtyIrqGuard guard;
            phys=alloc_phys_page();
            map_page_in(new_cr3,p,phys,0x04|0x02|USER_PAGE_OWNED);
        }
        // alloc_phys_page guarantees a zeroed stack page.
        if(wifi_start&&p+PAGE_SIZE==user_stack_top)
            *wifi_start=(WifiServiceLaunch*)(HHDM+phys+PAGE_SIZE-sizeof(WifiServiceLaunch));
    }
    
    // ── Create the PCB ────────────────────────────────────────────────────────
    Task* t = task_create_user(exec_trampoline, new_cr3, 4); // 4 pages for kernel stack
    t->user_entry = ehdr->e_entry;
    t->user_stack = elf_user_entry_stack(wifi_start?WIFI_START_ADDRESS:user_stack_top);
    
    return t;
}

// ── execve_path ───────────────────────────────────────────────────────────────
// Load a .wiz or .elf app from VFS. The filename extension does not select a
// loader. A file that ends in a valid .wiz footer is a package: only its ELF
// image is read into memory (icons and data stay on disk), and its manifest
// must be well-formed and not demand a newer ABI. Anything else is a plain ELF.
static int exec_wiz_read(void* ctx, wiz_u64 offset, void* buf, wiz_u64 len) {
    file* f = (file*)ctx;
    if (!len) return 1;
    f->offset = offset;
    return vfs_read(f, buf, len) == len;
}

static bool exec_check_package(file* f, uint64_t file_size, uint64_t* load_size) {
    wiz_package pkg;
    int status = wiz_open(&pkg, exec_wiz_read, f, file_size);
    if (status == WIZ_E_NOT_WIZ) { f->offset = 0; return true; }       // ordinary ELF
    if (status == 0) {
        // Task stacks are small and this kernel builds at -O0: keep the 5 KiB of
        // manifest state on the heap.
        wiz_manifest* manifest = (wiz_manifest*)kmalloc(sizeof(wiz_manifest));
        wiz_u8* scratch = (wiz_u8*)kmalloc(WIZ_MAX_MANIFEST);
        if (!manifest || !scratch) { kfree(manifest); kfree(scratch); return false; }
        status = wiz_read_manifest_with(&pkg, manifest, scratch);
        if (status == 0) status = wiz_manifest_check_package(manifest);
        kfree(manifest); kfree(scratch);
        if (status == 0) { *load_size = pkg.footer.elf_size; f->offset = 0; return true; }
    }
    print((char*)"[exec] rejected .wiz package: ");
    print((char*)wiz_error_text(status));
    return false;
}

static Task* execve_path(const char* path) {
    if (!path) return nullptr;
    file f;
    if (vfs_open(path, 0, &f) != 0) {
        print((char*)"[exec] failed to open: ");
        print((char*)path);
        return nullptr;
    }

    uint64_t checkpoint=g_tick_count;
    const bool worker=!strcmp(path,"/share/system/webcore-page.elf");
    FileSnapshot snapshot{};
    bool cacheable=worker && g_current_task && !vfs_file_snapshot(&f,path,&snapshot)
        && snapshot.size==f.vn->size && snapshot.size<=80*1024*1024;
    if(worker && g_current_task && pageExecutable.owner==g_current_task){
        const auto& saved=pageExecutable.snapshot;
        if(cacheable && saved.identity==snapshot.identity && saved.revision==snapshot.revision
           && saved.size==snapshot.size){
            vfs_close(&f);
            Task* child=execve_memory(pageExecutable.bytes);
            if(child)strcpy(child->executable,path);
            return child;
        }
        kfree(pageExecutable.bytes);
        pageExecutable={};
    }
    uint64_t sz = f.vn->size;
    if (sz < sizeof(Elf64_Ehdr)) {
        vfs_close(&f);
        return nullptr;
    }
    if (sz >= WIZ_FOOTER_SIZE && !exec_check_package(&f, sz, &sz)) {
        vfs_close(&f);
        return nullptr;
    }
    uint64_t image_limit = 32 * 1024 * 1024;
    // Only the bundled page worker needs the larger WebKit image.
    if (worker) image_limit = 80 * 1024 * 1024;
    if (sz < sizeof(Elf64_Ehdr) || sz > image_limit) {
        vfs_close(&f);
        return nullptr;
    }

    uint8_t* buf = (uint8_t*)kmalloc(sz);
    if (!buf) {
        vfs_close(&f);
        return nullptr;
    }

    // Bound each filesystem-lock hold. Batch the large bundled worker to
    // amortize repeated filesystem open/seek work, then yield outside the lock.
    uint64_t read_bytes=0,revision=f.vn->revision;
    while(read_bytes<sz){
        uint64_t amount=sz-read_bytes;if(amount>(worker?262144u:65536u))amount=worker?262144u:65536u;
        uint64_t got=vfs_read(&f,buf+read_bytes,amount);
        if(!got||got>amount||f.vn->revision!=revision)break;read_bytes+=got;
        exec_load_checkpoint(checkpoint);
    }
    cacheable=cacheable && read_bytes==sz && vfs_snapshot_matches(&f,path,snapshot);
    vfs_close(&f);

    if (read_bytes != sz) {
        kfree(buf);
        return nullptr;
    }

    Task* t = execve_memory(buf);
    if (t) vfs_resolve_path(g_current_task ? g_current_task->cwd : "/", path,
                            t->executable, sizeof(t->executable));
    if(t && cacheable){
        TtyIrqGuard guard;
        if(!pageExecutable.owner){
            pageExecutable={g_current_task,snapshot,buf};
            buf=nullptr;
        }
    }
    if(buf)kfree(buf);
    return t;
}

// Packages declare their subsystem; legacy executables default to console.
static bool exec_is_gui(const char* path) {
    file f{};if(vfs_open(path,0,&f)!=0)return false;
    wiz_package pkg;bool gui=false;
    if(wiz_open(&pkg,exec_wiz_read,&f,f.vn->size)==0){
        auto* m=(wiz_manifest*)kmalloc(sizeof(wiz_manifest));auto* scratch=(wiz_u8*)kmalloc(WIZ_MAX_MANIFEST);
        if(m&&scratch&&wiz_read_manifest_with(&pkg,m,scratch)==0&&wiz_manifest_check_package(m)==0)
            gui=(m->seen&WIZ_KEY_TYPE)&&wiz_str_equal(m->type,"gui");
        kfree(m);kfree(scratch);
    }
    vfs_close(&f);return gui;
}
static Task* exec_console_host(const char* path) {
    Task* host=execve_path("/share/system/console.elf");
    if(!host)return nullptr;
    auto* console=(AppConsole*)kmalloc(sizeof(AppConsole));
    if(!console){task_free(host);return nullptr;}
    memset(console,0,sizeof(*console));
    console->refs=1;console->echo=true;console->host_pid=host->pid;
    console->geometry[0]=wm_win_x;console->geometry[1]=wm_win_y+g_title_h;
    console->geometry[2]=test_w;console->geometry[3]=test_h;
    host->console=console;host->console_host=true;
    strcpy(host->launch_target,path);
    return host;
}
static int64_t launch_program(const char* path,bool desktop,bool* gui,const char* document) {
#if GPU_FRAME_DIAGNOSTICS
    GpuGapScope load(GpuGapActivity::Launch,path);
#endif
    GpuLaunchTrace* trace=nullptr;
    if(GPU_RCS_ALPHA){
        TtyIrqGuard guard;
        trace=gpu_launch_begin(path);
    }
    if(app_path_is_shell(path)&&!desktop)return -1;
    *gui=exec_is_gui(path);bool host=desktop&&!*gui;
    if(document&&*document&&!*gui&&desktop)return -1; // Private console hosts do not forward documents yet.
    Task* t=host?exec_console_host(path):execve_path(path);if(!t)return -1;
    t->parent_pid=(desktop||*gui)?0:g_current_task?g_current_task->pid:0;
    if(g_current_task)strcpy(t->cwd,g_current_task->cwd);
    if(document)strcpy(t->document_path,document);
    t->gui_app=desktop||*gui;
    t->focus_first_window=desktop;
    if(!desktop&&!*gui&&g_current_task&&g_current_task->console){
        TtyIrqGuard guard;
        auto* c=(AppConsole*)g_current_task->console;
        t->console=c;++c->refs;c->foreground=t->pid;
    }
    if(!t->console&&!desktop&&!*gui&&t->parent_pid==g_terminal_shell_pid)g_terminal_foreground_pid=t->pid;
    if(trace){trace->pid=t->pid;trace->ready=gpu_launch_now();}
    scheduler_add_task(t);return t->pid;
}
#endif // exec_h
