/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 8 -*- */
/*
 * soup-session.c
 *
 * Copyright (C) 2000-2003, Ximian, Inc.
 */

// WyzarOS port. The session serializes native requests on its owning context.
// The GET driver advances once per dispatch and returns a bounded GInputStream.
#include "soup-message-queue-item.h"
#include "soup-wyzar.h"
typedef struct {
    GQueue queue;
    SoupWyzarDriver driver;
    char* user_agent;
    gboolean dispatching;
} SoupSessionPrivate;
#define PACKAGE_VERSION "3.6.6"
#define SOUP_SESSION_USER_AGENT_BASE "libsoup/" PACKAGE_VERSION

G_DEFINE_TYPE_WITH_PRIVATE (SoupSession, soup_session, G_TYPE_OBJECT)

enum {
	REQUEST_QUEUED,
	REQUEST_UNQUEUED,
	LAST_SIGNAL
};

static guint signals[LAST_SIGNAL] = { 0 };
G_DEFINE_QUARK (soup-session-error-quark, soup_session_error)

static void soup_session_init(SoupSession* s){
    SoupSessionPrivate* p=soup_session_get_instance_private(s);
    g_queue_init(&p->queue);
}
static void finalize(GObject* object){
    SoupSessionPrivate* p=soup_session_get_instance_private(SOUP_SESSION(object));
    g_free(p->user_agent);
    G_OBJECT_CLASS(soup_session_parent_class)->finalize(object);
}
static void soup_session_class_init(SoupSessionClass* cls){
    GObjectClass* object_class=G_OBJECT_CLASS(cls);
    object_class->finalize=finalize;
	signals[REQUEST_QUEUED] =
		g_signal_new ("request-queued",
			      G_OBJECT_CLASS_TYPE (object_class),
                              G_SIGNAL_RUN_LAST,
                              G_STRUCT_OFFSET (SoupSessionClass, request_queued),
			      NULL, NULL,
			      NULL,
			      G_TYPE_NONE, 1,
			      SOUP_TYPE_MESSAGE);
	signals[REQUEST_UNQUEUED] =
		g_signal_new ("request-unqueued",
			      G_OBJECT_CLASS_TYPE (object_class),
                              G_SIGNAL_RUN_LAST,
                              G_STRUCT_OFFSET (SoupSessionClass, request_unqueued),
			      NULL, NULL,
			      NULL,
			      G_TYPE_NONE, 1,
			      SOUP_TYPE_MESSAGE);
}
void soup_wyzar_set_driver(SoupSession* s,SoupWyzarDriver driver){
    SoupSessionPrivate* p=soup_session_get_instance_private(s);
    p->driver=driver;
}
void soup_session_abort(SoupSession* s){
    SoupSessionPrivate* p=soup_session_get_instance_private(s);
    for(GList* l=p->queue.head;l;l=l->next)soup_message_queue_item_cancel(l->data);
}
static gboolean pump(gpointer data){
    SoupSession* session=data;
    SoupSessionPrivate* p=soup_session_get_instance_private(session);
    SoupMessageQueueItem* item=g_queue_peek_head(&p->queue);
    GInputStream* stream=NULL;
    if(g_cancellable_is_cancelled(item->cancellable)){
        if(item->io_started&&p->driver.cancel)p->driver.cancel();
        g_cancellable_set_error_if_cancelled(item->cancellable,&item->error);
    }else if(!p->driver.step){
        g_set_error_literal(&item->error,G_IO_ERROR,G_IO_ERROR_NOT_SUPPORTED,"Missing HTTPS adapter");
    }else{
        item->state=SOUP_MESSAGE_RUNNING;
        stream=p->driver.step(item->msg,!item->io_started,&item->error);
        item->io_started=TRUE;
        if(!stream&&!item->error)return G_SOURCE_CONTINUE;
    }
    g_queue_pop_head(&p->queue);
    item->state=SOUP_MESSAGE_FINISHED;
    GTask* task=g_steal_pointer(&item->task);
    g_signal_emit(session,signals[REQUEST_UNQUEUED],0,item->msg);
    if(item->error)g_task_return_error(task,g_steal_pointer(&item->error));
    else g_task_return_pointer(task,stream,g_object_unref);
    g_object_unref(task);
    if(p->queue.length)return G_SOURCE_CONTINUE;
    p->dispatching=FALSE;
    return G_SOURCE_REMOVE;
}
void soup_session_send_async(SoupSession* session,SoupMessage* msg,int priority,
                             GCancellable* cancellable,GAsyncReadyCallback callback,gpointer user){
    SoupSessionPrivate* p=soup_session_get_instance_private(session);
    SoupMessageQueueItem* item=soup_message_queue_item_new(session,msg,TRUE,cancellable);
    GTask* task=g_task_new(session,cancellable,callback,user);
    g_task_set_source_tag(task,soup_session_send_async);
    g_task_set_priority(task,priority);
    g_task_set_task_data(task,item,(GDestroyNotify)soup_message_queue_item_unref);
    for(GList* l=p->queue.head;l;l=l->next){
        if(((SoupMessageQueueItem*)l->data)->msg==msg){
            g_task_return_new_error(task,SOUP_SESSION_ERROR,SOUP_SESSION_ERROR_MESSAGE_ALREADY_IN_QUEUE,"Already queued");
            g_object_unref(task);
            return;
        }
    }
    if(p->queue.length>=8){
        g_task_return_new_error(task,G_IO_ERROR,G_IO_ERROR_BUSY,"Request queue full");
        g_object_unref(task);
        return;
    }
    if(p->user_agent)soup_message_headers_replace(soup_message_get_request_headers(msg),"User-Agent",p->user_agent);
    item->task=task;
    g_queue_push_tail(&p->queue,item);
    g_signal_emit(session,signals[REQUEST_QUEUED],0,msg);
    if(!p->dispatching){
        p->dispatching=TRUE;
        GSource* source=g_timeout_source_new(1);
        g_source_set_callback(source,pump,g_object_ref(session),g_object_unref);
        g_source_attach(source,item->context);
        g_source_unref(source);
    }
}
GInputStream* soup_session_send_finish(SoupSession* session,GAsyncResult* result,GError** error){
    if(!g_task_is_valid(result,session))return NULL;
    return g_task_propagate_pointer(G_TASK(result),error);
}
SoupSession *
soup_session_new (void)
{
	return g_object_new (SOUP_TYPE_SESSION, NULL);
}

