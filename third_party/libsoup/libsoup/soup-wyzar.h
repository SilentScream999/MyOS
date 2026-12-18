#pragma once
#include "soup-session.h"
typedef struct {
    GInputStream* (*step)(SoupMessage*,gboolean first,GError**);
    void (*cancel)(void);
} SoupWyzarDriver;
void soup_wyzar_set_driver(SoupSession*,SoupWyzarDriver);
gboolean soup_wyzar_response(SoupMessage*,const char*,const char*,unsigned);
