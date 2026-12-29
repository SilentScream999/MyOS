#ifndef scheduler_h
#define scheduler_h

// ── scheduler.h ───────────────────────────────────────────────────────────────
//
// Phase 3 — Round-Robin Scheduler + Context Switcher
//
// OVERVIEW
//   Tasks live in a circular singly-linked list (the "run-queue").
//   schedule() walks the list to find the next READY task and calls
//   switch_context() to swap execution onto it.
//
//   Timer integration
//   -----------------
//   Call scheduler_tick() from your timer IRQ handler every tick.
//   At 1000 Hz with SCHEDULER_TICKS = 10 you get 10 ms time slices.
//
//   Example — in your timer IRQ handler or timer.h callback:
//
//       #include "scheduler.h"
//       // ... inside the IRQ handler:
//       scheduler_tick();
//
//   That is the ONLY change needed in existing code.
//
// INITIALISATION ORDER (in kmain)
//   init_heap();
//   scheduler_init();          <- wraps kmain itself as the idle task (PID 0)
//   Task* t = task_create(my_fn);
//   scheduler_add_task(t);
//   // ... existing code continues; tasks run during timer ticks
//
// CONTEXT SWITCH MECHANISM
//   switch_context() is a naked function (no compiler-generated prologue).
//   It saves rbp, rbx, r12-r15 onto the OLD task's stack and RSP into
//   old->saved_rsp, then loads new->saved_rsp, pops those registers, and
//   returns into the new task's saved instruction pointer.
//   See task_setup_stack() in task.h for the matching initial stack layout.
//
// DEPENDENCIES
//   task.h        -- Task, TaskState, task_free
//   helpers.h     -- print, hcf
// ──────────────────────────────────────────────────────────────────────────────

#include "task.h"
#include "gdt.h"
#include "helpers.h"
#include "process_info.h"
#include "scheduler_deadline.h"
#include "kernel_gate.h"
static void (*g_secondary_schedule)()=nullptr;
static void (*g_task_ready_notify)(Task*)=nullptr;

// ── Scheduler configuration ───────────────────────────────────────────────────

// Timer ticks per time slice.  At 1000 Hz: 10 ticks = 10 ms per task.
#define SCHEDULER_TICKS  10u
#ifndef SMP_GPU_WAIT_US
#define SMP_GPU_WAIT_US 250
#endif
static_assert(SMP_GPU_WAIT_US>=0&&SMP_GPU_WAIT_US<=1000,"SMP_GPU_WAIT_US must be 0..1000");

// ── Module state ───────────────────────────────────────────────────────────────

Task*    g_task_list       = nullptr;   // head of circular run-queue
static uint64_t g_kernel_cr3      = 0;         // master kernel PML4 physical address
static pid_t g_terminal_shell_pid = 0;
static pid_t g_terminal_foreground_pid = 0;
static void (*g_task_exit_hook)(pid_t) = nullptr;
static void (*g_stdio_exit_hook)(Task*) = nullptr;
#if SMP_SELF_TEST
__attribute__((used)) static uint32_t g_test_last_exit_pid=0;
__attribute__((used)) static uint64_t g_test_last_exit_code=0;
#endif

// Mark only user processes for interruption. Do not free resources from a key
// IRQ or abandon a suspended kernel operation; cancellation happens at a safe
// syscall boundary or when the task is suspended in user mode.
static bool task_request_interrupt(pid_t pid) {
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
    bool found = false;
    Task* t = g_task_list;
    if (t && pid) do {
        if (t->pid == pid && t->user_entry && t->state != TaskState::DEAD) {
            t->interrupt_requested = true;
            if (t->state == TaskState::BLOCKED) { t->wake_at_tick = 0; t->state = TaskState::READY; }
            found = true; break;
        }
        t = t->next;
    } while (t != g_task_list);
    __asm__ volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc");
    return found;
}
static void task_complete(Task* exiting, uint64_t code);
static void task_wake_console(pid_t pid) {
    Task* task=g_task_list;
    if(task)do{
        if(task->pid==pid&&task->waiting_console&&task->state==TaskState::BLOCKED){
            task->wake_at_tick=0;task->state=TaskState::READY;return;
        }
        task=task->next;
    }while(task!=g_task_list);
}

