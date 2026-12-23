#ifndef LVGL_DISPLAY_H_
#define LVGL_DISPLAY_H_

#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"
#include "esp_lcd_types.h"
#include "lvgl.h"

// Bring up the panel, the touch screen, the LVGL port and the display (two full-frame buffers, partial redraws,
// the flush of display_flush.c), and start counting what each refresh costs
esp_err_t lvgl_display_init(i2c_master_bus_handle_t tp_i2c_handle, lv_display_t **disp);

// What the display did since the previous call: refreshes (a refresh redraws every area changed since the one before),
// how long they took from start to their last pixel sent, and how much of the screen they sent
typedef struct {
    uint32_t window_ms;
    uint32_t refreshes;
    uint32_t refresh_avg_us;    // start of the refresh to the end of its last flush call
    uint32_t refresh_max_us;
    uint32_t render_avg_us;     // LVGL drawing, per area drawn
    uint32_t render_max_us;
    uint64_t flushed_px;        // pixels sent to the panel
    uint32_t flushed_max_px;    // the most pixels one refresh sent
    uint32_t full_flushes;      // refreshes that sent the whole screen
    // How soon the screen answers a finger (ADR-010), from the moment the finger came (the touch chip's interrupt)
    uint32_t touch_reads;       // touches read
    uint32_t touch_wait_avg_us; // until the screen's task read it
    uint32_t touch_wait_max_us;
    uint32_t answers;           // presses followed by a refresh that drew
    uint32_t answer_avg_us;     // the press to the end of that refresh
    uint32_t answer_max_us;
    uint32_t unanswered;        // presses with no refresh that drew within 500 ms
    uint32_t stretch_max_us;    // the longest the screen's task was kept from its 10 ms heartbeat, beyond it
    uint32_t long_stretches;    // stretches over 20 ms
    uint32_t flush_calls;       // LVGL's flush callbacks (a refresh sends its areas in pieces of the draw buffer)
    uint32_t flush_call_us;     // in all of them, together
    uint32_t flush_wait_us;     // LVGL waiting for a piece to be sent before it reuses its buffer, together
} display_stats_t;

void display_stats_take(display_stats_t *stats);

// An input whose reads are timed (the remote control's finger; the touch screen's is already); under LVGL's lock
void display_probe_indev(lv_indev_t *indev);
// A finger came or moved on that input now (safe in an interrupt)
void display_probe_touched(lv_indev_t *indev);
// What every such input reads passes this gate, on the screen's task: given whether the finger is down and the
// input's own flag (false at start), it says whether LVGL must see the finger lifted for this read (standby.c)
typedef bool (*display_input_gate_t)(bool pressed, bool *held);
void display_input_gate(display_input_gate_t gate);

extern esp_lcd_panel_io_handle_t io_handle;

// The screen's brightness, in percent (30 to 100), kept in NVS (ADR-011); storing it does not light the panel
uint8_t display_brightness(void);
bool display_brightness_keep(uint8_t pct);

// The panel asleep and nothing drawn (true), or lit and drawn again: on the screen's task (standby.c, ADR-012)
void display_dark(bool dark);

#endif  // LVGL_DISPLAY_H_
