#include "crash_report.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "app_cfg.h"
#include "esp_core_dump.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"

#define TAG "CrashReport"

static char report[320] = "null";

static bool crashed(esp_reset_reason_t r) {
    return r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT;
}

void crash_report_read(void) {
    if (!crashed(esp_reset_reason())) {
        snprintf(report, sizeof report, "{\"crashed\":false}");
        return;
    }
    esp_core_dump_summary_t *s = heap_caps_malloc(sizeof *s, HEAPS_CAPS_ALLOC_DEFAULT_FLAGS);
    if (esp_core_dump_image_check() != ESP_OK || s == NULL || esp_core_dump_get_summary(s) != ESP_OK) {
        ESP_LOGW(TAG, "It crashed; no core dump to read");
        snprintf(report, sizeof report, "{\"crashed\":true,\"task\":null}");
        heap_caps_free(s);
        return;
    }
    char bt[16 * 11 + 1] = "";
    size_t n = 0;
    const uint32_t depth = s->exc_bt_info.depth < 16 ? s->exc_bt_info.depth : 16;
    for (uint32_t i = 0; i < depth; i++) {
        n += snprintf(bt + n, sizeof bt - n, "%s0x%08" PRIx32, i ? " " : "", s->exc_bt_info.bt[i]);
    }
    snprintf(report, sizeof report, "{\"crashed\":true,\"task\":\"%.*s\",\"pc\":\"0x%08" PRIx32 "\",\"backtrace\":\"%s%s\"}",
             (int) strnlen(s->exc_task, sizeof s->exc_task), s->exc_task, s->exc_pc, bt,
             s->exc_bt_info.corrupted ? " (corrupted)" : "");
    ESP_LOGW(TAG, "It crashed: %s", report);
    heap_caps_free(s);
}

const char *crash_report_json(void) {
    return report;
}
