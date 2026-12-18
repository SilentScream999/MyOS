#include <ctype.h>
#include <errno.h>
#undef toupper
#define toupper(c) browser_upper(c)
static inline int browser_upper(int c){return c>='a'&&c<='z'?c-32:c;}
#undef errno
extern int browser_errno;
#define errno browser_errno
