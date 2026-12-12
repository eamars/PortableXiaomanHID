// The PMIC: readings (ADR-004), the power button and power off, the chip's set-up and charging (ADR-009, as the Open
// Weapon Mount Computer's PMIC service)
#include "board_cfg.h"   // XPOWERS_CHIP_AXP2101, before the library
#include "power.h"
#include "standby.h"
#include "app_cfg.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "XPowersLib.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
#include "esp_heap_caps.h"
#include "nvs.h"

static const char *TAG = "Power";
#define AXP2101_ADDRESS 0x34

static XPowersPMU pmu;
static SemaphoreHandle_t lock;   // her task and the remote control may both read it
static bool ready;
static volatile int level = -1;
static volatile bool off_asked;
static void (*long_press_cb)(void);
static void (*before_off_cb)(void);

#define POLL_MS 100            // the interrupt line, read: a missed edge cannot leave the button dead
#define LEVEL_EVERY_MS 2000   // the readings, kept for whoever shows them (as the Open Weapon Mount Computer reads them)

// Low battery, as the Open Weapon Mount Computer's: the chip's levels only raise interrupts, and nothing powers off by
// itself until the hard cut-off. The unit powers off cleanly at the shutdown level, on battery, when the voltage agrees
// (a fuel gauge misreading alone must not switch it off), on two readings in a row
#define LOW_BATTERY_WARNING_PCT 10
#define LOW_BATTERY_SHUTDOWN_PCT 5
#define LOW_BATTERY_SHUTDOWN_MV 3600
#define POWER_DOWN_MV 3000     // the hard cut-off (reg 0x24): the usual floor for a Li-ion cell

// TS: TH1, a 10 kOhm NTC on the board (it reads the board, not the cell), measured as an input only, not gating the
// charge (reg 0x50); its current source on only while the TS channel converts
#define TS_PIN_CTRL_INPUT_ONLY_50UA 0x1A
#define TS_CURRENT_UA 50.0f
#define TS_MV_PER_STEP 0.5f
#define TS_INVALID 0x2000

// The charging settings, kept in NVS: an index into each one's choices
#define NVS_NAMESPACE "power"
static const char *const NVS_KEYS[POWER_SETTING_COUNT] = {"usb_limit", "charge_ma", "charge_v"};
static const char *const USB_LIMITS[] = {"100 mA", "500 mA", "900 mA", "1000 mA", "1500 mA", "2000 mA", NULL};
static const char *const CHARGE_CURRENTS[] = {"100 mA", "200 mA", "300 mA", "400 mA", "500 mA", "600 mA", "700 mA",
                                              "800 mA", "900 mA", "1000 mA", NULL};
static const char *const CHARGE_VOLTAGES[] = {"4.0 V", "4.1 V", "4.2 V", "4.35 V", "4.4 V", NULL};
static const char *const *const CHOICES[POWER_SETTING_COUNT] = {USB_LIMITS, CHARGE_CURRENTS, CHARGE_VOLTAGES};
// The Open Weapon Mount Computer's defaults: the running unit shares the USB limit with the charge
static const uint8_t DEFAULTS[POWER_SETTING_COUNT] = {3, 4, 2};   // 1000 mA, 500 mA, 4.2 V
static const xpowers_axp2101_vbus_cur_limit_t USB_LIMIT_REGS[] = {
    XPOWERS_AXP2101_VBUS_CUR_LIM_100MA, XPOWERS_AXP2101_VBUS_CUR_LIM_500MA, XPOWERS_AXP2101_VBUS_CUR_LIM_900MA,
    XPOWERS_AXP2101_VBUS_CUR_LIM_1000MA, XPOWERS_AXP2101_VBUS_CUR_LIM_1500MA, XPOWERS_AXP2101_VBUS_CUR_LIM_2000MA};
static const xpowers_axp2101_chg_curr_t CHARGE_CURRENT_REGS[] = {
    XPOWERS_AXP2101_CHG_CUR_100MA, XPOWERS_AXP2101_CHG_CUR_200MA, XPOWERS_AXP2101_CHG_CUR_300MA,
    XPOWERS_AXP2101_CHG_CUR_400MA, XPOWERS_AXP2101_CHG_CUR_500MA, XPOWERS_AXP2101_CHG_CUR_600MA,
    XPOWERS_AXP2101_CHG_CUR_700MA, XPOWERS_AXP2101_CHG_CUR_800MA, XPOWERS_AXP2101_CHG_CUR_900MA,
    XPOWERS_AXP2101_CHG_CUR_1000MA};
