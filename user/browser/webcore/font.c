#include "WyzarFont.h"
#include <cairo-ft.h>
#include <hb.h>
#include <hb-ot.h>
#include <stdint.h>
#include <stdlib.h>

extern const unsigned char _binary_selawk_ttf_start[], _binary_selawk_ttf_end[];

// These faces are confined to the single WebCore rendering thread. Keep
// FreeType alive while Cairo caches scaled fonts, including at page teardown.
static FT_Library library;
// Only the page worker links these additional font files.
extern const unsigned char _binary_DejaVuSans_ttf_start[] __attribute__((weak));
extern const unsigned char _binary_DejaVuSans_ttf_end[] __attribute__((weak));
extern const unsigned char _binary_DroidSansFallbackFull_ttf_start[] __attribute__((weak));
extern const unsigned char _binary_DroidSansFallbackFull_ttf_end[] __attribute__((weak));
static struct Family {
    const unsigned char *start, *end;
    cairo_font_face_t* faces[2];
    FT_Face ft[2];
    hb_face_t* hb;
} families[] = {
    { .start=_binary_selawk_ttf_start, .end=_binary_selawk_ttf_end },
    { .start=_binary_DejaVuSans_ttf_start, .end=_binary_DejaVuSans_ttf_end },
    { .start=_binary_DroidSansFallbackFull_ttf_start, .end=_binary_DroidSansFallbackFull_ttf_end },
};
static unsigned selected;
void wyzar_select_font(unsigned index) { selected=index<3?index:0; }
unsigned wyzar_font_index(cairo_scaled_font_t* scaled)
{
    if (!scaled) return 0;
    cairo_font_face_t* face=cairo_scaled_font_get_font_face(scaled);
    for (unsigned i=1;i<3;i++)
        if (families[i].faces[0]==face || families[i].faces[1]==face) return i;
    return 0;
}

static cairo_font_face_t* faceForWeight(int bold)
{
    struct Family* f=&families[selected];
    if (!f->start) return NULL;
    if (f->faces[bold]) return f->faces[bold];
    unsigned length=(uintptr_t)f->end-(uintptr_t)f->start;
    if (!library && FT_Init_FreeType(&library))
        return NULL;
    FT_Face ft;
    if (FT_New_Memory_Face(library, f->start, length, 0, &ft))
        return NULL;
    cairo_font_face_t* face = cairo_ft_font_face_create_for_ft_face(ft, FT_LOAD_NO_BITMAP);
    if (cairo_font_face_status(face)) {
        cairo_font_face_destroy(face);
        FT_Done_Face(ft);
        return NULL;
    }
    if (bold)
        cairo_ft_font_face_set_synthesize(face, CAIRO_FT_SYNTHESIZE_BOLD);
    if (!f->hb) {
        hb_blob_t* blob = hb_blob_create((const char*)f->start, length,
                                         HB_MEMORY_MODE_READONLY, NULL, NULL);
        f->hb = hb_face_create(blob, 0);
        hb_blob_destroy(blob);
    }
    f->ft[bold]=ft;
    f->faces[bold] = face;
    return face;
}

// HarfBuzz must shape with the same face that FreeType selected.
hb_face_t* wyzar_reference_hb_face(void* ft)
{
    for(unsigned i=0;i<3;i++)
        if(families[i].ft[0]==ft || families[i].ft[1]==ft)
            return hb_face_reference(families[i].hb);
    return hb_face_get_empty();
}

cairo_scaled_font_t* wyzar_scaled_font(double size, int bold, int oblique)
{
    // CSS font-size:0 still needs a valid face for WebCore font metrics.
    // Match the minimum cache size when resizing. Use one FreeType 26.6
    // unit for the backend so its transform stays invertible.
    if (!(size >= 0 && size <= 4096))
        return NULL;
    if (size < 1.0 / 64) size = 1.0 / 64;
    cairo_font_face_t* face = faceForWeight(!!bold);
    if (!face)
        return NULL;
    cairo_matrix_t matrix, ctm;
    cairo_matrix_init(&matrix, size, 0, oblique ? -0.2 * size : 0, size, 0, 0);
    cairo_matrix_init_identity(&ctm);
    cairo_font_options_t* options = cairo_font_options_create();
    cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_OFF);
    cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_NONE);
    cairo_scaled_font_t* scaled = cairo_scaled_font_create(face, &matrix, &ctm, options);
    cairo_font_options_destroy(options);
    if (cairo_scaled_font_status(scaled)) {
        cairo_scaled_font_destroy(scaled);
        return NULL;
    }
    return scaled;
}

double wyzar_text(cairo_t* cr, cairo_scaled_font_t* scaled, const char* text, int length,
                  double x, double baseline, double tracking)
{
    hb_face_t* hbFace=families[wyzar_font_index(scaled)].hb;
    if (!scaled || !hbFace || !text || length < 0 || length > 65536)
        return -1;
    if (!length)
        return 0;
    cairo_matrix_t matrix;
    cairo_scaled_font_get_font_matrix(scaled, &matrix);
    int scale = (int)(matrix.xx * 64 + 0.5);
    hb_font_t* font = hb_font_create(hbFace);
    hb_ot_font_set_funcs(font);
    hb_font_set_scale(font, scale, scale);
    hb_buffer_t* buf = hb_buffer_create();
    hb_buffer_add_utf8(buf, text, length, 0, length);
    hb_buffer_guess_segment_properties(buf);
    hb_shape(font, buf, NULL, 0);
    unsigned count;
    const hb_glyph_info_t* info = hb_buffer_get_glyph_infos(buf, &count);
    const hb_glyph_position_t* pos = hb_buffer_get_glyph_positions(buf, NULL);
    double result = -1;
    if (!count || !pos || !info || !hb_buffer_allocation_successful(buf))
        goto done;
    cairo_glyph_t* glyphs = cr ? cairo_glyph_allocate(count) : NULL;
    if (cr && !glyphs)
        goto done;
    double advance = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (glyphs)
            glyphs[i] = (cairo_glyph_t){ info[i].codepoint, x + advance + pos[i].x_offset / 64.,
                                         baseline - pos[i].y_offset / 64. };
        advance += pos[i].x_advance / 64.;
        if (i + 1 < count && info[i+1].cluster != info[i].cluster)
            advance += tracking;
    }
    if (cr) {
        cairo_set_scaled_font(cr, scaled);
        cairo_show_glyphs(cr, glyphs, count);
        cairo_glyph_free(glyphs);
        if (cairo_status(cr))
            goto done;
    }
    result = advance;
done:
    hb_buffer_destroy(buf);
    hb_font_destroy(font);
    return result;
}
