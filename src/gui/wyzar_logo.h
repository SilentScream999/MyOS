#ifndef WYZAR_LOGO_H
#define WYZAR_LOGO_H

#include <stddef.h>
#include <stdint.h>

constexpr uint32_t wyzar_logo_ink = 0xFFD2C2FF;
struct WyzarLogoPoint { int x, y; };

// Both 24-unit contours match assets/branding/wyzar.svg.
constexpr WyzarLogoPoint wyzar_logo_hat[] = {
    {1,20}, {2,18}, {7,16}, {10,7}, {15,2}, {21,3},
    {16,7}, {18,16}, {22,18}, {23,20}, {21,21}, {3,21},
};
constexpr WyzarLogoPoint wyzar_logo_star[] = {
    {13,8}, {14,11}, {16,12}, {14,13}, {13,16}, {12,13}, {10,12}, {12,11},
};

template<size_t N>
static bool wyzar_logo_contains(const WyzarLogoPoint (&outline)[N],int px,int py,int scale) {
    bool inside=false;
    // Cast a ray through a contour, using the same integer scale for both axes.
    for (size_t i=0,j=N-1;i<N;j=i++) {
        const auto a=outline[j], b=outline[i];
        int ax=a.x*scale, ay=a.y*scale;
        int bx=b.x*scale, by=b.y*scale;
        if ((ay>py)==(by>py)) continue;
        int cross=(bx-ax)*(py-ay)-(px-ax)*(by-ay);
        if (by>ay ? cross>0 : cross<0) inside=!inside;
    }
    return inside;
}

static uint8_t wyzar_logo_coverage(int x,int y,int size) {
    unsigned covered=0;
    for (int sy=0;sy<4;++sy) for (int sx=0;sx<4;++sx) {
        const int px=(8*x+2*sx+1)*24, py=(8*y+2*sy+1)*24;
        if (wyzar_logo_contains(wyzar_logo_hat,px,py,8*size) !=
            wyzar_logo_contains(wyzar_logo_star,px,py,8*size)) ++covered;
    }
    return (uint8_t)((covered*255+8)/16);
}

#endif