static const xpowers_axp2101_chg_vol_t CHARGE_VOLTAGE_REGS[] = {
    XPOWERS_AXP2101_CHG_VOL_4V, XPOWERS_AXP2101_CHG_VOL_4V1, XPOWERS_AXP2101_CHG_VOL_4V2,
    XPOWERS_AXP2101_CHG_VOL_4V35, XPOWERS_AXP2101_CHG_VOL_4V4};
static uint8_t chosen[POWER_SETTING_COUNT];
static volatile bool apply_asked;
static int low_battery_reads;

static int count_of(power_setting_t which) {
    int n = 0;
    while (CHOICES[which][n] != NULL) {
        n++;
    }
    return n;
}

static void load_settings(void) {
    memcpy(chosen, DEFAULTS, sizeof chosen);
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    for (int i = 0; i < POWER_SETTING_COUNT; i++) {
        uint8_t v;
        if (nvs_get_u8(h, NVS_KEYS[i], &v) == ESP_OK && v < count_of((power_setting_t) i)) {
            chosen[i] = v;
        }
    }
    nvs_close(h);
}

// On the power task, or at start before it runs: the chip is talked to by one task at a time
static void apply_charging(void) {
    pmu.setVbusCurrentLimit(USB_LIMIT_REGS[chosen[POWER_USB_LIMIT]]);
    pmu.setChargerConstantCurr(CHARGE_CURRENT_REGS[chosen[POWER_CHARGE_CURRENT]]);
    pmu.setChargeTargetVoltage(CHARGE_VOLTAGE_REGS[chosen[POWER_CHARGE_VOLTAGE]]);
    ESP_LOGI(TAG, "Charging: USB limit %s, charge %s to %s", USB_LIMITS[chosen[POWER_USB_LIMIT]],
             CHARGE_CURRENTS[chosen[POWER_CHARGE_CURRENT]], CHARGE_VOLTAGES[chosen[POWER_CHARGE_VOLTAGE]]);
}

// The datasheet's NTC table (p.26, a 10 kOhm TH11-3H103F at 50 uA): kOhm every 5 degC from -20 to 60
static const float TS_TABLE_KOHM[] = {63.00f, 50.15f, 40.26f, 32.55f, 26.49f, 21.68f, 17.78f, 14.63f, 12.07f,
                                      10.00f, 8.320f, 6.954f, 5.839f, 4.924f, 4.171f, 3.549f, 3.032f};

// Degrees C from the TS reading, NAN when the pin reads open or out of the table
static float ts_celsius(uint16_t raw) {
    if (raw == 0 || raw >= TS_INVALID) {
        return NAN;
    }
    const float kohm = raw * TS_MV_PER_STEP / TS_CURRENT_UA;   // mV / uA = kOhm
    const int n = sizeof TS_TABLE_KOHM / sizeof TS_TABLE_KOHM[0];
    for (int i = 0; i < n - 1; i++) {
        if (kohm <= TS_TABLE_KOHM[i] && kohm >= TS_TABLE_KOHM[i + 1]) {
            // in log resistance, close to linear in temperature over one step
            const float f = logf(TS_TABLE_KOHM[i] / kohm) / logf(TS_TABLE_KOHM[i] / TS_TABLE_KOHM[i + 1]);
            return -20.0f + (i + f) * 5.0f;
        }
    }
    return NAN;
}

// The chip's readings, taken by the power task alone and kept: the pages and her agent read this copy, never the chip
// (an I2C read on the screen's task held it while it waited for the bus)
typedef struct {
    bool valid, battery, usb;
    int percent;
    unsigned batt_mv, vbus_mv, sys_mv;
    float board_c;
    xpowers_chg_status_t charge;
} readings_t;
static readings_t now_readings;
static portMUX_TYPE readings_lock = portMUX_INITIALIZER_UNLOCKED;