// CPU idle cycles end before interrupt work or scheduler preemption.
#include "cpu_idle.h"
extern volatile uint64_t g_tick_count;
static bool kernel_cpu_active() { return g_kernel_cpu_until_tick && g_tick_count<g_kernel_cpu_until_tick; }
static uint64_t scheduler_cycles() {
    uint32_t lo,hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi<<32)|lo;
}
struct CompositorSleepTrace {
    uint64_t start,deadline,ready,ready_tick,resumed,resume_tick;
    int ready_pid;
    uint64_t deadline_tsc=0;
    bool fine=false;
};
static bool (*g_compositor_fine_wait)(uint32_t,CompositorSleepTrace*)=nullptr;
#if GPU_FRAME_DIAGNOSTICS
static CompositorSleepTrace* g_traced_sleep=nullptr;
// All callers hold interrupts disabled. Record the task running when the
// compositor became runnable, even when schedule() noticed the deadline first.
static void scheduler_trace_compositor_ready(){
    if(!g_traced_sleep||g_traced_sleep->ready)return;
    g_traced_sleep->ready=scheduler_cycles();
    g_traced_sleep->ready_tick=g_tick_count;
    g_traced_sleep->ready_pid=g_current_task?g_current_task->pid:-1;
}
#endif
// IRQs must be disabled. Charge before changing the current task or halting.
static void scheduler_account_cpu(uint64_t now) {
    if (g_scheduler_ready && g_current_task && !g_cpu_idle_clock.halted) {
        uint64_t delta=g_cpu_task_clock.charge(now);
        g_current_task->cpu_cycles += delta;
        if(g_current_task->pid==0 && kernel_cpu_active() && g_current_task->cpu_phase<KCPU_COUNT)
            g_kernel_cpu.cycles[g_current_task->cpu_phase]+=delta;
    }
    else g_cpu_task_clock.resume(now);
}
// A category follows its task across preemption and excludes halts. Nested
// interrupt/scheduler scopes temporarily replace the interrupted input phase.
struct KernelCpuScope {
    Task* task=nullptr;uint32_t previous=0;
    explicit KernelCpuScope(KernelCpuPhase phase) {
        if(!g_current_task || g_current_task->pid!=0 || !kernel_cpu_active())return;
        uint64_t flags;__asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
        scheduler_account_cpu(scheduler_cycles());task=g_current_task;
        previous=task->cpu_phase;task->cpu_phase=phase;++g_kernel_cpu.calls[phase];
        __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
    }
    ~KernelCpuScope() {
        if(!task)return;
        uint64_t flags;__asm__ volatile("pushfq; popq %0; cli":"=r"(flags)::"memory");
        scheduler_account_cpu(scheduler_cycles());task->cpu_phase=previous;
        __asm__ volatile("pushq %0; popfq"::"r"(flags):"memory","cc");
    }
};
static void scheduler_idle_interrupt() {
    uint64_t now;
    __asm__ volatile("rdtsc; shl $32, %%rdx; or %%rdx, %%rax" : "=a"(now) :: "rdx");
    if (g_cpu_idle_clock.halted) {
        now=cpu_idle_end(cpu_local());
        g_cpu_task_clock.resume(now);
    }
}
// Caller holds IRQs disabled. Interrupt entry closes the interval even if the
// handler schedules another task before this suspended stack can resume.
static void scheduler_idle_halt() {
    uint64_t now;
    __asm__ volatile("rdtsc; shl $32, %%rdx; or %%rdx, %%rax" : "=a"(now) :: "rdx");
    scheduler_account_cpu(now);
    cpu_idle_begin(cpu_local(),now);
    kernel_gate_leave();
    __asm__ volatile("sti; hlt; cli" ::: "memory");
    kernel_gate_enter();
    scheduler_idle_interrupt();
}

// Forward declaration from timer.h (cannot include timer.h here due to circular deps)
extern volatile uint64_t g_tick_count;

// ── switch_context ────────────────────────────────────────────────────────────
// Low-level kernel context switch.
//
// void switch_context(uint64_t* old_rsp_out, uint64_t new_rsp, uint64_t new_cr3)
//
//   old_rsp_out (rdi) -- pointer into the old Task PCB; receives its saved RSP.
//   new_rsp     (rsi) -- saved RSP of the task we are switching TO.
//   new_cr3     (rdx) -- physical PML4 address for the new task; 0 = no switch.
//
// The naked attribute suppresses the compiler's own prologue/epilogue so the
// function body is exactly what we write in the asm block.
//
// Callee-saved registers (SysV AMD64 ABI): rbp, rbx, r12, r13, r14, r15.
// C callers spill caller-saved XMM registers around this ordinary call. The
// interrupt/syscall entry stubs separately save interrupted x87/SSE state on
// this task's stack before entering C++, so that state resumes with the task.

