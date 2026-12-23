#include "lights.h"

#include <math.h>
#include <stdio.h>

#include "chinese.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "her.h"
#include "keyboard.h"
#include "look.h"
#include "power.h"
#include "questions.h"
#include "standby.h"
#include "talk_view.h"
#include "wifi.h"

#define STEP_MS 50
#define STACK 3072
#define PRIORITY 2

// The colour code: docs/developments_plans/ADR-015-tab5/README.md, "The keyboard's lights". The first that holds shows
#define RED 0xff0000
#define YELLOW 0xffbe00
#define WHITE 0xffffff
#define VIOLET 0x9600ff
#define CYAN 0x00c8ff
#define ORANGE 0xff5000
#define GREEN 0x00ff00
#define DARK 0

typedef enum { STEADY, BLINK_FAST, BLINK, BLINK_SLOW, BREATHE } way_t;

typedef struct {
    const char *says;
    uint32_t colour;
    way_t way;
} light_t;

static light_t left, right;


static light_t hers(void) {
    static question_t q;                // this task's only
    const her_state_t s = her_state();
    if (s == HER_OFF) {
        return (light_t) {"off", DARK, STEADY};
    }
    if (standby_state() == STANDBY_DARK) {
        return (light_t) {"the screen is dark", DARK, STEADY};
    }
    if (s == HER_TROUBLE) {
        return (light_t) {"trouble", RED, STEADY};
    }
    if (questions_first(&q)) {
        return (light_t) {"she asks you", YELLOW, BLINK};
    }
    return s == HER_TALKING || talk_view_saying() ? (light_t) {"talking", WHITE, STEADY}
           : s == HER_THINKING ? (light_t) {"thinking", VIOLET, BREATHE}
           : (light_t) {"ready", look_her_light(), STEADY};
}


static light_t the_tab5s(void) {
    battery_t b;
    const bool known = power_battery(&b);
    if (known && b.draining && b.percent <= 5) {
        return (light_t) {"battery empty", RED, BLINK_FAST};
    }
    if (known && b.draining && b.percent <= 15) {
        return (light_t) {"battery low", RED, BLINK};
    }
    if (standby_state() == STANDBY_DARK) {
        return known && b.charging ? (light_t) {"charging", GREEN, STEADY} : (light_t) {"nothing to say", DARK, STEADY};
    }
    if (!wifi_connected()) {
        return (light_t) {"no Wi-Fi", CYAN, BLINK_SLOW};
    }
    if (chinese_on()) {
        return (light_t) {"Chinese", ORANGE, STEADY};
    }
    if (known && b.charging) {
        return (light_t) {"charging", GREEN, STEADY};
    }
    return (light_t) {"nothing to say", DARK, STEADY};
}


static uint32_t shown(light_t l, int64_t ms) {
    static const int PERIOD[] = {[BLINK_FAST] = 250, [BLINK] = 1000, [BLINK_SLOW] = 2000, [BREATHE] = 2000};
    if (l.way == STEADY) {
        return l.colour;
    }
    const int at = (int) (ms % PERIOD[l.way]);
    if (l.way != BREATHE) {
        return at < PERIOD[l.way] / 2 ? l.colour : DARK;
    }
    const float k = 0.12f + 0.44f * (1 - cosf(6.2832f * at / PERIOD[l.way]));
    return (uint32_t) ((l.colour >> 16) * k) << 16 | (uint32_t) ((l.colour >> 8 & 0xFF) * k) << 8 | (uint32_t) ((l.colour & 0xFF) * k);
}


static void task(void *arg) {
    (void) arg;
    for (;;) {
        left = hers();
        right = the_tab5s();
        const int64_t ms = esp_timer_get_time() / 1000;
        keyboard_lights(shown(left, ms), shown(right, ms));
        vTaskDelay(pdMS_TO_TICKS(STEP_MS));
    }
}


void lights_start(void) {
    xTaskCreate(task, "lights", STACK, NULL, PRIORITY, NULL);
}


void lights_status(char *out, size_t size) {
    const light_t l = left, r = right;
    snprintf(out, size, "{\"left\":\"%s\",\"right\":\"%s\"}", l.says ? l.says : "", r.says ? r.says : "");
}
