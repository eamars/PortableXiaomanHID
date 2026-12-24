#include "lvgl.h"
#include "shared_cfg.h"

// LVGL's memory in PSRAM (CONFIG_LV_USE_CUSTOM_MALLOC), as in the Open Weapon Mount Computer's firmware

void lv_mem_init(void) {
}

void lv_mem_deinit(void) {
}

void *lv_malloc_core(size_t size) {
    return heap_caps_malloc(size, HEAPS_CAPS_ALLOC_DEFAULT_FLAGS);
}

void *lv_realloc_core(void *p, size_t new_size) {
    return heap_caps_realloc(p, new_size, HEAPS_CAPS_ALLOC_DEFAULT_FLAGS);
}

void lv_free_core(void *p) {
    heap_caps_free(p);
}