__attribute__((naked))
static void switch_context(uint64_t* old_rsp_out, uint64_t new_rsp, uint64_t new_cr3) {
    asm(
        // Save old task's callee-saved registers onto its kernel stack.
        "push %rbp          \n"
        "push %rbx          \n"
        "push %r12          \n"
        "push %r13          \n"
        "push %r14          \n"
        "push %r15          \n"

        // Save old task's RSP into Task::saved_rsp (rdi = old_rsp_out).
        "mov  %rsp, (%rdi)  \n"

        // Load new task's RSP (rsi = new_rsp).
        "mov  %rsi, %rsp    \n"

        // Switch CR3 only when non-zero (different address space).
        // Writing CR3 flushes the entire TLB; skip to save ~150 cycles when
        // both tasks share the same address space.
        "test %rdx, %rdx    \n"
        "jz   1f            \n"
        "mov  %rdx, %cr3    \n"
        "1:                 \n"

        // Restore new task's callee-saved registers.
        // For a fresh task, task_setup_stack() put zeroes here.
        // For a previously-preempted task, these are its real saved values.
        "pop  %r15          \n"
        "pop  %r14          \n"
        "pop  %r13          \n"
        "pop  %r12          \n"
        "pop  %rbx          \n"
        "pop  %rbp          \n"

        // ret pops the top of the new stack as RIP:
        //   fresh task  -> its entry function
        //   resumed task -> return address inside a previous switch_context call
        "ret                \n"
    );
}

// ── scheduler_add_task ────────────────────────────────────────────────────────
// Insert a task into the circular run-queue and mark it READY.

static void scheduler_add_task(Task* t) {
    if (!t) return;
    
    uint64_t rflags;
    __asm__ volatile("pushfq; pop %0; cli" : "=r"(rflags) :: "memory");

    t->state = TaskState::READY;

    if (!g_task_list) {
        g_task_list = t;
        t->next     = t;
    } else {
        // Insert right after the head so the new task runs soon.
        t->next           = g_task_list->next;
        g_task_list->next = t;
    }

    __asm__ volatile("push %0; popfq" :: "r"(rflags) : "memory", "cc");
}

// ── scheduler_reap_dead ───────────────────────────────────────────────────────
// Walk the run-queue and free any DEAD tasks.
// Called lazily from schedule() — no dedicated reaper thread needed.

static void scheduler_reap_dead() {
    if (!g_task_list || g_task_list->next == g_task_list) return;

    Task* prev = g_task_list;
    Task* cur  = g_task_list->next;

    while (cur != g_task_list) {
        Task* nxt = cur->next;
        if (cur != g_current_task && !cur->pinned_cpu && cur->state == TaskState::DEAD &&
            (!cur->owns_address_space || cur->cr3!=(read_cr3()&PTE_ADDR_MASK)) &&
            (cur->parent_pid == 0 || cur->exit_collected)) {
            prev->next = nxt;
            task_free(cur);
        } else {
            prev = cur;
        }
        cur = nxt;
    }

    // Check the head node itself (never remove if it is the current task).
    if (g_task_list != g_current_task && !g_task_list->pinned_cpu &&
        (!g_task_list->owns_address_space || g_task_list->cr3!=(read_cr3()&PTE_ADDR_MASK)) &&
        g_task_list->state == TaskState::DEAD &&
        (g_task_list->parent_pid == 0 || g_task_list->exit_collected) &&
        g_task_list->next  != g_task_list) {
        Task* old_head = g_task_list;
        prev->next  = old_head->next;
        g_task_list = old_head->next;
        task_free(old_head);
    }
}