void
soup_session_set_user_agent (SoupSession *session,
			     const char  *user_agent)
{
	SoupSessionPrivate *priv;

	g_return_if_fail (SOUP_IS_SESSION (session));

	priv = soup_session_get_instance_private (session);
	if (priv->user_agent == NULL && user_agent == NULL)
		return;

	if (user_agent == NULL) {
		g_free (priv->user_agent);
		priv->user_agent = NULL;
	} else if (!*user_agent) {
		if (g_strcmp0 (priv->user_agent, SOUP_SESSION_USER_AGENT_BASE) == 0)
			return;
		g_free (priv->user_agent);
		priv->user_agent = g_strdup (SOUP_SESSION_USER_AGENT_BASE);
	} else if (g_str_has_suffix (user_agent, " ")) {
		char *user_agent_to_set;

		user_agent_to_set = g_strdup_printf ("%s%s", user_agent, SOUP_SESSION_USER_AGENT_BASE);
		if (g_strcmp0 (priv->user_agent, user_agent_to_set) == 0) {
			g_free (user_agent_to_set);
			return;
		}
		g_free (priv->user_agent);
		priv->user_agent = user_agent_to_set;
	} else {
		if (g_strcmp0 (priv->user_agent, user_agent) == 0)
			return;
		g_free (priv->user_agent);
		priv->user_agent = g_strdup (user_agent);
	}

}

