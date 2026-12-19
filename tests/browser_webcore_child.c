#include "user/native_platform.h"

extern void browser_runtime_init(void);
extern unsigned webcore_child(void);

void _start(void)
{
    browser_runtime_init();
    native_platform_call(60, webcore_child(), 0, 0);
    for (;;) {}
}