static void schedule() {
    if (!g_scheduler_ready || !g_task_list) return;
    if(cpu_local().index&&g_secondary_schedule){g_secondary_schedule();return;}

    // Prevent re-entrancy: save interrupt state and disable interrupts
    uint64_t rflags;
    __asm__ volatile("pushfq; pop %0; cli" : "=r"(rflags) :: "memory");

    KernelCpuScope cpu_scope(KCPU_SCHEDULER);

    task_check_stack(g_current_task);

    scheduler_reap_dead();

    Task* pending = g_task_list;
    do {
        // A script may never yield. Use the same safe cancellation path
        // as an interrupted user task, including when a parent disappears.
        if (pending->parent_channel && pending->state != TaskState::DEAD &&
            !pending->interrupt_requested &&
            ((ipc::Channel*)pending->parent_channel)->expired(g_tick_count,!pending->parent_pid))
            task_request_interrupt(pending->pid);
        if (pending != g_current_task && pending->state != TaskState::DEAD &&
            pending->interrupt_requested && !pending->in_syscall)
            task_complete(pending, 130);
        pending = pending->next;
    } while (pending != g_task_list);

    // Check for any tasks that need to be unblocked
    Task* scan = g_task_list;
    do {
        if (scan->state == TaskState::BLOCKED && scan->wake_at_tick > 0) {
            if (g_tick_count >= scan->wake_at_tick) {
#if GPU_FRAME_DIAGNOSTICS
                if(scan->pid==1)scheduler_trace_compositor_ready();
#endif
                scan->state = TaskState::READY;
                scan->wake_at_tick = 0;
                if(g_task_ready_notify)g_task_ready_notify(scan);
            }
        }
        scan = scan->next;
    } while (scan != g_task_list);

    // Search starting from the task AFTER the current one.
    Task* start = g_current_task ? g_current_task->next : g_task_list;
    Task* next  = start;
    uint32_t guard = 0;

    // --- PRIORITY BOOST FOR COMPOSITOR (PID 1) ---
    // If the compositor is ready, it should almost always run immediately to maintain 60FPS.
    Task* comp = g_task_list;
    do {
        if (comp->pid == 1 && !comp->pinned_cpu && comp->state == TaskState::READY) {
            next = comp;
            goto switch_now;
        }
        comp = comp->next;
    } while (comp != g_task_list);

    do {
        if (!next->pinned_cpu&&next->state == TaskState::READY) break;
        next = next->next;
        if (++guard > 1024) {
            // list corruption
            __asm__ volatile("push %0; popfq" :: "r"(rflags) : "memory", "cc");
            return;
        }
    } while (next != start);

switch_now:

    // Nothing to switch to.
    if (next == g_current_task || next->pinned_cpu || next->state != TaskState::READY) {
        // The current stack can be halted inside task_sleep_ms with no other
        // runnable task. A timer waking it requires no context switch.
        if(next==g_current_task&&next->state==TaskState::READY)next->state=TaskState::RUNNING;
        if (g_current_task && g_current_task->yielded) {
             g_current_task->yielded = false;
             // Voluntary yield with no one else ready: idle until next interrupt.
             scheduler_idle_halt();
        }
        __asm__ volatile("push %0; popfq" :: "r"(rflags) : "memory", "cc");
        return;
    }

    Task* old = g_current_task;

    if (old && old->state == TaskState::RUNNING)
        old->state = TaskState::READY;
    next->state    = TaskState::RUNNING;
    next->yielded  = false; // always clear yielded flag when starting a turn
    scheduler_account_cpu(scheduler_cycles());
    kernel_gate_switch();
    g_current_task = next;

    // Update TSS.rsp[0] and g_current_kstack_top so hardware interrupts and syscalls
    // from Ring 3 land on this task's private kernel stack.
    if (next->stack_size > 0 && next->stack_base) {
        g_current_kstack_top = (uint64_t)(next->stack_base + next->stack_size);
    }
    cpu_local().tss->rsp[0] = g_current_kstack_top;

    // Kernel threads must not inherit a user CR3 that the reaper may release.
    switch_context(&old->saved_rsp, next->saved_rsp, next->cr3 ? next->cr3 : g_kernel_cr3);
    
    // Execution resumes here when the old task is scheduled back in.
    // Restore the exactly matching interrupt state we had before yielding.
    __asm__ volatile("push %0; popfq" :: "r"(rflags) : "memory", "cc");
}

// ── yield ─────────────────────────────────────────────────────────────────────
// Voluntarily surrender the rest of the current time slice.

static void yield() {
    if (g_current_task) g_current_task->yielded = true;
    schedule();
}

// ── task_sleep_ms ─────────────────────────────────────────────────────────────
// Block the current task for at least `ms` milliseconds.
// Yields the CPU immediately.

