#include "her_tab5.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "card.h"
#include "her.h"
#include "her_face.h"
#include "power.h"
#include "questions.h"

#define STORAGE HER_FOLDER "/her"


// The card is up already; without it she does not start: not without her memory, as if she had none
static esp_err_t mount(void) {
    if (card_state() == CARD_NONE) {
        return ESP_ERR_NOT_FOUND;
    }
    struct stat st;
    mkdir(HER_FOLDER, 0777);
    mkdir(STORAGE, 0777);
    return stat(STORAGE, &st) == 0 ? ESP_OK : ESP_FAIL;
}


static void sensors(char *out, size_t size) {
    battery_t b;
    size_t n = (size_t) snprintf(out, size, "You are on the Tab5, a small tablet with a keyboard, standing in its case. It does not feel "
                                 "yet whether it is moved.");
    if (power_battery(&b) && n < size) {
        snprintf(out + n, size - n, " Its battery is at %d %%%s.", b.percent, b.charging ? " and charging" : "");
    }
}


static bool dress(const char *kind, const char *item, char *err, size_t err_size) {
    static const char *const KINDS[WEAR_KINDS] = {[WEAR_OUTFIT] = "outfit", [WEAR_ACCESSORY] = "accessory", [WEAR_MAKEUP] = "makeup"};
    for (int k = 0; k < WEAR_KINDS; k++) {
        if (strcmp(kind, KINDS[k]) == 0) {
            return her_face_wear((wear_kind_t) k, item, "you", err, err_size);
        }
    }
    snprintf(err, err_size, "no such kind");
    return false;
}


void her_tab5_start(void) {
    static const her_device_t TAB5 = {.storage = STORAGE, .mount = mount, .sensors = sensors, .dress = dress, .earlier = true};
    questions_start();
    her_start(&TAB5);
}
