// The PMIC, read only (ADR-004)
#include "board_cfg.h"   // XPOWERS_CHIP_AXP2101, before the library
#include "power.h"

#include <stdio.h>

#include "XPowersLib.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "Power";
#define AXP2101_ADDRESS 0x34

static XPowersPMU pmu;
static SemaphoreHandle_t lock;   // her task and the remote control may both read it
static bool ready;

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
    ready = true;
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