static void task_sleep_ms(uint64_t ms
#if GPU_FRAME_DIAGNOSTICS
                          ,CompositorSleepTrace* trace=nullptr
#endif
                          ) {
    if (!g_current_task || !ms) return;
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
    Task* self = g_current_task;
    self->wake_at_tick = g_tick_count + ms;
#if GPU_FRAME_DIAGNOSTICS
    if(trace&&self->pid==1){
        trace->start=scheduler_cycles();
        trace->deadline=self->wake_at_tick;
        trace->deadline_tsc=0;trace->fine=false;
        g_traced_sleep=trace;
    }
#endif
    self->state = TaskState::BLOCKED;
    while (self->state == TaskState::BLOCKED) {
        schedule();
        if (self->state == TaskState::BLOCKED) {
            scheduler_idle_halt();
        }
    }
#if GPU_FRAME_DIAGNOSTICS
    if(trace&&g_traced_sleep==trace){
        trace->resumed=scheduler_cycles();
        trace->resume_tick=g_tick_count;
        g_traced_sleep=nullptr;
    }
#endif
    __asm__ volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc");
}

// GPU-owned immutable submissions can let the dedicated AP halt on its own
// timer, avoiding a BSP deadline scan/IPI and a whole millisecond of latency.
static void task_gpu_wait(CompositorSleepTrace* trace=nullptr){
    if(SMP_GPU_WAIT_US>0&&g_compositor_fine_wait&&g_compositor_fine_wait(SMP_GPU_WAIT_US,trace))return;
#if GPU_FRAME_DIAGNOSTICS
    task_sleep_ms(1,trace);
#else
    (void)trace;task_sleep_ms(1);
#endif
}

// Wait for one child, retaining completed children until status is collected.
static int64_t task_wait_child(pid_t pid, uint64_t* exit_code, bool nonblocking = false) {
    if (!g_current_task || !pid || pid == g_current_task->pid) return -1;
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
    Task* parent = g_current_task;
    for (;;) {
        if (parent->interrupt_requested) {
            parent->wait_pid = 0;
            __asm__ volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc");
            return -1;
        }
        Task* child = nullptr;
        Task* scan = g_task_list;
        if (scan) do {
            if (scan->pid == pid && scan->parent_pid == parent->pid && !scan->exit_collected) { child = scan; break; }
            scan = scan->next;
        } while (scan != g_task_list);
        if (!child) {
            __asm__ volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc");
            return -1;
        }
        if (child->state == TaskState::DEAD) {
            if (exit_code) *exit_code = child->exit_code;
            child->exit_collected = true;
            parent->wait_pid = 0;
            __asm__ volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc");
            return pid;
        }
        if (nonblocking) {
            __asm__ volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc");
            return 0; // A matching child exists but has not exited yet.
        }
        // Interrupts remain disabled between testing exit and blocking, so an
        // exit cannot race the waiter into sleeping after its wakeup was sent.
        parent->wait_pid = pid;
        parent->wake_at_tick = 0;
        parent->state = TaskState::BLOCKED;
        schedule();
        if (parent->state == TaskState::BLOCKED)
            scheduler_idle_halt();
    }
}

static void task_complete(Task* exiting, uint64_t code) {
    if (exiting && exiting->state != TaskState::DEAD) {
#if SMP_SELF_TEST
        g_test_last_exit_code=code;g_test_last_exit_pid=exiting->pid;
#endif
        if (g_task_exit_hook) g_task_exit_hook(exiting->pid);
        if (g_stdio_exit_hook) g_stdio_exit_hook(exiting);
        if (g_terminal_foreground_pid == exiting->pid) g_terminal_foreground_pid = 0;
        exiting->exit_code = code;
        // Release descriptors now, even if the parent has not waited yet.
        for (int fd = 0; fd < MAX_FDS; ++fd) if (exiting->fd_table[fd]) {
            vfs_close(exiting->fd_table[fd]);
            kfree(exiting->fd_table[fd]);
            exiting->fd_table[fd] = nullptr;
        }
        Task* scan = g_task_list;
        if (scan) do {
            if (scan->parent_pid == exiting->pid) scan->parent_pid = 0;
            if (scan->pid == exiting->parent_pid && scan->wait_pid == exiting->pid && scan->state == TaskState::BLOCKED) {
                scan->wait_pid = 0;
                scan->state = TaskState::READY;
            }
            scan = scan->next;
        } while (scan != g_task_list);
        exiting->state = TaskState::DEAD;
    }
}

[[noreturn]] static void task_exit(uint64_t code = 0) {
    __asm__ volatile("cli" ::: "memory");
    task_complete(g_current_task, code);
    // The parent may still be asleep (exit-before-wait), and the compositor
    // and input task can both be sleeping too. With no READY task, schedule()
    // returns. Keep this dead task's stack alive and idle until a timer wakes
    // another task instead of halting the whole OS.
    for (;;) {
        schedule();
        scheduler_idle_halt();
    }
}

