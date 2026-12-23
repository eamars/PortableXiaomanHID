#include "settings_unit.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "body.h"
#include "face_view.h"
#include "her.h"
#include "lvgl_display.h"
#include "power.h"
#include "settings.h"
#include "standby.h"

// ------------------------------------------------------------------------------------------------ screen
static const char *const BRIGHTS[] = {"30 %", "40 %", "50 %", "60 %", "70 %", "80 %", "90 %", "100 %"};

static int bright_choices(char *out, size_t size) { return SETTINGS_LIST(BRIGHTS, out, size); }

static void bright_get(char *out, size_t size) { snprintf(out, size, "%u %%", (unsigned) display_brightness()); }

static bool bright_set(const char *value, char *err, size_t err_size) {
    const int pct = atoi(value);
    if (pct < 30 || pct > 100) {
        snprintf(err, err_size, "30 to 100 %%");
        return false;
    }
    face_view_brightness((uint8_t) pct);
    standby_show("its brightness was changed");
    return true;
}

// The screen dark after this long with nobody with her (ADR-012)
static const struct { const char *name; int32_t seconds; } OFFS[] = {
    {"Never", 0}, {"1 minute", 60}, {"2 minutes", 120}, {"5 minutes", 300}, {"10 minutes", 600},
    {"30 minutes", 1800}, {"1 hour", 3600},
};
#define N_OFFS (sizeof OFFS / sizeof OFFS[0])

static int off_choices(char *out, size_t size) { return SETTINGS_NAMES(OFFS, out, size); }

static void off_get(char *out, size_t size) {
    const int32_t s = standby_off_s();
    for (size_t i = 0; i < N_OFFS; i++) {
        if (OFFS[i].seconds == s) {
            snprintf(out, size, "%s", OFFS[i].name);
            return;
        }
    }
    snprintf(out, size, "%ld seconds", (long) s);
}

static bool off_set(const char *v, char *err, size_t n) {
    for (size_t i = 0; i < N_OFFS; i++) {
        if (!strcmp(v, OFFS[i].name)) {
            if (!standby_set_off_s(OFFS[i].seconds)) {
                snprintf(err, n, "could not keep it");
                return false;
            }
            return true;
        }
    }
    snprintf(err, n, "one of the times offered");
    return false;
}

static const char *const TURNS[] = {"With gravity", "Portrait", "Landscape", "Portrait, upside down",
                                    "Landscape, upside down"};
static const int TURN_DEG[] = {-1, 0, 90, 180, 270};

static int turn_choices(char *out, size_t size) { return SETTINGS_LIST(TURNS, out, size); }

static void turn_get(char *out, size_t size) {
    if (body_auto_rotating()) {
        snprintf(out, size, "%s", TURNS[0]);
        return;
    }
    const int deg = face_view_rotation();
    for (size_t i = 1; i < sizeof TURNS / sizeof TURNS[0]; i++) {
        if (TURN_DEG[i] == deg) {
            snprintf(out, size, "%s", TURNS[i]);
            return;
        }
    }
    snprintf(out, size, "%d degrees", deg);
}

static bool turn_set(const char *value, char *err, size_t err_size) {
    for (size_t i = 0; i < sizeof TURNS / sizeof TURNS[0]; i++) {
        if (!strcmp(value, TURNS[i])) {
            if (TURN_DEG[i] < 0) {
                body_auto_rotate(true);
            } else {
                body_auto_rotate(false);
                face_view_rotate(TURN_DEG[i]);
            }
            standby_show("its turning was changed");
            return true;
        }
    }
    snprintf(err, err_size, "one of the listed ways");
    return false;
}

// ------------------------------------------------------------------------------------------------ power
static void readings_get(char *out, size_t size) { power_readings(out, size); }

static int power_choices_of(power_setting_t which, char *out, size_t size) {
    const char *const *c = power_choices(which);
    size_t n = 0;
    while (c[n] != NULL) {
        n++;
    }
    return settings_names(c, sizeof c[0], n, out, size);
}

