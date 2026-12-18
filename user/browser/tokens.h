#pragma once
#ifdef __cplusplus
extern "C" {
#endif
struct ReaderSink {
    void* page;
    void (*tag)(void*,const char*,const char*,const char*,int);
    void (*text)(void*,const char*,int);
};
int reader_parse(const char*,int,struct ReaderSink*);
#ifdef __cplusplus
}
#endif
