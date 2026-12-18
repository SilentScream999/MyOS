#pragma once
#include <glib.h>
#include "ipc.h"

G_BEGIN_DECLS
// A positive result delivers one borrowed immutable message. Keep a ref
// for deferred processing. EOF (0) and errors (<0) remove the source.
typedef gboolean (*BrowserMessage)(uint32_t peer,int result,GBytes* message,gpointer data);
GSource* browser_channel_source(uint32_t peer,BrowserMessage fn,gpointer data,GDestroyNotify destroy);
G_END_DECLS
