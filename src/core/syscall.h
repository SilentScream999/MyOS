#ifndef syscall_h
#define syscall_h
#include "fp_context.h"
#include "ipc.h"

// ── syscall.h ─────────────────────────────────────────────────────────────────
//
// Phase 4 — Syscall Interface + User Mode Prep
//
// MECHANISM: SYSCALL / SYSRET  (AMD64 fast-call path, same as Linux x86-64)
//
//   SYSCALL is a non-privileged instruction.  When executed it:
//     1. Saves RIP    → RCX   (return address for SYSRET)
//     2. Saves RFLAGS → R11   (restored by SYSRET)
//     3. Loads RIP from IA32_LSTAR MSR   (our entry point)
//     4. Loads CS/SS from IA32_STAR MSR  (kernel selectors)
//     5. Clears RFLAGS bits set in IA32_SFMASK (disables interrupts)
//
//   SYSRET (REX.W=1, 64-bit):
//     1. Restores RIP    from RCX
//     2. Restores RFLAGS from R11
//     3. CS = STAR[63:48]+16 | 3,  SS = STAR[63:48]+8
//        Set RPL=3 in STAR itself: AMD does not force SS.RPL to 3.
//
// MSR VALUES (derived from gdt.h layout):
//   STAR[47:32] = 0x08  syscall  CS=0x08(kcode)  SS=0x08+8=0x10(kdata)
//   STAR[63:48] = 0x13  sysretq  CS=0x13+16=0x23  SS=0x13+8=0x1B
//                                   SEG_USER_CODE         SEG_USER_DATA
//   LSTAR       = &syscall_entry
//   SFMASK      = (1<<9)   clear IF on syscall entry
//   EFER       |= (1<<0)   SCE — enables the SYSCALL instruction
//
// CALLING CONVENTION (Linux x86-64 ABI):
//   RAX = syscall number (in) / return value (out)
//   RDI = arg1,  RSI = arg2,  RDX = arg3
//   RCX destroyed by SYSCALL (holds user RIP)
//   R11 destroyed by SYSCALL (holds user RFLAGS)
//
// KERNEL STACK:
//   A dedicated 32 KiB static stack is used for every syscall.
//   TSS.rsp[0] is also pointed here so hardware interrupts arriving in
//   ring 3 land on a valid stack.
//
// RING 3 TRANSITION:
//   enter_usermode(entry_va, user_stack_va) builds an IRETQ frame and
//   executes it, landing at entry_va in ring 3 with RSP = user_stack_va.
//
// SYSCALL NUMBERS (match Linux x86-64 for forward compatibility):
//    1 = sys_write   (fd, buf_va, len)  -> bytes written
//   39 = sys_getpid ()                  -> current PID
//   60 = sys_exit   (code)              -> does not return
//
// DEPENDENCIES:
//   gdt.h       -- g_tss, SEG_USER_CODE, SEG_USER_DATA
//   scheduler.h -- g_current_task, task_exit()
//   helpers.h   -- print, hcf
// ──────────────────────────────────────────────────────────────────────────────

#include <stdint.h>
#include "gdt.h"
#include "helpers.h"
#include "scheduler.h"
#include "process_info.h"
#include "system_about.h"
static uint32_t g_about_firmware=ABOUT_FW_UNKNOWN;
#include "vfs.h"
#include "app.h"
#include "tty.h"
#include "acpi.h"
#include "wm.h"
#include "app_console.h"
#include "drivers/hda.h"
#include "firmware_diag.h"
#include "drivers/rtl8139.h"
#include "platform_service.h"
#include "file_operations.h"
#include "gui/game_input.h"
static GameInput game_input_snapshot(Window*);

// ── MSR addresses ─────────────────────────────────────────────────────────────

#define MSR_EFER   0xC0000080u
#define MSR_STAR   0xC0000081u
#define MSR_LSTAR  0xC0000082u
#define MSR_SFMASK 0xC0000084u

static inline void wrmsr(uint32_t msr, uint64_t val) {
    uint32_t lo = (uint32_t)(val);
    uint32_t hi = (uint32_t)(val >> 32);
    __asm__ volatile ("wrmsr" :: "c"(msr), "a"(lo), "d"(hi) : "memory");
}

