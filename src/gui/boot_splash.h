#ifndef BOOT_SPLASH_H
#define BOOT_SPLASH_H
#include "boot_splash_timing.h"

// Early boot has neither a scheduler nor a working IRQ timer yet. Pump this
// small animation from boot's wait loops using the TSC, never an extra delay.
extern volatile bool g_desktop_ready;
static volatile bool g_boot_splash_active = false;
static uint64_t g_boot_splash_last = 0;
static uint64_t g_boot_splash_frame_ticks = 1;
static uint32_t g_boot_splash_phase = 0;
static constexpr uint32_t BOOT_SPLASH_BG = 0xFF0A0F1E;

#if BOOT_DIAGNOSTICS
// Measure real frame gaps separately from the fractional animation clock.
// Only the BSP updates these fields, with interrupts masked.
static struct {
    const char* stage;
    const char* slow_stage;
    uint64_t last_frame, last_irq, longest_gap, gap_irqs;
    unsigned frames;
} splash_trace;

static void boot_splash_record_gap(uint64_t now) {
    auto& trace = splash_trace;
    uint64_t irq = g_tick_count;
    if (now >= trace.last_frame && now - trace.last_frame > trace.longest_gap) {
        trace.longest_gap = now - trace.last_frame;
        trace.gap_irqs = irq - trace.last_irq;
        trace.slow_stage = trace.stage;
    }
    trace.last_frame = now;
    trace.last_irq = irq;
}
#endif

// Diagnostic text uses the same IRQ exclusion as the splash handoff. Never
// borrow a terminal backbuffer: boot may already have scheduled other tasks.
static void boot_splash_diagnostic_line(int32_t y, const char* message) {
#if BOOT_DIAGNOSTICS
    if (!g_boot_splash_active || !fb || g_fatal_screen_visible) return;
    uint64_t flags;
    __asm__ volatile("pushfq; pop %0; cli" : "=r"(flags) :: "memory");
    if (g_boot_splash_active && !g_fatal_screen_visible) {
        for (int32_t row = y; row < y + 10; ++row)
            for (uint32_t x = 0; x < fb->width; ++x)
                vram_putpx(x, row, BOOT_SPLASH_BG);
        vram_draw_string_8x8(8, y, message, 0xFFC6D6EE);
        vram_fence();
    }
    if (flags & (1u << 9)) __asm__ volatile("sti" ::: "memory");
#else
    (void)y; (void)message;
#endif
}

static void boot_splash_stage(const char* message) {
#if BOOT_DIAGNOSTICS
    if (g_boot_splash_active) {
        TtyIrqGuard guard;
        boot_splash_tick(); // Charge an overdue frame to the stage that just ran.
        splash_trace.stage = message;
    }
#endif
    print((char*)message);
    boot_splash_diagnostic_line(8, message);
}

static uint32_t boot_splash_blend(uint32_t from, uint32_t to, uint32_t alpha) {
    uint32_t color = 0xFF000000;
    for (uint32_t shift = 0; shift < 24; shift += 8) {
        uint32_t a = (from >> shift) & 255, b = (to >> shift) & 255;
        color |= ((a * (256 - alpha) + b * alpha) >> 8) << shift;
    }
    return color;
}

// Integer octant approximation; avoids floating point before FPU task state
// exists. Angles increase clockwise in screen coordinates, in 1/256 turns.
static uint32_t boot_splash_angle(int32_t x, int32_t y) {
    uint32_t ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    uint32_t angle = ax >= ay ? (ax ? ay * 32 / ax : 0) : 64 - ax * 32 / ay;
    if (x < 0) angle = 128 - angle;
    if (y < 0) angle = 256 - angle;
    return angle & 255;
}

