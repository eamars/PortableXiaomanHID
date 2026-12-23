#include "power_menu.h"

#include "display_shape.h"
#include "esp_log.h"
#include "esp_system.h"
#include "over_her.h"
#include "power.h"
#include "settings_view.h"
#include "ui_theme.h"

#define TAG "PowerMenu"

static lv_obj_t *menu, *settings_button, *restart_button, *off_button, *cancel_button;

// Portrait: the four stacked; landscape: two by two, Cancel at the bottom left as the confirmations have it
static void layout(void) {
    static const int32_t portrait_cols[] = {LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
    static const int32_t portrait_rows[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1),
                                            LV_GRID_TEMPLATE_LAST};
    static const int32_t landscape_cols[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
    static const int32_t landscape_rows[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
    const bool portrait = lv_obj_get_height(menu) > lv_obj_get_width(menu);
    if (portrait) {
        lv_obj_set_grid_dsc_array(menu, portrait_cols, portrait_rows);
        lv_obj_set_grid_cell(settings_button, LV_GRID_ALIGN_STRETCH, 0, 1, LV_GRID_ALIGN_STRETCH, 0, 1);
        lv_obj_set_grid_cell(restart_button, LV_GRID_ALIGN_STRETCH, 0, 1, LV_GRID_ALIGN_STRETCH, 1, 1);
        lv_obj_set_grid_cell(off_button, LV_GRID_ALIGN_STRETCH, 0, 1, LV_GRID_ALIGN_STRETCH, 2, 1);
        lv_obj_set_grid_cell(cancel_button, LV_GRID_ALIGN_STRETCH, 0, 1, LV_GRID_ALIGN_STRETCH, 3, 1);
    } else {
        lv_obj_set_grid_dsc_array(menu, landscape_cols, landscape_rows);
        lv_obj_set_grid_cell(settings_button, LV_GRID_ALIGN_STRETCH, 0, 1, LV_GRID_ALIGN_STRETCH, 0, 1);
        lv_obj_set_grid_cell(restart_button, LV_GRID_ALIGN_STRETCH, 1, 1, LV_GRID_ALIGN_STRETCH, 0, 1);
        lv_obj_set_grid_cell(cancel_button, LV_GRID_ALIGN_STRETCH, 0, 1, LV_GRID_ALIGN_STRETCH, 1, 1);
        lv_obj_set_grid_cell(off_button, LV_GRID_ALIGN_STRETCH, 1, 1, LV_GRID_ALIGN_STRETCH, 1, 1);
    }
}

static void size_changed_cb(lv_event_t *e) {
    (void) e;
    layout();
}

static void settings_cb(lv_event_t *e) {
    (void) e;
    power_menu_show(false);
    settings_view_show(true);
}

static void restart_cb(lv_event_t *e) {
    (void) e;
    ESP_LOGI(TAG, "Restart");
    esp_restart();
}

static void off_cb(lv_event_t *e) {
    (void) e;
    ESP_LOGI(TAG, "Power off");
    power_off();   // the power task, which alone talks to the chip
}

static void cancel_cb(lv_event_t *e) {
    (void) e;
    power_menu_show(false);
}

static lv_obj_t *button(const char *text, ui_look_t look, lv_event_cb_t cb) {
    lv_obj_t *b = ui_button_create(menu, look);
    lv_label_set_text(ui_label_create(b, &lv_font_montserrat_28), text);
    lv_obj_add_event_cb(b, cb, LV_EVENT_SHORT_CLICKED, NULL);
    return b;
}

void power_menu_create(lv_obj_t *screen) {
    menu = lv_obj_create(screen);
    lv_obj_remove_style_all(menu);
    lv_obj_set_size(menu, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(menu, UI_COLOUR_BACKGROUND, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(menu, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_pad_all(menu, DISPLAY_MARGIN_PX, LV_PART_MAIN);
    lv_obj_set_style_pad_row(menu, UI_GAP_PX / 2, LV_PART_MAIN);
    lv_obj_set_style_pad_column(menu, UI_GAP_PX / 2, LV_PART_MAIN);
    lv_obj_set_scrollable(menu, false);
    lv_obj_set_clickable(menu, true);   // nothing under it takes a touch: her face is not touched through it
    lv_obj_add_event_cb(menu, size_changed_cb, LV_EVENT_SIZE_CHANGED, NULL);
    settings_button = button("Settings", UI_LOOK_ACTION, settings_cb);
    restart_button = button("Restart", UI_LOOK_NEUTRAL, restart_cb);
    off_button = button("Power off", UI_LOOK_DANGER, off_cb);
    cancel_button = button("Cancel", UI_LOOK_NEUTRAL, cancel_cb);
    layout();
    lv_obj_set_hidden(menu, true);
}

void power_menu_show(bool show) {
    if (menu == NULL) {
        return;
    }
    if (show) {
        layout();
        lv_obj_move_foreground(menu);
    }
    planes_cover_screen(PLANE_MENU, show);     // over all of her face: she composes nothing under it
    lv_obj_set_hidden(menu, !show);
}

bool power_menu_shown(void) {
    return menu != NULL && !lv_obj_is_hidden(menu);
}
