#pragma once
typedef unsigned long jmp_buf[9];
#ifdef __cplusplus
extern "C" {
#endif
int setjmp(jmp_buf) __attribute__((returns_twice));
void longjmp(jmp_buf,int) __attribute__((noreturn));
#ifdef __cplusplus
}
#endif