// Called with kernel ownership on the scheduling CPU. Never recover
// hardware failures, supervisor faults or a task inside a syscall here.
void isolate_page_fault(uint64_t vector,uint64_t ip){
    auto* task=g_current_task;
    if(!task || !task->pid || task->in_syscall || !task->owns_address_space ||
       !task->parent_channel || !((ipc::Channel*)task->parent_channel)->pageWorker)return;
    switch(vector){
        case 0: case 3: case 4: case 5: case 6: case 11: case 12:
        case 13: case 14: case 16: case 17: case 19:
#ifdef WYZAR_WEBCORE_ISO
            char location[20];
            print((char*)"[page] Isolated user exception");
            to_str(vector,location);print(location);
            to_hex(ip,location);print(location);
#else
            (void)ip;
#endif
            task_exit(128+vector);
    }
}

// ── scheduler_tick ────────────────────────────────────────────────────────────
// Call from your timer IRQ handler every tick (1000 Hz).
// Ordinary time slices remain SCHEDULER_TICKS = 10 ms. A due compositor
// timed sleep can schedule immediately at the one-ms timer boundary.
//
// HOW TO WIRE IT UP
// -----------------
// Find your timer IRQ handler (probably in timer.h or irq.h) and add
// one line at the end of the handler body:
//
//     scheduler_tick();
//
// That is the only change needed in existing code.

static void scheduler_tick() {
    if (!g_scheduler_ready) return;
    bool compositor_due=scheduler_wake_compositor_deadline(g_task_list,g_tick_count);
    if(compositor_due&&g_task_ready_notify){
        Task* task=g_task_list;
        if(task)do{if(task->pid==1){g_task_ready_notify(task);break;}task=task->next;}while(task!=g_task_list);
    }
#if GPU_FRAME_DIAGNOSTICS
    if(compositor_due)scheduler_trace_compositor_ready();
#endif
    if (scheduler_tick_due(g_tick_counter,compositor_due,SCHEDULER_TICKS)) {
        schedule();
    }
}

// ── scheduler_init ────────────────────────────────────────────────────────────
// Bootstrap the scheduler.  Wraps the currently-running context (kmain) as
// the idle task (PID 0).  The idle task keeps executing its existing loop
// whenever all other tasks are blocked or dead.
//
// Call once, after init_heap() and before adding other tasks.

static void scheduler_init() {
    Task* idle = task_alloc();
    idle->state      = TaskState::RUNNING;
    idle->stack_base = nullptr;   // boot stack -- not heap-allocated, never freed
    idle->stack_size = 0;
    // VERY IMPORTANT: Record the authoritative kernel CR3 so returning to kmain 
    // from a user task flushes the TLB back to the master page tables.
    idle->cr3        = read_cr3() & PTE_ADDR_MASK;
    // Save the master kernel CR3 so syscall_entry can switch back to it
    g_kernel_cr3     = idle->cr3;
    // idle->saved_rsp is written on the first switch_context call away from here.

    g_current_task = idle;
    g_task_list    = idle;
    idle->next     = idle;

    const char* name="Kernel / input";
    for (unsigned i=0; name[i]; ++i) idle->executable[i]=name[i];
    g_cpu_started_at=scheduler_cycles();g_cpu_task_clock.resume(g_cpu_started_at);
    g_scheduler_ready = true;

    char str[32];
    print((char*)"[sched] ready. Idle PID:");
    to_str(idle->pid, str); print(str);
}

// ── scheduler_status ──────────────────────────────────────────────────────────
// Debug helper: dump all tasks in the run-queue.

static void scheduler_status() {
    char str[32];
    print((char*)"-- Scheduler status --");
    Task* t = g_task_list;
    if (!t) { print((char*)"  (empty)"); return; }
    do {
        print((char*)"PID:"); to_str(t->pid, str); print(str);
        const char* st =
            (t->state == TaskState::READY)   ? "READY"   :
            (t->state == TaskState::RUNNING)  ? "RUNNING" :
            (t->state == TaskState::BLOCKED)  ? "BLOCKED" : "DEAD";
        print((char*)st);
        if (t == g_current_task) print((char*)"<-- current");
        t = t->next;
    } while (t != g_task_list);
}

#endif // scheduler_h
