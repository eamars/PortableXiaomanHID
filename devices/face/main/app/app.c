// XiaomanHID: her face on the Open Weapon Mount Computer's screen, and the remote control that drives it over Wi-Fi.
// Start-up order: storage and networking first, then the screen with her face, then Wi-Fi and the remote control.

#include <string.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_netif.h"
#include "esp_flash.h"
#include "esp_system.h"
#include "nvs_flash.h"

#include "app_cfg.h"
#include "body.h"
#include "power.h"
#include "display_flush.h"
#include "face_pack.h"
#include "face_view.h"
#include "bsp.h"
#include "planes.h"
#include "speed.h"
#include "standby.h"
#include "her.h"
#include "her_unit.h"
#include "power_menu.h"
#include "question_card.h"
#include "questions.h"
#include "firmware.h"
#include "screen.h"
#include "settings_unit.h"
#include "settings_view.h"
#include "ui_theme.h"
#include "log_ring.h"
#include "lvgl_display.h"
#include "crash_report.h"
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


// The power button held: its menu over her face (again: it closes)
static void toggle_menu(void *arg) {
    (void) arg;
    power_menu_show(!power_menu_shown());
}

static void power_button_held(void) {
    screen_run(toggle_menu, NULL, 0);
}


// ---- Standby (ADR-012) ----

static int brightness(void) {
    return display_brightness();
}

static void light(int percent) {
    set_display_brightness(&io_handle, (uint8_t) percent);
}

static void dark(bool on) {
    if (on) {
        display_dark(true);
        speed_hold(SPEED_SCREEN, false);
    } else {
        speed_hold(SPEED_SCREEN, true);
        display_dark(false);
    }
}

static const char *holds(void) {
    return face_view_showing() ? "her words are on the screen"
           : planes_cover_all() ? "the menu or her settings are open" : NULL;
}

static const standby_device_t SCREEN = {
    .brightness = brightness, .light = light, .fade_ms = DISPLAY_FADE_MS, .dimmed = 30, .dark = dark, .holds = holds,
};


static void build_views(void *arg) {
    (void) arg;
    face_view_create(lv_screen_active());   // turns the screen as it was set
    question_card_create(lv_screen_active());   // over her face, under her settings and the menu
    settings_view_create(lv_screen_active());
    power_menu_create(lv_screen_active());
}


static void offer_setup(void *arg) {
    (void) arg;
    settings_view_show_setup(true);   // offered at a start with no network; it closes once she is on one
}


// The skin her settings wear (ADR-009): the girl whose face is on the unit, by her pack's name
static void wear_her_skin(void) {
    const char *name = face_pack_text("name");
    ui_theme_use_skin(name && !strcmp(name, "claude") ? UI_SKIN_CLAUDE
                      : name && !strcmp(name, "deepseek") ? UI_SKIN_DEEPSEEK : UI_SKIN_STANDARD);
}


void app_main(void) {
    log_ring_init();
    // Why it last stopped: a crash shows here, without a cable on the serial port
    static const char *const REASONS[] = {"unknown", "power on", "external pin", "restarted", "crashed", "interrupt watchdog",
                                          "task watchdog", "other watchdog", "woke from deep sleep", "brownout", "SDIO",
                                          "USB", "JTAG", "eFuse error", "power glitch", "CPU lock-up"};
    const esp_reset_reason_t why = esp_reset_reason();
    ESP_LOGI(TAG, "XiaomanHID %s (last stop: %s)", esp_app_get_description()->version,
             why < sizeof REASONS / sizeof REASONS[0] ? REASONS[why] : "unknown");
    uint32_t flash_id = 0;
    esp_flash_read_id(NULL, &flash_id);
    ESP_LOGI(TAG, "Flash chip %06lx", (unsigned long) flash_id);   // which can suspend an erase (ADR-010)

    // NVS holds the Wi-Fi network the unit was given; it is erased only when it cannot be read at all
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS unreadable (%s), erasing it", esp_err_to_name(ret));
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
    crash_report_read();    // a crash's task and backtrace, for /status
    her_zone_start();   // the local time, before anything reads the clock (ADR-011)
    speed_start();      // the processor slows only when nothing needs it (ADR-012)
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(gpio_install_isr_service(0));   // the panel's TE line and the touch screen

    face_pack_init(FACE_PSRAM_LEFT);   // without a face the screen says so, and the remote control can upload one
    face_view_start();  // what she wore, out of flash: here, not on the screen's task (ADR-013)

    lv_display_t *disp = NULL;
    i2c_master_bus_handle_t i2c0 = i2c0_init();
    ESP_ERROR_CHECK(lvgl_display_init(i2c0, &disp));
    power_start(i2c0);   // the battery and USB power (ADR-004), the power button (ADR-009)
    wear_her_skin();
    // Each changed area is sent at once, not after the panel's scan has passed it: the face changes a few small areas
    // a refresh, and waiting for the scan before each one cost more than half of the refresh (ADR-001)
    display_flush_set_tear_free(DISPLAY_TEAR_FREE);
    settings_unit_start();   // the task that makes every change of a setting
    screen_start();     // from here, only the screen's task changes the screen: the rest send it commands
    if (screen_run_wait(build_views, NULL, 0, 5000)) {
        face_view_keep_orientation();   // only her orientation's layouts stay in PSRAM (ADR-013)
    }
    power_on_long_press(power_button_held);
    power_before_off(her_storage_stop);
    standby_start(&SCREEN);   // the screen's state: dark face down, and when nobody is with her (ADR-012)
    body_start();   // the IMU: her hair follows motion, she feels knocks, sleeps face down (ADR-004)

    ESP_ERROR_CHECK_WITHOUT_ABORT(remote_http_start());   // first: the Wi-Fi set-up serves its pages on it
    ESP_ERROR_CHECK_WITHOUT_ABORT(wifi_init());   // or its set-up, by the QR code (ADR-009)
    questions_start();   // hers and another agent's, on the screen as a card (ADR-010)
    her_unit_start();   // her agent harness (ADR-003)
    if (wifi_setting_up()) {
        screen_run(offer_setup, NULL, 0);
    }
    firmware_check_start();   // a new firmware is kept once it shows it works, else the one before runs
}
