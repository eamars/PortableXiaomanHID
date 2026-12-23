#ifndef POWER_H
#define POWER_H

#include <stdbool.h>
#include <stddef.h>
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

// The PMIC (AXP2101 on the first I2C bus): the battery, the charger, USB power (ADR-004), and the power button and
// power off (ADR-009, as the Open Weapon Mount Computer's PMIC service). Start-up turns on its voltage measurements and
// the button's interrupts, with the Open Weapon Mount Computer's button times (a press of 128 ms starts the unit, a
// hold of 1 s is a long press, 10 s restarts it), the chip set up as that firmware sets it, and the charging
// settings. It powers the unit off cleanly when the battery is low. Its task is the only code that talks to the chip
// once started.

// False when the PMIC does not answer
bool power_start(i2c_master_bus_handle_t bus);

// The power now, in words: the battery's charge and voltage, charging or not, USB power. Empty without a PMIC
void power_describe(char *out, size_t size);
// The battery for a status line: its percent (0-100); 101 on USB power with no battery; -1 with no reading
int power_level(void);
// Called (on the power task) when the power button is held for a second
void power_on_long_press(void (*cb)(void));
// Shut the unit down (on the power task): the button starts it again
void power_off(void);
// Called (on the power task) once before the unit is shut down, by the button or a low battery: her storage's wait
void power_before_off(void (*cb)(void));
// The readings for the Power page, a line each: the battery's charge and voltage, USB, the system supply, the board's
// temperature
void power_readings(char *out, size_t size);

// The charging settings (as the Open Weapon Mount Computer's Power page), kept in NVS and written to the chip at start
// and when changed
typedef enum {
    POWER_USB_LIMIT,        // the current taken from USB, shared by the running unit and the charge
    POWER_CHARGE_CURRENT,
    POWER_CHARGE_VOLTAGE,
    POWER_SETTING_COUNT,
} power_setting_t;
// Its choices' labels, ending with NULL
const char *const *power_choices(power_setting_t which);
int power_get(power_setting_t which);
bool power_set(power_setting_t which, int index);
// Each back to its default
void power_reset(void);

#ifdef __cplusplus
}
#endif

#endif  // POWER_H
