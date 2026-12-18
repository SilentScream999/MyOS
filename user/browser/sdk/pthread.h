#pragma once
#include <stddef.h>
#include <time.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef unsigned long pthread_t;
typedef unsigned pthread_key_t;
typedef unsigned pthread_once_t;
typedef struct {size_t stack;} pthread_attr_t;
typedef struct {pthread_t owner;} pthread_mutex_t;
typedef struct {unsigned unused;} pthread_cond_t;
typedef struct {int unused;} pthread_mutexattr_t, pthread_condattr_t;
#define PTHREAD_MUTEX_INITIALIZER {0}
#define PTHREAD_COND_INITIALIZER {0}
#define PTHREAD_ONCE_INIT 0
int pthread_create(pthread_t*,const pthread_attr_t*,void*(*)(void*),void*);
int pthread_join(pthread_t,void**);
void pthread_exit(void*) __attribute__((noreturn));
pthread_t pthread_self(void);
int pthread_equal(pthread_t,pthread_t);
int sched_yield(void);
int pthread_mutex_init(pthread_mutex_t*,const pthread_mutexattr_t*);
int pthread_mutex_destroy(pthread_mutex_t*);
int pthread_mutex_lock(pthread_mutex_t*);
int pthread_mutex_trylock(pthread_mutex_t*);
int pthread_mutex_unlock(pthread_mutex_t*);
int pthread_cond_init(pthread_cond_t*,const pthread_condattr_t*);
int pthread_cond_destroy(pthread_cond_t*);
int pthread_cond_wait(pthread_cond_t*,pthread_mutex_t*);
int pthread_cond_clockwait(pthread_cond_t*,pthread_mutex_t*,clockid_t,const struct timespec*);
int pthread_cond_signal(pthread_cond_t*);
int pthread_cond_broadcast(pthread_cond_t*);
int pthread_once(pthread_once_t*,void(*)(void));
int pthread_key_create(pthread_key_t*,void(*)(void*));
int pthread_key_delete(pthread_key_t);
int pthread_setspecific(pthread_key_t,const void*);
void* pthread_getspecific(pthread_key_t);
#ifdef __cplusplus
}
#endif
