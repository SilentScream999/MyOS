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
// Returns the token count. An out-of-range index produces an empty string.
int reader_class_item(const char* tokens,unsigned index,char* out,unsigned capacity);
int reader_has_class(const char* tokens,const char* value);
// Positive widths are CSS pixels. Negative widths encode hundredths of a percent.
int reader_box_width(int column,int margin,int width,int start,int end,
                     int minimum,int maximum,int borderPadding);
int reader_parse(const char*,int,struct ReaderSink*);
#ifdef __cplusplus
}
#endif