static inline uint64_t rdmsr(uint32_t msr) {
    uint32_t lo, hi;
    __asm__ volatile ("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((uint64_t)hi << 32) | lo;
}

// ── Syscall kernel stack tracking ─────────────────────────────────────────────
// Every user task has its own private kernel stack allocated in its Task PCB.
// CpuLocal::kernel_stack_top is maintained by the scheduler so syscall_entry switches
// directly to the current task's private kernel stack.
// CpuLocal::user_rsp_scratch is a temporary stash used ONLY while interrupts are disabled
// before user RSP is pushed onto the task's private stack.


// ── Syscall numbers ───────────────────────────────────────────────────────────

#define SYS_READ    0u
#define SYS_WRITE   1u
#define SYS_OPEN    2u
#define SYS_CLOSE   3u
#define SYS_STAT    4u
#define SYS_LSEEK   8u
#define SYS_SCROLL  16u
#define SYS_TTYRAW  17u
#define SYS_TTYECHO 18u
#define SYS_TTYFLUSH_INPUT 19u
#define SYS_TTYTAKE_LAUNCH 20u
#define SYS_SLEEP   35u
#define SYS_GETPID  39u
#define SYS_READDIR 40u
#define SYS_SPAWN   59u
#define SYS_EXIT    60u
#define SYS_WAITPID 61u
#define SYS_FSYNC   74u
#define SYS_FTRUNCATE 77u
#define SYS_RENAME 82u
#define SYS_REPLACE 138u
#define SYS_GETCWD  79u
#define SYS_EXEPATH 210u   // path of the calling program (like /proc/self/exe)
#define SYS_EXCHANGE 211u  // atomically swap two closed files in one directory
#define SYS_TRYWAIT 212u   // nonblocking wait for one child; 0 means still running
#define SYS_LAUNCH 213u    // subsystem-aware launch; desktop origin=1, shell origin=0
#define SYS_CONSOLE 214u   // private console-host channel
#define SYS_DOCUMENT_PATH 215u // copy the optional launch document path
#define SYS_OPEN_WITH 216u // app path, document path, origin (0=desktop,1=shell)
#define SYS_TEXT_CLIPBOARD 217u // action 0=set bytes, 1=get NUL-terminated text
#define SYS_PROCESS_INFO 218u // (records, capacity|placement flag, totals, metadata?, placement?)
#define SYS_KERNEL_CPU 219u // (KernelCpuInfo*); renew PID 0 profiling lease
#define SYS_EJECT 220u // external drive path; 0=done, 1=no explicit flush, -2=busy, -3=flush failed
#define SYS_STORAGE_STATE 221u // 0=generation,1=eject support,2=owning mount path,3=directory mount enumeration
#define SYS_AUDIO 224u // action 0=query,1=test,2=alt DAC,3=firmware status,4=unmute,5=toggle; kind 0=auto,1=speaker,2=headphone,3=line
#define SYS_FIRMWARE_DIAG 225u // bounded Fn trace and read-only ACPI table export
#define SYS_CPU_INFO 226u // CpuSnapshot*: per-logical-processor idle/time snapshot
#define SYS_CPU_TOPOLOGY 227u // CpuTopology*: physical-core grouping of online logical CPUs
#define SYS_GPU_INFO 228u
#define SYS_FILE_OPERATION 229u // 0=snapshot,1=validate,2=guarded consume,3=publish staged file
#define SYS_WIN_INPUT 231u // (owned window, GameInput*, sizeof(GameInput))
#define SYS_WIN_POINTER 232u // (owned window, RelativeInput*, size, mode)
#define SYS_WIN_FULLSCREEN 233u // owned window; 0 query, 1 enter, 2 exit, 3 hide cursor, 4 show; returns active state
#define SYS_VIDEO_PRESENT 235u
#define SYS_READDIR_INFO 236u
#define SYS_DESKTOP 237u
#define SYS_USER_ALLOC 238u // bytes -> zeroed private pages, retained until exit
static int64_t sys_video_present(int,uint64_t,uint64_t);
#define SYS_AVC_DECODE 234u
static int64_t sys_avc_decode(uint64_t,uint64_t,uint64_t);
static GpuInfo gpu_info_snapshot(GpuDisplay* display);
#define SYS_CHDIR   80u
#define SYS_MKDIR   83u
#define SYS_RMDIR   84u
#define SYS_UNLINK  87u
#define SYS_SHUTDOWN 88u
#define SYS_STATFS  137u
#define SYS_REBOOT   169u

#define SYS_WIN_CREATE    200u
#define SYS_WIN_SYNC      201u
#define SYS_WIN_PUBLISH   222u // (id, first row << 32 | height, 0=full): publish an immutable image.
#define SYS_WIN_ALPHA     223u // (owned id, 0=opaque, 1=premultiplied source-over, 2=frosted backdrop)
#define SYS_WIN_DESTROY   202u
#define SYS_WIN_GET_BUFFER 203u
#define SYS_WIN_DAMAGE     204u   // (win_id, x, y, w, h): part of the surface changed
#define SYS_WIN_POLL_EVENT 205u
#define SYS_WIN_RESIZABLE 206u
#define SYS_WIN_ACCEPT_RESIZE 207u
#define SYS_WIN_INFO 208u
#define SYS_WIN_ROLE 209u // (owned window, role): 0=app, 1=common file dialog

// ── string copying from user ──────────────────────────────────────────────────
// For safety we should check if buf_va is within user limits.
// Right now kernel/user space is unified in our prototype PML4.
static void copy_string_from_user(char* dest, uint64_t src_va, uint64_t max_len) {
    const char* src = (const char*)src_va;
    uint64_t i = 0;
    while (i < max_len - 1 && src[i] != '\0') {
        dest[i] = src[i];
        i++;
    }
    dest[i] = '\0';
}

static void copy_string_to_user(uint64_t dest_va, const char* src, uint64_t len) {
    char* dest = (char*)dest_va;
    for (uint64_t i = 0; i < len; i++) {
        dest[i] = src[i];
    }
}

static bool get_user_path(uint64_t path_va, char* out_path, uint64_t max_len) {
    if (!path_va || !out_path) return false;
    char raw[256];
    copy_string_from_user(raw, path_va, sizeof(raw));
    const char* cwd = g_current_task ? g_current_task->cwd : "/";
    return vfs_resolve_path(cwd, raw, out_path, max_len);
}

// ── sys_open ──────────────────────────────────────────────────────────────────

static uint64_t sys_open(uint64_t path_va, uint64_t flags) {
    if (!g_current_task) return (uint64_t)-1;
    
    char path[256];
    if (!get_user_path(path_va, path, sizeof(path))) return (uint64_t)-1;
    
    file* f = (file*)kmalloc(sizeof(file));
    if (!f) return (uint64_t)-1;
    
    if (vfs_open(path, flags, f) == 0) {
        int fd = task_alloc_fd(g_current_task, f);
        if (fd != -1) return fd;
        // FD table is full
        vfs_close(f);
    }
    kfree(f);
    return (uint64_t)-1;
}

static int64_t sys_lseek(uint64_t fd, int64_t offset, uint64_t whence) {
    if (!g_current_task || fd >= MAX_FDS) return -1;
    file* f = g_current_task->fd_table[fd];
    if (!f || !f->vn) return -1;
    int64_t new_offset = 0;
    if (whence == 0) { // SEEK_SET
        new_offset = offset;
    } else if (whence == 1) { // SEEK_CUR
        new_offset = (int64_t)f->offset + offset;
    } else if (whence == 2) { // SEEK_END
        new_offset = (int64_t)f->vn->size + offset;
    } else {
        return -1;
    }
    if (new_offset < 0) return -1;
    f->offset = (uint64_t)new_offset;
    return new_offset;
}

// ── sys_close ─────────────────────────────────────────────────────────────────

static uint64_t sys_close(uint64_t fd) {
    if (!g_current_task || fd >= MAX_FDS) return (uint64_t)-1;
    if (fd <= 2) return 0; // standard FDs, ignore for now
    
    file* f = g_current_task->fd_table[fd];
    if (f) {
        vfs_close(f);
        kfree(f);
        g_current_task->fd_table[fd] = nullptr;
        return 0;
    }
    return (uint64_t)-1;
}

// ── sys_read ──────────────────────────────────────────────────────────────────

static uint64_t sys_read(uint64_t fd, uint64_t buf_va, uint64_t len) {
    if (!g_current_task) return (uint64_t)-1;
    if (len == 0) return 0;
    
    if (fd == 0) { // stdin
        if(g_current_task->console){if(!buf_va||buf_va>=USERSPACE_END||len>USERSPACE_END-buf_va)return (uint64_t)-1;
            if(g_current_task->pid==g_terminal_shell_pid)g_terminal_shell_ready=true;
            return console_read((AppConsole*)g_current_task->console,(char*)buf_va,len);}
        if(g_current_task->gui_app)return 0;
        if (g_current_task->pid==g_terminal_shell_pid) g_terminal_shell_ready=true;
        char tmp[128];
        size_t to_read = len > 128 ? 128 : len;
        size_t read_bytes = tty_read(tmp, to_read);
        if (!read_bytes && tty_shell_launch_ready()) return (uint64_t)-2;
        copy_string_to_user(buf_va, tmp, read_bytes);
        return read_bytes;
    }
    
    if (fd >= MAX_FDS) return (uint64_t)-1;
    
    file* f = g_current_task->fd_table[fd];
    if (f) {
        return vfs_read(f, (void*)buf_va, len);
    }
    return (uint64_t)-1;
}

// ── sys_write ─────────────────────────────────────────────────────────────────
// fd 1 (stdout) and fd 2 (stderr) print to the terminal emulator.

static uint64_t sys_write(uint64_t fd, uint64_t buf_va, uint64_t len) {
    if (!g_current_task) return (uint64_t)-1;
    if (len == 0) return 0;
    
    if (fd == 1 || fd == 2) {
        if(g_current_task->console){
            if(!buf_va||buf_va>=USERSPACE_END||len>USERSPACE_END-buf_va)return (uint64_t)-1;
            console_output((AppConsole*)g_current_task->console,(const char*)buf_va,len);return len;
        }
        if(g_current_task->gui_app)return len;
        char* tmp = (char*)kmalloc(len + 1);
        if (!tmp) return (uint64_t)-1;
        
        copy_string_from_user(tmp, buf_va, len + 1); // +1 because it reserves the last byte for '\0'
        tty_write(tmp, len); // tty_write doesn't care about the null terminator, it uses length
        kfree(tmp);
        return len;
    }
    
    if (fd < MAX_FDS && g_current_task->fd_table[fd]) {
        return vfs_write(g_current_task->fd_table[fd], (const void*)buf_va, len);
    }
    
    return (uint64_t)-1;
}

// ── sys_getpid ────────────────────────────────────────────────────────────────

static uint64_t sys_getpid() {
    return g_current_task ? (uint64_t)g_current_task->pid : 0ULL;
}

// ── sys_exit ──────────────────────────────────────────────────────────────────

[[noreturn]] static void sys_exit(uint64_t code) {
    if (g_current_task) {
#ifdef WYZAR_WEBCORE_ISO
        auto* channel=(ipc::Channel*)g_current_task->parent_channel;
        if(code&&channel&&channel->webCoreWorker){
            char value[20];
            if(code==130 && channel->closed[0])print((char*)"[page] parent closed channel");
            else print((char*)"[page] worker exit");
            to_hex(code,value);print(value);
            print((char*)"[page] committed arena bytes");
            to_hex(g_current_task->user_arena_used,value);print(value);
        }
#endif
        task_exit(code);   // wakes a waiting parent, then schedules away
    }
    hcf();
}

// ── sys_shutdown ──────────────────────────────────────────────────────────────

static inline void outw(uint16_t port, uint16_t val) {
    __asm__ volatile ("outw %0, %1" : : "a"(val), "Nd"(port));
}

static void graphics_prepare_poweroff(bool restart);
static void storage_prepare_poweroff(bool restart=false) {
    graphics_prepare_poweroff(restart);
    if (vfs_shutdown_hook && vfs_shutdown_hook() != 0) {
        // A removed/failed root cannot be flushed. It must not prevent the
        // requested power action; leave its journal for next-boot recovery.
        print((char*)"[storage] System filesystem could not close cleanly; continuing power action.");
    }
}

static uint64_t sys_shutdown() {
    storage_prepare_poweroff();
    // Real Hardware ACPI poweroff (prefers UEFI ResetSystem, falls back to raw AML parsing)
    hardware_shutdown();

    // QEMU / Bochs ACPI poweroff
    outw(0x604, 0x2000);
    
    // VirtualBox poweroff
    outw(0x4004, 0x3400);

    hcf(); // fallback
    return 0;
}

static uint64_t sys_scroll(int64_t delta) {
    if(g_current_task&&(g_current_task->console||g_current_task->gui_app))return 0;
    term_scroll_view(delta);
    return 0;
}

static uint64_t sys_ttyraw(uint64_t raw) {
    if(g_current_task&&g_current_task->console){((AppConsole*)g_current_task->console)->raw=raw!=0;return 0;}
    if(g_current_task&&g_current_task->gui_app)return 0;
    tty_set_raw(raw != 0);
    return 0;
}

// ── sys_win_create ────────────────────────────────────────────────────────────
static uint64_t sys_create_owned_window(const char* title,uint64_t x,uint64_t y,uint64_t w,uint64_t h,bool hidden=false) {
    bool closable = true; // All user windows are closable
    pid_t owner = g_current_task ? g_current_task->pid : 0;
    Window* win = wm_create_window(title, (int32_t)x, (int32_t)y, (int32_t)w, (int32_t)h, closable, false, WIN_TYPE_USER, owner,hidden);
    if (!win) return 0;

    // Map window surface pages into user process address space (Ring 3 accessible)
    if (g_current_task && g_current_task->cr3 && win->buffer_phys) {
        uint64_t user_va = USER_WIN_BASE + (uint64_t)win->id * USER_WIN_STRIDE;
        win->user_va = user_va;
        for (uint64_t p = 0; p < win->buffer_pages; p++) {
            uint64_t v  = user_va + p * PAGE_SIZE;
            uint64_t pa = win->buffer_phys + p * PAGE_SIZE;
            map_page_in(g_current_task->cr3, v, pa, PRESENT | WRITABLE | USER);
            __asm__ volatile("invlpg (%0)" :: "r"(v) : "memory");
        }
    }
    return (uint64_t)win->id;
}
static uint64_t sys_win_create(uint64_t title_va,uint64_t x,uint64_t y,uint64_t w,uint64_t h,uint64_t){
    char title[64];copy_string_from_user(title,title_va,sizeof(title));
    return sys_create_owned_window(title,x,y,w,h);
}

// ── sys_win_sync ──────────────────────────────────────────────────────────────
// Whole surface changed. (Before: only set g_needs_refresh, with NO dirty rect, so the compositor was never
// told WHICH part of the screen to recompose.)
static uint64_t sys_win_sync(uint64_t win_id) {
    Window* win = wm_find_window((int)win_id);
    if (win) {gpu_launch_paint(win->id);wm_surface_damage_all(win);}
    g_needs_refresh = true;
    return 0;
}

// ── sys_win_damage ────────────────────────────────────────────────────────────
// Partial update: only the given rectangle of the surface (surface coordinates) is recomposed.
static uint64_t sys_win_damage(uint64_t win_id, uint64_t x, uint64_t y, uint64_t w, uint64_t h) {
    if (x > 0x7FFFFFFFu || y > 0x7FFFFFFFu || w > 0x7FFFFFFFu || h > 0x7FFFFFFFu) return (uint64_t)-1;
    Window* win = wm_find_window((int)win_id);
    if (!win) return (uint64_t)-1;
    gpu_launch_paint(win->id);
    wm_surface_damage(win, (int32_t)x, (int32_t)y,
                      (int32_t)((x + w > 0x7FFFFFFFu) ? 0x7FFFFFFFu : x + w),
                      (int32_t)((y + h > 0x7FFFFFFFu) ? 0x7FFFFFFFu : y + h));
    return 0;
}

// ── sys_win_destroy ───────────────────────────────────────────────────────────
static uint64_t sys_win_destroy(uint64_t win_id) {
    wm_destroy_window((int)win_id);
    return 0;
}

// ── sys_win_get_buffer ────────────────────────────────────────────────────────
static uint64_t sys_win_get_buffer(uint64_t win_id) {
    Window* win = wm_find_window((int)win_id);
    if (!win) return 0;
    if (win->user_va) return win->user_va;
    return (uint64_t)win->buffer;
}

// ── sys_win_poll_event ────────────────────────────────────────────────────────
static uint64_t sys_win_poll_event(uint64_t win_id, uint64_t ev_va) {
    if (!ev_va) return 0;
    Window* win = wm_find_window((int)win_id);
    if (!win) return 0;
    WinEvent ev;
    if (!wm_win_pop_event(win, &ev)) return 0;
    WinEvent* u_ev = (WinEvent*)ev_va;
    *u_ev = ev;
    return 1;
}

// ── syscall_dispatch ──────────────────────────────────────────────────────────
static uint64_t sys_console_wait(uint64_t win_id) {
    Task* self=g_current_task;
    Window* win=wm_find_window((int)win_id);
    if(!self||!self->console_host||!self->console||!win||win->owner_pid!=self->pid)return (uint64_t)-1;
    auto* console=(AppConsole*)self->console;
    if(console->host_pid!=self->pid)return (uint64_t)-1;
    TtyIrqGuard guard;
    uint64_t deadline=g_tick_count+caret_half_period_ms;
    while(!self->interrupt_requested&&console->output_head==console->output_tail&&!console->child_exited&&
          win->event_head==win->event_tail&&!win->close_pending&&!win->resize_pending&&g_tick_count<deadline){
        self->waiting_console=true;self->wake_at_tick=deadline;self->state=TaskState::BLOCKED;
        while(self->state==TaskState::BLOCKED){schedule();if(self->state==TaskState::BLOCKED)scheduler_idle_halt();}
        self->waiting_console=false;
    }
    console->child_exited=false;
    bool cursor=!g_menu_open&&wm_window_shown(win)&&win->id==g_focused_win_id&&console->raw;
    return (g_tick_count<<1)|(cursor?1:0);
}
// Called from the naked entry stub.  Returns the value to place in RAX.

static uint64_t sys_readdir(uint64_t path_va, uint64_t index, uint64_t name_out_va, uint64_t size_out_va, uint64_t type_out_va) {
    char path[256];
    if (!get_user_path(path_va, path, sizeof(path))) return (uint64_t)-1;
    char name[256];
    uint64_t sz = 0;
    VnodeType type = VnodeType::FILE;
    int res = vfs_readdir(path, index, name, &sz, &type);
    if (res <= 0) return (uint64_t)res; // 0 = EOF, -1 = error

    if (name_out_va) {
        char* u_name = (char*)name_out_va;
        int i = 0;
        while (name[i] && i < 255) { u_name[i] = name[i]; i++; }
        u_name[i] = '\0';
    }

    if (size_out_va) *(uint64_t*)size_out_va = sz;
    if (type_out_va) *(uint64_t*)type_out_va = (type == VnodeType::DIRECTORY) ? 2 : 1;
    return 1;
}

static __attribute__((noinline)) uint64_t sys_readdir_info(uint64_t path_va,uint64_t index,uint64_t output){
    if(!path_va)return 1;
    if(!firmware_diag::writable(output,sizeof(DirectoryEntryInfo)))return (uint64_t)-1;
    char path[256];
    if(!get_user_path(path_va,path,sizeof(path)))return (uint64_t)-1;
    DirectoryEntryInfo entry{};
    int result=vfs_readdir_info(path,index,entry.name,&entry.info);
    if(result==1)
        copy_string_to_user(output,(const char*)&entry,sizeof(entry));
    return result;
}

static Task* execve_path(const char* path);
static int64_t start_wifi_service(uint64_t buffer,uint64_t size);
static int64_t wifi_profile_control(unsigned action,uint64_t buffer,uint64_t size);
static int64_t launch_program(const char* path,bool desktop,bool* gui,const char* document=nullptr);

static uint64_t sys_unlink(uint64_t path_va) {
    char path[256];
    if (!get_user_path(path_va, path, sizeof(path))) return (uint64_t)-1;
    return (uint64_t)vfs_unlink(path);
}
static uint64_t sys_stat(uint64_t path_va, uint64_t info_va) {
    if (!info_va || info_va >= USERSPACE_END || sizeof(file_info) > USERSPACE_END - info_va) return (uint64_t)-1;
    char path[256];
    if (!get_user_path(path_va, path, sizeof(path))) return (uint64_t)-1;
    file_info info;
    int result = vfs_stat(path, &info);
    if (result != 0) return (uint64_t)result;
    const uint8_t* src = (const uint8_t*)&info;
    uint8_t* dest = (uint8_t*)info_va;
    for (uint64_t i = 0; i < sizeof(info); ++i) dest[i] = src[i];
    return 0;
}

static uint64_t sys_chdir(uint64_t path_va) {
    if (!g_current_task) return (uint64_t)-1;
    char path[256];
    if (!get_user_path(path_va, path, sizeof(path))) return (uint64_t)-1;
    vnode* vn = vfs_namei(path);
    if (!vn || vn->type != VnodeType::DIRECTORY) return (uint64_t)-1;
    strcpy(g_current_task->cwd, path);
    return 0;
}

// Copy the absolute path of the caller's own executable into buf. Returns its
// length (excluding the NUL) or -1. Lets a portable .wiz open its own bundle.
static uint64_t sys_exepath(uint64_t buf_va, uint64_t size) {
    if (!g_current_task || !buf_va || !size || buf_va >= USERSPACE_END) return (uint64_t)-1;
    const char* path = g_current_task->executable;
    uint64_t len = strlen(path);
    if (!len || size < len + 1 || len + 1 > USERSPACE_END - buf_va) return (uint64_t)-1;
    copy_string_to_user(buf_va, path, len + 1);
    return len;
}

static uint64_t sys_getcwd(uint64_t buf_va, uint64_t size) {
    if (!g_current_task || !buf_va || !size || buf_va >= USERSPACE_END) return 0;
    const char* cwd = g_current_task->cwd[0] ? g_current_task->cwd : "/";
    uint64_t len = strlen(cwd) + 1;
    if (size < len || len > USERSPACE_END - buf_va) return 0;
    copy_string_to_user(buf_va, cwd, len);
    return buf_va;
}

static uint64_t sys_mkdir(uint64_t path_va, uint64_t mode) {
    (void)mode;
    char path[256];
    if (!get_user_path(path_va, path, sizeof(path))) return (uint64_t)-1;
    return (uint64_t)vfs_mkdir(path);
}

static uint64_t sys_rmdir(uint64_t path_va) {
    char path[256];
    if (!get_user_path(path_va, path, sizeof(path))) return (uint64_t)-1;
    if (strcmp(path, "/") == 0) return (uint64_t)-1;
    if (g_current_task && strcmp(path, g_current_task->cwd) == 0) return (uint64_t)-1;
    return (uint64_t)vfs_rmdir(path);
}

static uint64_t sys_statfs(uint64_t path_va, uint64_t buf_va) {
    if (!buf_va || buf_va >= USERSPACE_END || sizeof(fs_info) > USERSPACE_END - buf_va) return (uint64_t)-1;
    char path[256];
    if (path_va) {
        if (!get_user_path(path_va, path, sizeof(path))) return (uint64_t)-1;
    } else {
        strcpy(path, "/");
    }
    fs_info info;
    int res = vfs_statfs(path, &info);
    if (res != 0) return (uint64_t)res;
    const uint8_t* src = (const uint8_t*)&info;
    uint8_t* dest = (uint8_t*)buf_va;
    for (uint64_t i = 0; i < sizeof(info); ++i) dest[i] = src[i];
    return 0;
}

// ── sys_sleep ─────────────────────────────────────────────────────────────────
// Block the calling task for `ms` milliseconds (rounded up to tick granularity).
// At 1000 Hz each tick = 1 ms, so ms == ticks.  Blocks the task immediately
// and forces a schedule(), yielding the CPU until wake_at_tick is reached.

static uint64_t sys_sleep(uint64_t ms) {
    task_sleep_ms(ms);
    return 0;
}

static uint64_t sys_spawn(uint64_t path_va, bool channel=false) {
    char path[256];
    if (!get_user_path(path_va, path, sizeof(path))) return (uint64_t)-1;
    // Guard: prevent spawning a duplicate interactive init shell
    if (app_path_is_shell(path) && !(g_current_task && g_current_task->console_host)) {
        print((char*)"[spawn] Refused: cannot spawn duplicate init shell\n");
        return (uint64_t)-1;
    }
    ipc::Channel* pair=nullptr;
    if(channel){
        pair=(ipc::Channel*)kmalloc(sizeof(ipc::Channel));
        if(!pair)return (uint64_t)-12;
        memset(pair,0,sizeof(*pair));
    }
    Task* t = execve_path(path);
    if (!t) {
        if(pair)kfree(pair);
        return (uint64_t)-1;
    }
    t->parent_channel=pair;
    t->parent_pid = g_current_task ? g_current_task->pid : 0;
    if (g_current_task) {
        strcpy(t->cwd, g_current_task->cwd);
        {TtyIrqGuard guard;t->gui_app=g_current_task->gui_app;
            t->console=g_current_task->console;
            if(t->console){auto* c=(AppConsole*)t->console;++c->refs;
                c->foreground=t->pid;if(g_current_task->console_host)c->root_pid=t->pid;t->gui_app=false;}}
    }
    if (!t->console && t->parent_pid == g_terminal_shell_pid) g_terminal_foreground_pid = t->pid;
    scheduler_add_task(t);
    return (uint64_t)t->pid;
}

struct PrivateVmIO {
    uint64_t cr3;
    volatile uint64_t* table(uint64_t phys){return (volatile uint64_t*)(HHDM+phys);}
    volatile uint64_t* root(){return table(cr3);}
    uint64_t take(){return try_alloc_phys_page();}
    void drop(uint64_t phys){free_phys_page(phys);}
    void flush(uint64_t va){__asm__ volatile("invlpg (%0)"::"r"(va):"memory");}
    void checkpoint(){kernel_gate_checkpoint();}
};

static __attribute__((noinline)) int64_t sys_ipc(uint64_t command,uint64_t buffer,uint64_t bytes){
    Task* caller=g_current_task;
    if(!caller||!caller->pid||!caller->owns_address_space)return IPC_BAD_PEER;
    unsigned op=(uint32_t)command,peer=command>>32;
    bool webCore=op==IPC_RESTRICT_WEBCORE;
#ifndef WYZAR_WEBCORE_ISO
    if(webCore&&strcmp(caller->executable,"/share/system/webcore-page.elf"))return IPC_INVALID;
#endif
    if(op==IPC_RESTRICT_SELF||op==IPC_RESTRICT_PAGE||webCore){
        if(peer||buffer||bytes)return IPC_INVALID;
        if(!caller->parent_channel)return IPC_BAD_PEER;
        TtyIrqGuard guard;
        auto* channel=(ipc::Channel*)caller->parent_channel;
        if(op==IPC_RESTRICT_PAGE||webCore){
            if(!caller->parent_pid||channel->closed[0]||
               caller->user_arena_used>IPC_PAGE_HEAP_BYTES)return IPC_INVALID;
            channel->pageWorker=true;
            channel->webCoreWorker=webCore;
        }
        channel->restrictedChild=true;
        return 0;
    }
    if(op==IPC_SPAWN){
        if(peer||bytes<2||bytes>256)return IPC_INVALID;
        if(!user_memory::user_range(buffer,bytes,false))return IPC_BAD_ADDRESS;
        const char* path=(const char*)buffer;
        if(path[bytes-1])return IPC_INVALID;
        for(unsigned i=0;i+1<bytes;++i)if(!path[i])return IPC_INVALID;
        return sys_spawn(buffer,true);
    }
    bool surface=op==IPC_PUBLISH||op==IPC_ACQUIRE;
    bool reverse=op==IPC_OFFER_REPLY||op==IPC_TAKE_REPLY;
    bool resource=reverse||op==IPC_OFFER_RESOURCE||op==IPC_TAKE_RESOURCE;
    if(surface||resource){
        static_assert(sizeof(IpcResource)==sizeof(IpcSurface)&&alignof(IpcResource)==alignof(IpcSurface));
        if((op==IPC_PUBLISH||op==IPC_TAKE_RESOURCE||op==IPC_OFFER_REPLY)!=(peer==0)||bytes!=sizeof(IpcSurface)||buffer%alignof(IpcSurface))
            return IPC_INVALID;
        if(!user_memory::user_range(buffer,bytes,op==IPC_ACQUIRE||op==IPC_TAKE_RESOURCE||op==IPC_TAKE_REPLY))return IPC_BAD_ADDRESS;
        if(!caller->cr3||(read_cr3()&PTE_ADDR_MASK)!=caller->cr3||
           !(rdmsr(MSR_EFER)&(1ull<<11)))return -38;
    }else if(op==IPC_SEND||op==IPC_RECV){
        if(!bytes||bytes>IPC_MAX)return IPC_SIZE;
        if(!user_memory::user_range(buffer,bytes,op==IPC_RECV))return IPC_BAD_ADDRESS;
    }else if(op!=IPC_CLOSE||buffer||bytes)return IPC_INVALID;

    // Keep the endpoint lookup, exit check and bounded copy atomic with
    // respect to scheduling, orphaning, collection and reaping.
    TtyIrqGuard guard;
    Task* child=caller;
    if(peer){
        Task* scan=g_task_list;
        child=nullptr;
        if(scan)do{
            if(scan->pid==peer&&scan->parent_pid==caller->pid&&!scan->exit_collected){
                child=scan;break;
            }
            scan=scan->next;
        }while(scan!=g_task_list);
    }
    if(!child||!child->parent_channel)return IPC_BAD_PEER;
    bool gone=peer?child->state==TaskState::DEAD:!child->parent_pid;
    auto* channel=(ipc::Channel*)child->parent_channel;
    if(surface||resource){
        PrivateVmIO io{caller->cr3};
        if(resource)return channel->resource(io,!peer,(IpcResource*)buffer,gone,reverse);
        return channel->surface(io,!peer,(IpcSurface*)buffer,gone);
    }
    int result=channel->transfer(!peer,op,(uint8_t*)buffer,bytes,gone);
    if(!peer)channel->progress(op,result,g_tick_count);
    return result;
}

static uint64_t sys_take_launch(uint64_t dest, uint64_t capacity) {
    if (!tty_shell_launch_ready() || !dest || dest >= USERSPACE_END || capacity > USERSPACE_END - dest) return (uint64_t)-1;
    uint64_t length = strlen(tty_launch_path);
    if (capacity <= length) return (uint64_t)-1;
    for (uint64_t i = 0; i <= length; ++i) ((char*)dest)[i] = tty_launch_path[i];
    tty_launch_pending = false;
    tty_discard_input();
    return length;
}
static uint64_t syscall_dispatch_body(uint64_t nr, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5);
extern "C" __attribute__((used))
uint64_t syscall_dispatch(uint64_t nr, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    kernel_gate_enter();
    __asm__ volatile("sti":::"memory");
    Task* caller = g_current_task;
    uint64_t syscall_started=stall_clock();
    if (caller) {
        caller->in_syscall = true;
        if (caller->interrupt_requested) sys_exit(130);
    }
    uint64_t result = syscall_dispatch_body(nr, a1, a2, a3, a4, a5);
    // Wall time includes preemption/sleep; correlate with separate gate events
    // before attributing any of this interval to exclusive kernel ownership.
    if(nr!=SYS_SLEEP&&nr!=SYS_WAITPID&&!(nr==SYS_READ&&a1==0)&&!(nr==SYS_CONSOLE&&a1==7)){
        TtyIrqGuard guard;
        kernel_stall_record(STALL_SYSCALL,cpu_local().index,caller?caller->pid:UINT32_MAX,
            nr,syscall_started,stall_clock());
    }
    if (caller) {
        if (caller->interrupt_requested) sys_exit(130);
        caller->in_syscall = false;
    }
    return result;
}
// Keep bulky per-syscall locals off unrelated syscall paths. At -O0 the
// shared switch otherwise reserves all of them on every 16 KiB task stack.
static __attribute__((noinline)) uint64_t sys_dispatch_file_operation(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4) {
    char path[256];
    if(a1==3){char target[256];
        return get_user_path(a2,path,256)&&get_user_path(a3,target,256)?vfs_publish(path,target):(uint64_t)-1;}
    if(a1>2||!g_current_task||a2>=MAX_FDS||!a4||a4>=USERSPACE_END||sizeof(FileSnapshot)>USERSPACE_END-a4||
        !get_user_path(a3,path,256))return (uint64_t)-1;
    file* f=g_current_task->fd_table[a2];if(!f)return (uint64_t)-1;
    if(a1==0)return vfs_file_snapshot(f,path,(FileSnapshot*)a4);
    FileSnapshot expected=*(const FileSnapshot*)a4;
    if(a1==1)return vfs_snapshot_matches(f,path,expected)?0:(uint64_t)-1;
    int result=vfs_consume_snapshot(f,path,expected);
    if(result!=-1){g_current_task->fd_table[a2]=nullptr;kfree(f);}return result;
}

static __attribute__((noinline)) uint64_t sys_dispatch_rename(uint64_t nr, uint64_t a1, uint64_t a2) {
    char path[256], destination[256];
    if (!get_user_path(a1, path, sizeof(path)) || !get_user_path(a2, destination, sizeof(destination))) return (uint64_t)-1;
    return nr == SYS_EXCHANGE ? vfs_exchange(path, destination) : vfs_rename(path, destination);
}

static __attribute__((noinline)) uint64_t sys_dispatch_replace(uint64_t a1, uint64_t a2, uint64_t a3) {
    char path[256];
    if (!get_user_path(a1, path, sizeof(path))) return (uint64_t)-1;
    return vfs_replace(path, (const void*)a2, a3);
}

static __attribute__((noinline)) uint64_t sys_dispatch_launch(uint64_t a1, uint64_t a2, uint64_t a3) {
    char path[256];if(a2>1||!get_user_path(a1,path,sizeof(path))||
        (a3&&(a3>=USERSPACE_END||sizeof(uint64_t)>USERSPACE_END-a3)))return (uint64_t)-1;
    bool gui=false;int64_t pid=launch_program(path,a2==1,&gui);
    if(pid>0&&a3)*(uint64_t*)a3=gui?1:0;return pid;
}

static __attribute__((noinline)) uint64_t sys_dispatch_open_with(uint64_t a1, uint64_t a2, uint64_t a3) {
    char app[256],document[256];
    if(a3>1||!a2||!get_user_path(a1,app,sizeof(app)))return (uint64_t)-1;
    // Preserve the authority and query for the browser. Files still use
    // normal path resolution. Never launch with a truncated address.
    if(!strcmp(app,"/bin/browser.wiz")){
        copy_string_from_user(document,a2,sizeof(document));
        if(strlen(document)>=sizeof(document)-1)return (uint64_t)-1;
        const char scheme[]="https://";
        bool https=true;
        for(unsigned i=0;i<sizeof(scheme)-1;++i)
            if(document[i]!=scheme[i]){https=false;break;}
        if(!https&&!get_user_path(a2,document,sizeof(document)))return (uint64_t)-1;
    }else if(!get_user_path(a2,document,sizeof(document)))return (uint64_t)-1;
    bool gui=false;return launch_program(app,a3==0,&gui,document);
}

static __attribute__((noinline)) uint64_t sys_dispatch_cpu_info(uint64_t a1) {
    if(!a1 || a1>=USERSPACE_END || sizeof(CpuSnapshot)>USERSPACE_END-a1)return (uint64_t)-1;
    TtyIrqGuard guard;
    CpuSnapshot snapshot{};snapshot.tick_ms=g_tick_count;
    for(unsigned i=0;i<32;++i){
        auto* cpu=__atomic_load_n(&g_cpu_registry[i],__ATOMIC_ACQUIRE);
        if(cpu)snapshot.cpus[snapshot.count++]=cpu_info_snapshot(*cpu);
    }
    copy_string_to_user(a1,(const char*)&snapshot,sizeof(snapshot));return 0;
}

static __attribute__((noinline)) uint64_t sys_dispatch_cpu_topology(uint64_t a1) {
    if(!a1 || a1>=USERSPACE_END || sizeof(CpuTopology)>USERSPACE_END-a1)return (uint64_t)-1;
    TtyIrqGuard guard;
    CpuTopology topology=cpu_topology_snapshot();
#if SMP_SELF_TEST
    g_test_cpu_topology=topology;
#endif
    copy_string_to_user(a1,(const char*)&topology,sizeof(topology));return 0;
}

static __attribute__((noinline)) uint64_t sys_dispatch_process_info(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    uint64_t capacity=a2&~PROCESS_INFO_WITH_PLACEMENT;
    bool placed=(a2&PROCESS_INFO_WITH_PLACEMENT)!=0;
    if(capacity>256 || (capacity && (!a1 || a1>=USERSPACE_END || capacity*sizeof(ProcessInfo)>USERSPACE_END-a1)) ||
       !a3 || a3>=USERSPACE_END || sizeof(ProcessTotals)>USERSPACE_END-a3 ||
       (a4 && (a4>=USERSPACE_END || sizeof(ProcessMetadata)>USERSPACE_END-a4)) ||
       (placed && (!a5 || a5>=USERSPACE_END || sizeof(ProcessPlacement)>USERSPACE_END-a5))) return (uint64_t)-1;
    TtyIrqGuard guard;
    uint64_t now=scheduler_cycles();scheduler_account_cpu(now);
    ProcessTotals totals{now-g_cpu_started_at,g_idle_tsc_accum};
    copy_string_to_user(a3,(const char*)&totals,sizeof(totals));
    ProcessMetadata metadata{};metadata.tick_ms=g_tick_count;
    ProcessPlacement placement{};
    uint64_t count=0;Task* t=g_task_list;
    if(t) do {
        if(count<capacity) {
            ProcessInfo info{};info.pid=t->pid;info.state=(uint32_t)t->state;info.cpu_cycles=t->cpu_cycles;
            placement.cpu[count]=t->pinned_cpu;
            const char* name=t->executable[0]?t->executable:"Kernel worker";
            unsigned i=0;for(;name[i]&&i<255;++i)info.name[i]=name[i];
            copy_string_to_user(a1+count*sizeof(info),(const char*)&info,sizeof(info));
            if(a4)metadata.kinds[count]=!t->user_entry?PROCESS_KERNEL:
                (t->gui_app||t->console||t->pid==g_terminal_foreground_pid)?PROCESS_PROGRAM:PROCESS_BACKGROUND;
        }
        ++count;t=t->next;
    } while(t!=g_task_list);
    if(a4)copy_string_to_user(a4,(const char*)&metadata,sizeof(metadata));
    if(placed)copy_string_to_user(a5,(const char*)&placement,sizeof(placement));
    return count;
}

static __attribute__((noinline)) uint64_t sys_dispatch_storage_state(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4) {
    if (a1 == 0) return vfs_storage_generation;
    if(a1==2||a1==3){
        if(!a3||a3>=USERSPACE_END||a4<256||256>USERSPACE_END-a3)return (uint64_t)-1;
        if(a1==3)return vfs_mount_path(a2,(char*)a3);
        char source[256];if(!get_user_path(a2,source,256))return (uint64_t)-1;
        return vfs_volume_path(source,(char*)a3);
    }
    char path[256];
    if (a1 != 1 || !get_user_path(a2, path, sizeof(path))) return (uint64_t)-1;
    vnode* vn = vfs_namei(path);
    return vn && vn->ops && vn->ops->eject ? 1 : 0;
}

static __attribute__((noinline)) uint64_t sys_dispatch_eject(uint64_t a1) {
    char path[256];
    if (!get_user_path(a1, path, sizeof(path))) return (uint64_t)-1;
    return vfs_eject(path);
}

#include "user_arena.h"
#include "private_vm.h"
static __attribute__((noinline)) int64_t sys_private_vm(uint64_t address,uint64_t bytes,uint64_t op){
    auto* task=g_current_task;
    if(!task||!task->owns_address_space||!task->cr3||
       (read_cr3()&PTE_ADDR_MASK)!=task->cr3||!(rdmsr(MSR_EFER)&(1ull<<11)))return -38;
    PrivateVmIO io{task->cr3};
    return private_vm::control(io,address,bytes,op);
}
static __attribute__((noinline)) uint64_t sys_user_alloc(uint64_t bytes){
    auto* task=g_current_task;
    if(!task||!task->owns_address_space||!task->cr3)return (uint64_t)-1;
    struct IO {
        uint64_t cr3;
        bool mapped(uint64_t va){
            auto* table=(uint64_t*)(HHDM+cr3);
            for(int shift=39;shift>=12;shift-=9){
                uint64_t entry=table[(va>>shift)&511];
                if(!(entry&PRESENT))return false;
                if(shift==12||(entry&HUGE))return true;
                table=(uint64_t*)(HHDM+(entry&PTE_ADDR_MASK));
            }
            return false;
        }
        void install(uint64_t va){
            TtyIrqGuard guard;
            uint64_t phys=alloc_phys_page();
            map_page_in(cr3,va,phys,USER|WRITABLE|USER_PAGE_OWNED);
        }
        void checkpoint(){kernel_gate_checkpoint();}
    } io{task->cr3};
    uint64_t limit=USER_ARENA_BYTES;
    if(task->parent_channel && ((ipc::Channel*)task->parent_channel)->webCoreWorker){
        // Keep physical headroom for other tasks and page tables.
        if(bytes>IPC_WEBCORE_HEAP_BYTES || get_free_ram_count()<bytes+(64ull<<20))return (uint64_t)-1;
        limit=IPC_WEBCORE_HEAP_BYTES;
    }
    auto address=user_arena_allocate(task->user_arena_used,bytes,io,limit);
    return address?address:(uint64_t)-1;
}

static __attribute__((noinline)) uint64_t sys_dispatch_win_publish(uint64_t a1, uint64_t a2) {
    Window* win=wm_find_window((int)a1);
    if(!win || !g_current_task || win->is_system || win->owner_pid!=g_current_task->pid)
        return (uint64_t)-1;
    // Low word is the source-space height, high word the first row.
    // A zero argument still publishes the full canvas.
    uint32_t top=a2>>32,rows=(uint32_t)a2;
    if(a2&&(!rows||top>=win->canvas_height||rows>win->canvas_height-top))return (uint64_t)-1;
    if(g_gpu_quarantine_sources)return sys_win_sync(a1);
    unsigned next=1-win->published_slot;
    auto& slot=win->published[next];
    if(slot.retired_frame==g_compositor_frame)return (uint64_t)-1;
    uint64_t bytes=(uint64_t)win->buffer_pitch*win->canvas_height;
    if(bytes>win->buffer_pages*PAGE_SIZE)return (uint64_t)-1;
    if(bytes>slot.capacity){
        uint64_t pages=(bytes+PAGE_SIZE-1)/PAGE_SIZE,physical=alloc_phys_pages(pages);
        if(!physical)return (uint64_t)-1;
        // Page clearing can hand off the kernel gate. A failure or
        // video publication during that handoff must not release a
        // snapshot newly pinned by the compositor or quarantined DMA.
        if(g_gpu_quarantine_sources){free_phys_pages(physical,pages);return sys_win_sync(a1);}
        if(slot.retired_frame==g_compositor_frame){free_phys_pages(physical,pages);return (uint64_t)-1;}
        if(slot.allocation){++g_gpu_surface_epoch;wm_release_publication(slot);}
        slot.allocation=(void*)(HHDM+physical);
        slot.pixels=(uint32_t*)slot.allocation;
        slot.capacity=pages*PAGE_SIZE;
    }
    auto& prior=win->published[win->published_slot];
    uint32_t first=top,end=a2?top+rows:win->canvas_height;
    // Only the new offset-band API promises unchanged outside rows.
    // Preserve full-copy semantics for legacy height-only callers.
    slot.baseRevision=prior.revision;
    slot.damageTop=top;
    slot.damageEnd=top?end:win->canvas_height;
    if(top)prior.copyRange(slot,win->canvas_width,win->canvas_height,first,end);
    else end=win->canvas_height;
    uint64_t offset=uint64_t(first)*win->buffer_pitch;
    // Staging follows the reused slot, not the preceding front buffer.
    slot.uploadBand={slot.revision,offset,uint64_t(end-first)*win->buffer_pitch};
    memcpy((uint8_t*)slot.pixels+offset,(uint8_t*)win->buffer+offset,
           uint64_t(end-first)*win->buffer_pitch);
    slot.video=nullptr;
    slot.width=win->canvas_width;slot.height=win->canvas_height;
    {
        // Retirement stamp and publication must observe the same
        // compositor frame. Preemption between them could let the
        // next publish reuse a snapshot still sampled by that frame.
        TtyIrqGuard guard;
        if(!++g_surface_publication)++g_surface_publication;
        slot.revision=g_surface_publication;
        win->published[win->published_slot].retired_frame=g_compositor_frame;
        win->published_slot=next;
        gpu_launch_paint(win->id);
    }
    if(a2){
        wm_surface_damage(win,0,top,win->canvas_width,top+rows);
        return 0;
    }
    return sys_win_sync(a1);
}

static uint64_t syscall_dispatch_body(uint64_t nr, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    // One-way opt-in by a child before receiving untrusted content.
    // Both profiles retain only the child's own channel endpoint.
    if(g_current_task && g_current_task->parent_channel &&
       ((ipc::Channel*)g_current_task->parent_channel)->restrictedChild){
        bool endpoint=nr==SYS_IPC && (a1==IPC_SEND||a1==IPC_RECV||a1==IPC_CLOSE);
        bool clock=nr==SYS_PLATFORM_CLOCK && a1==PLATFORM_CLOCK_MONOTONIC_MS;
        auto* channel=(ipc::Channel*)g_current_task->parent_channel;
        // The worker can only receive parent offers and donate reply pages.
        if(channel->webCoreWorker && nr==SYS_IPC && (a1==IPC_PUBLISH||a1==IPC_TAKE_RESOURCE||a1==IPC_OFFER_REPLY))endpoint=true;
        bool heap=nr==SYS_USER_ALLOC&&channel->canAllocate(g_current_task->user_arena_used,a1);
        // The VM syscall only manages the caller's bounded NX arena.
        bool page=channel->pageWorker&&(nr==SYS_PRIVATE_VM||
            (nr==SYS_SECURE_RANDOM&&a3==PLATFORM_RANDOM_GET&&a2>0&&a2<=PLATFORM_RANDOM_MAX));
        if(!endpoint&&!clock&&!heap&&!page&&nr!=SYS_SLEEP&&nr!=SYS_EXIT)
            return (uint64_t)-1;
    }
    switch (nr) {
        case SYS_NETWORK:
            if(a1==NET_WIFI_PROFILES||a1==NET_WIFI_SESSION_KEY)return wifi_profile_control(a1,a2,a3);
            if(a1==NET_WIFI_START_SERVICE)return start_wifi_service(a2,a3);
            return (uint64_t)ethernet::control(a1,a2,a3);
        case SYS_SOCKET:return (uint64_t)ethernet::socket_control(a1,a2,a3);
        case SYS_PLATFORM_CLOCK:return (uint64_t)platform_service::clock_control(a1,a2,a3);
        case SYS_SECURE_RANDOM:return (uint64_t)platform_service::random_control(a1,a2,a3);
        case SYS_USER_ALLOC:return sys_user_alloc(a1);
        case SYS_PRIVATE_VM:return sys_private_vm(a1,a2,a3);
        case SYS_IPC:return sys_ipc(a1,a2,a3);
        case SYS_DESKTOP: {
            if(a2>TASKBAR_STYLE_SET)return (uint64_t)-1;
            bool screenshot=g_current_task&&strcmp(g_current_task->executable,"/bin/screenshot.wiz")==0;
            if(a2==SNIP_SET_SELECTION&&!screenshot)return (uint64_t)-1;
            if(a2==SNIP_TAKE_REQUEST&&screenshot&&!a1&&!a5){
                TtyIrqGuard guard;bool pending=g_snip_requested&&(!g_snip_target_pid||g_snip_target_pid==g_current_task->pid);
                if(pending){g_snip_requested=false;g_snip_target_pid=0;}return pending;
            }
            if(a2==SNIP_CREATE_TOOL&&screenshot&&!a1&&!a5){uint64_t id=sys_create_owned_window("Screenshot",180,90,760,520,true);if(id)g_snip_owner=id;return id;}
            Window* win=wm_find_window((int)a1);
            if(a1>0x7fffffffu||!win||win->is_system||!g_current_task||win->owner_pid!=g_current_task->pid)return (uint64_t)-1;
            if(a2==START_STYLE_GET)return !a3&&!a4&&!a5 ? (uint64_t)g_start_style : (uint64_t)-1;
            if(a2==TASKBAR_STYLE_GET)return !a3&&!a4&&!a5?(uint64_t)g_taskbar_style:(uint64_t)-1;
            if(a2==TASKBAR_STYLE_SET){
                if(a3||a5||a4>=TASKBAR_STYLE_COUNT||!fb||!g_desktop_ready)return (uint64_t)-1;
                storage_guard storage;
                auto style=(TaskbarStyle)a4;
                if(style==g_taskbar_style)return 0;
                const char config[]={(char)('0'+style),'\n'};
                if(vfs_mkdir_p("/etc")!=0||vfs_replace(taskbar_style_path,config,sizeof(config))!=0)return (uint64_t)-1;
                TtyIrqGuard guard;
                g_taskbar_style=style;
                wm_dirty_add(0,fb->width-1,fb->height-g_taskbar_h,fb->height-1);
                g_needs_refresh=true;
                return 0;
            }
            if(a2==START_STYLE_SET){
                if(a3||a5||a4>=START_STYLE_COUNT||!fb||!g_desktop_ready)return (uint64_t)-1;
                storage_guard storage;
                auto style=(StartButtonStyle)a4;
                if(style==g_start_style)return 0;
                const char config[]={(char)('0'+style),'\n'};
                if(vfs_mkdir_p("/etc")!=0||vfs_replace(start_style_path,config,sizeof(config))!=0)return (uint64_t)-1;
                TtyIrqGuard guard;
                wm_taskbar_close();
                wm_set_start_style(style);
                return 0;
            }
            if(a2==SNIP_CREATE_OVERLAY&&screenshot&&!a5){
                if(!fb||fb->width>3840||fb->height>2160||(uint64_t)fb->width*fb->height>DESKTOP_MAX_PIXELS)return (uint64_t)-1;
                uint64_t id=sys_create_owned_window("Select screenshot region",0,0,fb->width,fb->height,true);
                TtyIrqGuard guard;if(auto* overlay=wm_find_window(id)){overlay->snip_overlay=true;overlay->fullscreen=true;overlay->maximized=true;overlay->shadow_enabled=false;}
                return id;
            }
            if(a2==SNIP_SHOW_WINDOW&&screenshot&&!a5){
                TtyIrqGuard guard;if(a4==1)return !win->minimized&&g_focused_win_id==win->id&&(!win->snip_overlay||(!g_clipboard_open&&!g_menu_open&&!g_taskbar_popup));
                if(win->snip_overlay){wm_clipboard_close();wm_menu_close();wm_taskbar_close();}
                if(g_snip_owner==win->id)g_snip_owner=0;
                win->minimized=false;wm_damage_window_full(win);g_needs_refresh=true;
                if(!a4)for(int i=0;i<g_window_count;++i)if(g_window_list[i]==win){wm_raise_window(i);break;}
                return 0;
            }
            if(a5&&(!a3||a3>=USERSPACE_END||a5>USERSPACE_END-a3))return (uint64_t)-1;
            if(a5>DESKTOP_CHUNK)return (uint64_t)-1;
            // Validate every supplied page before copying; never accept kernel mappings.
            for(uint64_t p=a3&~4095ull;a5&&p<a3+a5;p+=4096){
                uint64_t table=read_cr3()&PTE_ADDR_MASK;
                bool writing=a2==DESKTOP_INFO||a2==CAPTURE_READ;
                for(int shift=39;shift>=12;shift-=9){
                    uint64_t e=((volatile uint64_t*)(HHDM+table))[(p>>shift)&511];
                    if((e&5)!=5||(writing&&!(e&2)))return (uint64_t)-1;
                    if(shift==12||((shift==30||shift==21)&&(e&128)))break;
                    table=e&PTE_ADDR_MASK;
                }
            }
            return wm_desktop_control(win,(unsigned)a2,(void*)a3,a4,a5);
        }
        case SYS_AUDIO: return (uint64_t)hda::control(a1, a2, a3);
        case SYS_FIRMWARE_DIAG: return firmware_diag::control(a1,a2,a3,a4,a5);
        case SYS_VIDEO_PRESENT: return sys_video_present((int)a1,a2,a3);
        case SYS_AVC_DECODE: return sys_avc_decode(a1,a2,a3);
        case SYS_READ:   return sys_read(a1, a2, a3);
        case SYS_WRITE:  return sys_write(a1, a2, a3);
        case SYS_OPEN:   return sys_open(a1, a2);
        case SYS_CLOSE:  return sys_close(a1);
        case SYS_FILE_OPERATION: return sys_dispatch_file_operation(a1, a2, a3, a4);
        case SYS_FSYNC:
            return g_current_task && a1 < MAX_FDS ? vfs_fsync(g_current_task->fd_table[a1]) : (uint64_t)-1;
        case SYS_FTRUNCATE:
            return g_current_task && a1 < MAX_FDS ? vfs_ftruncate(g_current_task->fd_table[a1], a2) : (uint64_t)-1;
        case SYS_EXCHANGE:
        case SYS_RENAME: return sys_dispatch_rename(nr, a1, a2);
        case SYS_REPLACE: return sys_dispatch_replace(a1, a2, a3);
        case SYS_STAT:   return sys_stat(a1, a2);
        case SYS_LSEEK:  return (uint64_t)sys_lseek(a1, (int64_t)a2, a3);
        case SYS_UNLINK: return sys_unlink(a1);
        case SYS_SCROLL: return sys_scroll((int64_t)a1);
        case SYS_TTYRAW: return sys_ttyraw(a1);
        case SYS_TTYECHO:
            if(g_current_task&&g_current_task->console){auto* c=(AppConsole*)g_current_task->console;bool old=c->echo;c->echo=a1!=0;return old;}
            return g_current_task&&g_current_task->gui_app?0:tty_set_echo(a1 != 0) ? 1 : 0;
        case SYS_TTYFLUSH_INPUT:
            if(g_current_task&&g_current_task->console){auto* c=(AppConsole*)g_current_task->console;TtyIrqGuard guard;c->input_tail=c->input_head;c->line_len=0;}
            else if(!g_current_task||!g_current_task->gui_app)tty_discard_input();return 0;
        case SYS_TTYTAKE_LAUNCH: return sys_take_launch(a1, a2);
        case SYS_SLEEP:  return sys_sleep(a1);
        case SYS_GETPID: return sys_getpid();
        case SYS_READDIR: return sys_readdir(a1, a2, a3, a4, a5);
        case SYS_READDIR_INFO: return sys_readdir_info(a1,a2,a3);
        case SYS_SPAWN:   return sys_spawn(a1);
        case SYS_LAUNCH: return sys_dispatch_launch(a1, a2, a3);
        case SYS_CONSOLE:return a1==7?sys_console_wait(a2):sys_console(a1,a2,a3);
        case SYS_OPEN_WITH: return sys_dispatch_open_with(a1, a2, a3);
        case FILE_EXCHANGE_SYSCALL: {
            TtyIrqGuard guard;Window* win=a1<=0x7fffffff?wm_find_window((int)a1):nullptr;
            if(!win||win->is_system||!g_current_task||win->owner_pid!=g_current_task->pid||
               a2>FX_FEEDBACK||!a3||a3>=USERSPACE_END||sizeof(FileExchangeRequest)>USERSPACE_END-a3)return (uint64_t)-1;
            if(a2==FX_DRAG&&!wm_file_drag_can_begin(win->id))return (uint64_t)-1;
            // Modifier keys and hover navigation can change a stationary drag.
            if(a2==FX_INFO)wm_file_drag_route(false);
            auto result=g_file_exchange.call(win->id,(unsigned)a2,*(FileExchangeRequest*)a3);
            if(result==0&&a2==FX_DRAG)wm_file_drag_route(false);
            return result;
        }
        case SYS_TEXT_CLIPBOARD: {
            if(a1>1||!a2||a2>=USERSPACE_END||a3>USERSPACE_END-a2||
                (a1==0&&a3>TextClipboard::capacity))return (uint64_t)-1;
            TtyIrqGuard guard;
            if(a1==1)return g_text_clipboard.get((char*)a2,a3);
            int64_t result=g_text_clipboard.set((const char*)a2,a3);
            if(result==0)wm_clipboard_damage();
            return result;
        }
        case SYS_KERNEL_CPU: {
            if(!a1 || a1>=USERSPACE_END || sizeof(KernelCpuInfo)>USERSPACE_END-a1)return (uint64_t)-1;
            TtyIrqGuard guard;
            if(!kernel_cpu_active()) {
                for(unsigned i=0;i<KCPU_COUNT;++i){g_kernel_cpu.cycles[i]=0;g_kernel_cpu.calls[i]=0;}
            }
            g_kernel_cpu_until_tick=g_tick_count+2000;
            uint64_t now=scheduler_cycles();scheduler_account_cpu(now);g_kernel_cpu.sampled_at=now;
            g_kernel_cpu.tick=g_tick_count;
            copy_string_to_user(a1,(const char*)&g_kernel_cpu,sizeof(g_kernel_cpu));return 0;
        }
        case SYS_WIN_INPUT: {
            Window* win=wm_find_window((int)a1);
            if(!win||!g_current_task||win->is_system||win->owner_pid!=g_current_task->pid||
               a3!=sizeof(GameInput)||!a2||a2>=USERSPACE_END||sizeof(GameInput)>USERSPACE_END-a2)return (uint64_t)-1;
            for(uint64_t page=a2&~4095ULL;page<=((a2+sizeof(GameInput)-1)&~4095ULL);page+=4096){
                uint64_t table=read_cr3()&PTE_ADDR_MASK;
                for(int shift=39;shift>=12;shift-=9){
                    uint64_t entry=((uint64_t*)(HHDM+table))[(page>>shift)&511];
                    if((entry&(PRESENT|USER|WRITABLE))!=(PRESENT|USER|WRITABLE))return (uint64_t)-1;
                    if(shift==12||((shift==30||shift==21)&&(entry&HUGE)))break;
                    table=entry&PTE_ADDR_MASK;
                }
            }
            TtyIrqGuard guard;auto info=game_input_snapshot(win);
            copy_string_to_user(a2,(const char*)&info,sizeof(info));return 0;
        }
        case SYS_WIN_POINTER: {
            Window*win=wm_find_window((int)a1);
            if(!win||!g_current_task||win->is_system||win->owner_pid!=g_current_task->pid||
               a3!=sizeof(RelativeInput)||a4>2||!a2||a2>=USERSPACE_END||a3>USERSPACE_END-a2)return (uint64_t)-1;
            // Match snapshot validation: every destination page must be writable.
            for(uint64_t page=a2&~4095ULL;page<=((a2+a3-1)&~4095ULL);page+=4096){
                uint64_t table=read_cr3()&PTE_ADDR_MASK;
                for(int shift=39;shift>=12;shift-=9){
                    uint64_t entry=((uint64_t*)(HHDM+table))[(page>>shift)&511];
                    if((entry&(PRESENT|USER|WRITABLE))!=(PRESENT|USER|WRITABLE))return (uint64_t)-1;
                    if(shift==12||((shift==30||shift==21)&&(entry&HUGE)))break;
                    table=entry&PTE_ADDR_MASK;
                }
            }
            TtyIrqGuard guard;
            bool active=wm_relative_active();
            if(a4==2&&g_relative_win_id==win->id){wm_relative_release();active=false;}
            if(a4==1){
                if(!game_input_snapshot(win).focused)return (uint64_t)-2;
                if(!active){g_relative_win_id=win->id;g_relative_x=g_relative_y=0;g_needs_refresh=true;}
                active=g_relative_win_id==win->id;
            }
            RelativeInput info{};
            if(active&&g_relative_win_id==win->id)info={g_relative_x,g_relative_y,1,g_mouse_buttons};
            copy_string_to_user(a2,(const char*)&info,sizeof(info));return 0;
        }
        case SYS_SYSTEM_ABOUT: {
            if(a2!=sizeof(SystemAbout)||!user_memory::user_range(a1,a2,true))return (uint64_t)-1;
            SystemAbout info{};
            info.version=SYSTEM_ABOUT_VERSION;info.abi=WIZ_ABI;info.firmware=g_about_firmware;
            info.usable_ram_bytes=get_total_ram_count();info.uptime_ms=g_tick_count;
            uint32_t a,b,c,d;
            __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(0x80000000u),"c"(0));
            if(a>=0x80000004u){
                char raw[48];
                for(unsigned i=0;i<3;++i){
                    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(0x80000002u+i),"c"(0));
                    uint32_t regs[]={a,b,c,d};memcpy(raw+16*i,regs,16);
                }
                unsigned start=0,end=0;while(end<48&&raw[end])++end;
                while(start<end&&raw[start]==' ')++start;while(end>start&&raw[end-1]==' ')--end;
                for(unsigned i=start;i<end;++i){unsigned ch=(unsigned char)raw[i];info.cpu[i-start]=ch>=32&&ch<=126?ch:'?';}
            }
            static constexpr char built[]=__DATE__ " " __TIME__;
            memcpy(info.build,built,sizeof(built));
            copy_string_to_user(a1,(const char*)&info,sizeof(info));return 0;
        }
        case SYS_GPU_INFO: {
            const auto bytes=a2==sizeof(GpuSnapshot)?sizeof(GpuSnapshot):sizeof(GpuInfo);
            if(!a1||a1>=USERSPACE_END||bytes>USERSPACE_END-a1)return (uint64_t)-1;
            GpuSnapshot sample{};
            sample.info=gpu_info_snapshot(&sample.display);
            copy_string_to_user(a1,(const char*)&sample,bytes);return 0;
        }
        case SYS_CPU_INFO: return sys_dispatch_cpu_info(a1);
        case SYS_CPU_TOPOLOGY: return sys_dispatch_cpu_topology(a1);
        case SYS_PROCESS_INFO: return sys_dispatch_process_info(a1, a2, a3, a4, a5);
        case SYS_DOCUMENT_PATH: {
            if(!g_current_task||!a1||a1>=USERSPACE_END)return (uint64_t)-1;
            const char* path=g_current_task->document_path;uint64_t len=strlen(path);
            if(a2<len+1||len+1>USERSPACE_END-a1)return (uint64_t)-1;
            copy_string_to_user(a1,path,len+1);return len;
        }
        case SYS_EXIT:   sys_exit(a1);
        case SYS_TRYWAIT:
        case SYS_WAITPID: {
            if (a1 > 0xffffffffULL || (a2 && (a2 >= USERSPACE_END || sizeof(uint64_t) > USERSPACE_END - a2))) return (uint64_t)-1;
            uint64_t code = 0;
            int64_t pid = task_wait_child((pid_t)a1, &code, nr == SYS_TRYWAIT);
            if (pid > 0 && a2) *(uint64_t*)a2 = code;
            return (uint64_t)pid;
        }
        case SYS_GETCWD: return sys_getcwd(a1, a2);
        case SYS_EXEPATH: return sys_exepath(a1, a2);
        case SYS_CHDIR:  return sys_chdir(a1);
        case SYS_MKDIR:  return sys_mkdir(a1, a2);
        case SYS_RMDIR:  return sys_rmdir(a1);
        case SYS_STATFS: return sys_statfs(a1, a2);
        case SYS_EJECT: return sys_dispatch_eject(a1);
        case SYS_STORAGE_STATE: return sys_dispatch_storage_state(a1, a2, a3, a4);
        case SYS_SHUTDOWN: return sys_shutdown();
        case SYS_REBOOT:
            storage_prepare_poweroff(true);
            hardware_reset(); return 0;
        
        case SYS_WIN_CREATE: return sys_win_create(a1, a2, a3, a4, a5, 0); // 6th arg flags omitted for now or added
        case SYS_WIN_SYNC:   return sys_win_sync(a1);
        case SYS_WIN_ALPHA: {
            TtyIrqGuard guard;
            Window* win=wm_find_window((int)a1);
            if(a1>0x7fffffffu||!win||!g_current_task||win->is_system||win->owner_pid!=g_current_task->pid||
               a2>WIN_ALPHA_GLASS)return (uint64_t)-1;
            bool alpha=a2!=WIN_ALPHA_OPAQUE, glass=a2==WIN_ALPHA_GLASS;
            if(win->premultiplied!=alpha || win->backdrop_blur!=glass){
                win->backdrop_blur=glass;
                win->premultiplied=alpha;wm_damage_window_full(win);g_needs_refresh=true;
            }
            return 0;
        }
        case SYS_WIN_PUBLISH: return sys_dispatch_win_publish(a1,a2);
        case SYS_WIN_DESTROY: return sys_win_destroy(a1);
        case SYS_WIN_GET_BUFFER: return sys_win_get_buffer(a1);
        case SYS_WIN_DAMAGE: return sys_win_damage(a1, a2, a3, a4, a5);
        case SYS_WIN_POLL_EVENT: return sys_win_poll_event(a1, a2);
        case SYS_WIN_RESIZABLE: {
            Window* win=wm_find_window((int)a1);
            if(a2>3840||a3>2160||!wm_enable_native_resize(win,(int)a2,(int)a3))return 0;
            // Use the creation bounds for Restore when launching maximized.
            if(a4==1){
                TtyIrqGuard guard;
                if(!win->maximized)wm_toggle_maximize(win);
            }
            return win->user_va;
        }
        case SYS_WIN_FULLSCREEN: {
            Window*win=wm_find_window((int)a1);
            if(!win||!g_current_task||win->is_system||win->owner_pid!=g_current_task->pid||a2>4)return (uint64_t)-1;
            TtyIrqGuard guard;
            if(a2==1||a2==2)wm_set_fullscreen(win,a2==1);
            if(a2>=3){if(!win->fullscreen)return (uint64_t)-1;win->fullscreen_hide_cursor=a2==3;g_needs_refresh=true;}
            return win->fullscreen?1:0;
        }
        case SYS_WIN_ACCEPT_RESIZE: {
            Window* win=wm_find_window((int)a1);
            if(!win||!g_current_task||win->owner_pid!=g_current_task->pid||!win->native_resize)return 0;
            TtyIrqGuard guard;win->canvas_width=win->w;win->canvas_height=win->h;win->buffer_pitch=win->w*4;
            win->resize_pending=false;wm_discard_pointer_events(win);return win->user_va;
        }
        case SYS_WIN_ROLE: {
            Window* win=wm_find_window((int)a1);
            if(!win||!g_current_task||win->is_system||win->owner_pid!=g_current_task->pid||a2>WIN_ROLE_FILE_DIALOG)return (uint64_t)-1;
            TtyIrqGuard guard;win->role=(uint32_t)a2;win->chrome_drawn=false;
            // A foreground app's common dialog must receive keyboard input
            // immediately. Background apps must not steal another app's focus.
            Window* focused=wm_find_window(g_focused_win_id);
            if(a2==WIN_ROLE_FILE_DIALOG&&focused&&!focused->is_system&&focused->owner_pid==win->owner_pid)
                for(int i=0;i<g_window_count;++i)if(g_window_list[i]==win){wm_raise_window(i);break;}
            ++g_resource_demand_generation;g_resources_requested=true;
            wm_damage_window_full(win);g_needs_refresh=true;return 0;
        }
        case SYS_WIN_INFO: {
            Window* win=wm_find_window((int)a1);
            if(!win||!g_current_task||win->owner_pid!=g_current_task->pid||!a2||a2>=USERSPACE_END||24>USERSPACE_END-a2)return (uint64_t)-1;
            TtyIrqGuard guard;uint32_t* info=(uint32_t*)a2;info[0]=win->canvas_width;info[1]=win->canvas_height;info[2]=win->buffer_pitch;info[3]=0;
            *(uint64_t*)(a2+16)=win->user_va;return 0;
        }
        
        default:         return (uint64_t)-1;
    }
}

