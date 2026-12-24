#ifndef APP_CFG_H
#define APP_CFG_H

// The unit's build-time settings: its display, its face. What every device builds with is in shared_cfg.h
// (components/unit_base); the board's pins and panel are in board_cfg.h.

#include "sdkconfig.h"
#include "esp_heap_caps.h"
#include "board_cfg.h"
#include "shared_cfg.h"

// LVGL's two draw buffers: a band of the screen each, in internal RAM. Drawing into PSRAM was what limited a refresh
#define DISPLAY_DRAW_BUF_BYTES (DISP_V_RES_PIXEL * 48 * 2)
#define DISPLAY_DRAW_BUF_CAPS (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)

// Anti-tearing (display_flush.c): off, so the remote control's /tear_free turns it on for a comparison
#define DISPLAY_TEAR_FREE false

// The screen's brightness at start, in percent: an AMOLED keeps a still picture's ghost longer when bright
#define DISPLAY_BRIGHTNESS_PCT 70

// The panel's own fade (its dimming switch, which has no speed to set): waited at brightness 0 before the panel goes
// dark, her face still moving (ADR-014)
#define DISPLAY_FADE_MS 1500

// How the screen is turned until the remote control's /rotate sets it (kept in NVS): 0 and 180 are portrait, 90 and
// 270 landscape. LVGL turns the picture (the panel's controller cannot)
#define FACE_ROTATION_DEFAULT 90
// PSRAM her face pack leaves to the rest of the firmware when it is copied there (face_pack.c): measured on the unit
#define FACE_PSRAM_LEFT (768 * 1024)

#endif  // APP_CFG_H
