#include "crash_report.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "shared_cfg.h"
#include "esp_core_dump.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"

#define TAG "CrashReport"

static char report[320] = "null";

static bool crashed(esp_reset_reason_t r) {
    return r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT;
}

#define DEPTH_MAX 16

#if __riscv
extern const uint8_t _instruction_reserved_start, _instruction_reserved_end, _iram_text_start, _iram_text_end;

static bool is_code(uint32_t at) {
    return (at >= (uint32_t) &_instruction_reserved_start && at < (uint32_t) &_instruction_reserved_end) ||
           (at >= (uint32_t) &_iram_text_start && at < (uint32_t) &_iram_text_end);
}
#endif

// The calls that led to the crash, the innermost first. RISC-V keeps no chain of frames: there it is where it crashed,
// its caller, then every address of code on the stack, among which the path is, in order (as the Open Weapon Mount
// Computer's crash_report.c)
static uint32_t call_path(const esp_core_dump_summary_t *s, uint32_t path[DEPTH_MAX], bool *corrupted) {
    uint32_t n = 0;
    *corrupted = false;
#if __riscv
    const esp_core_dump_bt_info_t *stack = &s->exc_bt_info;
    path[n++] = s->exc_pc;
    if (is_code(s->ex_info.ra)) {
        path[n++] = s->ex_info.ra;
    }
    for (uint32_t at = 0; at + 4 <= stack->dump_size && at + 4 <= sizeof stack->stackdump && n < DEPTH_MAX; at += 4) {
        uint32_t word;
        memcpy(&word, stack->stackdump + at, sizeof word);
        if (is_code(word) && word != path[n - 1]) {
            path[n++] = word;
        }
    }
#else
    for (; n < s->exc_bt_info.depth && n < DEPTH_MAX; n++) {
        path[n] = s->exc_bt_info.bt[n];
    }
    *corrupted = s->exc_bt_info.corrupted;
#endif
    return n;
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
    char bt[DEPTH_MAX * 11 + 1] = "";
    uint32_t path[DEPTH_MAX];
    bool corrupted;
    const uint32_t depth = call_path(s, path, &corrupted);
    size_t n = 0;
    for (uint32_t i = 0; i < depth; i++) {
        n += snprintf(bt + n, sizeof bt - n, "%s0x%08" PRIx32, i ? " " : "", path[i]);
    }
    snprintf(report, sizeof report, "{\"crashed\":true,\"task\":\"%.*s\",\"pc\":\"0x%08" PRIx32 "\",\"backtrace\":\"%s%s\"}",
             (int) strnlen(s->exc_task, sizeof s->exc_task), s->exc_task, s->exc_pc, bt,
             corrupted ? " (corrupted)" : "");
    ESP_LOGW(TAG, "It crashed: %s", report);
    heap_caps_free(s);
}

const char *crash_report_json(void) {
    return report;
}