static void read_level(void) {
    readings_t r = {};
    r.valid = true;
    r.battery = pmu.isBatteryConnect();
    r.usb = pmu.isVbusIn();
    r.percent = pmu.getBatteryPercent();
    r.batt_mv = pmu.getBattVoltage();
    r.vbus_mv = pmu.getVbusVoltage();
    r.sys_mv = pmu.getSystemVoltage();
    r.board_c = ts_celsius(pmu.getTsPinValue());
    r.charge = pmu.getChargerStatus();
    taskENTER_CRITICAL(&readings_lock);
    now_readings = r;
    taskEXIT_CRITICAL(&readings_lock);
    const bool battery = r.battery, usb = r.usb;
    level = battery ? r.percent : usb ? 101 : -1;
    // Low battery: power off cleanly, on two readings in a row
    const unsigned mv = battery ? r.batt_mv : 0;
    const bool low = battery && !usb && level <= LOW_BATTERY_SHUTDOWN_PCT && mv > 0 && mv < LOW_BATTERY_SHUTDOWN_MV;
    low_battery_reads = low ? low_battery_reads + 1 : 0;
    if (low_battery_reads >= 2) {
        ESP_LOGW(TAG, "Battery low (%d%%, %u mV): powering off", level, mv);
        off_asked = true;
    }
}

