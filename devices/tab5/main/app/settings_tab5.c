#include "settings_tab5.h"

#include <stdio.h>
#include <stdlib.h>

#include "firmware.h"
#include "girl.h"
#include "her.h"
#include "loader.h"
#include "location.h"
#include "panel.h"
#include "permission.h"
#include "settings.h"
#include "standby.h"

static const char *const BRIGHTS[] = {"10 %", "20 %", "30 %", "40 %", "50 %", "60 %", "70 %", "80 %", "90 %", "100 %"};

static int bright_choices(char *out, size_t size) { return SETTINGS_LIST(BRIGHTS, out, size); }
static void bright_get(char *out, size_t size) { snprintf(out, size, "%d %%", panel_brightness()); }

static bool bright_set(const char *value, char *err, size_t err_size) {
    const int percent = atoi(value);
    if (percent < 10 || percent > 100) {
        snprintf(err, err_size, "10 to 100 %%");
        return false;
    }
    if (!panel_set_brightness(percent)) {
        snprintf(err, err_size, "could not keep it");
        return false;
    }
    standby_show("its brightness was changed");
    return true;
}

// It has nothing to show, but leads to another place: the page puts its arrow there
static void leads_on(char *out, size_t size) { snprintf(out, size, "%s", ""); }

static bool applications_set(const char *value, char *err, size_t err_size) {
    (void) value, (void) err, (void) err_size;
    loader_ask();
    firmware_restart_soon();
    return true;
}

static bool reset_set(const char *value, char *err, size_t err_size) {
    (void) value, (void) err, (void) err_size;
    her_set_on(true);
    standby_set_off_s(300);
    permission_all_off();
    return panel_set_brightness(PANEL_BRIGHTNESS);
}

static const setting_t OWN[] = {
    {"permission.camera", "Permissions", "Camera", "Pictures from the camera, for her or over the network. Allow once: the next "
     "picture only. Off: she asks you when she wants to look", SETTING_CHOICE, false, permission_choices, permission_camera_get,
     permission_camera_set, NULL},
    {"screen.bright", "Screen", "Brightness", "How bright the screen is", SETTING_CHOICE, false, bright_choices, bright_get,
     bright_set, NULL},
    {"screen.off", "Screen", "Screen off after", "With nobody typing or touching it this long, the screen dims, then goes dark; "
     "she still hears messages, and a key or a touch lights it", SETTING_CHOICE, false, standby_off_choices, standby_off_get,
     standby_off_set, NULL},
    {"tab5.applications", "Tab5", "Applications", "The Tab5's list of applications: the station, or her again", SETTING_ACTION,
     true, NULL, leads_on, applications_set, "Open the list of applications? She is away until you start her again there."},
    {"tab5.version", "Tab5", "Version", "The firmware running", SETTING_STATUS, false, NULL, settings_version, NULL, NULL},
    {"tab5.restart", "Tab5", "Restart", "Starts her again", SETTING_ACTION, true, NULL, NULL, settings_restart, NULL},
    {"tab5.reset", "Tab5", "Reset settings", "Her agent on, the screen at 80 % and off after 5 minutes, no permissions; her engine and character stay",
     SETTING_ACTION, true, NULL, NULL, reset_set, NULL},
};

static const setting_t HERS[] = {{.key = "location", .set = location_go}};

void settings_tab5_start(void) {
    permission_start();
    static const settings_device_t TAB5 = {
        .own = OWN, .own_count = sizeof OWN / sizeof OWN[0], .has_face = girl_there, .put_on_face = girl_change,
        .hers = HERS, .hers_count = sizeof HERS / sizeof HERS[0], .here_page = "Permissions",
    };
    settings_start(&TAB5);
}
