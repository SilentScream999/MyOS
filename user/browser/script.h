#pragma once
#ifdef __cplusplus
extern "C" {
#endif
enum { DOM_FIND, DOM_READ, DOM_WRITE, DOM_STYLE, DOM_CREATE, DOM_APPEND, DOM_TAG, DOM_GET_STYLE, DOM_LISTEN,
       DOM_PARENT, DOM_FIRST, DOM_NEXT, DOM_REMOVE, DOM_ID, DOM_SET_ID, DOM_CLASS, DOM_SET_CLASS,
       DOM_HAS_CLASS, DOM_CLASS_ITEM, DOM_CLASS_COUNT };
int document_op(int op,int id,const char* text,const char** result);
extern const char page_bindings[];
void stop_scripts(void);
int dispatch_script(unsigned target,unsigned elapsed);
unsigned script_delay(void);
int run_scripts(const char* const* scripts,unsigned count);
#ifdef __cplusplus
}
#endif
