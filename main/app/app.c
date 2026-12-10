// XiaomanHID: her face on the Open Weapon Mount Computer's screen, and the remote control that drives it over Wi-Fi.
// Start-up order: storage and networking first, then the screen with her face, then Wi-Fi and the remote control.

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_netif.h"
#include "nvs_flash.h"

#include "app_cfg.h"
#include "body.h"
#include "power.h"
#include "display_flush.h"
#include "face_pack.h"
#include "face_view.h"
#include "her.h"
#include "log_ring.h"
#include "lvgl_display.h"
#include "remote_http.h"
#include "wifi.h"

#define TAG "App"


static i2c_master_bus_handle_t i2c0_init(void) {
    i2c_master_bus_handle_t bus;
    i2c_master_bus_config_t cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = I2C0_PORT_NUM,
        .scl_io_num = I2C0_MASTER_SCL,
        .sda_io_num = I2C0_MASTER_SDA,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = 1,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&cfg, &bus));
    return bus;
}


void app_main(void) {
    log_ring_init();
    ESP_LOGI(TAG, "XiaomanHID %s", esp_app_get_description()->version);

    // NVS holds the Wi-Fi network the unit was given; it is erased only when it cannot be read at all
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS unreadable (%s), erasing it", esp_err_to_name(ret));
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(gpio_install_isr_service(0));   // the panel's TE line and the touch screen

    face_pack_init();   // without a face the screen says so, and the remote control can upload one

    lv_display_t *disp = NULL;
    i2c_master_bus_handle_t i2c0 = i2c0_init();
    ESP_ERROR_CHECK(lvgl_display_init(i2c0, &disp));
    power_start(i2c0);   // the battery and USB power, read only (ADR-004)
    // Each changed area is sent at once, not after the panel's scan has passed it: the face changes a few small areas
    // a refresh, and waiting for the scan before each one cost more than half of the refresh (ADR-001)
    display_flush_set_tear_free(DISPLAY_TEAR_FREE);
    if (lvgl_port_lock(0)) {
        face_view_create(lv_screen_active());   // turns the screen as it was set
        lvgl_port_unlock();
    }
    body_start();   // the IMU: her hair follows motion, she feels knocks, sleeps face down (ADR-004)

    if (wifi_init() == ESP_OK) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(remote_http_start());
        her_start();   // her agent harness (ADR-003)
    }
}


// LVGL's memory in PSRAM (CONFIG_LV_USE_CUSTOM_MALLOC), as in the Open Weapon Mount Computer's firmware

void lv_mem_init(void) {
}

void lv_mem_deinit(void) {
}

void *lv_malloc_core(size_t size) {
    return heap_caps_malloc(size, HEAPS_CAPS_ALLOC_DEFAULT_FLAGS);
}

void *lv_realloc_core(void *p, size_t new_size) {
    return heap_caps_realloc(p, new_size, HEAPS_CAPS_ALLOC_DEFAULT_FLAGS);
}

void lv_free_core(void *p) {
    heap_caps_free(p);
}
