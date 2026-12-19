/* -*- Mode: C; tab-width: 8; indent-tabs-mode: nil; c-basic-offset: 8 -*- */
/*
 * soup-message.c: HTTP request/response
 *
 * Copyright (C) 2000-2003, Ximian, Inc.
 */

// WyzarOS HTTPS profile. The browser owns the bounded POST body.
#include "soup-headers.h"
#include <string.h>
struct _SoupMessage { GObject parent_instance; };
typedef struct {
    SoupMessageHeaders *request_headers, *response_headers;
    const char* method;
    SoupStatus status_code;
    GUri* uri;
} SoupMessagePrivate;
G_DEFINE_FINAL_TYPE_WITH_PRIVATE (SoupMessage, soup_message, G_TYPE_OBJECT)
static void soup_message_init(SoupMessage* msg){
    SoupMessagePrivate* p=soup_message_get_instance_private(msg);
    p->method="GET";
    p->request_headers=soup_message_headers_new(SOUP_MESSAGE_HEADERS_REQUEST);
    p->response_headers=soup_message_headers_new(SOUP_MESSAGE_HEADERS_RESPONSE);
}
static void soup_message_finalize(GObject* object){
    SoupMessagePrivate* p=soup_message_get_instance_private(SOUP_MESSAGE(object));
    soup_message_headers_unref(p->request_headers);
    soup_message_headers_unref(p->response_headers);
    g_clear_pointer(&p->uri,g_uri_unref);
    G_OBJECT_CLASS(soup_message_parent_class)->finalize(object);
}
static void soup_message_class_init(SoupMessageClass* cls){
    G_OBJECT_CLASS(cls)->finalize=soup_message_finalize;
}
static gboolean soup_uri_is_valid(GUri* uri){
    return g_uri_get_host(uri)&&!g_uri_get_userinfo(uri)&&
           !g_ascii_strcasecmp(g_uri_get_scheme(uri),"https");
}
#define SOUP_HTTP_URI_FLAGS G_URI_FLAGS_ENCODED
SoupMessage* soup_message_new_from_uri(const char* method,GUri* uri){
    if(!method||(strcmp(method,"GET")&&strcmp(method,"POST"))||!uri||!soup_uri_is_valid(uri))return NULL;
    SoupMessage* msg=g_object_new(SOUP_TYPE_MESSAGE,NULL);
    SoupMessagePrivate* p=soup_message_get_instance_private(msg);
    p->method=!strcmp(method,"POST")?"POST":"GET";
    p->uri=g_uri_ref(uri);
    return msg;
}
gboolean soup_wyzar_response(SoupMessage* msg,const char* url,const char* headers,unsigned size){
    SoupMessagePrivate* p=soup_message_get_instance_private(msg);
    GUri* uri=g_uri_parse(url,SOUP_HTTP_URI_FLAGS,NULL);
    if(!uri)return FALSE;
    g_uri_unref(p->uri);
    p->uri=uri;
    soup_message_headers_clear(p->response_headers);
    guint status=0;
    if(!soup_headers_parse_response(headers,size,p->response_headers,NULL,&status,NULL))return FALSE;
    p->status_code=status;
    return TRUE;
}
SoupMessage *
soup_message_new (const char *method, const char *uri_string)
{
	SoupMessage *msg;
	GUri *uri;

	g_return_val_if_fail (method != NULL, NULL);
	g_return_val_if_fail (uri_string != NULL, NULL);

	uri = g_uri_parse (uri_string, SOUP_HTTP_URI_FLAGS, NULL);
	if (!uri)
		return NULL;

	if (!soup_uri_is_valid (uri)) {
		g_uri_unref (uri);
		return NULL;
	}

	msg = soup_message_new_from_uri (method, uri);
	g_uri_unref (uri);
	return msg;
}

const char *
soup_message_get_method (SoupMessage *msg)
{
        SoupMessagePrivate *priv = soup_message_get_instance_private (msg);

	g_return_val_if_fail (SOUP_IS_MESSAGE (msg), NULL);

        return priv->method;
}

GUri *
soup_message_get_uri (SoupMessage *msg)
{
	SoupMessagePrivate *priv;

	g_return_val_if_fail (SOUP_IS_MESSAGE (msg), NULL);

	priv = soup_message_get_instance_private (msg);

	return priv->uri;
}

SoupStatus
soup_message_get_status (SoupMessage *msg)
{
        SoupMessagePrivate *priv = soup_message_get_instance_private (msg);

	g_return_val_if_fail (SOUP_IS_MESSAGE (msg), SOUP_STATUS_NONE);

        return priv->status_code;
}

SoupMessageHeaders *
soup_message_get_request_headers (SoupMessage  *msg)
{
        SoupMessagePrivate *priv = soup_message_get_instance_private (msg);

	g_return_val_if_fail (SOUP_IS_MESSAGE (msg), NULL);

        return priv->request_headers; 
}

SoupMessageHeaders *
soup_message_get_response_headers (SoupMessage  *msg)
{
        SoupMessagePrivate *priv = soup_message_get_instance_private (msg);

	g_return_val_if_fail (SOUP_IS_MESSAGE (msg), NULL);

        return priv->response_headers; 
}

