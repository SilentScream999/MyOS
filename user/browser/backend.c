// Static GIO TLS client. All trust decisions stay in the verified mbedTLS
// client. No certificate override, anonymous TLS or downgrade path.
#include <gio/gio.h>
#include <string.h>
#include "services.h"
#include "secure.h"

typedef GObject WyzarBackend;
typedef GObjectClass WyzarBackendClass;
typedef struct {
    GTlsConnection parent;
    GIOStream* base;
    GSocketConnectable* peer;
    GInputStream* input;
    GOutputStream* output;
    int code;
    gboolean started,closed;
} WyzarTls;
typedef GTlsConnectionClass WyzarTlsClass;
typedef struct { GInputStream parent; WyzarTls* tls; } SecureInput;
typedef struct { GOutputStream parent; WyzarTls* tls; } SecureOutput;
typedef GInputStreamClass SecureInputClass;
typedef GOutputStreamClass SecureOutputClass;
static void init_iface(GInitableIface*);
static void backend_iface(GTlsBackendInterface*);
G_DEFINE_TYPE_WITH_CODE(WyzarBackend,wyzar_backend,G_TYPE_OBJECT,
    G_IMPLEMENT_INTERFACE(G_TYPE_TLS_BACKEND,backend_iface))
G_DEFINE_TYPE_WITH_CODE(WyzarTls,wyzar_tls,G_TYPE_TLS_CONNECTION,
    G_IMPLEMENT_INTERFACE(G_TYPE_TLS_CLIENT_CONNECTION,NULL)
    G_IMPLEMENT_INTERFACE(G_TYPE_INITABLE,init_iface))
