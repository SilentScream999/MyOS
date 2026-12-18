/* GL dispatch code.
 * This is code-generated from the GL API XML files from Khronos.
 * 
 * Copyright (c) 2013-2018 The Khronos Group Inc.
 * 
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 * 
 *     http://www.apache.org/licenses/LICENSE-2.0
 * 
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 * 
 */



#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define PACKED __attribute__((packed))
#define ENDPACKED
#define USING_DISPATCH_TABLE 0
void *epoxy_get_core_proc_address(const char*, int);
#include "epoxy/gl.h"
#include "dispatch_common.h"

#ifdef __GNUC__
#define EPOXY_NOINLINE __attribute__((noinline))
#elif defined (_MSC_VER)
#define EPOXY_NOINLINE __declspec(noinline)
#endif
struct dispatch_table {
    PFNGLCLEARPROC epoxy_glClear;
    PFNGLCLEARCOLORPROC epoxy_glClearColor;
    PFNGLDISABLEPROC epoxy_glDisable;
    PFNGLENABLEPROC epoxy_glEnable;
    PFNGLGETERRORPROC epoxy_glGetError;
    PFNGLSCISSORPROC epoxy_glScissor;
    PFNGLVIEWPORTPROC epoxy_glViewport;
};

#if USING_DISPATCH_TABLE
static inline struct dispatch_table *
get_dispatch_table(void);

#endif

enum gl_provider {
    gl_provider_terminator = 0,
    PROVIDER_Desktop_OpenGL_1_0,
} PACKED;
ENDPACKED

static const char *enum_string =
    "Desktop OpenGL 1.0\0"
     ;

static const uint16_t enum_string_offsets[] = {
    -1, /* gl_provider_terminator, unused */
    0, /* Desktop OpenGL 1.0 */
};

static const char entrypoint_strings[] = {
   'g',
   'l',
   'C',
   'l',
   'e',
   'a',
   'r',
   0, // glClear
   'g',
   'l',
   'C',
   'l',
   'e',
   'a',
   'r',
   'C',
   'o',
   'l',
   'o',
   'r',
   0, // glClearColor
   'g',
   'l',
   'D',
   'i',
   's',
   'a',
   'b',
   'l',
   'e',
   0, // glDisable
   'g',
   'l',
   'E',
   'n',
   'a',
   'b',
   'l',
   'e',
   0, // glEnable
   'g',
   'l',
   'G',
   'e',
   't',
   'E',
   'r',
   'r',
   'o',
   'r',
   0, // glGetError
   'g',
   'l',
   'S',
   'c',
   'i',
   's',
   's',
   'o',
   'r',
   0, // glScissor
   'g',
   'l',
   'V',
   'i',
   'e',
   'w',
   'p',
   'o',
   'r',
   't',
   0, // glViewport
    0 };

static void *gl_provider_resolver(const char *name,
                                   const enum gl_provider *providers,
                                   const uint32_t *entrypoints)
{
    int i;
    for (i = 0; providers[i] != gl_provider_terminator; i++) {
        const char *provider_name = enum_string + enum_string_offsets[providers[i]];
        switch (providers[i]) {

        case PROVIDER_Desktop_OpenGL_1_0:
            if (epoxy_is_desktop_gl())
                return epoxy_get_core_proc_address(entrypoint_strings + entrypoints[i], 10);
            break;
        case gl_provider_terminator:
            abort(); /* Not reached */
        }
    }

    abort();
}

EPOXY_NOINLINE static void *
gl_single_resolver(enum gl_provider provider, uint32_t entrypoint_offset);

static void *
gl_single_resolver(enum gl_provider provider, uint32_t entrypoint_offset)
{
    enum gl_provider providers[] = {
        provider,
        gl_provider_terminator
    };
    return gl_provider_resolver(entrypoint_strings + entrypoint_offset,
                                providers, &entrypoint_offset);
}

static PFNGLCLEARPROC
epoxy_glClear_resolver(void)
{
    return gl_single_resolver(PROVIDER_Desktop_OpenGL_1_0, 0 /* glClear */);
}

static PFNGLCLEARCOLORPROC
epoxy_glClearColor_resolver(void)
{
    return gl_single_resolver(PROVIDER_Desktop_OpenGL_1_0, 8 /* glClearColor */);
}

