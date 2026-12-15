#ifndef WYZAR_TLS_ASSERT_H
#define WYZAR_TLS_ASSERT_H
void abort(void) __attribute__((noreturn));
#define assert(value) ((value)?(void)0:abort())
#endif
