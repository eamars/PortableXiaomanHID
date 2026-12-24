#include "seen_view.h"

#include <math.h>
#include <stdlib.h>

#include "chat_feed.h"
#include "driver/jpeg_decode.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "look.h"
#include "screen.h"

#define W 480
#define H 270
#define RIGHT 24
#define TOP 72
#define RADIUS 14
#define EDGE 2
#define BLOCK 16            // a JPEG is decoded in squares of this many pixels

static const char TAG[] = "seen";
static lv_obj_t *view;
static lv_image_dsc_t picture;      // no data: none
static uint32_t since;              // the chat's entries from here on are newer


// The whole picture as RGB565, `*stride` pixels a row
static uint16_t *decoded(const uint8_t *jpeg, size_t size, jpeg_decode_picture_info_t *is, int *stride) {
    ESP_RETURN_ON_FALSE(jpeg_decoder_get_info(jpeg, size, is) == ESP_OK, NULL, TAG, "not a JPEG");
    *stride = (is->width + BLOCK - 1) / BLOCK * BLOCK;
    const size_t rows = (is->height + BLOCK - 1) / BLOCK * BLOCK;
    const jpeg_decode_memory_alloc_cfg_t out = {.buffer_direction = JPEG_DEC_ALLOC_OUTPUT_BUFFER};
    size_t room;
    uint16_t *px = jpeg_alloc_decoder_mem(*stride * rows * 2, &out, &room);
    jpeg_decoder_handle_t decoder;
    const jpeg_decode_engine_cfg_t engine = {.timeout_ms = 500};
    if (px == NULL || jpeg_new_decoder_engine(&engine, &decoder) != ESP_OK) {
        free(px);
        return NULL;
    }
    const jpeg_decode_cfg_t cfg = {.output_format = JPEG_DECODE_OUT_FORMAT_RGB565, .rgb_order = JPEG_DEC_RGB_ELEMENT_ORDER_BGR,
                                   .conv_std = JPEG_YUV_RGB_CONV_STD_BT601};
    uint32_t made;
    const esp_err_t ret = jpeg_decoder_process(decoder, &cfg, jpeg, size, (uint8_t *) px, room, &made);
    jpeg_del_decoder_engine(decoder);
    if (ret != ESP_OK) {
        free(px);
        return NULL;
    }
    return px;
}


// How much of the pixel is inside the rounded corners, of 255
static uint8_t inside(int x, int y) {
    const int dx = x < RADIUS ? RADIUS - x : x >= W - RADIUS ? x - (W - RADIUS - 1) : 0;
    const int dy = y < RADIUS ? RADIUS - y : y >= H - RADIUS ? y - (H - RADIUS - 1) : 0;
    if (dx == 0 || dy == 0) {
        return 255;
    }
    const float in = (float) RADIUS + 0.5f - sqrtf((float) (dx * dx + dy * dy));
    return in <= 0 ? 0 : in >= 1 ? 255 : (uint8_t) (in * 255);
}


// From `from` to W x H, each pixel between the four it lies among, with the corners' share after the colours (RGB565A8)
static uint8_t *fitted(const uint16_t *from, int stride, int w, int h) {
    uint8_t *all = heap_caps_malloc(W * H * 3, MALLOC_CAP_SPIRAM);
    if (all == NULL) {
        return NULL;
    }
    uint16_t *to = (uint16_t *) all;
    for (int y = 0; y < H; y++) {
        const int fy = y * (h - 1) * 16 / (H - 1), sy = LV_MIN(fy >> 4, h - 2), py = fy - sy * 16;
        for (int x = 0; x < W; x++) {
            const int fx = x * (w - 1) * 16 / (W - 1), sx = LV_MIN(fx >> 4, w - 2), px = fx - sx * 16;
            const uint16_t *a = from + sy * stride + sx, four[4] = {a[0], a[1], a[stride], a[stride + 1]};
            const int share[4] = {(16 - px) * (16 - py), px * (16 - py), (16 - px) * py, px * py};
            int r = 128, g = 128, b = 128;
            for (int i = 0; i < 4; i++) {
                r += (four[i] >> 11) * share[i], g += (four[i] >> 5 & 63) * share[i], b += (four[i] & 31) * share[i];
            }
            to[y * W + x] = (uint16_t) (r >> 8 << 11 | g >> 8 << 5 | b >> 8);
            all[W * H * 2 + y * W + x] = inside(x, y);
        }
    }
    return all;
}


static void set(const uint8_t *px) {
    const uint8_t *before = picture.data;
    lv_obj_set_hidden(view, true);
    lv_image_set_src(view, NULL);
    picture = (lv_image_dsc_t) {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565A8, .w = W, .h = H, .stride = W * 2},
        .data_size = W * H * 3, .data = px,
    };
    free((void *) before);
    if (px != NULL) {
        lv_image_set_src(view, &picture);
        since = chat_feed_end();
    }
}

static void show(void *arg) {
    set(*(uint8_t **) arg);         // it is seen from the next tick on, if there is room
}

static void end(void *arg) {
    (void) arg;
    if (picture.data != NULL) {
        set(NULL);
    }
}


void seen_view_show(const uint8_t *jpeg, size_t size) {
    jpeg_decode_picture_info_t is;
    int stride;
    uint16_t *whole = decoded(jpeg, size, &is, &stride);
    uint8_t *px = whole != NULL ? fitted(whole, stride, is.width, is.height) : NULL;
    free(whole);
    if (px == NULL || !screen_run(show, &px, sizeof px)) {
        ESP_LOGE(TAG, "what she sees could not be shown");
        free(px);
    }
}


void seen_view_end(void) {
    screen_run(end, NULL, 0);
}


void seen_view_tick(bool room) {
    if (picture.data == NULL) {
        return;
    }
    for (uint32_t i = LV_MAX(since, chat_feed_first()); i < chat_feed_end(); i++) {
        if (chat_feed_at(i)->kind == SAID_YOU) {
            set(NULL);
            return;
        }
    }
    if (lv_obj_is_hidden(view) == room) {
        lv_obj_set_hidden(view, !room);
    }
}


lv_obj_t *seen_view_area(void) {
    return view;
}


void seen_view_create(lv_obj_t *screen) {
    view = lv_image_create(screen);
    lv_obj_set_size(view, W, H);
    lv_obj_align(view, LV_ALIGN_TOP_RIGHT, -RIGHT, TOP);
    lv_obj_set_style_radius(view, RADIUS, 0);
    lv_obj_set_style_border_width(view, EDGE, 0);
    lv_obj_set_style_border_color(view, C_BOX_EDGE, 0);
    lv_obj_set_style_border_post(view, true, 0);
    lv_obj_set_hidden(view, true);
}
