#ifndef WYZAR_NATIVE_DOCUMENT_H
#define WYZAR_NATIVE_DOCUMENT_H
static constexpr unsigned native_text_document_limit=65536;
// Archive Manager owns these short-lived RAMFS copies. Editors must export
// changes instead of saving into a directory which may be cleaned on close.
static bool native_archive_copy(const char* path){
    const char* prefix="/tmp/.wyzar-archive-";
    while(*prefix)if(*path++!=*prefix++)return false;
    return true;
}
#endif
