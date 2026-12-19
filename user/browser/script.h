#pragma once
#ifdef __cplusplus
extern "C" {
#endif
enum { DOM_FIND, DOM_READ, DOM_WRITE, DOM_STYLE, DOM_CREATE, DOM_APPEND, DOM_TAG, DOM_GET_STYLE };
int document_op(int op,int id,const char* text,const char** result);
int run_scripts(const char* const* scripts,unsigned count);
#ifdef __cplusplus
}
#endif
