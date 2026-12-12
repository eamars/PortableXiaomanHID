// The PMIC: readings (ADR-004), the power button and power off (ADR-009)
#include "board_cfg.h"   // XPOWERS_CHIP_AXP2101, before the library
#include "power.h"

#include <stdio.h>

#include "XPowersLib.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
#include "esp_heap_caps.h"

static const char *TAG = "Power";
#define AXP2101_ADDRESS 0x34

static XPowersPMU pmu;
static SemaphoreHandle_t lock;   // her task and the remote control may both read it
static bool ready;
static volatile int level = -1;
static volatile bool off_asked;
static void (*long_press_cb)(void);

#define POLL_MS 100            // the interrupt line, read: a missed edge cannot leave the button dead
#define LEVEL_EVERY_MS 5000

static void read_level(void) {
    const bool battery = pmu.isBatteryConnect(), usb = pmu.isVbusIn();
    level = battery ? pmu.getBatteryPercent() : usb ? 101 : -1;
}

// The chip's interrupt line stays low until its status is cleared (as the Open Weapon Mount Computer reads it)
static void power_task(void *arg) {
    (void) arg;
    TickType_t last_level = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
        if (off_asked) {
            xSemaphoreTake(lock, portMAX_DELAY);
            ESP_LOGW(TAG, "Powering off");
            pmu.disableBATFET();
            pmu.shutdown();
            xSemaphoreGive(lock);
        }
        bool long_press = false;
        if (gpio_get_level(PMIC_AXP2101_INT_PIN) == 0 && xSemaphoreTake(lock, pdMS_TO_TICKS(500)) == pdTRUE) {
            pmu.getIrqStatus();
            long_press = pmu.isPekeyLongPressIrq();
            pmu.clearIrqStatus();
            xSemaphoreGive(lock);
        }
        if (long_press) {
            ESP_LOGI(TAG, "Power button held");
            if (long_press_cb != NULL) {
                long_press_cb();
            }
        }
        if (xTaskGetTickCount() - last_level >= pdMS_TO_TICKS(LEVEL_EVERY_MS) &&
            xSemaphoreTake(lock, pdMS_TO_TICKS(500)) == pdTRUE) {
            read_level();
            xSemaphoreGive(lock);
            last_level = xTaskGetTickCount();
        }
    }
}

int power_level(void) {
    return level;
}

void power_on_long_press(void (*cb)(void)) {
    long_press_cb = cb;
}

void power_off(void) {
    off_asked = true;
}

bool power_start(i2c_master_bus_handle_t bus) {
    lock = xSemaphoreCreateMutex();
    if (lock == NULL || !pmu.begin(bus, AXP2101_ADDRESS)) {
        ESP_LOGW(TAG, "No PMIC: no battery readings");
        return false;
    }
    pmu.enableSystemVoltageMeasure();
    pmu.enableBattVoltageMeasure();
    pmu.enableVbusVoltageMeasure();
    pmu.enableBattDetection();
    // The button as the Open Weapon Mount Computer sets it: a short press starts the unit, a 1 s hold is a long press
    // (the menu), and a 10 s hold restarts the unit: the way out of a hang
    pmu.setPowerKeyPressOnTime(XPOWERS_POWERON_128MS);
    pmu.setPowerKeyPressOffTime(XPOWERS_POWEROFF_10S);
    pmu.setIrqLevelTime(XPOWERS_AXP2101_IRQ_TIME_1S);
    pmu.enableLongPressShutdown();
    pmu.setLongPressRestart();
    pmu.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
    pmu.clearIrqStatus();
    pmu.enableIRQ(XPOWERS_AXP2101_PKEY_LONG_IRQ);
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << PMIC_AXP2101_INT_PIN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
    read_level();
    ready = true;
    // Its stack in PSRAM: internal RAM is the scarce one (ADR-009)
    xTaskCreatePinnedToCoreWithCaps(power_task, "power", 3072, NULL, 4, NULL, tskNO_AFFINITY, MALLOC_CAP_SPIRAM);
    ESP_LOGI(TAG, "Started");
    return true;
}

void power_describe(char *out, size_t size) {
    out[0] = '\0';
    if (!ready || xSemaphoreTake(lock, pdMS_TO_TICKS(500)) != pdTRUE) {
        return;
    }
    const bool battery = pmu.isBatteryConnect(), usb = pmu.isVbusIn();
    const int percent = pmu.getBatteryPercent();
    const unsigned batt_mv = pmu.getBattVoltage(), vbus_mv = pmu.getVbusVoltage(), sys_mv = pmu.getSystemVoltage();
    const xpowers_chg_status_t chg = pmu.getChargerStatus();
    xSemaphoreGive(lock);

    const char *charging = chg == XPOWERS_AXP2101_CHG_DONE_STATE ? "fully charged"
                         : chg == XPOWERS_AXP2101_CHG_PRE_STATE || chg == XPOWERS_AXP2101_CHG_CC_STATE ||
                                   chg == XPOWERS_AXP2101_CHG_CV_STATE ? "charging"
                         : usb ? "not charging" : "running on it";
    size_t at = 0;
    if (battery) {
        at += snprintf(out, size, "Battery %d%% (%.2f V), %s. ", percent, batt_mv / 1000.0, charging);
    } else {
        at += snprintf(out, size, "No battery. ");
    }
    if (at < size) {
        at += usb ? snprintf(out + at, size - at, "USB power in (%.2f V). ", vbus_mv / 1000.0)
                  : snprintf(out + at, size - at, "No USB power. ");
    }
    if (at < size) {
        snprintf(out + at, size - at, "System supply %.2f V.", sys_mv / 1000.0);
    }
}
