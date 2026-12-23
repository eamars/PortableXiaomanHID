#include "chinese.h"

#include "card.h"
#include "card_files.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "pinyin.h"
#include "web.h"

#define TAG "Chinese"
#define FOLDER HER_FOLDER "/pinyin"
#define NVS_SPACE "chinese"
#define NVS_ON "on"
#define SAVE_AFTER_MS 8000           // without a key
#define STACK 8192
#define PRIORITY 2

static TaskHandle_t keeper;
static volatile bool on, ready, busy;


static bool kept(void) {
    nvs_handle_t h;
    uint8_t v = 0;
    if (nvs_open(NVS_SPACE, NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, NVS_ON, &v);
        nvs_close(h);
    }
    return v != 0;
}


static void keep(void *arg) {
    (void) arg;
    if (!pinyin_open(FOLDER "/dict.bin", FOLDER "/learned.dat")) {
        ESP_LOGW(TAG, "No pinyin dictionary on the card (tools/remote/xh.py fonts): only English is typed");
        keeper = NULL;
        vTaskDelete(NULL);
        return;
    }
    bool was = kept();
    on = was;
    ready = true;
    ESP_LOGI(TAG, "Pinyin ready");
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        while (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(SAVE_AFTER_MS)) != 0) {
        }
        if (!pinyin_typing()) {                         // else once that is typed to its end
            const int64_t t0 = esp_timer_get_time();
            busy = true;
            const bool saved = pinyin_save();
            busy = false;
            if (saved) {
                ESP_LOGI(TAG, "What it learned is on the card, %d ms", (int) ((esp_timer_get_time() - t0) / 1000));
            }
        }
        nvs_handle_t h;
        if (on != was && nvs_open(NVS_SPACE, NVS_READWRITE, &h) == ESP_OK) {
            was = on;
            nvs_set_u8(h, NVS_ON, was);
            nvs_commit(h);
            nvs_close(h);
        }
    }
}


void chinese_start(void) {
    xTaskCreate(keep, "chinese", STACK, NULL, PRIORITY, &keeper);
}

bool chinese_ready(void) {
    return ready;
}

bool chinese_on(void) {
    return ready && on;
}

void chinese_switch(void) {
    on = !on;
    chinese_typed();
}

bool chinese_busy(void) {
    return busy;
}

void chinese_typed(void) {
    if (ready) {
        xTaskNotifyGive(keeper);
    }
}


esp_err_t chinese_post(httpd_req_t *req) {
    char path[FILE_PATH_LEN];
    if (file_receive(req, FOLDER, path, sizeof path) != ESP_OK) {
        return ESP_OK;
    }
    return file_place(path, FOLDER, "dict") == ESP_OK ?
           web_reply(req, "200 OK", "text/plain", "ok, used from the next restart\n") :
           web_reply(req, "500 Internal Server Error", "text/plain", "not written to the card\n");
}
