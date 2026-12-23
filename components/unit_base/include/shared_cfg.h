#ifndef SHARED_CFG_H
#define SHARED_CFG_H

// The build-time settings every device shares: memory placement, the network, each task's priority. A device's own are
// in its app_cfg.h, which includes this file.

#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "sdkconfig.h"

// By default memory is allocated in PSRAM
#define HEAPS_CAPS_ALLOC_DEFAULT_FLAGS MALLOC_CAP_SPIRAM
#define HEAPS_CAPS_ATTR EXT_RAM_BSS_ATTR

// The unit's network name, with its number (ADR-009): xiaoman-<n>.local; its set-up access point XIAOMAN_<n>
#define WIFI_HOSTNAME_PREFIX "xiaoman-"
#define WIFI_SETUP_AP_PREFIX "XIAOMAN_"

// The remote control over HTTP
#define REMOTE_HTTP_PORT 80
#define REMOTE_HTTP_STACK 8192

// Each task's priority by how soon it must answer, fixed (ADR-010). Above these: ESP-IDF's own (Wi-Fi, TCP/IP,
// esp_timer, IPC: 18-24), the IMU's poller (8: it empties the IMU's buffer in time) and FreeRTOS's timer task (5,
// CONFIG_FREERTOS_TIMER_TASK_PRIORITY: it carries a touch's interrupt to the screen). LVGL's drawing tasks run with the
// screen (CONFIG_LV_DRAW_THREAD_PRIO 4, LVGL's highest): below it, the screen would wait on what runs above them
#define PRIO_SCREEN 4       // LVGL's task: a finger answered at once (on core 1)
#define CORE_SCREEN 1
#define PRIO_BODY 3         // short and periodic: a fall, a knock, the power button answered soon
#define PRIO_REMOTE 2       // a person or an agent over the network, never before a finger
#define PRIO_HER 1          // her agent: long stretches (her JSON, compaction); everything above cuts in (on core 0)
#define CORE_HER 0
#define PRIO_BACKGROUND 1   // settings written to flash, the firmware's trial

// The log kept for the remote control, in PSRAM
#define LOG_RING_BYTES (64 * 1024)

#endif  // SHARED_CFG_H
