#pragma once
#include <cairo.h>
#ifdef __cplusplus
extern "C" {
#endif
// The returned reference belongs to the caller. Only bundled fonts are used.
cairo_scaled_font_t* wyzar_scaled_font(double size, int bold, int oblique);
// Shape one UTF-8 run. A null context measures without painting.
double wyzar_text(cairo_t*, cairo_scaled_font_t*, const char*, int length,
                  double x, double baseline, double tracking);
#ifdef __cplusplus
}
#endif
