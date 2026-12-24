// The C6's start from the Open Weapon Mount Computer's planning station, on the same Tab5 (its
// devices/station/main/services/st_c6_esp.c)

#include "radio.h"

#include <stdio.h>

#include "bsp/esp-bsp.h"
#include "esp_hosted.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TAG "Radio"

#define MATCHING_MAJOR 3        // the two sides of ESP-Hosted must be of one major version (idf_component.yml)

static char state[120] = "not started";

static bool bring_up(void) {
    snprintf(state, sizeof state, "starting");
    if (bsp_feature_enable(BSP_FEATURE_WIFI, true) != ESP_OK) {
        snprintf(state, sizeof state, "has no power");
        return false;
    }
    vTaskDelay(pdMS_TO_TICKS(100));     // the C6's own start, before its reset pin is driven
    if (esp_hosted_init() != 0 || esp_hosted_connect_to_slave() != 0) {
        snprintf(state, sizeof state, "does not answer");
        return false;
    }
    esp_hosted_coprocessor_fwver_t v = {0};
    if (esp_hosted_get_coprocessor_fwversion(&v) != 0) {
        snprintf(state, sizeof state, "up, its version not read");
    } else {
        snprintf(state, sizeof state, "up, version %u.%u.%u%s", (unsigned) v.major1, (unsigned) v.minor1,
                 (unsigned) v.patch1, v.major1 == MATCHING_MAJOR ? "" : ": not the one this needs (start the station once)");
    }
    return true;
}

static void radio_task(void *arg) {
    void (*up)(void) = arg;
    const bool ok = bring_up();
    ESP_LOGI(TAG, "The C6 %s", state);
    if (ok) {
        up();
    }
    vTaskDelete(NULL);
}

void radio_start(void (*up)(void)) {
    if (xTaskCreate(radio_task, "radio", 8192, up, 3, NULL) != pdPASS) {
        snprintf(state, sizeof state, "has no task");
    }
}

const char *radio_state(void) {
    return state;
}
