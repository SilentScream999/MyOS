#pragma once
#ifdef __cplusplus
extern "C" {
#endif
struct ReaderSink {
    void* page;
    void (*tag)(void*,const char*,const char*,const char*,int);
    void (*text)(void*,const char*,int);
    // Optional start-tag attributes. Strings live only for the callback.
    void (*attribute)(void*,const char*,const char*);
};
// Resolve a reader link into the caller's 2049-byte navigation buffer.
int reader_resolve(const char* base,const char* href,char* out);
int reader_parse(const char*,int,struct ReaderSink*);
#ifdef __cplusplus
}
#endif
