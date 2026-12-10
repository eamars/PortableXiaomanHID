#ifndef APP_CFG_H
#define APP_CFG_H

// The app's build-time settings: memory placement, task sizes, the face's timing.
// The board's pins and panel are in board_cfg.h.

#include "sdkconfig.h"
#include "esp_heap_caps.h"
#include "board_cfg.h"

// By default memory is allocated in PSRAM
#define HEAPS_CAPS_ALLOC_DEFAULT_FLAGS MALLOC_CAP_SPIRAM
#define HEAPS_CAPS_ATTR EXT_RAM_BSS_ATTR

// LVGL's two draw buffers: a band of the screen each, in internal RAM. Drawing into PSRAM was what limited a refresh
#define DISPLAY_DRAW_BUF_BYTES (DISP_V_RES_PIXEL * 48 * 2)
#define DISPLAY_DRAW_BUF_CAPS (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)

// Anti-tearing (display_flush.c): off, so the remote control's /tear_free turns it on for a comparison
#define DISPLAY_TEAR_FREE false

// The screen's brightness at start, in percent: an AMOLED keeps a still picture's ghost longer when bright
#define DISPLAY_BRIGHTNESS_PCT 70

// Landscape: the panel is turned this way by LVGL (the panel's controller cannot rotate). The remote control's
// /rotate turns it the other way for the unit as it is mounted
#define FACE_ROTATION LV_DISPLAY_ROTATION_90
// The screen as the face sees it, turned to landscape
#define FACE_SCREEN_W DISP_V_RES_PIXEL
#define FACE_SCREEN_H DISP_H_RES_PIXEL

// The unit's network name (mDNS: xiaoman.local)
#define WIFI_HOSTNAME "xiaoman"

// The remote control over HTTP
#define REMOTE_HTTP_PORT 80
#define REMOTE_HTTP_STACK 8192

// The log kept for the remote control, in PSRAM
#define LOG_RING_BYTES (64 * 1024)

#endif  // APP_CFG_H
