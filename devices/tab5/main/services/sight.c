#include "sight.h"

#include <stdio.h>
#include <stdlib.h>

#include "camera.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "permission.h"
#include "seen_view.h"

static SemaphoreHandle_t one;       // a permission given once is for one picture, also when two are asked for at once


void sight_start(void) {
    static StaticSemaphore_t memory;
    one = xSemaphoreCreateMutexStatic(&memory);
}


sight_t sight_take(bool small, uint8_t **jpeg, size_t *size) {
    xSemaphoreTake(one, portMAX_DELAY);
    sight_t seen = SIGHT_NOT_ALLOWED;
    *jpeg = NULL, *size = 0;
    if (permission_given(PERMISSION_CAMERA)) {
        camera_took_t took;
        seen = camera_take(small, jpeg, size, &took) == ESP_OK ? SIGHT_SEEN : SIGHT_FAILED;
        if (seen == SIGHT_SEEN) {
            permission_used(PERMISSION_CAMERA);
        }
    }
    xSemaphoreGive(one);
    return seen;
}


bool sight_see(const char *asking, void (*picture)(void *ctx, const uint8_t *jpeg, size_t size), void *ctx, char *out,
               size_t out_size) {
    uint8_t *jpeg;
    size_t size;
    switch (sight_take(true, &jpeg, &size)) {
        case SIGHT_SEEN:
            picture(ctx, jpeg, size);
            seen_view_show(jpeg, size);
            free(jpeg);
            snprintf(out, out_size, "You look: the picture is below.");
            return true;
        case SIGHT_NOT_ALLOWED:
            return permission_ask(PERMISSION_CAMERA, asking, out, out_size);
        default:
            snprintf(out, out_size, "The camera gave no picture this time.");
            return false;
    }
}