// ── syscall_entry (naked) ─────────────────────────────────────────────────────
//
// CPU state on arrival (set by the SYSCALL instruction):
//   RCX = user RIP,  R11 = user RFLAGS,  RSP = STILL user stack
//   CS/SS switched to kernel selectors,  IF cleared by SFMASK
//
// We must save/restore: RCX, R11 (clobbered by SYSCALL/SYSRET),
// and callee-saved regs: RBP, RBX, R12-R15.
// RAX carries the return value; RDI/RSI/RDX are argument registers.
// Entry also saves x87, MXCSR and XMM0-15 on the private kernel stack before C++.

// ── syscall_entry (Pure Assembly) ─────────────────────────────────────────────
//
// CPU state on arrival:
//   RCX = user RIP,  R11 = user RFLAGS,  RSP = user stack
//   CS=0x08, SS=0x10, IF=0
//
// We use a global asm block to ensure the compiler cannot clobber RCX/R11
// before we push them. The first three CpuLocal slots have asserted offsets.

__asm__ (
    ".globl syscall_entry\n"
    "syscall_entry:\n"
    CPU_ENTRY_TEST_NMI
    // 1. Interrupts are disabled on entry (MSR_SFMASK cleared IF).
    // Stash user RSP in scratch while switching to the task's private kernel stack.
    "swapgs\n"
    "lfence\n"
    "movq %rsp, %gs:16\n"

    // 2. Switch to the current task's private kernel stack.
    "movq %gs:8, %rsp\n"

    // 3. Push user RSP onto THIS task's private stack.
    // User RSP is now safely preserved per-task on its own stack frame.
    "pushq %gs:16\n"

    // 4. Push user register state for safe keeping.
    "pushq %r11\n"   // user RFLAGS (from SYSCALL)
    "pushq %rcx\n"   // user RIP (from SYSCALL)
    "pushq %rbp\n"
    "pushq %rbx\n"
    "pushq %r15\n"
    "pushq %r14\n"
    "pushq %r13\n"
    "pushq %r12\n"
    // Inline user syscall wrappers declare only RAX/RCX/R11 clobbered.
    // Preserve their argument/scratch registers across the C dispatcher too.
    "pushq %rdi\n"
    "pushq %rsi\n"
    "pushq %rdx\n"
    "pushq %r8\n"
    "pushq %r9\n"
    "pushq %r10\n"

    // 5. 16-byte stack alignment:
    // Fifteen pushes = 120 bytes; another 8 bytes aligns the C call.
    "subq $8, %rsp\n"

    // Inline syscall wrappers keep SSE registers live. Preserve the complete
    // x87/SSE state before C++ can use it or interrupts can switch tasks.
    FP_ENTRY_SAVE("%rsp")

    // 6. Stay masked until the C dispatcher acquires kernel ownership, then STI.
    // 7. Pass arguments to C++ dispatcher (SysV AMD64 ABI).
    // nr:RAX -> RDI
    // a1:RDI -> RSI, a2:RSI -> RDX, a3:RDX -> RCX, a4:R10 -> R8, a5:R8 -> R9
    "movq %r8,  %r9\n"
    "movq %r10, %r8\n"
    "movq %rdx, %rcx\n"
    "movq %rsi, %rdx\n"
    "movq %rdi, %rsi\n"
    "movq %rax, %rdi\n"
    "call syscall_dispatch\n"

    // 8. Disable interrupts before restoring user state to prevent stack corruption.
    "cli\n"
    "pushq %rax\n"
    "subq $8,%rsp\n"
    "call kernel_gate_leave\n"
    "addq $8,%rsp\n"
    "popq %rax\n"

    // 9. Remove 16-byte alignment padding.
    FP_ENTRY_RESTORE("%rsp")
    "addq $8, %rsp\n"

    // 10. Restore user register state from the private stack.
    "popq %r10\n"
    "popq %r9\n"
    "popq %r8\n"
    "popq %rdx\n"
    "popq %rsi\n"
    "popq %rdi\n"
    "popq %r12\n"
    "popq %r13\n"
    "popq %r14\n"
    "popq %r15\n"
    "popq %rbx\n"
    "popq %rbp\n"
    "popq %rcx\n"   // restored user RIP
    "popq %r11\n"   // restored user RFLAGS

    // 11. Restore user stack pointer directly from the private stack.
    "popq %rsp\n"

    // 12. Return to Ring 3.
    "swapgs\n"
    CPU_ENTRY_TEST_NMI
    "sysretq\n"
);

