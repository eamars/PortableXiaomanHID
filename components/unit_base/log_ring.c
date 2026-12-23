#include "log_ring.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "shared_cfg.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define LOG_LINE_MAX 256
#define FORMAT_WAIT_MS 10

HEAPS_CAPS_ATTR static char ring[LOG_RING_BYTES];
HEAPS_CAPS_ATTR static char line[LOG_LINE_MAX];
static uint32_t written = 0;               // every byte ever put in the ring
static portMUX_TYPE ring_lock = portMUX_INITIALIZER_UNLOCKED;
static SemaphoreHandle_t format_lock = NULL;
static vprintf_like_t console_vprintf = NULL;


static int log_vprintf(const char *fmt, va_list args) {
    va_list copy;
    va_copy(copy, args);
    if (xSemaphoreTake(format_lock, pdMS_TO_TICKS(FORMAT_WAIT_MS)) == pdTRUE) {
        int n = vsnprintf(line, sizeof(line), fmt, copy);
        if (n > 0) {
            if (n >= LOG_LINE_MAX) {
                n = LOG_LINE_MAX - 1;
                line[n - 1] = '\n';
            }
            portENTER_CRITICAL(&ring_lock);
            for (int i = 0; i < n; i++) {
                ring[(written + i) % LOG_RING_BYTES] = line[i];
            }
            written += n;
            portEXIT_CRITICAL(&ring_lock);
        }
        xSemaphoreGive(format_lock);
    }
    va_end(copy);
    return console_vprintf(fmt, args);
}


void log_ring_init(void) {
    format_lock = xSemaphoreCreateMutex();
    console_vprintf = esp_log_set_vprintf(log_vprintf);
}


size_t log_ring_read(uint32_t from, char *buf, size_t size, uint32_t *next, uint32_t *start) {
    portENTER_CRITICAL(&ring_lock);
    const uint32_t oldest = written > LOG_RING_BYTES ? written - LOG_RING_BYTES : 0;
    if (from < oldest || from > written) {
        from = from > written ? written : oldest;
    }
    size_t n = written - from;
    if (n > size) {
        n = size;
    }
    for (size_t i = 0; i < n; i++) {
        buf[i] = ring[(from + i) % LOG_RING_BYTES];
    }
    *next = from + n;
    *start = oldest;
    portEXIT_CRITICAL(&ring_lock);
    return n;
}


uint32_t log_ring_end(void) {
    portENTER_CRITICAL(&ring_lock);
    const uint32_t end = written;
    portEXIT_CRITICAL(&ring_lock);
    return end;
}
