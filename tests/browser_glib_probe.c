#include <glib.h>
#include <string.h>
#include "user/browser/engine.h"
extern volatile unsigned browser_probe_result;
#define STAGE() (browser_probe_result=0x80000000u|__LINE__)
#define CHECK(x) do {STAGE();if(!(x))return __LINE__;} while(0)
static int fired;
static void step(void){++fired;}
static gboolean timer(gpointer p){++*(int*)p;return G_SOURCE_REMOVE;}
static gpointer enqueue(gpointer data){
    STAGE();
    GSource* idle=g_idle_source_new();
    g_source_set_callback(idle,timer,&fired,NULL);
    g_source_attach(idle,data);
    g_source_unref(idle);
    STAGE();
    return data;
}
static gpointer worker(gpointer data){
    g_async_queue_push(data,GINT_TO_POINTER(7));
    return data;
}
int glib_probe(void){
    CHECK(g_utf8_validate("Caf\xc3\xa9",-1,NULL));
    CHECK(!g_utf8_validate("\xc0\x80",2,NULL));
    char* nfc=g_utf8_normalize("Cafe\xcc\x81",-1,G_NORMALIZE_NFC);
    CHECK(nfc&&!strcmp(nfc,"Caf\xc3\xa9"));
    GHashTable* map=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
    g_hash_table_insert(map,nfc,GINT_TO_POINTER(42));
    CHECK(GPOINTER_TO_INT(g_hash_table_lookup(map,"Caf\xc3\xa9"))==42);
    g_hash_table_unref(map);
    STAGE();
    GString* title=g_string_new("Tab");
    g_string_append_printf(title," %d",3);
    GBytes* bytes=g_string_free_to_bytes(title);
    CHECK(g_bytes_get_size(bytes)==5&&!memcmp(g_bytes_get_data(bytes,NULL),"Tab 3",5));
    g_bytes_unref(bytes);
    GError* error=NULL;
    CHECK(!g_locale_to_utf8("\xff",1,NULL,NULL,&error));
    CHECK(g_error_matches(error,G_CONVERT_ERROR,G_CONVERT_ERROR_ILLEGAL_SEQUENCE));
    g_clear_error(&error);
    GRecMutex rec;
    g_rec_mutex_init(&rec);
    g_rec_mutex_lock(&rec);
    CHECK(g_rec_mutex_trylock(&rec));
    g_rec_mutex_unlock(&rec);
    g_rec_mutex_unlock(&rec);
    g_rec_mutex_clear(&rec);
    GRWLock rw;
    g_rw_lock_init(&rw);
    g_rw_lock_reader_lock(&rw);
    CHECK(!g_rw_lock_writer_trylock(&rw));
    g_rw_lock_reader_unlock(&rw);
    CHECK(g_rw_lock_writer_trylock(&rw));
    g_rw_lock_writer_unlock(&rw);
    g_rw_lock_clear(&rw);
    GAsyncQueue* queue=g_async_queue_new();
    GThread* thread=g_thread_new("test",worker,queue);
    CHECK(GPOINTER_TO_INT(g_async_queue_timeout_pop(queue,500000))==7);
    CHECK(g_thread_join(thread)==queue);
    g_async_queue_unref(queue);
    GMainContext* ctx=g_main_context_new();
    GSource* source=g_timeout_source_new(4);
    g_source_set_callback(source,timer,&fired,NULL);
    g_source_attach(source,ctx);
    g_source_unref(source);
    for(int i=0;i<4&&!fired;++i)g_main_context_iteration(ctx,TRUE);
    CHECK(fired==1);
    thread=g_thread_new("enqueue",enqueue,ctx);
    STAGE();
    for(int i=0;i<4&&fired==1;++i)g_main_context_iteration(ctx,TRUE);
    CHECK(g_thread_join(thread)==ctx&&fired==2);
    g_main_context_unref(ctx);
    browser_dispatch(step);browser_dispatch(step);
    CHECK(fired==4);
    CHECK(browser_text_init());
    int a[4];
    CHECK(browser_shape(16,"e\xcc\x81!",4,a)>0);
    CHECK(a[0]>0&&a[1]<0&&a[2]<0&&a[3]>0);
    CHECK(browser_shape(16,"iii",3,NULL)<browser_shape(16,"WWW",3,NULL));
    static uint32_t image[32*24+2];
    browser_paint(image+1,32,24,-4,0,20,"Caf\xc3\xa9",5,0xffffffff);
    int ink=0;
    for(int i=1;i<=32*24;++i)if(image[i]&&image[i]!=0xffffffff)++ink;
    CHECK(ink>12&&!image[0]&&!image[32*24+1]);
    browser_text_shutdown();
    return 0;
}
