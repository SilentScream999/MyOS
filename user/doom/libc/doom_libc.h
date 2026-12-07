#ifndef WYZAR_DOOM_LIBC_H
#define WYZAR_DOOM_LIBC_H
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef long ssize_t;
typedef long off_t;
typedef unsigned mode_t;
typedef struct DoomFile { int fd, used, error, eof; } FILE;
extern FILE *stdin, *stdout, *stderr;
extern int errno;
#define EOF (-1)
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define EISDIR 21
#define ENOENT 2
#define ENOMEM 12
#define EINVAL 22
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_CREAT 64
#define O_TRUNC 512
#define O_BINARY 0
#define R_OK 4
#define W_OK 2
#define F_OK 0
void *malloc(size_t), *calloc(size_t,size_t), *realloc(void*,size_t);
void free(void*);
void *memcpy(void*,const void*,size_t), *memmove(void*,const void*,size_t), *memset(void*,int,size_t);
int memcmp(const void*,const void*,size_t);
size_t strlen(const char*);
char *strcpy(char*,const char*), *strncpy(char*,const char*,size_t), *strcat(char*,const char*);
char *strchr(const char*,int), *strrchr(const char*,int), *strstr(const char*,const char*), *strdup(const char*);
int strcmp(const char*,const char*), strncmp(const char*,const char*,size_t);
int strcasecmp(const char*,const char*), strncasecmp(const char*,const char*,size_t);
int toupper(int), tolower(int), isspace(int), isdigit(int), isalpha(int), isprint(int), isalnum(int);
int atoi(const char*), abs(int);
long strtol(const char*,char**,int);
double atof(const char*), fabs(double), atan(double);
char *getenv(const char*);
int system(const char*);
void exit(int) __attribute__((noreturn));
void abort(void) __attribute__((noreturn));
FILE *fopen(const char*,const char*);
int fclose(FILE*), fflush(FILE*), fseek(FILE*,long,int), feof(FILE*), ferror(FILE*);
long ftell(FILE*);
size_t fread(void*,size_t,size_t,FILE*), fwrite(const void*,size_t,size_t,FILE*);
int fgetc(FILE*), fputc(int,FILE*), putchar(int), puts(const char*);
char *fgets(char*,int,FILE*);
int printf(const char*,...), fprintf(FILE*,const char*,...), vfprintf(FILE*,const char*,va_list);
int snprintf(char*,size_t,const char*,...), vsnprintf(char*,size_t,const char*,va_list), sprintf(char*,const char*,...);
int sscanf(const char*,const char*,...);
int remove(const char*), rename(const char*,const char*), mkdir(const char*,mode_t);
int access(const char*,int), fileno(FILE*), isatty(int);
void *doom_heap_base(void);
void doom_platform_exit(int) __attribute__((noreturn));
void doom_log(const char*);
void doom_io_service(void);
long doom_call(unsigned long,unsigned long,unsigned long,unsigned long,unsigned long,unsigned long);
#ifdef __cplusplus
}
#endif
#endif
