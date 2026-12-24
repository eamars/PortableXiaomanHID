// From the Open Weapon Mount Computer's planning station, on the same Tab5 (its devices/station/main/services/st_sd_esp.c)

#include "card.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "bsp/m5stack_tab5.h"
#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_ldo_regulator.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "card";

#define TRIES 3
#define BETWEEN_MS 100
#define PINS_LDO 4                      /* the card's pins' supply, as the board support has it */

static void clocks(int n) {
    for (int i = 0; i < n; i++) {
        esp_rom_delay_us(2);
        gpio_set_level(BSP_SD_CLK, 1);
        esp_rom_delay_us(2);
        gpio_set_level(BSP_SD_CLK, 0);
    }
}

/* A restart in the middle of a read leaves the card sending, one data line held low, and the driver waits a second for
 * that line before every command: the card is told to stop and be idle (CMD0) by hand, before the driver has it */
static void card_to_idle(void) {
    static const uint8_t CMD0[] = {0x40, 0, 0, 0, 0, 0x95};
    esp_ldo_channel_handle_t supply;
    const esp_ldo_channel_config_t ldo = {.chan_id = PINS_LDO, .voltage_mv = 3300, .flags.adjustable = true};
    if (esp_ldo_acquire_channel(&ldo, &supply) != ESP_OK) {
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(2));
    const gpio_config_t out = {.pin_bit_mask = 1ULL << BSP_SD_CLK | 1ULL << BSP_SD_CMD, .mode = GPIO_MODE_OUTPUT};
    const gpio_config_t in = {.pin_bit_mask = 1ULL << BSP_SD_D0, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    gpio_set_level(BSP_SD_CLK, 0);
    gpio_set_level(BSP_SD_CMD, 1);
    gpio_config(&out);
    gpio_config(&in);
    esp_rom_delay_us(50);
    const bool sending = gpio_get_level(BSP_SD_D0) == 0;
    clocks(80);
    for (int i = 0; i < 48; i++) {
        gpio_set_level(BSP_SD_CMD, CMD0[i / 8] >> (7 - i % 8) & 1);
        clocks(1);
    }
    gpio_set_level(BSP_SD_CMD, 1);
    clocks(16);
    if (sending) {
        ESP_LOGW(TAG, "left sending by the restart: %s", gpio_get_level(BSP_SD_D0) ? "stopped" : "still sending");
    }
    gpio_reset_pin(BSP_SD_CLK);
    gpio_reset_pin(BSP_SD_CMD);
    gpio_reset_pin(BSP_SD_D0);
    esp_ldo_release_channel(supply);
}

static bool s_mounted;

esp_err_t card_start(void) {
    esp_err_t err = ESP_FAIL;
    for (int i = 0; i < TRIES && err != ESP_OK; i++) {
        if (i) {
            bsp_sdcard_unmount();       /* the last try's supply, still held: with it no other can start */
            vTaskDelay(pdMS_TO_TICKS(BETWEEN_MS));
        }
        const int64_t t0 = esp_timer_get_time();
        card_to_idle();
        err = bsp_sdcard_mount();
        ESP_LOGI(TAG, "try %d: %s, %lld ms", i + 1, esp_err_to_name(err), (esp_timer_get_time() - t0) / 1000);
    }
    s_mounted = err == ESP_OK;
    return err;
}

card_state_t card_state(void) {
    struct stat st;
    return !s_mounted ? CARD_NONE : stat(HER_FOLDER, &st) == 0 && S_ISDIR(st.st_mode) ? CARD_READY : CARD_NOT_HERS;
}

#define READ_PIECE (256 * 1024)
#define READ_ALIGN 128                  /* the cache's line: the card's reads go straight into PSRAM */

static void *read_whole(const char *path, size_t *size, bool *failed) {
    struct stat st;
    const int f = s_mounted ? open(path, O_RDONLY) : -1;
    if (f < 0) {
        return NULL;
    }
    const int64_t t0 = esp_timer_get_time();
    uint8_t *data = fstat(f, &st) == 0 && st.st_size > 0 ?
                    heap_caps_aligned_alloc(READ_ALIGN, (st.st_size + READ_ALIGN - 1) / READ_ALIGN * READ_ALIGN, MALLOC_CAP_SPIRAM) : NULL;
    size_t at = 0;
    while (data != NULL && at < (size_t) st.st_size) {
        const size_t left = (size_t) st.st_size - at;
        const ssize_t n = read(f, data + at, left < READ_PIECE ? left : READ_PIECE);
        if (n <= 0) {
            heap_caps_free(data);
            data = NULL;
            break;
        }
        at += (size_t) n;
    }
    close(f);
    if (data == NULL) {
        ESP_LOGE(TAG, "%s could not be read", path);
        *failed = true;
        return NULL;
    }
    ESP_LOGI(TAG, "%s: %u KB read in %lld ms", path, (unsigned) (at / 1024), (esp_timer_get_time() - t0) / 1000);
    *size = at;
    return data;
}

// A card restarted right after much was written to it can stop answering for longer than the driver waits, and stays
// stopped: brought up again, it reads
void *card_read(const char *path, size_t *size) {
    for (int i = 0; i < TRIES; i++) {
        bool failed = false;
        void *data = read_whole(path, size, &failed);
        if (!failed) {
            return data;
        }
        bsp_sdcard_unmount();
        vTaskDelay(pdMS_TO_TICKS(BETWEEN_MS));
        card_start();
    }
    return NULL;
}

void *card_read_once(const char *path, size_t *size) {
    bool failed;
    return read_whole(path, size, &failed);
}
