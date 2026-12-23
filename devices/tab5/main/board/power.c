// Pins and their order from the Open Weapon Mount Computer's planning station, on the same Tab5 (its
// devices/station/main/services/st_board_esp.c)

#include "power.h"

#include "bsp/esp-bsp.h"
#include "esp_io_expander.h"
#include "esp_log.h"

#define TAG "Power"

#define PIN_POWER_OFF IO_EXPANDER_PIN_NUM_4
#define PIN_SLOW_CHARGE IO_EXPANDER_PIN_NUM_5       // high: the slower charge, for any USB port
#define PIN_CHARGE IO_EXPANDER_PIN_NUM_7

void power_start(void) {
    esp_io_expander_handle_t io = bsp_io_expander1_init();
    if (io == NULL) {
        ESP_LOGE(TAG, "The power's I/O expander does not answer: the battery is not charged");
    } else {
        const uint32_t out = PIN_POWER_OFF | PIN_SLOW_CHARGE | PIN_CHARGE;
        esp_io_expander_set_dir(io, out, IO_EXPANDER_OUTPUT);
        // Its outputs start floating, so a level alone drives nothing
        esp_io_expander_set_output_mode(io, out, IO_EXPANDER_OUTPUT_MODE_PUSH_PULL);
        esp_io_expander_set_level(io, PIN_POWER_OFF, 0);
        esp_io_expander_set_level(io, PIN_SLOW_CHARGE, 1);
        esp_io_expander_set_level(io, PIN_CHARGE, 1);
    }
    ESP_ERROR_CHECK_WITHOUT_ABORT(bsp_feature_enable(BSP_FEATURE_USB, true));
}
