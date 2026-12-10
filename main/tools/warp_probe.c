#include "warp_probe.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "face_pack.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lvgl.h"

#define TAG "WarpProbe"

#define COLS 24        // mesh cells across the screen
#define ROWS 15
#define MARGIN 1       // cells beyond each edge, so the bent picture always covers the screen
#define TILT_RAD 0.06f // the head tilt's swing
#define TILT_S 3.2f
#define BREATH_PX 2.0f
#define BREATH_S 4.1f

typedef struct {
    float x, y;   // on the screen
    float u, v;   // in her picture
} vtx_t;

static lv_obj_t *img;
static lv_image_dsc_t frame[2];
static int back;
static volatile bool running;
static TaskHandle_t task;
static SemaphoreHandle_t shown;   // the display finished a refresh
static const face_image_t *pic;
static bool smooth;
static uint32_t frames;
static int64_t started_us, warp_us_sum, warp_us_max;

// ------------------------------------------------------------ one textured triangle, affine
static inline uint16_t bilerp(const uint16_t *t, int tw, int32_t iu, int32_t iv) {
    const int x = iu >> 16, y = iv >> 16, fx = (iu >> 11) & 31, fy = (iv >> 11) & 31;
    const uint16_t *p = t + y * tw + x;
    const uint32_t a = p[0], b = p[1], c = p[tw], d = p[tw + 1];
    // each channel of RGB565, weighted in fifths of 32
#define CH(s, m) ((((((a >> s) & m) * (32 - fx) + ((b >> s) & m) * fx) * (32 - fy) + \
                    (((c >> s) & m) * (32 - fx) + ((d >> s) & m) * fx) * fy) >> 10) & m)
    return (uint16_t) ((CH(11, 31) << 11) | (CH(5, 63) << 5) | CH(0, 31));
#undef CH
}

static void triangle(uint16_t *dst, int w, int h, const uint16_t *tex, int tw, vtx_t a, vtx_t b, vtx_t c) {
    const float d = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
    if (fabsf(d) < 1e-3f) {
        return;
    }
    const float dudx = ((b.u - a.u) * (c.y - a.y) - (c.u - a.u) * (b.y - a.y)) / d;
    const float dudy = ((c.u - a.u) * (b.x - a.x) - (b.u - a.u) * (c.x - a.x)) / d;
    const float dvdx = ((b.v - a.v) * (c.y - a.y) - (c.v - a.v) * (b.y - a.y)) / d;
    const float dvdy = ((c.v - a.v) * (b.x - a.x) - (b.v - a.v) * (c.x - a.x)) / d;
    const float ymin = fminf(a.y, fminf(b.y, c.y)), ymax = fmaxf(a.y, fmaxf(b.y, c.y));
    int y0 = (int) ceilf(ymin - .5f), y1 = (int) ceilf(ymax - .5f);
    if (y0 < 0) y0 = 0;
    if (y1 > h) y1 = h;
    const vtx_t *e[3][2] = {{&a, &b}, {&b, &c}, {&c, &a}};
    const int32_t idu = (int32_t) (dudx * 65536.f), idv = (int32_t) (dvdx * 65536.f);
    for (int y = y0; y < y1; y++) {
        const float yc = y + .5f;
        float xs[2];
        int n = 0;
        for (int k = 0; k < 3 && n < 2; k++) {
            const vtx_t *p = e[k][0], *q = e[k][1];
            if ((yc >= p->y && yc < q->y) || (yc >= q->y && yc < p->y)) {
                xs[n++] = p->x + (yc - p->y) * (q->x - p->x) / (q->y - p->y);
            }
        }
        if (n < 2) {
            continue;
        }
        const float xl = fminf(xs[0], xs[1]), xr = fmaxf(xs[0], xs[1]);
        int x0 = (int) ceilf(xl - .5f), x1 = (int) ceilf(xr - .5f);
        if (x0 < 0) x0 = 0;
        if (x1 > w) x1 = w;
        if (x0 >= x1) {
            continue;
        }
        int32_t iu = (int32_t) ((a.u + dudx * (x0 + .5f - a.x) + dudy * (yc - a.y)) * 65536.f);
        int32_t iv = (int32_t) ((a.v + dvdx * (x0 + .5f - a.x) + dvdy * (yc - a.y)) * 65536.f);
        uint16_t *o = dst + y * w + x0;
        if (smooth) {
            for (int x = x0; x < x1; x++, iu += idu, iv += idv) {
                *o++ = bilerp(tex, tw, iu, iv);
            }
        } else {
            for (int x = x0; x < x1; x++, iu += idu, iv += idv) {
                *o++ = tex[(iv >> 16) * tw + (iu >> 16)];
            }
        }
    }
}

