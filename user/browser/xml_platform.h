#include <ctype.h>
#include <errno.h>
#undef toupper
#define toupper(c) browser_upper(c)
static inline int browser_upper(int c){return c>='a'&&c<='z'?c-32:c;}
#undef errno
extern int* __errno_location(void);
#define errno (*__errno_location())
