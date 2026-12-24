#include "her_tab5.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "card.h"
#include "her.h"
#include "location.h"
#include "power.h"
#include "questions.h"
#include "settings.h"
#include "sight.h"
#include "standby.h"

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
    size_t n = (size_t) snprintf(out, size, "You are on the Tab5, a small tablet in one case with its keyboard. You do not feel "
                                 "whether it is moved.");
    if (power_battery(&b) && n < size) {
        snprintf(out + n, size - n, " Its battery is at %d %%%s.", b.percent, b.charging ? " and charging" : "");
    }
}


// Her words are in the box as they come. A dark screen lights for them, but for an answer to somebody's browser (ADR-012)
static void say(const char *words, bool whole, bool from_chat) {
    static bool begun;
    if (!begun && *words != '\0' && !from_chat) {
        standby_show("she spoke");
    }
    begun = !whole && *words != '\0';
}

static bool dark(void) {
    return standby_state() == STANDBY_DARK;
}


static bool go(const char *place, char *err, size_t err_size) {
    return settings_hers("location", place, "you", err, err_size);
}


void her_tab5_start(void) {
    static const her_device_t TAB5 = {
        .storage = STORAGE, .mount = mount, .sensors = sensors, .dress = settings_dress, .say = say, .dark = dark, .earlier = true,
        .places = location_places, .go = go, .where = location_words, .see = sight_see,
    };
    questions_start();
    her_start(&TAB5);
}