// ------------------------------------------------------------ the mesh: a head tilt about her neck, and breathing
static void warp(uint16_t *dst, float t) {
    const int w = pic->dsc.header.w, h = pic->dsc.header.h;
    const uint16_t *tex = (const uint16_t *) pic->dsc.data;
    static vtx_t m[ROWS + 2 * MARGIN + 1][COLS + 2 * MARGIN + 1];
    const float px = w * .5f, py = h * 1.1f;   // her neck, below the screen
    const float tilt = TILT_RAD * sinf(2 * (float) M_PI * t / TILT_S);
    const float breath = BREATH_PX * sinf(2 * (float) M_PI * t / BREATH_S);
    const float umax = w - 2.01f, vmax = h - 2.01f;   // room for the bilinear neighbour
    for (int j = 0; j <= ROWS + 2 * MARGIN; j++) {
        for (int i = 0; i <= COLS + 2 * MARGIN; i++) {
            const float sx = (i - MARGIN) * (float) w / COLS, sy = (j - MARGIN) * (float) h / ROWS;
            float k = (py - sy) / (h * .9f);   // 0 at her neck, 1 at the top of her head
            k = k < 0 ? 0 : k > 1 ? 1 : k * k * (3 - 2 * k);
            const float a = tilt * k, c = cosf(a), s = sinf(a);
            vtx_t *v = &m[j][i];
            v->x = px + (sx - px) * c - (sy - py) * s;
            v->y = py + (sx - px) * s + (sy - py) * c - breath * k;
            v->u = sx < 0 ? 0 : sx > umax ? umax : sx;
            v->v = sy < 0 ? 0 : sy > vmax ? vmax : sy;
        }
    }
    for (int j = 0; j < ROWS + 2 * MARGIN; j++) {
        for (int i = 0; i < COLS + 2 * MARGIN; i++) {
            triangle(dst, w, h, tex, w, m[j][i], m[j][i + 1], m[j + 1][i]);
            triangle(dst, w, h, tex, w, m[j][i + 1], m[j + 1][i + 1], m[j + 1][i]);
        }
    }
}

static void refreshed(lv_event_t *e) {
    (void) e;
    xSemaphoreGive(shown);
}

static void probe_task(void *arg) {
    (void) arg;
    while (running) {
        const int64_t t0 = esp_timer_get_time();
        warp((uint16_t *) frame[back].data, (t0 - started_us) / 1e6f);
        const int64_t dt = esp_timer_get_time() - t0;
        warp_us_sum += dt;
        if (dt > warp_us_max) {
            warp_us_max = dt;
        }
        xSemaphoreTake(shown, 0);
        if (lvgl_port_lock(0)) {
            lv_image_set_src(img, &frame[back]);
            lv_obj_invalidate(img);
            lvgl_port_unlock();
        }
        back ^= 1;
        xSemaphoreTake(shown, pdMS_TO_TICKS(200));   // one bent picture per frame the display shows
        frames++;
    }
    task = NULL;
    vTaskDelete(NULL);
}

bool warp_probe_start(bool bilinear) {
    if (running) {
        return true;
    }
    pic = face_pack_base("face");
    if (pic == NULL || pic->dsc.header.cf != LV_COLOR_FORMAT_RGB565) {
        ESP_LOGW(TAG, "No RGB565 landscape face to bend");
        return false;
    }
    const int w = pic->dsc.header.w, h = pic->dsc.header.h;
    for (int i = 0; i < 2; i++) {
        uint8_t *data = heap_caps_malloc(w * h * 2, MALLOC_CAP_SPIRAM);
        if (data == NULL) {
            ESP_LOGW(TAG, "No memory for the frames");
            return false;
        }
        memcpy(data, pic->dsc.data, w * h * 2);
        frame[i] = (lv_image_dsc_t) {
            .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = w, .h = h, .stride = w * 2},
            .data_size = w * h * 2,
            .data = data,
        };
    }
    if (shown == NULL) {
        shown = xSemaphoreCreateBinary();
    }
    smooth = bilinear;
    frames = 0;
    warp_us_sum = warp_us_max = 0;
    started_us = esp_timer_get_time();
    if (lvgl_port_lock(0)) {
        img = lv_image_create(lv_screen_active());   // last child: over her face, and it covers it
        lv_obj_set_pos(img, 0, 0);
        lv_image_set_src(img, &frame[0]);
        lv_display_add_event_cb(lv_display_get_default(), refreshed, LV_EVENT_REFR_READY, NULL);
        lvgl_port_unlock();
    }
    running = true;
    xTaskCreatePinnedToCore(probe_task, "warp_probe", 6144, NULL, 2, &task, 0);
    ESP_LOGI(TAG, "Started, %s, %dx%d, mesh %dx%d", bilinear ? "bilinear" : "nearest pixel", w, h, COLS, ROWS);
    return true;
}

void warp_probe_stop(void) {
    if (!running) {
        return;
    }
    running = false;
    while (task != NULL) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (lvgl_port_lock(0)) {
        lv_display_remove_event_cb_with_user_data(lv_display_get_default(), refreshed, NULL);
        lv_obj_delete(img);
        img = NULL;
        lvgl_port_unlock();
    }
    for (int i = 0; i < 2; i++) {
        heap_caps_free((void *) frame[i].data);
        frame[i].data = NULL;
    }
    ESP_LOGI(TAG, "Stopped");
}

size_t warp_probe_stats(char *buf, size_t size) {
    const float s = (esp_timer_get_time() - started_us) / 1e6f;
    const int n = snprintf(buf, size,
                           "{\"running\":%s,\"bilinear\":%s,\"seconds\":%.1f,\"frames\":%lu,\"fps\":%.1f,"
                           "\"warp_avg_ms\":%.1f,\"warp_max_ms\":%.1f,\"mesh\":\"%dx%d\"}",
                           running ? "true" : "false", smooth ? "true" : "false", s, (unsigned long) frames,
                           s > 0 ? frames / s : 0, frames ? warp_us_sum / 1000.0 / frames : 0, warp_us_max / 1000.0,
                           COLS, ROWS);
    return n > 0 ? (size_t) n : 0;
}
