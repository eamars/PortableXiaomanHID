#include "screen_shot.h"

// LVGL's snapshot (lv_snapshot.c, lv_snapshot_take_to_draw_buf), with the layer's area one band of the screen instead
// of all of it: LVGL draws every object clipped to that band
#include "src/core/lv_obj_private.h"
#include "src/core/lv_refr_private.h"
#include "src/display/lv_display_private.h"
#include "src/draw/lv_draw_private.h"

#define STALLED_MAX 512U

static uint32_t pending(const lv_layer_t *layer) {
    uint32_t n = 0;
    for (; layer != NULL; layer = layer->next) {
        for (const lv_draw_task_t *t = layer->draw_task_head; t != NULL; t = t->next) {
            n++;
        }
    }
    return n;
}

static void discard(lv_layer_t *layer) {
    lv_draw_task_t *t = layer->draw_task_head;
    while (t != NULL) {
        lv_draw_task_t *next = t->next;
        if (t->type == LV_DRAW_TASK_TYPE_LAYER) {
            lv_layer_t *sub = (lv_layer_t *) ((lv_draw_image_dsc_t *) t->draw_dsc)->src;
            if (sub != NULL) {
                discard(sub);
            }
        }
        lv_draw_cleanup_task(t);
        t = next;
    }
    layer->draw_task_head = NULL;
}

bool screen_shot_band(lv_draw_buf_t *buf, int32_t y0) {
    lv_obj_t *screen = lv_screen_active();
    lv_display_t *disp = lv_obj_get_display(screen);
    lv_area_t band = {0, y0, (int32_t) buf->header.w - 1, y0 + (int32_t) buf->header.h - 1};
    lv_draw_buf_clear(buf, NULL);

    lv_layer_t layer;
    lv_layer_init(&layer);
    layer.draw_buf = buf;
    layer.display = disp;
    layer.buf_area = band;
    layer.color_format = buf->header.cf;
    layer._clip_area = band;
    layer.phy_clip_area = band;
    lv_draw_unit_send_event(NULL, LV_EVENT_CHILD_CREATED, &layer);

    lv_display_t *disp_old = lv_refr_get_disp_refreshing();
    lv_layer_t *layer_old = disp->layer_head;
    disp->layer_head = &layer;
    lv_refr_set_disp_refreshing(disp);
    lv_obj_redraw(&layer, screen);
    lv_obj_redraw(&layer, lv_display_get_layer_top(disp));
    layer.all_tasks_added = true;

    bool ok = true;
    uint32_t stalled = 0, last = pending(&layer);
    while (layer.draw_task_head != NULL) {
        lv_draw_dispatch_wait_for_request();
        lv_draw_dispatch();
        const uint32_t now = pending(&layer);
        if (now != last) {
            last = now;
            stalled = 0;
        } else if (++stalled > STALLED_MAX) {
            lv_draw_wait_for_finish();
            discard(&layer);
            ok = false;
            break;
        }
    }
    disp->layer_head = layer_old;
    lv_refr_set_disp_refreshing(disp_old);
    if (ok) {
        lv_draw_unit_send_event(NULL, LV_EVENT_SCREEN_LOAD_START, &layer);
    }
    lv_draw_unit_send_event(NULL, LV_EVENT_CHILD_DELETED, &layer);
    return ok;
}
