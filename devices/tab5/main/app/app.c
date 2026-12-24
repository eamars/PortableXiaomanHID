// XiaomanHID on the M5Stack Tab5 (ADR-015). Start-up order: the console and the log, the settings, the card, the
// screen, the power and the keyboard, the web interface, then the radio. Nothing waits on a part that may be missing:
// without a card, a keyboard or a radio it starts all the same, and says what it lacks.

#include "camera.h"
#include "camera_light.h"
#include "card.h"
#include "chinese.h"
#include "crash_report.h"
#include "display_stats.h"
#include "bsp/esp-bsp.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "firmware.h"
#include "girl.h"
#include "her_face.h"
#include "her.h"
#include "her_tab5.h"
#include "her_view.h"
#include "keyboard.h"
#include "lights.h"
#include "location.h"
#include "log_ring.h"
#include "nvs_flash.h"
#include "panel.h"
#include "power.h"
#include "radio.h"
#include "remote.h"
#include "rtt.h"
#include "screen.h"
#include "settings_tab5.h"
#include "settings_view.h"
#include "seen_view.h"
#include "sight.h"
#include "standby.h"
#include "start_view.h"
#include "talk_view.h"
#include "touch.h"
#include "wifi.h"

#define TAG "App"


static void on_frame(int64_t start_us) {
    rtt_frame(start_us);
    standby_frame(start_us);
}


static void dark(bool on) {
    panel_dark(on);
    if (on) {
        seen_view_end();
    }
    if (!on) {
        panel_light(panel_brightness());
    }
}

// Dark already, her words to somebody's browser do not light it
static const char *holds(void) {
    return settings_view_shown() ? "her settings are open"
           : standby_state() != STANDBY_DARK && (her_busy() || talk_view_saying()) ? "she is answering" : NULL;
}

static const standby_device_t SCREEN = {
    .brightness = panel_brightness, .light = panel_light, .fade_ms = PANEL_FADE_OUT_MS, .dimmed = 10, .dark = dark, .holds = holds,
};


static void build_views(void *arg) {
    touch_start();
    display_stats_start(lv_display_get_default(), on_frame);
    display_probe_indev(bsp_display_get_input_dev());
    if (*(bool *) arg && her_view_create()) {
        standby_start(&SCREEN);
    } else {
        start_view_create();        // says what is missing, and stays lit
    }
}


static void network_start(void) {
    ESP_ERROR_CHECK_WITHOUT_ABORT(wifi_init());
}


void app_main(void) {
    // The console on the USB-C port, buffered: a computer that stops reading never holds the log
    usb_serial_jtag_driver_config_t console = {.tx_buffer_size = 4096, .rx_buffer_size = 1024};
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&console));
    usb_serial_jtag_vfs_use_driver();
    log_ring_init();
    ESP_LOGI(TAG, "XiaomanHID on the Tab5, %s", esp_app_get_description()->version);

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS unreadable (%s), erasing it", esp_err_to_name(ret));
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
    crash_report_read();
    her_zone_start();   // the local time, before anything reads the clock
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    sight_start();
    settings_tab5_start();      // the task that makes every change of a setting
    card_start();       // before the screen, which says so when there is none
    bool she_is_here = girl_load();
    if (she_is_here) {
        her_face_dress();
        location_load();
    }

    lv_display_t *disp = NULL;
    if (panel_start(&disp) == ESP_OK) {
        screen_start();
        screen_run_wait(build_views, &she_is_here, sizeof she_is_here, 5000);
        screen_watch();
        location_start();
        panel_light(panel_brightness());
        camera_start(camera_light);
    } else {
        ESP_LOGE(TAG, "No screen: the panel or its touch did not start");
    }
    power_start();
    keyboard_start();   // on the 5 V that power_start switches on

    ESP_ERROR_CHECK_WITHOUT_ABORT(remote_start());      // first: the Wi-Fi set-up serves its pages on it
    radio_start(network_start);
    her_tab5_start();   // her agent, her memory on the card
    chinese_start();    // the pinyin engine, its dictionary on the card
    lights_start();
    firmware_check_start();     // a new firmware is kept once it shows it works, else the one before runs
}
