#pragma once
// The guest has one fixed locale. Avoid glibc's per-thread ctype tables.
#include <ctype.h>
#undef isdigit
#undef tolower
static inline int browser_ascii_lower(int c){return c>='A'&&c<='Z'?c+32:c;}
static inline int browser_ascii_digit(int c){return c>='0'&&c<='9';}
#define isdigit(c) browser_ascii_digit(c)
#define tolower(c) browser_ascii_lower(c)