const char *
soup_session_get_user_agent (SoupSession *session)
{
	SoupSessionPrivate *priv;

	g_return_val_if_fail (SOUP_IS_SESSION (session), NULL);

	priv = soup_session_get_instance_private (session);
	return priv->user_agent;
}

SoupMessage *
soup_session_get_async_result_message (SoupSession  *session,
                                       GAsyncResult *result)
{
        SoupMessageQueueItem *item;

        g_return_val_if_fail (SOUP_IS_SESSION (session), NULL);
        g_return_val_if_fail (g_task_is_valid (result, session), NULL);

        item = g_task_get_task_data (G_TASK (result));
        return item ? item->msg : NULL;
}

static void
send_and_read_splice_ready_cb (SoupSession  *session,
			       GAsyncResult *result,
			       GTask        *task)
{
	GOutputStream *ostream;
	GError *error = NULL;

        ostream = g_object_ref (g_task_get_task_data (task));

        // In order for soup_session_get_async_result_message() to work it must
        // have the task data for the task it wrapped
        SoupMessageQueueItem *item = g_task_get_task_data (G_TASK (result));
        g_task_set_task_data (task, soup_message_queue_item_ref (item), (GDestroyNotify)soup_message_queue_item_unref);

        if (soup_session_send_and_splice_finish (session, result, &error) != -1) {
                g_task_return_pointer (task,
                                       g_memory_output_stream_steal_as_bytes (G_MEMORY_OUTPUT_STREAM (ostream)),
                                       (GDestroyNotify)g_bytes_unref);
        } else {
                g_task_return_error (task, error);
        }
        g_object_unref (ostream);
        g_object_unref (task);
}
void
soup_session_send_and_read_async (SoupSession        *session,
				  SoupMessage        *msg,
				  int                 io_priority,
				  GCancellable       *cancellable,
				  GAsyncReadyCallback callback,
				  gpointer            user_data)
{
	GTask *task;
        GOutputStream *ostream;

	g_return_if_fail (SOUP_IS_SESSION (session));
	g_return_if_fail (SOUP_IS_MESSAGE (msg));

        ostream = g_memory_output_stream_new_resizable ();
	task = g_task_new (session, cancellable, callback, user_data);
        g_task_set_source_tag (task, soup_session_send_and_read_async);
	g_task_set_priority (task, io_priority);
        g_task_set_task_data (task, ostream, g_object_unref);

        soup_session_send_and_splice_async (session, msg, ostream,
                                            G_OUTPUT_STREAM_SPLICE_CLOSE_SOURCE |
                                            G_OUTPUT_STREAM_SPLICE_CLOSE_TARGET,
                                            g_task_get_priority (task),
                                            g_task_get_cancellable (task),
                                            (GAsyncReadyCallback)send_and_read_splice_ready_cb,
                                            task);
}
GBytes *
soup_session_send_and_read_finish (SoupSession  *session,
				   GAsyncResult *result,
				   GError      **error)
{
	g_return_val_if_fail (SOUP_IS_SESSION (session), NULL);
	g_return_val_if_fail (g_task_is_valid (result, session), NULL);

	return g_task_propagate_pointer (G_TASK (result), error);
}
typedef struct {
        GOutputStream *out_stream;
        GOutputStreamSpliceFlags flags;
        GTask *task;
} SendAndSpliceAsyncData;

static void
send_and_splice_async_data_free (SendAndSpliceAsyncData *data)
{
        g_clear_object (&data->out_stream);
        g_clear_object (&data->task);

        g_free (data);
}

static void
send_and_splice_ready_cb (GOutputStream *ostream,
                          GAsyncResult  *result,
                          GTask         *task)
{
        GError *error = NULL;
        gssize retval;

        retval = g_output_stream_splice_finish (ostream, result, &error);
        if (retval != -1)
                g_task_return_int (task, retval);
        else
                g_task_return_error (task, error);
        g_object_unref (task);
}

