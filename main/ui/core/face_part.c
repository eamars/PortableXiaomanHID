#include "face_part.h"

#include <string.h>

#include "face_pack.h"


static const face_image_t *sprite(const face_part_t *part, const char *state) {
    return face_pack_part(part->layout, part->region, state);
}


static void show(lv_obj_t *img, const face_image_t *s, lv_opa_t opa) {
    if (s == NULL) {
        lv_obj_set_hidden(img, true);
        return;
    }
    lv_image_set_src(img, &s->dsc);
    lv_obj_set_pos(img, s->x, s->y);
    lv_obj_set_style_image_opa(img, opa, 0);
    lv_obj_set_hidden(img, false);
}


// img[1] is drawn over img[0]. A settled part shows its state in img[1]; a fade copies it to img[0] and brings the new
// state up in img[1] over it. (Reordering the two would make LVGL redraw the whole screen.)
#define TOP 1
#define BOTTOM 0

static void fade_exec(void *var, int32_t v) {
    face_part_t *part = var;
    lv_obj_t *top = part->img[TOP];
    lv_obj_t *bottom = part->img[BOTTOM];
    if (!lv_obj_is_hidden(top)) {
        lv_obj_set_style_image_opa(top, (lv_opa_t) v, 0);
    }
    if (part->fade_out_old && !lv_obj_is_hidden(bottom)) {
        lv_obj_set_style_image_opa(bottom, (lv_opa_t) (255 - v), 0);
    }
}


static void fade_done(lv_anim_t *a) {
    face_part_t *part = a->var;
    lv_obj_set_hidden(part->img[BOTTOM], true);
}


// Finish a fade under way at once, so the next starts from a settled part
static void settle(face_part_t *part) {
    if (lv_anim_delete(part, fade_exec)) {
        lv_obj_set_hidden(part->img[BOTTOM], true);
        if (!lv_obj_is_hidden(part->img[TOP])) {
            lv_obj_set_style_image_opa(part->img[TOP], LV_OPA_COVER, 0);
        }
    }
}


static bool contains(const face_image_t *outer, const face_image_t *inner) {
    return outer != NULL && inner != NULL &&
           outer->x <= inner->x && outer->y <= inner->y &&
           outer->x + outer->dsc.header.w >= inner->x + inner->dsc.header.w &&
           outer->y + outer->dsc.header.h >= inner->y + inner->dsc.header.h;
}


static void change(face_part_t *part, const char *state, uint16_t fade_ms) {
    if (state == NULL) {
        state = part->rest;
    }
    settle(part);
    if (part->state != NULL && strcmp(part->state, state) == 0) {
        return;
    }
    const face_image_t *from = part->state ? sprite(part, part->state) : NULL;
    const face_image_t *to = sprite(part, state);
    part->state = state;
    if (part->hidden) {
        return;
    }

    if (fade_ms == 0 || (from == NULL && to == NULL)) {
        show(part->img[TOP], to, LV_OPA_COVER);
        return;
    }

    // The new sprite fades in over the old one, which stays solid where the new one covers it; an old sprite that
    // reaches outside the new one (or a new state that is the base picture itself) fades out at the same time
    show(part->img[BOTTOM], from, LV_OPA_COVER);
    show(part->img[TOP], to, LV_OPA_TRANSP);
    part->fade_out_old = to == NULL || !contains(to, from);

    lv_anim_init(&part->fade);
    lv_anim_set_var(&part->fade, part);
    lv_anim_set_exec_cb(&part->fade, fade_exec);
    lv_anim_set_values(&part->fade, 0, 255);
    lv_anim_set_duration(&part->fade, fade_ms);
    lv_anim_set_completed_cb(&part->fade, fade_done);
    lv_anim_start(&part->fade);
}


void face_part_create(face_part_t *part, lv_obj_t *parent, const char *region, const char *rest) {
    memset(part, 0, sizeof(*part));
    part->region = region;
    part->layout = "face";
    part->rest = rest;
    for (int i = 0; i < 2; i++) {
        part->img[i] = lv_image_create(parent);
        lv_obj_set_hidden(part->img[i], true);
        lv_obj_set_clickable(part->img[i], false);
    }
    change(part, rest, 0);
}


void face_part_set(face_part_t *part, const char *state, uint16_t fade_ms) {
    part->step_count = 0;
    change(part, state, fade_ms);
}


void face_part_rest(face_part_t *part, const char *rest, uint16_t fade_ms) {
    part->rest = rest;
    if (!face_part_playing(part)) {
        change(part, rest, fade_ms);
    }
}


bool face_part_playing(const face_part_t *part) {
    return part->step_at < part->step_count;
}


void face_part_play(face_part_t *part, const face_step_t *steps, uint8_t count) {
    if (count > FACE_PART_STEPS) {
        count = FACE_PART_STEPS;
    }
    memcpy(part->steps, steps, count * sizeof(face_step_t));
    part->step_count = count;
    part->step_at = 0;
    part->step_until_ms = lv_tick_get() + steps[0].fade_ms + steps[0].hold_ms;
    change(part, steps[0].state, steps[0].fade_ms);
}


void face_part_tick(face_part_t *part, uint32_t now_ms) {
    if (!face_part_playing(part) || (int32_t) (now_ms - part->step_until_ms) < 0) {
        return;
    }
    if (++part->step_at >= part->step_count) {
        // Back to rest as the sequence moved: in cuts after cuts
        const uint16_t fade_ms = part->steps[part->step_count - 1].fade_ms ? 90 : 0;
        part->step_count = 0;
        part->step_at = 0;
        change(part, FACE_PART_REST, fade_ms);
        return;
    }
    const face_step_t *s = &part->steps[part->step_at];
    part->step_until_ms = now_ms + s->fade_ms + s->hold_ms;
    change(part, s->state, s->fade_ms);
}


void face_part_set_layout(face_part_t *part, const char *layout) {
    settle(part);
    part->layout = layout;
    if (part->hidden) {
        lv_obj_set_hidden(part->img[TOP], true);
    } else {
        show(part->img[TOP], sprite(part, part->state), LV_OPA_COVER);
    }
}


void face_part_hide(face_part_t *part, bool hidden) {
    part->hidden = hidden;
    face_part_set_layout(part, part->layout);
}
