#pragma once

#include "lvgl.h"
#include "planes.h"

// The Tab5's colours (ADR-015's mockup, make_mockup.py)
#define C_BOX lv_color_hex(0x171a34)
#define C_BOX_EDGE lv_color_hex(0x454859)
#define C_TEXT lv_color_hex(0xf3f1f8)
#define C_YOU lv_color_hex(0xb5653f)
#define C_YOU_TEXT lv_color_hex(0xffb98a)
#define C_HER_TEXT lv_color_hex(0xa9bdf5)
#define C_LINE lv_color_hex(0xfaf8ff)
#define C_LINE_TEXT lv_color_hex(0x23243d)
#define C_HINT lv_color_hex(0x77768c)
#define C_CURSOR lv_color_hex(0x3f5fb5)
#define C_WARNING lv_color_hex(0xc23b3b)
#define C_CAMERA lv_color_hex(0x30d158)
#define C_SIGN_OFF lv_color_hex(0xdedbea)
#define C_ROW lv_color_hex(0x262b52)         // a row of the settings a finger or the arrows are on, and a button
#define C_ROW_EDGE lv_color_hex(0x292c44)
#define C_THINKING lv_color_hex(0xa9a6c2)
#define C_THINKING_EDGE lv_color_hex(0x5d5b80)
#define C_TOOL lv_color_hex(0x8fd6cf)
#define C_NOTE lv_color_hex(0x8a88a3)
#define C_DIM 0x0e1024          // what lies over the screen under the history
#define DIM_SHARE 232           // of 255

// The girl's own colour: her name's tag, and her light on the keyboard (ADR-015), a stronger one
lv_color_t look_her_colour(void);
uint32_t look_her_light(void);

// What is over her on the Tab5, each a plane (planes.h)
enum { PLANE_BOX, PLANE_BOX_SIDES, PLANE_LINE, PLANE_LINE_SIDES, PLANE_SETTINGS, PLANE_SETTINGS_SIDES, PLANE_HISTORY };

// A rounded shape hides her everywhere but at its corners: two rectangles, each a plane
void look_cover(plane_t across, plane_t down, int32_t x, int32_t y, int32_t w, int32_t h, int32_t radius);
