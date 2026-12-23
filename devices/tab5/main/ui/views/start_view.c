#include "start_view.h"

#include <stdio.h>
#include <string.h>

#include "card.h"
#include "esp_system.h"
#include "keyboard.h"
#include "loader.h"
#include "lvgl.h"
#include "radio.h"
#include "wifi.h"

#define LOOK_EVERY_MS 500
#define KEYS_EVERY_MS 15
#define TYPED_MAX 120

static lv_obj_t *card_line, *keyboard_line, *network_line, *typed_line, *code;
static char typed[TYPED_MAX + 1];


// Set only when it changes, so a line that stays the same is not drawn again
static void say(lv_obj_t *label, const char *text) {
    if (strcmp(lv_label_get_text(label), text)) {
        lv_label_set_text(label, text);
    }
}


static void look(lv_timer_t *timer) {
    (void) timer;
    static const char *const CARD[] = {
        [CARD_NONE] = "No SD card. Her pictures and her memory are on it.",
        [CARD_NOT_HERS] = "This SD card has no xiaoman folder. Her pictures and her memory go there.",
        [CARD_READY] = "SD card: ready",
    };
    char line[160], address[24];
    say(card_line, CARD[card_state()]);
    say(keyboard_line, keyboard_present() ? "Keyboard: on" : "Keyboard: not there");
    const bool set_up = wifi_setting_up();
    if (set_up) {
        snprintf(line, sizeof line, "Wi-Fi: scan the code with the ESP SoftAP Prov app");
    } else if (wifi_connected()) {
        wifi_address(address, sizeof address);
        snprintf(line, sizeof line, "Wi-Fi: http://%s.local (%s)", wifi_name(), address);
    } else {
        snprintf(line, sizeof line, "Wi-Fi: not connected; the radio %s", radio_state());
    }
    say(network_line, line);
    if (set_up && lv_obj_has_flag(code, LV_OBJ_FLAG_HIDDEN)) {
        wifi_setup_code(line, sizeof line);
        lv_qrcode_update(code, line, strlen(line));
    }
    lv_obj_set_flag(code, LV_OBJ_FLAG_HIDDEN, !set_up);
}


static void take_keys(lv_timer_t *timer) {
    (void) timer;
    uint32_t key;
    bool changed = false;
    while (keyboard_next(&key)) {
        key &= ~KEY_HELD;
        size_t n = strlen(typed);
        if (key == LV_KEY_BACKSPACE && n > 0) {
            typed[n - 1] = '\0';
        } else if (key == LV_KEY_ENTER || key == LV_KEY_ESC) {
            typed[0] = '\0';
        } else if (key >= ' ' && key < 127 && n < TYPED_MAX) {
            typed[n] = (char) key;
            typed[n + 1] = '\0';
        }
        changed = true;
    }
    if (changed) {
        char line[TYPED_MAX + 16];
        snprintf(line, sizeof line, "Typed: %s", typed);
        say(typed_line, line);
    }
}


static void open_applications(lv_event_t *e) {
    (void) e;
    loader_ask();
    esp_restart();
}


static lv_obj_t *add_line(int y, const char *text) {
    lv_obj_t *l = lv_label_create(lv_screen_active());
    lv_obj_set_style_text_font(l, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(0xE8ECF4), 0);
    lv_obj_set_pos(l, 60, y);
    lv_label_set_text(l, text);
    return l;
}


void start_view_create(void) {
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x10141F), 0);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *title = add_line(56, "XiaomanHID");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_40, 0);
    card_line = add_line(170, "");
    keyboard_line = add_line(230, "");
    network_line = add_line(290, "");
    typed_line = add_line(350, "Typed:");

    lv_obj_t *button = lv_button_create(screen);
    lv_obj_set_pos(button, 60, 580);
    lv_obj_set_size(button, 280, 84);
    lv_obj_add_event_cb(button, open_applications, LV_EVENT_CLICKED, NULL);
    lv_obj_t *label = lv_label_create(button);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_28, 0);
    lv_label_set_text(label, "Applications");
    lv_obj_center(label);

    code = lv_qrcode_create(screen);
    lv_qrcode_set_size(code, 260);
    lv_obj_set_style_border_width(code, 16, 0);
    lv_obj_set_style_border_color(code, lv_color_white(), 0);
    lv_obj_align(code, LV_ALIGN_BOTTOM_RIGHT, -60, -56);
    lv_obj_add_flag(code, LV_OBJ_FLAG_HIDDEN);

    look(NULL);
    lv_timer_create(look, LOOK_EVERY_MS, NULL);
    lv_timer_create(take_keys, KEYS_EVERY_MS, NULL);
}