static void boot_splash_render(uint32_t phase,uint8_t* surface=nullptr) {
    int32_t radius = (int32_t)(fb->height / 54);
    if (radius < 18) radius = 18;
    if (radius > 28) radius = 28;
    int32_t cx = fb->width / 2, cy = fb->height / 2;
    int32_t extent = radius + 3;
    // A two-pixel ring, with a one-pixel antialiased edge. Only this small
    // square is touched each frame; no full-screen clear or heap allocation.
    for (int32_t y = -extent; y <= extent; y++) {
        for (int32_t x = -extent; x <= extent; x++) {
            int32_t radial = ((x*x + y*y - radius*radius) * 128) / radius;
            if (radial < 0) radial = -radial;
            int32_t coverage = 384 - radial;
            uint32_t color = BOOT_SPLASH_BG;
            if (coverage > 0) {
                if (coverage > 256) coverage = 256;
                uint32_t trail = (phase - boot_splash_angle(x, y)) & 255;
                uint32_t arc = trail < 80 ? (80 - trail) * 256 / 80 : 0;
                uint32_t ring = boot_splash_blend(0xFF283248, 0xFFC6D6EE, arc);
                color = boot_splash_blend(BOOT_SPLASH_BG, ring, coverage);
            }
            const auto px=uint32_t(cx+x),py=uint32_t(cy+y);
            if (px>=fb->width || py>=fb->height) continue;
            if (surface) reinterpret_cast<uint32_t*>(surface+py*fb->pitch)[px]=color;
            else vram_putpx(px,py,color);
        }
    }
    vram_fence();
}

void boot_splash_tick() {
    if (!g_boot_splash_active || g_fatal_screen_visible) return;
    // Lock the handoff against preemption. Once the compositor starts, no old
    // splash frame may paint over its desktop or over a fatal error screen.
    uint64_t flags;
    __asm__ volatile("pushfq; pop %0; cli" : "=r"(flags) :: "memory");
    // Read time and advance only after excluding IRQ reentry. An IRQ can have
    // rendered a newer frame since the caller's first eligibility check.
    if (g_boot_splash_active && !g_fatal_screen_visible &&
        boot_splash_advance(rdtsc(),g_boot_splash_last,g_boot_splash_frame_ticks,g_boot_splash_phase)) {
        boot_splash_render(g_boot_splash_phase);
#if BOOT_DIAGNOSTICS
        boot_splash_record_gap(rdtsc());
        ++splash_trace.frames;
        char status[64] = "Timer interrupt count: ";
        to_str(g_tick_count, status + 23);
        boot_splash_diagnostic_line(20, status);
#endif
    }
    if (flags & (1u << 9)) __asm__ volatile("sti" ::: "memory");
}

static void boot_splash_set_frequency(uint64_t hz) {
    uint64_t flags;__asm__ volatile("pushfq; pop %0; cli":"=r"(flags)::"memory");
    g_boot_splash_frame_ticks=hz/30;if(!g_boot_splash_frame_ticks)g_boot_splash_frame_ticks=1;
    g_boot_splash_last=rdtsc();
#if BOOT_DIAGNOSTICS
    // Discard measurements made with the provisional pre-calibration clock.
    splash_trace = {};
    splash_trace.last_frame = g_boot_splash_last;
    splash_trace.last_irq = g_tick_count;
#endif
    if(flags&(1u<<9))__asm__ volatile("sti":::"memory");
}

static void boot_splash_begin() {
    if (!fb || !fb->address || fb->bpp != 32) return;
    boot_splash_set_frequency(_usb_tsc_hz());
    g_boot_splash_phase = 192;
    g_boot_splash_active = true;
    vram_fill(BOOT_SPLASH_BG);
    boot_splash_render(g_boot_splash_phase);
}

// The compositor has already prepared the entire desktop offscreen. Retire
// the splash and present that complete image in one contiguous streaming copy,
// without scheduler slices exposing a partly replaced splash for many frames.
// GOP provides a visible framebuffer, not an atomic hardware page flip.
static bool boot_splash_present_desktop(const uint8_t* desktop) {
    if (!desktop || !fb || !fb->address || g_fatal_screen_visible) return false;
    uint64_t flags;
    __asm__ volatile("pushfq; pop %0; cli" : "=r"(flags) :: "memory");
    if (g_fatal_screen_visible) {
        if (flags & (1u << 9)) __asm__ volatile("sti" ::: "memory");
        return false;
    }
#if BOOT_DIAGNOSTICS
    boot_splash_record_gap(rdtsc());
#endif
    g_boot_splash_active = false;
    memcpy_vram_sse_headless(fb->address, desktop, fb->pitch * fb->height);
    vram_fence();
    if (flags & (1u << 9)) __asm__ volatile("sti" ::: "memory");
    return true;
}

static void boot_loading_screen_until_ready() {
    while (!g_desktop_ready) {
        boot_splash_tick();
        __asm__ volatile("pause");
    }
}

#endif