static bool power_set_label(power_setting_t which, const char *value, char *err, size_t err_size) {
    const char *const *c = power_choices(which);
    for (int i = 0; c[i] != NULL; i++) {
        if (!strcmp(c[i], value)) {
            return power_set(which, i);
        }
    }
    snprintf(err, err_size, "not one of its choices");
    return false;
}

#define POWER_CHOICE(name, which)                                                                                  \
    static int name##_choices(char *out, size_t size) { return power_choices_of(which, out, size); }              \
    static void name##_get(char *out, size_t size) { snprintf(out, size, "%s", power_choices(which)[power_get(which)]); } \
    static bool name##_set(const char *value, char *err, size_t err_size) {                                        \
        return power_set_label(which, value, err, err_size);                                                       \
    }
POWER_CHOICE(usb_limit, POWER_USB_LIMIT)
POWER_CHOICE(charge_current, POWER_CHARGE_CURRENT)
POWER_CHOICE(charge_voltage, POWER_CHARGE_VOLTAGE)

static bool power_reset_set(const char *value, char *err, size_t err_size) {
    (void) value, (void) err, (void) err_size;
    power_reset();
    return true;
}

static bool reset_set(const char *value, char *err, size_t err_size) {
    (void) value, (void) err, (void) err_size;
    her_set_on(true);
    body_auto_rotate(true);
    standby_set_off_s(300);
    return true;
}

// ------------------------------------------------------------------------------------------------ the table
static const setting_t OWN[] = {
    {"screen.turn", "Screen", "Turning", "With gravity, it stays upright as she is turned; or fixed one way",
     SETTING_CHOICE, false, turn_choices, turn_get, turn_set, NULL},
    {"screen.bright", "Screen", "Brightness", "How bright the screen is", SETTING_CHOICE, false, bright_choices,
     bright_get, bright_set, NULL},
    {"screen.off", "Screen", "Screen off after", "With nobody touching or moving her this long, the screen dims, then "
     "goes dark; she still hears messages, and a touch, the button or picking her up lights it", SETTING_CHOICE, false,
     off_choices, off_get, off_set, NULL},
    {"power.readings", "Power", "", "The battery, USB and system supply, and the board's temperature",
     SETTING_STATUS, false, NULL, readings_get, NULL, NULL},
    {"power.usb_limit", "Power", "USB current limit", "What it takes from USB, for itself and the charge", SETTING_CHOICE,
     true, usb_limit_choices, usb_limit_get, usb_limit_set,
     "USB limit %s? Too low, it may not charge; too high can overload a weak port."},
    {"power.charge_current", "Power", "Charge current", "The battery's charging current", SETTING_CHOICE, true,
     charge_current_choices, charge_current_get, charge_current_set,
     "Charge at %s? More than the cell is made for can damage it."},
    {"power.charge_voltage", "Power", "Charge voltage", "What the battery is charged to", SETTING_CHOICE, true,
     charge_voltage_choices, charge_voltage_get, charge_voltage_set,
     "Charge to %s? Only for a cell made for it: more can damage it."},
    {"power.reset", "Power", "Reset Power", "Charging back to its defaults: 1000 mA from USB, 500 mA to 4.2 V",
     SETTING_ACTION, true, NULL, NULL, power_reset_set, NULL},
    {"unit.version", "Unit", "Version", "The firmware running", SETTING_STATUS, false, NULL, settings_version, NULL, NULL},
    {"unit.restart", "Unit", "Restart", "Starts the unit again", SETTING_ACTION, true, NULL, NULL, settings_restart, NULL},
    {"unit.reset", "Unit", "Reset settings", "Her agent on, the screen turning with gravity and off after 5 minutes; her engine and "
     "character stay", SETTING_ACTION, true, NULL, NULL, reset_set, NULL},
};

void settings_unit_start(void) {
    static const settings_device_t UNIT = {.own = OWN, .own_count = sizeof OWN / sizeof OWN[0]};
    settings_start(&UNIT);
}
