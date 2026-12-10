#ifndef WYZAR_CARET_BLINK_H
#define WYZAR_CARET_BLINK_H

#include <stdint.h>

constexpr unsigned caret_half_period_ms = 500;
constexpr int text_caret_width = 2;
constexpr uint32_t text_caret_color = 0xFFB9C5EE;

// Each field has its own epoch so edits and focus changes can restart its blink.
// The caller supplies an unsigned clock and its half-period in the same units.
template<class Tick, Tick HalfPeriod = caret_half_period_ms>
struct CaretBlink {
    void reset(Tick now) { epoch = now; }

    bool visible(Tick now, bool active = true) const {
        return active && (Tick(now - epoch) / HalfPeriod) % 2 == 0;
    }

private:
    Tick epoch = 0;
};

#endif
