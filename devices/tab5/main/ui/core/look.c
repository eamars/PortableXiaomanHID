#include "look.h"

#include <string.h>

#include "girl.h"

static const struct {
    const char *name;
    uint32_t tag, light;        // the lights as the Open Weapon Mount Computer's skins have them
} GIRLS[] = {
    {"deepseek", 0x3f5fb5, 0x1838ff},
    {"claude", 0xc4603f, 0xff4818},
    {"xiaoman", 0x7a5fb0, 0xff5000},
};

static int girl(void) {
    for (int i = 0; i < (int) (sizeof GIRLS / sizeof GIRLS[0]); i++) {
        if (strcmp(GIRLS[i].name, girl_name()) == 0) {
            return i;
        }
    }
    return 0;
}

lv_color_t look_her_colour(void) {
    return lv_color_hex(GIRLS[girl()].tag);
}

uint32_t look_her_light(void) {
    return GIRLS[girl()].light;
}

void look_cover(plane_t across, plane_t down, int32_t x, int32_t y, int32_t w, int32_t h, int32_t radius) {
    const lv_area_t a = {x + radius, y, x + w - 1 - radius, y + h - 1}, b = {x, y + radius, x + w - 1, y + h - 1 - radius};
    planes_cover(across, &a);
    planes_cover(down, &b);
}
