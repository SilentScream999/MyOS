#include "native_audio.h"
#include "native_controls.h"

namespace {
constexpr uint32_t background = 0xff1a1925, panel = 0xff2b273b;
constexpr uint32_t ink = 0xffeeebf8, muted_ink = 0xffa49bb6;
NativeSurface surface;
uint64_t window;
int64_t mixer = -1;
bool dirty = true;
const char* error = "";

void refresh() {
    int64_t next = NativeAudio::control(NativeAudio::Mixer);
    if (next != mixer) dirty = true;
    mixer = next;
}

enum Control { Lower, Raise, Toggle };
constexpr Control controls[] = {Lower, Raise, Toggle};
NativeToolbarButton button(Control control) {
    int right = surface.w - 32;
    switch (control) {
    case Lower: return {right-76, 82, 34, 30, NativeIcon::Minus, nullptr, "Lower volume"};
    case Raise: return {right-34, 82, 34, 30, NativeIcon::Plus, nullptr, "Raise volume"};
    default: return {right-100, 130, 100, 30, NativeIcon::Music,
                     mixer >= 0 && (mixer & 256) ? "Unmute" : "Mute", nullptr};
    }
}

bool enabled(Control control) {
    if (mixer < 0) return false;
    int volume = mixer & 255;
    return (control != Lower || volume > 0) && (control != Raise || volume < 100);
}

void activate(Control control) {
    refresh();
    if (!enabled(control)) return;
    int level = (mixer & 255) + (control == Raise ? 5 : -5);
    int64_t result = control == Toggle ? NativeAudio::control(NativeAudio::Mute, 2)
        : NativeAudio::control(NativeAudio::Volume, level < 0 ? 0 : level > 100 ? 100 : level);
    error = result < 0 ? "Could not apply the audio change." : "";
    refresh();
    dirty = true;
}

void draw() {
    surface.rect(0, 0, surface.w, surface.h, background);
    surface.text(20, 16, "Sound", ink, 0, 20);
    surface.text(20, 47, "System output", muted_ink, 0, 12);
    surface.rounded(16, 70, surface.w-32, 103, 7, panel);
    surface.text(32, 88, "Volume", ink);
    char value[24] = "-";
    if (mixer >= 0) {
        native_number(mixer & 255, value);
        unsigned length = native_length(value);
        value[length] = '%';
        value[length+1] = 0;
    }
    surface.text(surface.w-162, 89, value, muted_ink);
    surface.rect(32, 120, surface.w-64, 1, 0xff41394f);
    surface.text(32, 137, mixer < 0 ? "Output" : (mixer & 256) ? "Output muted" : "Output on", ink);
    for (Control control : controls)
        button(control).draw(surface, enabled(control), false, control == Toggle && mixer >= 0 && (mixer & 256));
    surface.text(20, surface.h-26, mixer < 0 ? "System mixer unavailable." : error, muted_ink, surface.w-20, 12);
    dirty = (int64_t)native_call(222, window) < 0;
}

bool event(const NativeEvent& e) {
    if (e.type == 7) return false;
    if (e.type == 8 && native_accept_resize(window, surface)) dirty = true;
    if (e.type == 1 && e.key == 1) {
        for (Control control : controls)
            if (button(control).hit(e.x, e.y)) activate(control);
    }
    return true;
}
}

#ifndef NATIVE_HOST_TEST
extern "C" void _start() {
    window = native_call(200, (uint64_t)"Settings", 160, 120, 440, 240);
    if (window) surface = {(uint32_t*)native_call(203, window), 440, 240};
    if (!surface.pixels) { native_call(60, 1); for (;;) {} }
    native_enable_resize(window, 300, 216, surface);
    unsigned tick = 0;
    for (;;) {
        NativeEvent e{};
        for (int n = 0; n < 64 && native_call(205, window, (uint64_t)&e); ++n)
            if (!event(e)) { native_call(60, 0); for (;;) {} }
        if (tick == 0) refresh();
        tick = (tick+1) % 10;
        if (dirty) draw();
        native_call(35, 50);
    }
}
#endif