static void
send_and_splice_stream_ready_cb (SoupSession            *session,
                                 GAsyncResult           *result,
                                 SendAndSpliceAsyncData *data)
{
        GInputStream *stream;
        GTask *task;
        GError *error = NULL;

        // In order for soup_session_get_async_result_message() to work it must
        // have the task data for the task it wrapped
        SoupMessageQueueItem *item = g_task_get_task_data (G_TASK (result));
        g_task_set_task_data (data->task, soup_message_queue_item_ref (item), (GDestroyNotify)soup_message_queue_item_unref);

        stream = soup_session_send_finish (session, result, &error);
        if (!stream) {
                g_task_return_error (data->task, error);
                send_and_splice_async_data_free (data);
                return;
        }

        task = g_steal_pointer (&data->task);
        g_output_stream_splice_async (data->out_stream, stream, data->flags,
                                      g_task_get_priority (task),
                                      g_task_get_cancellable (task),
                                      (GAsyncReadyCallback)send_and_splice_ready_cb,
                                      task);
        g_object_unref (stream);
        send_and_splice_async_data_free (data);
}

/**
 * soup_session_send_and_splice_async:
 * @session: a #SoupSession
 * @msg: (transfer none): a #SoupMessage
 * @out_stream: (transfer none): a #GOutputStream
 * @flags: a set of #GOutputStreamSpliceFlags
 * @io_priority: the I/O priority of the request
 * @cancellable: (nullable): a #GCancellable
 * @callback: (scope async): the callback to invoke
 * @user_data: data for @callback
 *
 * Asynchronously sends @msg and splices the response body stream into @out_stream.
 * When @callback is called, then either @msg has been sent and its response body
 * spliced, or else an error has occurred.
 *
 * See [method@Session.send] for more details on the general semantics.
 *
 * Since: 3.4
 */
void
soup_session_send_and_splice_async (SoupSession             *session,
                                    SoupMessage             *msg,
                                    GOutputStream           *out_stream,
                                    GOutputStreamSpliceFlags flags,
                                    int                      io_priority,
                                    GCancellable            *cancellable,
                                    GAsyncReadyCallback      callback,
                                    gpointer                 user_data)
{
        SendAndSpliceAsyncData *data;

        g_return_if_fail (SOUP_IS_SESSION (session));
        g_return_if_fail (SOUP_IS_MESSAGE (msg));
        g_return_if_fail (G_IS_OUTPUT_STREAM (out_stream));

        data = g_new (SendAndSpliceAsyncData, 1);
        data->out_stream = g_object_ref (out_stream);
        data->flags = flags;
        data->task = g_task_new (session, cancellable, callback, user_data);
        g_task_set_source_tag (data->task, soup_session_send_and_splice_async);
        g_task_set_priority (data->task, io_priority);

        soup_session_send_async (session, msg,
                                 g_task_get_priority (data->task),
                                 g_task_get_cancellable (data->task),
                                 (GAsyncReadyCallback)send_and_splice_stream_ready_cb,
                                 data);
}

/**
 * soup_session_send_and_splice_finish:
 * @session: a #SoupSession
 * @result: the #GAsyncResult passed to your callback
 * @error: return location for a #GError, or %NULL
 *
 * Gets the response to a [method@Session.send_and_splice_async].
 *
 * Returns: a #gssize containing the size of the data spliced, or -1 if an error occurred.
 *
 * Since: 3.4
 */
gssize
soup_session_send_and_splice_finish (SoupSession  *session,
                                     GAsyncResult *result,
                                     GError      **error)
{
        g_return_val_if_fail (SOUP_IS_SESSION (session), -1);
        g_return_val_if_fail (g_task_is_valid (result, session), -1);

        return g_task_propagate_int (G_TASK (result), error);
}