G_DEFINE_TYPE(SecureInput,secure_input,G_TYPE_INPUT_STREAM)
G_DEFINE_TYPE(SecureOutput,secure_output,G_TYPE_OUTPUT_STREAM)
static GType unsupported(void){return G_TYPE_INVALID;}
static gboolean supported(GTlsBackend* backend){return TRUE;}
static void backend_iface(GTlsBackendInterface* iface){
    iface->supports_tls=supported;
    iface->get_client_connection_type=wyzar_tls_get_type;
    iface->get_server_connection_type=unsupported;
    iface->get_certificate_type=unsupported;
    iface->get_file_database_type=unsupported;
}
static void wyzar_backend_init(WyzarBackend* b){}
static void wyzar_backend_class_init(WyzarBackendClass* c){}
static gboolean construct(GInitable* obj,GCancellable* cancel,GError** error){
    WyzarTls* self=(WyzarTls*)obj;
    if(!G_IS_SOCKET_CONNECTION(self->base)||!G_IS_NETWORK_ADDRESS(self->peer)){
        g_set_error_literal(error,G_IO_ERROR,G_IO_ERROR_NOT_SUPPORTED,"Expected a TCP stream and DNS identity");
        return FALSE;
    }
    return !g_cancellable_set_error_if_cancelled(cancel,error);
}
static void init_iface(GInitableIface* i){i->init=construct;}
static gboolean handshake(GTlsConnection* conn,GCancellable* cancel,GError** error){
    WyzarTls* self=(WyzarTls*)conn;
    if(g_cancellable_set_error_if_cancelled(cancel,error))return FALSE;
    if(self->closed){
        g_set_error_literal(error,G_IO_ERROR,G_IO_ERROR_CLOSED,"TLS stream closed");
        return FALSE;
    }
    if(!self->started){
        if(!G_IS_NETWORK_ADDRESS(self->peer)){
            g_set_error_literal(error,G_IO_ERROR,G_IO_ERROR_INVALID_ARGUMENT,"TLS server identity required");
            return FALSE;
        }
        const char* name=g_network_address_get_hostname(G_NETWORK_ADDRESS(self->peer));
        self->code=secure_begin(self,name,self->base);
        if(self->code<0)goto failed;
        self->started=TRUE;
    }
    self->code=secure_step(self);
    if(!self->code)return TRUE;
    if(self->code>0){
        g_set_error_literal(error,G_IO_ERROR,G_IO_ERROR_WOULD_BLOCK,"TLS handshake in progress");
        return FALSE;
    }
failed:
    g_set_error_literal(error,G_TLS_ERROR,G_TLS_ERROR_HANDSHAKE,"Verified handshake failed");
    return FALSE;
}
static gboolean step_task(gpointer data){
    GTask* task=data;
    GTlsConnection* conn=g_task_get_source_object(task);
    GError* error=NULL;
    if(handshake(conn,g_task_get_cancellable(task),&error))g_task_return_boolean(task,TRUE);
    else if(g_error_matches(error,G_IO_ERROR,G_IO_ERROR_WOULD_BLOCK)){
        g_clear_error(&error);
        return G_SOURCE_CONTINUE;
    }else g_task_return_error(task,error);
    return G_SOURCE_REMOVE;
}
static void begin_async(GTlsConnection* conn,int prio,GCancellable* cancel,GAsyncReadyCallback cb,gpointer user){
    GTask* task=g_task_new(conn,cancel,cb,user);
    g_task_set_priority(task,prio);
    GSource* source=g_timeout_source_new(2);
    g_source_set_callback(source,step_task,task,g_object_unref);
    g_source_attach(source,g_task_get_context(task));
    g_source_unref(source);
}
static gboolean end_async(GTlsConnection* conn,GAsyncResult* result,GError** error){
    return g_task_propagate_boolean(G_TASK(result),error);
}
static gssize transfer(WyzarTls* self,void* data,gsize n,gboolean writing,GCancellable* c,GError** e){
    if(g_cancellable_set_error_if_cancelled(c,e))return -1;
    if(!self||self->closed){
        g_set_error_literal(e,G_IO_ERROR,G_IO_ERROR_CLOSED,"TLS stream closed");
        return -1;
    }
    n=MIN(n,16384);
    self->code=writing?secure_write(self,data,n):secure_read(self,data,n);
    if(self->code>=0)return self->code;
    if(secure_retry(self->code))g_set_error_literal(e,G_IO_ERROR,G_IO_ERROR_WOULD_BLOCK,"TLS pending");
    else g_set_error_literal(e,G_TLS_ERROR,G_TLS_ERROR_MISC,"TLS stream error");
    return -1;
}
static gssize read_tls(GInputStream* in,void* data,gsize n,GCancellable* c,GError** e){
    return transfer(((SecureInput*)in)->tls,data,n,FALSE,c,e);
}
static gssize write_tls(GOutputStream* out,const void* data,gsize n,GCancellable* c,GError** e){
    return transfer(((SecureOutput*)out)->tls,(void*)data,n,TRUE,c,e);
}
static void secure_input_init(SecureInput* in){}
static void secure_output_init(SecureOutput* out){}
static void secure_input_class_init(SecureInputClass* c){c->read_fn=read_tls;}
static void secure_output_class_init(SecureOutputClass* c){c->write_fn=write_tls;}
static GInputStream* input(GIOStream* io){return ((WyzarTls*)io)->input;}
static GOutputStream* output(GIOStream* io){return ((WyzarTls*)io)->output;}
static gboolean close_tls(GIOStream* io,GCancellable* c,GError** e){
    WyzarTls* self=(WyzarTls*)io;
    if(self->closed)return TRUE;
    self->closed=TRUE;
    secure_close(self);
    return !self->base||g_io_stream_close(self->base,c,e);
}
static void finalize(GObject* obj){
    WyzarTls* self=(WyzarTls*)obj;
    close_tls(G_IO_STREAM(obj),NULL,NULL);
    ((SecureInput*)self->input)->tls=NULL;
    ((SecureOutput*)self->output)->tls=NULL;
    g_clear_object(&self->input);
    g_clear_object(&self->output);
    g_clear_object(&self->base);
    g_clear_object(&self->peer);
    G_OBJECT_CLASS(wyzar_tls_parent_class)->finalize(obj);
}
static void wyzar_tls_init(WyzarTls* self){
    self->input=g_object_new(secure_input_get_type(),NULL);
    self->output=g_object_new(secure_output_get_type(),NULL);
    ((SecureInput*)self->input)->tls=self;
    ((SecureOutput*)self->output)->tls=self;
}
enum { BASE=1,IDENTITY,FLAGS,SSL3,CAS };
static void set_prop(GObject* obj,guint id,const GValue* val,GParamSpec* spec){
    WyzarTls* self=(WyzarTls*)obj;
    if(self->started)return;
    if(id==BASE)g_set_object(&self->base,g_value_get_object(val));
    if(id==IDENTITY)g_set_object(&self->peer,g_value_get_object(val));
}
static void get_prop(GObject* obj,guint id,GValue* val,GParamSpec* spec){
    WyzarTls* self=(WyzarTls*)obj;
    if(id==BASE)g_value_set_object(val,self->base);
    if(id==IDENTITY)g_value_set_object(val,self->peer);
    if(g_str_equal(spec->name,"use-system-certdb")||g_str_equal(spec->name,"require-close-notify"))
        g_value_set_boolean(val,TRUE);
    if(id==FLAGS)g_value_set_flags(val,G_TLS_CERTIFICATE_VALIDATE_ALL);
}
static void wyzar_tls_class_init(WyzarTlsClass* cls){
    GObjectClass* object=G_OBJECT_CLASS(cls);
    object->finalize=finalize;
    object->set_property=set_prop;
    object->get_property=get_prop;
    const char* names[]={"base-io-stream","server-identity","validation-flags","use-ssl3","accepted-cas",
        "use-system-certdb","require-close-notify","rehandshake-mode","database","certificate",
        "interaction","advertised-protocols","peer-certificate","peer-certificate-errors",
        "negotiated-protocol","protocol-version","ciphersuite-name"};
    for(unsigned n=0;n<G_N_ELEMENTS(names);++n)g_object_class_override_property(object,n+1,names[n]);
    GIOStreamClass* io=G_IO_STREAM_CLASS(cls);
    io->get_input_stream=input;
    io->get_output_stream=output;
    io->close_fn=close_tls;
    cls->handshake=handshake;
    cls->handshake_async=begin_async;
    cls->handshake_finish=end_async;
}
int browser_secure_start(void** stream,const char* host,uint16_t port){
    GSocketConnectable* identity=g_network_address_new(host,port);
    GIOStream* tls=g_tls_client_connection_new(*stream,identity,NULL);
    g_object_unref(identity);
    if(!tls)return -1;
    g_object_unref(*stream);
    *stream=tls;
    return 0;
}
int browser_secure_handshake(void* stream){
    if(g_tls_connection_handshake(stream,NULL,NULL))return 0;
    return ((WyzarTls*)stream)->code;
}
int browser_secure_io(void* stream,void* bytes,unsigned n,int write){
    WyzarTls* self=stream;
    gssize result=write?g_output_stream_write(self->output,bytes,n,NULL,NULL):
                        g_input_stream_read(self->input,bytes,n,NULL,NULL);
    return result<0?self->code:result;
}