extern "C" void syscall_entry(); // declaration for C++


// ── syscall_init ──────────────────────────────────────────────────────────────
// Program the MSRs.  Call after init_gdt(), before entering ring 3.

static void syscall_init() {
    // Enable SCE (System Call Extensions) in EFER.
    wrmsr(MSR_EFER, rdmsr(MSR_EFER) | 1ULL);

    // STAR: kernel CS base in [47:32], user CS base in [63:48].
    // SYSCALL  → CS=0x08, SS=0x10  (kernel code/data)
    // SYSRETQ  → CS=0x13+16=0x23, SS=0x13+8=0x1B (user code/data).
    // AMD preserves STAR's RPL bits when forming SS, unlike Intel. Without
    // RPL=3 here, SYSRET leaves SS=0x18 and a later interrupt's IRETQ faults
    // with #GP(0x18), even though the first entry via IRETQ succeeded.
    constexpr uint64_t user_base = (SEG_USER_DATA - 8u) | 3u;
    static_assert(user_base + 8u == (SEG_USER_DATA | 3u));
    static_assert(user_base + 16u == (SEG_USER_CODE | 3u));
    static_assert(SEG_KERNEL_CODE + 8u == SEG_KERNEL_DATA);
    wrmsr(MSR_STAR, (user_base << 48) | ((uint64_t)SEG_KERNEL_CODE << 32));

    // LSTAR: entry point for SYSCALL.
    wrmsr(MSR_LSTAR, (uint64_t)(uintptr_t)syscall_entry);

    // SFMASK: clear IF on SYSCALL entry so we save registers with interrupts off.
    wrmsr(MSR_SFMASK, (1u << 9)|(1u << 10)); // clear IF and DF in kernel

    // TSS.rsp[0]: kernel stack for hardware interrupts arriving in ring 3.
    cpu_local().tss->rsp[0] = g_current_kstack_top;

    print((char*)"[syscall] SYSCALL/SYSRET armed.");
}

