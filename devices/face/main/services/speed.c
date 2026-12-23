#include "speed.h"

#include <stdio.h>

#include "esp_log.h"
#include "esp_pm.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

#define TAG "Speed"
#define FAST_MHZ 240
#define SLOW_MHZ 80              // the lowest the Wi-Fi driver keeps without power save

static const char *const NAMES[SPEED_REASONS] = {"screen", "her", "web"};
static esp_pm_lock_handle_t locks[SPEED_REASONS];
static int count[SPEED_REASONS];         // a reason may be held from several places (web connections)
static int held;                         // reasons holding now
static int64_t slow_since_us, slow_us, start_us;
static bool on, slow_allowed = true;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;


void speed_start(void) {
    start_us = esp_timer_get_time();
    for (int i = 0; i < SPEED_REASONS; i++) {
        if (esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, NAMES[i], &locks[i]) != ESP_OK) {
            ESP_LOGW(TAG, "No lock for %s: the processor stays at %d MHz", NAMES[i], FAST_MHZ);
            return;
        }
    }
    // Every reason holds until it says otherwise: the screen is lit at start, her agent opening, the web unknown
    for (int i = 0; i < SPEED_REASONS; i++) {
        count[i] = 1;
        esp_pm_lock_acquire(locks[i]);
    }
    held = SPEED_REASONS;
    const esp_pm_config_t cfg = {.max_freq_mhz = FAST_MHZ, .min_freq_mhz = SLOW_MHZ, .light_sleep_enable = false};
    const esp_err_t err = esp_pm_configure(&cfg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Power management not set up (%s): the processor stays at %d MHz", esp_err_to_name(err),
                 FAST_MHZ);
        return;
    }
    on = true;
    ESP_LOGI(TAG, "%d MHz while the screen is lit, her agent works or the web is open; %d MHz otherwise", FAST_MHZ,
             SLOW_MHZ);
}


void speed_hold(speed_reason_t reason, bool hold) {
    if (!on || reason >= SPEED_REASONS) {
        return;
    }
    bool acquire = false, release = false;
    const int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&lock);
    if (hold) {
        acquire = count[reason]++ == 0;
        if (acquire && held++ == 0) {
            slow_us += now - slow_since_us;
        }
    } else if (count[reason] > 0) {
        release = --count[reason] == 0;
        if (release && --held == 0) {
            slow_since_us = now;
        }
    }
    taskEXIT_CRITICAL(&lock);
    if (acquire) {
        esp_pm_lock_acquire(locks[reason]);
    } else if (release) {
        esp_pm_lock_release(locks[reason]);
    }
}


void speed_slow(bool allowed) {
    if (!on) {
        return;
    }
    const esp_pm_config_t cfg = {.max_freq_mhz = FAST_MHZ, .min_freq_mhz = allowed ? SLOW_MHZ : FAST_MHZ,
                                 .light_sleep_enable = false};
    esp_pm_configure(&cfg);
    slow_allowed = allowed;
    ESP_LOGI(TAG, "Slow when idle: %s", allowed ? "allowed" : "not allowed");
}


void speed_describe(char *out, size_t size) {
    const int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&lock);
    const int64_t slow = slow_us + (on && held == 0 ? now - slow_since_us : 0);
    const int c0 = count[0], c1 = count[1], c2 = count[2];
    taskEXIT_CRITICAL(&lock);
    snprintf(out, size, "{\"managed\":%s,\"slow_allowed\":%s,\"holding\":{\"screen\":%d,\"her\":%d,\"web\":%d},\"slow_s\":%lld,"
             "\"up_s\":%lld}", on ? "true" : "false", slow_allowed ? "true" : "false", c0, c1, c2, (long long) (slow / 1000000),
             (long long) ((now - start_us) / 1000000));
}
