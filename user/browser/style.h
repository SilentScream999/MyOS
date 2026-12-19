#pragma once
#include <stdint.h>
namespace style {
enum Property { Display, Size, Color, Inset, Margin, Width, MinWidth, MaxWidth, BoxSizing, Align, Leading, Space, PaddingStart, PaddingEnd, Count };
enum DisplayMode { Inline=1, Block, None };
struct Values { int value[Count]; unsigned present,important; };
struct Rule { char selector[64]; Values values; };
struct Sheet { Rule rules[192]; unsigned count; };
}
extern "C" void parse_stylesheet(style::Sheet*,const char*);
extern "C" void parse_declarations(style::Values*,const char*);