// The chip's interrupt line stays low until its status is cleared (as the Open Weapon Mount Computer reads it)
static void power_task(void *arg) {
    (void) arg;
    TickType_t last_level = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
        if (off_asked) {
            if (before_off_cb != NULL) {
                before_off_cb();
                before_off_cb = NULL;
            }
            xSemaphoreTake(lock, portMAX_DELAY);
            ESP_LOGW(TAG, "Powering off");
            pmu.disableBATFET();
            pmu.shutdown();
            xSemaphoreGive(lock);
        }
        if (apply_asked) {
            xSemaphoreTake(lock, portMAX_DELAY);
            apply_asked = false;
            apply_charging();
            xSemaphoreGive(lock);
        }
        bool long_press = false, short_press = false;
        if (gpio_get_level(PMIC_AXP2101_INT_PIN) == 0 && xSemaphoreTake(lock, pdMS_TO_TICKS(500)) == pdTRUE) {
            pmu.getIrqStatus();
            long_press = pmu.isPekeyLongPressIrq();
            short_press = pmu.isPekeyShortPressIrq();
            pmu.clearIrqStatus();
            xSemaphoreGive(lock);
        }
        if (short_press) {
            standby_activity("the power button was pressed");   // lights the screen (ADR-012)
        }
        if (long_press) {
            standby_activity("the power button was held");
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

void power_before_off(void (*cb)(void)) {
    before_off_cb = cb;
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
    load_settings();
    // The chip set up as the Open Weapon Mount Computer sets it (the same board), so a unit never run with that
    // firmware is the same. DCDC1 powers the whole board (one 3.3 V rail): its under- and over-voltage power off stay
    // on, so a failing rail powers the unit off instead of brown-out resets; every other output is unused, and off
    pmu.enableDCHighVoltageTurnOff();
    pmu.enableDC1LowVoltageTurnOff();
    pmu.disableDC2LowVoltageTurnOff();
    pmu.disableDC3LowVoltageTurnOff();
    pmu.disableDC4LowVoltageTurnOff();
    pmu.disableDC5LowVoltageTurnOff();
    pmu.disableDC2();
    pmu.disableDC3();
    pmu.disableDC4();
    pmu.disableDC5();
    pmu.disableALDO1();
    pmu.disableALDO2();
    pmu.disableALDO3();
    pmu.disableALDO4();
    pmu.disableBLDO1();
    pmu.disableBLDO2();
    pmu.disableDLDO1();
    pmu.disableDLDO2();
    pmu.enableSystemVoltageMeasure();
    pmu.enableBattVoltageMeasure();
    pmu.enableVbusVoltageMeasure();
    pmu.enableBattDetection();
    pmu.disablePwrOk();
    pmu.writeRegister(XPOWERS_AXP2101_TS_PIN_CTRL,
                      (pmu.readRegister(XPOWERS_AXP2101_TS_PIN_CTRL) & 0xE0) | TS_PIN_CTRL_INPUT_ONLY_50UA);
    pmu.writeRegister(XPOWERS_AXP2101_ADC_CHANNEL_CTRL, pmu.readRegister(XPOWERS_AXP2101_ADC_CHANNEL_CTRL) | 0x02);
    pmu.setSysPowerDownVoltage(POWER_DOWN_MV);
    pmu.setVbusVoltageLimit(XPOWERS_AXP2101_VBUS_VOL_LIM_3V88);   // takes even a weak USB supply
    pmu.setChargingLedMode(XPOWERS_CHG_LED_CTRL_CHG);
    pmu.setPrechargeCurr(XPOWERS_AXP2101_PRECHARGE_100MA);
    // About a tenth of the cell's 950 mAh: a higher one stops short of full, and is no faster
    pmu.setChargerTerminationCurr(XPOWERS_AXP2101_CHG_ITERM_100MA);
    // The charger holds the system supply at this level by cutting its current; USB reaches it at 4.6 V through a
    // diode, below the chip's default 4.7 V, which left it charging with next to no current. 4.1 V, the lowest
    pmu.setLinearChargerVsysDpm(XPOWERS_AXP2101_VSYS_VOL_4V1);
    apply_charging();
    pmu.setLowBatWarnThreshold(LOW_BATTERY_WARNING_PCT);
    pmu.setLowBatShutdownThreshold(LOW_BATTERY_SHUTDOWN_PCT);
    pmu.setPwrOkDelay(XPOWER_PWROK_DELAY_8MS);
    // The button: a short press starts the unit, a 1 s hold is a long press (the menu), and a 10 s hold restarts the
    // unit: the way out of a hang
    pmu.setPowerKeyPressOnTime(XPOWERS_POWERON_128MS);
    pmu.setPowerKeyPressOffTime(XPOWERS_POWEROFF_10S);
    pmu.setIrqLevelTime(XPOWERS_AXP2101_IRQ_TIME_1S);
    pmu.enableLongPressShutdown();
    pmu.setLongPressRestart();
    pmu.disablePwrOkPinPullLow();
    pmu.disablePwronShutPMIC();
    ESP_LOGI(TAG, "Read back: 0x14 vsys dpm=0x%02x 0x24 voff=0x%02x 0x50 ts=0x%02x 0x63 iterm=0x%02x",
             pmu.readRegister(0x14), pmu.readRegister(0x24), pmu.readRegister(XPOWERS_AXP2101_TS_PIN_CTRL),
             pmu.readRegister(0x63));
    pmu.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
    pmu.clearIrqStatus();
    pmu.enableIRQ(XPOWERS_AXP2101_PKEY_LONG_IRQ | XPOWERS_AXP2101_PKEY_SHORT_IRQ);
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
    xTaskCreatePinnedToCoreWithCaps(power_task, "power", 3072, NULL, PRIO_BODY, NULL, tskNO_AFFINITY, MALLOC_CAP_SPIRAM);
    ESP_LOGI(TAG, "Started");
    return true;
}

static readings_t readings(void) {
    taskENTER_CRITICAL(&readings_lock);
    const readings_t r = now_readings;
    taskEXIT_CRITICAL(&readings_lock);
    return r;
}

void power_describe(char *out, size_t size) {
    out[0] = '\0';
    const readings_t r = readings();
    if (!r.valid) {
        return;
    }
    const bool battery = r.battery, usb = r.usb;
    const int percent = r.percent;
    const unsigned batt_mv = r.batt_mv, vbus_mv = r.vbus_mv, sys_mv = r.sys_mv;
    const xpowers_chg_status_t chg = r.charge;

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

void power_readings(char *out, size_t size) {
    const readings_t r = readings();
    if (!r.valid) {
        snprintf(out, size, "No reading");
        return;
    }
    char temp[16] = "--";
    if (!isnan(r.board_c)) {
        snprintf(temp, sizeof temp, "%.1f\xC2\xB0" "C", (double) r.board_c);
    }
    if (r.battery) {
        snprintf(out, size, "Battery %d%%, %u mV\nUSB %u mV\nSystem %u mV\nBoard %s", r.percent, r.batt_mv, r.vbus_mv,
                 r.sys_mv, temp);
    } else {
        snprintf(out, size, "No battery\nUSB %u mV\nSystem %u mV\nBoard %s", r.vbus_mv, r.sys_mv, temp);
    }
}

const char *const *power_choices(power_setting_t which) {
    return CHOICES[which];
}

int power_get(power_setting_t which) {
    return chosen[which];
}

bool power_set(power_setting_t which, int index) {
    if (index < 0 || index >= count_of(which)) {
        return false;
    }
    chosen[which] = (uint8_t) index;
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, NVS_KEYS[which], (uint8_t) index);
        nvs_commit(h);
        nvs_close(h);
    }
    apply_asked = true;   // the chip at once, on the power task
    return true;
}

void power_reset(void) {
    for (int i = 0; i < POWER_SETTING_COUNT; i++) {
        power_set((power_setting_t) i, DEFAULTS[i]);
    }
}