// ── enter_usermode ────────────────────────────────────────────────────────────
// Transfer execution to ring 3 at entry_va with RSP = user_stack_va.
// Builds an IRETQ frame on the current kernel stack and fires it.
// Frame (high → low on stack):
//   SS     SEG_USER_DATA | 3  (0x1B)
//   RSP    user_stack_va
//   RFLAGS 0x202  (IF=1, reserved bit 1 set)
//   CS     SEG_USER_CODE | 3  (0x23)
//   RIP    entry_va

[[noreturn]] static void enter_usermode(uint64_t entry_va, uint64_t user_stack_va) {
    __asm__ volatile("cli":::"memory");
    kernel_gate_leave();
    const uint64_t ucs    = SEG_USER_CODE | 3u;   // 0x23
    const uint64_t uss    = SEG_USER_DATA | 3u;   // 0x1B
    const uint64_t rflags = 0x202ULL;             // IF=1

    __asm__ volatile (
        "push %[ss]        \n"
        "push %[rsp_u]     \n"
        "push %[rfl]       \n"
        "push %[cs]        \n"
        "push %[rip]       \n"

        // Zero all GP registers so user sees a clean slate.
        "xor %%rax, %%rax  \n"
        "xor %%rbx, %%rbx  \n"
        "xor %%rcx, %%rcx  \n"
        "xor %%rdx, %%rdx  \n"
        "xor %%rdi, %%rdi  \n"
        "xor %%rsi, %%rsi  \n"
        "xor %%rbp, %%rbp  \n"
        "xor %%r8,  %%r8   \n"
        "xor %%r9,  %%r9   \n"
        "xor %%r10, %%r10  \n"
        "xor %%r11, %%r11  \n"
        "xor %%r12, %%r12  \n"
        "xor %%r13, %%r13  \n"
        "xor %%r14, %%r14  \n"
        "xor %%r15, %%r15  \n"

        "swapgs            \n"
        CPU_ENTRY_TEST_NMI
        "iretq             \n"
        :
        : [rip]   "r"(entry_va),
          [cs]    "r"(ucs),
          [rfl]   "r"(rflags),
          [rsp_u] "r"(user_stack_va),
          [ss]    "r"(uss)
        : "memory"
    );
    __builtin_unreachable();
}

#endif // syscall_h
