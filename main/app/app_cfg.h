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

// How the screen is turned until the remote control's /rotate sets it (kept in NVS): 0 and 180 are portrait, 90 and
// 270 landscape. LVGL turns the picture (the panel's controller cannot)
#define FACE_ROTATION_DEFAULT 90

// Where the settings pages put their rows and pages (ADR-009, as the Open Weapon Mount Computer): PSRAM
#define HEAPS_CAPS_ALLOC_DEFAULT_FLAGS MALLOC_CAP_SPIRAM
#define HEAPS_CAPS_ATTR EXT_RAM_BSS_ATTR

// The unit's network name, with its number (ADR-009): xiaoman-<n>.local; its set-up access point XIAOMAN_<n>
#define WIFI_HOSTNAME_PREFIX "xiaoman-"
#define WIFI_SETUP_AP_PREFIX "XIAOMAN_"

// The remote control over HTTP
#define REMOTE_HTTP_PORT 80
#define REMOTE_HTTP_STACK 8192

// The log kept for the remote control, in PSRAM
#define LOG_RING_BYTES (64 * 1024)

#endif  // APP_CFG_H
