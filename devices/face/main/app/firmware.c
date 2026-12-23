// A new firmware proves itself before it is kept; one that does not, the bootloader replaces with the one before
// (its two slots, ota_0 and ota_1: CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE)

#include "firmware.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "app_cfg.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "remote_http.h"
#include "screen.h"
#include "wifi.h"

#define TAG "Firmware"

#define KEEP_AFTER_S 30     // up this long, its screen drawing and (with a network stored) on it, answering: kept
#define GIVE_UP_S 90        // not by then: the one before
#define TASK_STACK 3072     // it writes the OTA data (flash): internal RAM
#define RESTART_DELAY_MS 500

static volatile bool screen_ran;
static const char *state = "kept";
static char failed[64];   // its version and its build's hash, as /status names the running one


static void screen_ran_cb(lv_timer_t *timer) {
    screen_ran = true;
    lv_timer_delete(timer);
}


static void watch_screen(void *arg) {
    (void) arg;
    lv_timer_create(screen_ran_cb, 500, NULL);
}


static bool proven(void) {
    if (!screen_ran) {
        return false;
    }
    if (wifi_on() && !wifi_setting_up()) {
        return wifi_connected() && remote_http_running();
    }
    return true;    // no network to join: the screen is what it can show
}


static void check_task(void *arg) {
    (void) arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        const int64_t up_s = esp_timer_get_time() / 1000000;
        if (up_s >= KEEP_AFTER_S && proven()) {
            esp_ota_mark_app_valid_cancel_rollback();
            state = "kept";
            ESP_LOGI(TAG, "This firmware works: kept (%lld s up)", up_s);
            break;
        }
        if (up_s >= GIVE_UP_S) {
            ESP_LOGE(TAG, "This firmware did not show it works in %d s (screen %s, network %s): back to the one before",
                     GIVE_UP_S, screen_ran ? "drawing" : "not drawing", wifi_connected() ? "joined" : "not joined");
            vTaskDelay(pdMS_TO_TICKS(200));    // the line reaches the log
            esp_ota_mark_app_invalid_rollback_and_reboot();
            break;  // only if there is no other firmware to go back to: it stays
        }
    }
    vTaskDelete(NULL);
}


void firmware_check_start(void) {
    const esp_partition_t *bad = esp_ota_get_last_invalid_partition();
    esp_app_desc_t desc;
    if (bad != NULL && esp_ota_get_partition_description(bad, &desc) == ESP_OK) {
        int at = snprintf(failed, sizeof failed, "%s ", desc.version);
        for (int i = 0; i < 8 && at < (int) sizeof failed - 2; i++) {
            at += snprintf(failed + at, sizeof failed - at, "%02x", desc.app_elf_sha256[i]);
        }
        ESP_LOGW(TAG, "Firmware %s (%s) failed, and this one before it runs", failed, bad->label);
    }

    esp_ota_img_states_t ota_state;
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (esp_ota_get_state_partition(running, &ota_state) != ESP_OK || ota_state != ESP_OTA_IMG_PENDING_VERIFY) {
        return;     // kept already, or flashed by cable
    }
    state = "checking";
    ESP_LOGI(TAG, "New firmware in %s: kept once it works for %d s, else the one before after %d s", running->label,
             KEEP_AFTER_S, GIVE_UP_S);
    screen_run(watch_screen, NULL, 0);
    xTaskCreatePinnedToCoreWithCaps(check_task, "fw_check", TASK_STACK, NULL, PRIO_BACKGROUND, NULL, tskNO_AFFINITY,
                                    MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}


static void restart_task(void *arg) {
    (void) arg;
    vTaskDelay(pdMS_TO_TICKS(RESTART_DELAY_MS));
    esp_restart();
}


void firmware_restart_soon(void) {
    xTaskCreate(restart_task, "restart", 2048, NULL, PRIO_BACKGROUND, NULL);
}


void firmware_status(char *out, size_t size) {
    char why[96] = "";
    if (!strcmp(state, "checking")) {   // what it has shown so far
        snprintf(why, sizeof why, ",\"screen\":%s,\"network\":%s,\"remote\":%s", screen_ran ? "true" : "false",
                 wifi_connected() ? "true" : "false", remote_http_running() ? "true" : "false");
    }
    if (failed[0]) {
        snprintf(out, size, "{\"state\":\"%s\",\"failed\":\"%s\"%s}", state, failed, why);
    } else {
        snprintf(out, size, "{\"state\":\"%s\",\"failed\":null%s}", state, why);
    }
}
