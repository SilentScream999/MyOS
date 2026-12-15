#ifndef WYZAR_TLS_STDIO_H
#define WYZAR_TLS_STDIO_H
#include <stddef.h>
#include <stdarg.h>
typedef struct wyzar_tls_file FILE;
int snprintf(char*,size_t,const char*,...);
int vsnprintf(char*,size_t,const char*,va_list);
#endif
