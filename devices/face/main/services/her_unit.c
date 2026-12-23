#include "her_unit.h"

#include <stdio.h>
#include <string.h>

#include "body.h"
#include "esp_littlefs.h"
#include "esp_log.h"
#include "face_view.h"
#include "her.h"
#include "power.h"
#include "settings.h"
#include "speed.h"
#include "standby.h"

#define TAG "Her"
#define STORAGE "/h"
#define PARTITION "harness"


// LittleFS (ADR-010): a small write adds to flash, it does not rewrite 4 KB sectors (FAT on wear levelling erased about
// seven for each, and every erase stops the screen)
static esp_err_t mount(void) {
    const esp_vfs_littlefs_conf_t conf = {
        .base_path = STORAGE,
        .partition_label = PARTITION,
        .format_if_mount_failed = true,
    };
    const esp_err_t ret = esp_vfs_littlefs_register(&conf);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Is the partition table with `" PARTITION "` flashed?");
    }
    return ret;
}


// Less room for the files beside her data and for LittleFS to write a changed block anew before freeing the old
static size_t room(void) {
    size_t total = 0, used = 0;
    if (esp_littlefs_info(PARTITION, &total, &used) != ESP_OK || total < 512 * 1024) {
        return (size_t) -1;
    }
    return total - 256 * 1024;
}


// Her words go to the bubble and light the screen, unless what she answers came from the chat page: whoever typed it
// reads her there (ADR-012). From the chat page with the screen dark, the bubble is left as it is
static void say(const char *words, bool from_chat) {
    if (!from_chat) {
        standby_show("she spoke");
    } else if (standby_state() == STANDBY_DARK) {
        return;
    }
    face_view_say(words);
}


// Her body, then the power
static void sensors(char *out, size_t size) {
    body_describe(out, size);
    const size_t at = strlen(out);
    if (at + 2 < size) {
        out[at] = ' ';
        power_describe(out + at + 1, size - at - 1);
        if (out[at + 1] == '\0') {
            out[at] = '\0';
        }
    }
}


// Through her settings, as the owner's pages do (the settings' task reads flash), said as hers
static bool dress(const char *kind, const char *item, char *err, size_t err_size) {
    char key[24];
    snprintf(key, sizeof key, "wardrobe.%s", kind);
    return settings_set_by(key, item, "you", err, err_size);
}


static void working(bool on) {
    speed_hold(SPEED_HER, on);      // the processor at full speed (ADR-012)
}

static bool dark(void) {
    return standby_state() == STANDBY_DARK;
}


void her_unit_start(void) {
    static const her_device_t UNIT = {
        .storage = STORAGE, .mount = mount, .room = room, .say = say, .sensors = sensors, .dress = dress,
        .working = working, .dark = dark,
    };
    her_start(&UNIT);
}
