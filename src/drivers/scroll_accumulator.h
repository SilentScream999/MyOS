#pragma once
#include <stdint.h>

// Signed input cancels small reversals before crossing a scroll threshold.
struct ScrollAccumulator {
    int32_t remainder=0;
    int add(int32_t movement,int32_t threshold){
        remainder+=movement;
        int steps=remainder/threshold;
        remainder%=threshold;
        return steps;
    }
    void reset(){remainder=0;}
};
