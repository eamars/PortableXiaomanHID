#include "fonts.h"

#include <stdio.h>
#include <string.h>

#include "card.h"
#include "card_files.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "web.h"

#define TAG "Fonts"
#define FONTS HER_FOLDER "/fonts"

#if !LV_FONT_FMT_TXT_LARGE
#error "the files hold LVGL's large glyph descriptions (CONFIG_LV_FONT_FMT_TXT_LARGE)"
#endif
_Static_assert(sizeof(lv_font_fmt_txt_glyph_dsc_t) == 16, "a glyph's description as make_tab5_fonts.py writes it");

// The file's head (make_tab5_fonts.py); then the characters, the glyphs' descriptions and the bitmaps
typedef struct {
    char magic[4];
    uint16_t line, base;
    uint32_t glyphs, bytes, first;
} head_t;

static struct {
    lv_font_t font;
    lv_font_fmt_txt_dsc_t dsc;
    lv_font_fmt_txt_cmap_t map;
} text[TEXT_SIZES];
static const char *const NAMES[TEXT_SIZES] = {[TEXT_30] = "text_30", [TEXT_26] = "text_26", [TEXT_22] = "text_22"};
// What the text's font has not: LVGL's own signs
static const lv_font_t *const SIGNS[TEXT_SIZES] = {
    [TEXT_30] = &lv_font_montserrat_28, [TEXT_26] = &lv_font_montserrat_28, [TEXT_22] = &lv_font_montserrat_14,
};


static bool load(text_size_t which) {
    char path[FILE_PATH_LEN];
    size_t size;
    snprintf(path, sizeof path, FONTS "/%s.bin", NAMES[which]);
    const uint8_t *data = card_read(path, &size);
    if (data == NULL) {
        return false;
    }
    const head_t *h = (const head_t *) data;
    const size_t index = sizeof *h, glyphs = index + (((h->glyphs - 1) * 2 + 3) & ~3u);
    const size_t bits = glyphs + h->glyphs * sizeof(lv_font_fmt_txt_glyph_dsc_t);
    if (size < sizeof *h || memcmp(h->magic, "XFNT", 4) || h->glyphs < 2 || h->glyphs > 0xFFFF || bits + h->bytes != size) {
        ESP_LOGE(TAG, "%s is not a font (tools/fonts/make_tab5_fonts.py)", path);
        heap_caps_free((void *) data);
        return false;
    }
    const uint16_t *chars = (const uint16_t *) (data + index);
    text[which].map = (lv_font_fmt_txt_cmap_t) {
        .range_start = h->first, .range_length = chars[h->glyphs - 2] + 1, .glyph_id_start = 1, .unicode_list = chars,
        .list_length = h->glyphs - 1, .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY,
    };
    text[which].dsc = (lv_font_fmt_txt_dsc_t) {
        .glyph_bitmap = data + bits, .glyph_dsc = (const lv_font_fmt_txt_glyph_dsc_t *) (data + glyphs),
        .cmaps = &text[which].map, .cmap_num = 1, .bpp = 4, .bitmap_format = LV_FONT_FMT_TXT_PLAIN,
    };
    text[which].font = (lv_font_t) {
        .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt, .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,
        .line_height = h->line, .base_line = h->base, .subpx = LV_FONT_SUBPX_NONE,
        .underline_position = -3, .underline_thickness = 2, .dsc = &text[which].dsc, .fallback = SIGNS[which],
    };
    return true;
}


bool fonts_load(void) {
    for (int i = 0; i < TEXT_SIZES; i++) {
        if (text[i].dsc.glyph_bitmap == NULL && !load(i)) {
            return false;
        }
    }
    return true;
}


const lv_font_t *font(text_size_t size) {
    return &text[size].font;
}


esp_err_t font_post(httpd_req_t *req) {
    char path[FILE_PATH_LEN], name[FILE_NAME_LEN];
    if (!web_query(req, "name", name, sizeof name) || !file_name_ok(name)) {
        return web_reply(req, "400 Bad Request", "text/plain", "font?name=text_30\n");
    }
    if (file_receive(req, FONTS, path, sizeof path) != ESP_OK) {
        return ESP_OK;
    }
    return file_place(path, FONTS, name) == ESP_OK ?
           web_reply(req, "200 OK", "text/plain", "ok, used from the next restart\n") :
           web_reply(req, "500 Internal Server Error", "text/plain", "not written to the card\n");
}