static PFNGLDISABLEPROC
epoxy_glDisable_resolver(void)
{
    return gl_single_resolver(PROVIDER_Desktop_OpenGL_1_0, 21 /* glDisable */);
}

static PFNGLENABLEPROC
epoxy_glEnable_resolver(void)
{
    return gl_single_resolver(PROVIDER_Desktop_OpenGL_1_0, 31 /* glEnable */);
}

static PFNGLGETERRORPROC
epoxy_glGetError_resolver(void)
{
    return gl_single_resolver(PROVIDER_Desktop_OpenGL_1_0, 40 /* glGetError */);
}

static PFNGLSCISSORPROC
epoxy_glScissor_resolver(void)
{
    return gl_single_resolver(PROVIDER_Desktop_OpenGL_1_0, 51 /* glScissor */);
}

static PFNGLVIEWPORTPROC
epoxy_glViewport_resolver(void)
{
    return gl_single_resolver(PROVIDER_Desktop_OpenGL_1_0, 61 /* glViewport */);
}

GEN_THUNKS(glClear, (GLbitfield mask), (mask))
GEN_THUNKS(glClearColor, (GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha), (red, green, blue, alpha))
GEN_THUNKS(glDisable, (GLenum cap), (cap))
GEN_THUNKS(glEnable, (GLenum cap), (cap))
GEN_THUNKS_RET(GLenum, glGetError, (void), ())
GEN_THUNKS(glScissor, (GLint x, GLint y, GLsizei width, GLsizei height), (x, y, width, height))
GEN_THUNKS(glViewport, (GLint x, GLint y, GLsizei width, GLsizei height), (x, y, width, height))

#if USING_DISPATCH_TABLE
static struct dispatch_table resolver_table = {
    epoxy_glClear_dispatch_table_rewrite_ptr, /* glClear */
    epoxy_glClearColor_dispatch_table_rewrite_ptr, /* glClearColor */
    epoxy_glDisable_dispatch_table_rewrite_ptr, /* glDisable */
    epoxy_glEnable_dispatch_table_rewrite_ptr, /* glEnable */
    epoxy_glGetError_dispatch_table_rewrite_ptr, /* glGetError */
    epoxy_glScissor_dispatch_table_rewrite_ptr, /* glScissor */
    epoxy_glViewport_dispatch_table_rewrite_ptr, /* glViewport */
};

uint32_t gl_tls_index;
uint32_t gl_tls_size = sizeof(struct dispatch_table);

static inline struct dispatch_table *
get_dispatch_table(void)
{
	return TlsGetValue(gl_tls_index);
}

void
gl_init_dispatch_table(void)
{
    struct dispatch_table *dispatch_table = get_dispatch_table();
    memcpy(dispatch_table, &resolver_table, sizeof(resolver_table));
}

void
gl_switch_to_dispatch_table(void)
{
    epoxy_glClear = epoxy_glClear_dispatch_table_thunk;
    epoxy_glClearColor = epoxy_glClearColor_dispatch_table_thunk;
    epoxy_glDisable = epoxy_glDisable_dispatch_table_thunk;
    epoxy_glEnable = epoxy_glEnable_dispatch_table_thunk;
    epoxy_glGetError = epoxy_glGetError_dispatch_table_thunk;
    epoxy_glScissor = epoxy_glScissor_dispatch_table_thunk;
    epoxy_glViewport = epoxy_glViewport_dispatch_table_thunk;
}

#endif /* !USING_DISPATCH_TABLE */
PFNGLCLEARPROC epoxy_glClear = epoxy_glClear_global_rewrite_ptr;

PFNGLCLEARCOLORPROC epoxy_glClearColor = epoxy_glClearColor_global_rewrite_ptr;

PFNGLDISABLEPROC epoxy_glDisable = epoxy_glDisable_global_rewrite_ptr;

PFNGLENABLEPROC epoxy_glEnable = epoxy_glEnable_global_rewrite_ptr;

PFNGLGETERRORPROC epoxy_glGetError = epoxy_glGetError_global_rewrite_ptr;

PFNGLSCISSORPROC epoxy_glScissor = epoxy_glScissor_global_rewrite_ptr;

PFNGLVIEWPORTPROC epoxy_glViewport = epoxy_glViewport_global_rewrite_ptr;

