#pragma once
#include <stdint.h>

// Exact division for a fixed blur kernel. Prepare once per pass instead
// of executing four integer divisions for every output pixel.
class WyzarBlurAverage {
    uint32_t divisor;
    uint64_t reciprocal;
public:
    explicit WyzarBlurAverage(uint32_t value)
        : divisor(value),reciprocal(value?(uint64_t{1}<<32)/value:0) { if(!value)__builtin_trap(); }
    __attribute__((always_inline)) uint32_t operator()(uint32_t sum) const {
        uint32_t quotient=(uint64_t(sum)*reciprocal)>>32;
        return quotient+(sum-quotient*divisor>=divisor);
    }
};
