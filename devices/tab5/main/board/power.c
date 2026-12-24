// Pins and their order from the Open Weapon Mount Computer's planning station, on the same Tab5 (its
// devices/station/main/services/st_board_esp.c)

#include "power.h"

#include "bsp/esp-bsp.h"
#include "driver/i2c_master.h"
#include "esp_io_expander.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define TAG "Power"

#define PIN_POWER_OFF IO_EXPANDER_PIN_NUM_4
#define PIN_SLOW_CHARGE IO_EXPANDER_PIN_NUM_5       // high: the slower charge, for any USB port
#define PIN_CHARGE IO_EXPANDER_PIN_NUM_7

// The battery's monitor, an INA226 on a 5 mOhm shunt: 2 A at most, so 61 uA a step
#define MONITOR 0x41
#define MONITOR_ID 0x2260
#define UA_A_STEP 61.035f
#define I2C_MS 50
#define READ_EVERY_US 1000000
#define CELL_EMPTY_MV 3300
#define CELL_FULL_MV 4150

static i2c_master_dev_handle_t monitor;
static SemaphoreHandle_t lock;

static bool read16(uint8_t reg, uint16_t *v) {
    uint8_t b[2];
    if (monitor == NULL || i2c_master_transmit_receive(monitor, &reg, 1, b, 2, I2C_MS) != ESP_OK) {
        return false;
    }
    *v = (uint16_t) (b[0] << 8 | b[1]);
    return true;
}

static void write16(uint8_t reg, uint16_t v) {
    const uint8_t b[] = {reg, (uint8_t) (v >> 8), (uint8_t) v};
    i2c_master_transmit(monitor, b, sizeof b, I2C_MS);
}


static void monitor_start(void) {
    const i2c_device_config_t cfg = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = MONITOR, .scl_speed_hz = 400000};
    uint16_t id = 0;
    if (i2c_master_bus_add_device(bsp_i2c_get_handle(), &cfg, &monitor) != ESP_OK || !read16(0xFF, &id) || id != MONITOR_ID) {
        ESP_LOGW(TAG, "The battery's monitor does not answer (id %04x)", id);
        monitor = NULL;
        return;
    }
    // 16 samples averaged, 1.1 ms each for the voltage and the current, both continuously; then the shunt and the step
    write16(0x00, 0x4000 | 2 << 9 | 4 << 6 | 4 << 3 | 7);
    write16(0x05, (uint16_t) (0.00512f / (UA_A_STEP * 1e-6f * 0.005f)));
}


bool power_battery(battery_t *out) {
    static battery_t now;
    static bool known;
    static int64_t read_at = -READ_EVERY_US;
    if (lock == NULL) {
        return false;
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    if (esp_timer_get_time() - read_at >= READ_EVERY_US) {
        uint16_t volts, amps;
        read_at = esp_timer_get_time();
        known = read16(0x02, &volts) && read16(0x04, &amps);
        if (known) {
            const int cell_mv = (int) (volts * 1.25f) / 2;                              // two cells in a row
            const int ma = (int) (-(int16_t) amps * UA_A_STEP / 1000);                  // + is into it
            const int pct = (cell_mv - CELL_EMPTY_MV) * 100 / (CELL_FULL_MV - CELL_EMPTY_MV);
            now = (battery_t) {.percent = pct < 0 ? 0 : pct > 100 ? 100 : pct, .charging = ma > (now.charging ? 20 : 100),
                               .draining = ma < 0};     // near full it is a trickle that comes and goes
        }
    }
    *out = now;
    const bool ok = known;
    xSemaphoreGive(lock);
    return ok;
}


void power_start(void) {
    lock = xSemaphoreCreateMutex();
    monitor_start();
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
