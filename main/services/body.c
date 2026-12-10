// Her body: the IMU's reports into her face, her sleep, the screen's rotation, and news for her harness (ADR-004)
#include "body.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "bno085.h"
#include "board_cfg.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "face_view.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"

static const char *TAG = "Body";

#define TICK_MS 10
#define MOTION_US 10000             // motion and gravity: 100 reports a second
#define STILL_US 200000             // the chip's stillness: 5 a second
#define G 9.80665f

// The sensor's axes on this board (gravity reads up). Its +Y is up with the screen upright at rotation 0 (the OWMC
// firmware's measurement). Measured here (ADR-004 progress): leaning back on a desk at rotation 270, it read
// (-6.1, -0.1, -7.8), so its +Z points into the screen (Z_OUT -1) and her up at 270 is its -X (Z_OUT × TURN +1)
#define Z_OUT -1
#define TURN -1

#define FACE_DOWN_G 0.85f           // of gravity along the screen's normal, into the table
#define ASLEEP_AFTER_MS 1000        // face down and still this long: asleep
#define AWAKE_AFTER_MS 300          // not face down this long: awake
#define TURN_OFF_DEG 60.f           // held this far from the screen's way ...
#define TURN_AFTER_MS 1000          // ... this long, and the screen turns
#define TURN_MIN_G 0.5f             // only while the screen is not near flat: its plane holds this much of gravity
#define TOUCH_NOT_KNOCK_MS 300      // a tap this close to a touch on the screen was the finger, not a knock
#define POSE_HOLD_MS 1000           // lying flat or upright this long before it counts (ADR-005)
#define ACTIVITY_HOLD_MS 10000      // carried or riding this long before it counts, and not, before it ends
#define ACTIVITY_US 1000000         // the activity classifier: a report a second
#define ACTIVITY_STATES ((1 << PAC_IN_VEHICLE) | (1 << PAC_ON_BICYCLE) | (1 << PAC_ON_FOOT) | (1 << PAC_STILL) | \
                         (1 << PAC_WALKING) | (1 << PAC_RUNNING))
#define EVENTS_KEPT 12
#define NVS_NAMESPACE "body"
#define NVS_AUTO "auto_rotate"

static bno085_i2c_ctx_t imu;
static portMUX_TYPE events_lock = portMUX_INITIALIZER_UNLOCKED;   // the events: written here, taken by her task
static bool auto_rotate = true;

// What happened to her, for her next event turn (ADR-005)
static struct {
    time_t at;
    char what[72];
} events[EVENTS_KEPT];
static unsigned event_count;
static void (*on_event)(void);

typedef enum { POSE_UNKNOWN, POSE_UPRIGHT, POSE_FLAT, POSE_FACE_DOWN } pose_t;
typedef enum { ACT_NONE, ACT_ON_FOOT, ACT_WALKING, ACT_RUNNING, ACT_VEHICLE, ACT_BICYCLE } activity_t;

static struct {
    float g[3];                     // gravity as the sensor reads it (m/s², pointing up)
    uint8_t still;                  // the chip's class: 0 unknown, 1 on a table, 2 stationary, 3 stable, 4 moving
    bool asleep;
    int64_t asleep_since_ms, face_down_since_ms, up_since_ms, off_since_ms;
    int on_table;                   // the classifier last said on a table (1) or moving (0); -1 not yet
    pose_t pose, pose_seen;         // as counted, and as seen since pose_since_ms
    int64_t pose_since_ms;
    activity_t activity, activity_seen;
    int64_t activity_since_ms;
    // Since start, for the status
    unsigned all_knocks, all_shakes, all_pickups;
} b = {.on_table = -1};

static int64_t now_ms(void) {
    return esp_timer_get_time() / 1000;
}


// Something happened to her: kept for her next event turn, and her service is told
static void event(const char *fmt, ...) {
    char what[72];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(what, sizeof what, fmt, ap);
    va_end(ap);
    taskENTER_CRITICAL(&events_lock);
    if (event_count == EVENTS_KEPT) {
        memmove(&events[0], &events[1], sizeof events[0] * (EVENTS_KEPT - 1));
        event_count--;
    }
    events[event_count].at = time(NULL);
    memcpy(events[event_count].what, what, sizeof what);
    event_count++;
    taskEXIT_CRITICAL(&events_lock);
    ESP_LOGI(TAG, "{\"event\":\"%s\"}", what);
    if (on_event != NULL) {
        on_event();
    }
}


void body_test_event(const char *what) {
    event("%s", what);
}


void body_on_event(void (*fn)(void)) {
    on_event = fn;
}


bool body_take_events(char *out, size_t size) {
    typeof(events) taken;
    taskENTER_CRITICAL(&events_lock);
    const unsigned n = event_count;
    memcpy(taken, events, sizeof events[0] * n);
    event_count = 0;
    taskEXIT_CRITICAL(&events_lock);
    if (n == 0) {
        return false;
    }
    size_t at = (size_t) snprintf(out, size, "[device] Something happened to the device you live on:");
    for (unsigned i = 0; i < n && at < size; i++) {
        struct tm t;
        localtime_r(&taken[i].at, &t);
        at += (size_t) snprintf(out + at, size - at, "%s at %02d:%02d you were %s", i ? ";" : "", t.tm_hour, t.tm_min,
                                taken[i].what);
    }
    if (at < size) {
        snprintf(out + at, size - at, ".");
    }
    return true;
}


// The screen's up and right in the sensor's frame, for the rotation she is drawn at
static void screen_axes(int deg, float up[2], float right[2]) {
    const float a = -(float) (Z_OUT * TURN * deg) * (float) M_PI / 180.f;
    up[0] = -sinf(a);
    up[1] = cosf(a);
    right[0] = Z_OUT * cosf(a);
    right[1] = Z_OUT * sinf(a);
}


static void load_auto(void) {
    nvs_handle_t h;
    uint8_t on = 1;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, NVS_AUTO, &on);
        nvs_close(h);
    }
    auto_rotate = on != 0;
}


void body_auto_rotate(bool on) {
    auto_rotate = on;
    b.off_since_ms = 0;
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, NVS_AUTO, on ? 1 : 0);
        nvs_commit(h);
        nvs_close(h);
    }
}


// Asleep face down and still; awake once lifted
static void sleep_tick(int64_t now) {
    const bool face_down = Z_OUT * b.g[2] < -FACE_DOWN_G * G;
    const bool still = b.still == 1 || b.still == 2;
    if (!b.asleep) {
        b.face_down_since_ms = face_down && still ? (b.face_down_since_ms ? b.face_down_since_ms : now) : 0;
        if (b.face_down_since_ms && now - b.face_down_since_ms >= ASLEEP_AFTER_MS) {
            b.asleep = true;
            b.asleep_since_ms = now;
            b.up_since_ms = 0;
            ESP_LOGI(TAG, "{\"asleep\":true}");
            face_view_sleep(true);
            event("laid face down, and you fell asleep");
        }
        return;
    }
    b.up_since_ms = face_down ? 0 : (b.up_since_ms ? b.up_since_ms : now);
    if (b.up_since_ms && now - b.up_since_ms >= AWAKE_AFTER_MS) {
        b.asleep = false;
        b.face_down_since_ms = 0;
        const int64_t slept_min = (now - b.asleep_since_ms) / 60000;
        face_view_sleep(false);
        if (slept_min >= 1) {
            event("lifted after %lld minute%s asleep, and you woke", (long long) slept_min, slept_min > 1 ? "s" : "");
        } else {
            event("lifted again, and you woke");
        }
    }
}


// The screen follows gravity once held well away from its way for a moment
static void rotate_tick(int64_t now) {
    const float in_plane = hypotf(b.g[0], b.g[1]);
    if (!auto_rotate || b.asleep || in_plane < TURN_MIN_G * G) {
        b.off_since_ms = 0;
        return;
    }
    const int deg = face_view_rotation();
    float up[2], right[2];
    screen_axes(deg, up, right);
    const float off = acosf(fmaxf(-1.f, fminf(1.f, (b.g[0] * up[0] + b.g[1] * up[1]) / in_plane))) * 180.f / (float) M_PI;
    if (off < TURN_OFF_DEG) {
        b.off_since_ms = 0;
        return;
    }
    if (b.off_since_ms == 0) {
        b.off_since_ms = now;
        return;
    }
    if (now - b.off_since_ms < TURN_AFTER_MS) {
        return;
    }
    int best = deg;
    float best_dot = -2;
    for (int d = 0; d < 360; d += 90) {
        screen_axes(d, up, right);
        const float dot = b.g[0] * up[0] + b.g[1] * up[1];
        if (dot > best_dot) {
            best_dot = dot;
            best = d;
        }
    }
    b.off_since_ms = 0;
    if (best != deg) {
        ESP_LOGI(TAG, "{\"rotate\":%d}", best);
        face_view_rotate(best);
    }
}


// Laid down flat and sat up again, from gravity, once held a moment; face down is her sleep (sleep_tick)
static void pose_tick(int64_t now) {
    const float g = sqrtf(b.g[0] * b.g[0] + b.g[1] * b.g[1] + b.g[2] * b.g[2]);
    if (g < 1.f) {
        return;
    }
    const float facing = Z_OUT * b.g[2] / g;   // 1: the screen faces straight up
    const pose_t seen = facing > FACE_DOWN_G ? POSE_FLAT : facing < -FACE_DOWN_G ? POSE_FACE_DOWN
                      : fabsf(facing) < 0.6f ? POSE_UPRIGHT : b.pose_seen;   // in between: as it was
    if (seen != b.pose_seen) {
        b.pose_seen = seen;
        b.pose_since_ms = now;
        return;
    }
    if (seen == b.pose || now - b.pose_since_ms < POSE_HOLD_MS) {
        return;
    }
    if (b.pose == POSE_UPRIGHT && seen == POSE_FLAT) {
        event("laid down flat, your screen up");
    } else if (b.pose == POSE_FLAT && seen == POSE_UPRIGHT) {
        event("sat up again");
    }
    b.pose = seen;
}


// Carried and riding, from the activity classifier's most likely state, once held a while
static void activity_report(int64_t now, uint8_t state) {
    const activity_t seen = state == PAC_WALKING ? ACT_WALKING : state == PAC_RUNNING ? ACT_RUNNING
                          : state == PAC_ON_FOOT ? ACT_ON_FOOT : state == PAC_IN_VEHICLE ? ACT_VEHICLE
                          : state == PAC_ON_BICYCLE ? ACT_BICYCLE : ACT_NONE;
    if (seen != b.activity_seen) {
        b.activity_seen = seen;
        b.activity_since_ms = now;
        return;
    }
    if (seen == b.activity || now - b.activity_since_ms < ACTIVITY_HOLD_MS) {
        return;
    }
    static const char *const STARTS[] = {"", "carried by someone on foot", "carried by someone walking",
                                         "carried by someone running", "taken along in a vehicle",
                                         "taken along on a bicycle"};
    static const char *const ENDS[] = {"", "no longer carried", "no longer carried", "no longer carried",
                                       "out of the vehicle", "off the bicycle"};
    const bool carried_before = b.activity >= ACT_ON_FOOT && b.activity <= ACT_RUNNING;
    const bool carried_now = seen >= ACT_ON_FOOT && seen <= ACT_RUNNING;
    if (seen != ACT_NONE && !(carried_before && carried_now && seen == ACT_ON_FOOT)) {
        event("%s", STARTS[seen]);          // on foot after walking says nothing new
    } else if (seen == ACT_NONE) {
        event("%s", ENDS[b.activity]);
    }
    b.activity = seen;
}


typedef struct {
    bool seen, fired;
    uint16_t flags;
} detector_t;

static void detector_report(detector_t *d, uint16_t flags) {
    d->fired = d->fired || (d->seen && flags && !d->flags);
    d->seen = true;
    d->flags = flags;
}

// Whether it fired since the previous call
static bool detector_fired(detector_t *d) {
    const bool fired = d->fired;
    d->fired = false;
    return fired;
}


static void body_task(void *arg) {
    (void) arg;
    bno085_ctx_t *ctx = &imu.parent;
    float acc[3] = {0};
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
        const int64_t now = now_ms();
        sh2_SensorValue_t v;
        if (bno085_take_report(ctx, SH2_GRAVITY, &v)) {
            b.g[0] = v.un.gravity.x;
            b.g[1] = v.un.gravity.y;
            b.g[2] = v.un.gravity.z;
        }
        if (bno085_take_report(ctx, SH2_LINEAR_ACCELERATION, &v)) {
            acc[0] = v.un.linearAcceleration.x;
            acc[1] = v.un.linearAcceleration.y;
            acc[2] = v.un.linearAcceleration.z;
        }
        bool picked_up = false;
        if (bno085_take_report(ctx, SH2_STABILITY_CLASSIFIER, &v)) {
            b.still = v.un.stabilityClassifier.classification;
            // Picked up: from on a table to moving; put down: back on a table (ADR-005; the chip has no pickup
            // detector)
            if (b.still == STABILITY_CLASSIFIER_ON_TABLE) {
                if (b.on_table == 0) {
                    event("put down");
                }
                b.on_table = 1;
            } else if (b.still == STABILITY_CLASSIFIER_MOTION) {
                picked_up = b.on_table == 1;
                b.on_table = 0;
            }
        }
        if (bno085_take_report(ctx, SH2_PERSONAL_ACTIVITY_CLASSIFIER, &v) &&
            v.un.personalActivityClassifier.page == 0) {
            activity_report(now, v.un.personalActivityClassifier.mostLikelyState);
        }
        // The detectors report all the time; an event is their flags going up from one report to the next (the first
        // report only says where they stand)
        static detector_t tap_d, shake_d;
        bool double_tap = false;
        if (bno085_take_report(ctx, SH2_TAP_DETECTOR, &v)) {
            double_tap = (v.un.tapDetector.flags & TAPDET_DOUBLE) != 0;
            detector_report(&tap_d, v.un.tapDetector.flags & (TAPDET_X | TAPDET_Y | TAPDET_Z));
        }
        if (bno085_take_report(ctx, SH2_SHAKE_DETECTOR, &v)) {
            detector_report(&shake_d, v.un.shakeDetector.shake & (SHAKE_X | SHAKE_Y | SHAKE_Z));
        }
        const bool tapped = detector_fired(&tap_d), shaken = detector_fired(&shake_d);
        if (tapped && face_view_touch_ago_ms() > TOUCH_NOT_KNOCK_MS) {
            b.all_knocks += double_tap ? 2 : 1;
            event(double_tap ? "knocked on twice" : "knocked on");
            if (!b.asleep) {
                face_view_react("surprised", 1200, NULL);
            }
        }
        if (shaken) {
            b.all_shakes++;
            event("shaken");
            if (!b.asleep) {
                face_view_react("dizzy", 2500, NULL);
            }
        }
        if (picked_up) {
            b.all_pickups++;
            event("picked up off the table");
            if (!b.asleep) {
                face_view_react("surprised", 1000, "happy");
            }
        }

        // Her bangs follow the motion across the screen
        float up[2], right[2];
        screen_axes(face_view_rotation(), up, right);
        face_view_motion(acc[0] * right[0] + acc[1] * right[1], (b.g[0] * right[0] + b.g[1] * right[1]) / G);

        sleep_tick(now);
        pose_tick(now);
        rotate_tick(now);
    }
}


bool body_start(void) {
    i2c_master_bus_handle_t bus;
    const i2c_master_bus_config_t cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = I2C1_PORT_NUM,
        .scl_io_num = I2C1_MASTER_SCL,
        .sda_io_num = I2C1_MASTER_SDA,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = 1,
    };
    if (i2c_new_master_bus(&cfg, &bus) != ESP_OK ||
        bno085_init_i2c(&imu, bus, BNO085_INT_PIN, BNO085_RESET_PIN, BNO085_BOOT_PIN) != ESP_OK) {
        ESP_LOGW(TAG, "No IMU: her body does not feel motion");
        return false;
    }
    bno085_ctx_t *ctx = &imu.parent;
    const struct { sh2_SensorId_t id; uint32_t us; } reports[] = {
        {SH2_GRAVITY, MOTION_US}, {SH2_LINEAR_ACCELERATION, MOTION_US}, {SH2_STABILITY_CLASSIFIER, STILL_US},
        {SH2_TAP_DETECTOR, MOTION_US}, {SH2_SHAKE_DETECTOR, MOTION_US},
    };
    for (size_t i = 0; i < sizeof reports / sizeof reports[0]; i++) {
        if (bno085_enable_report(ctx, reports[i].id, reports[i].us) != ESP_OK) {
            ESP_LOGW(TAG, "Sensor 0x%02x did not start", reports[i].id);
        }
    }
    // The activity classifier reports only the states asked for (SH-2 6.5.36)
    if (bno085_enable_report_with(ctx, SH2_PERSONAL_ACTIVITY_CLASSIFIER, ACTIVITY_US, ACTIVITY_STATES) != ESP_OK) {
        ESP_LOGW(TAG, "The activity classifier did not start");
    }
    load_auto();
    xTaskCreate(body_task, "body", 4096, NULL, 4, NULL);
    ESP_LOGI(TAG, "Started; the screen %s", auto_rotate ? "turns with gravity" : "stays as set");
    return true;
}


void body_describe(char *out, size_t size) {
    out[0] = '\0';
    const float g = sqrtf(b.g[0] * b.g[0] + b.g[1] * b.g[1] + b.g[2] * b.g[2]);
    if (g < 1.f) {
        snprintf(out, size, "No reading from the motion sensor.");
        return;
    }
    static const char *const STILL[] = {"not settled on a reading yet", "resting still on something",
                                        "still", "held steady", "moving"};
    const float facing = Z_OUT * b.g[2] / g;   // 1: the screen faces straight up
    char pose[96];
    if (facing > FACE_DOWN_G) {
        snprintf(pose, sizeof pose, "lying flat, screen up");
    } else if (facing < -FACE_DOWN_G) {
        snprintf(pose, sizeof pose, "lying face down");
    } else {
        const int lean = (int) lroundf(asinf(facing) * 180.f / (float) M_PI);
        snprintf(pose, sizeof pose, "upright, the screen tilted %d degrees %s", lean < 0 ? -lean : lean,
                 lean >= 0 ? "back (facing up a little)" : "forward (facing down a little)");
    }
    const int deg = face_view_rotation();
    const int64_t up_min = esp_timer_get_time() / 60000000;
    snprintf(out, size,
             "The device is %s; it is %s. Its screen is in %s and %s. In the %lld minutes since it started: knocked "
             "on %u times, shaken %u times, picked up %u times.%s",
             pose, STILL[b.still <= 4 ? b.still : 0], deg == 90 || deg == 270 ? "landscape" : "portrait",
             auto_rotate ? "turns with how it is held" : "stays turned as set", (long long) up_min, b.all_knocks,
             b.all_shakes, b.all_pickups, b.asleep ? " You are asleep, the screen dark." : "");
}


bool body_probe(int id, uint32_t interval_us, uint32_t specific, char *out, size_t size) {
    bno085_ctx_t *ctx = &imu.parent;
    if (id < 0 || id > SH2_MAX_SENSOR_ID || ctx->sh2_lock == NULL) {
        snprintf(out, size, "{\"error\":\"no such sensor, or no IMU\"}");
        return false;
    }
    if (interval_us > 0 && bno085_enable_report_with(ctx, (sh2_SensorId_t) id, interval_us, specific) != ESP_OK) {
        snprintf(out, size, "{\"error\":\"the hub refused the request\"}");
        return false;
    }
    sh2_SensorValue_t v;
    if (!bno085_take_report(ctx, (sh2_SensorId_t) id, &v)) {
        snprintf(out, size, "{\"id\":%d,\"report\":false}", id);
        return true;
    }
    const uint8_t *raw = (const uint8_t *) &v.un;
    snprintf(out, size, "{\"id\":%d,\"report\":true,\"status\":%u,\"first_bytes\":[%u,%u,%u,%u,%u,%u,%u,%u]}", id,
             v.status, raw[0], raw[1], raw[2], raw[3], raw[4], raw[5], raw[6], raw[7]);
    return true;
}


size_t body_status(char *buf, size_t size) {
    const int n = snprintf(buf, size,
                           "{\"gravity\":[%.2f,%.2f,%.2f],\"still\":%u,\"asleep\":%s,\"auto_rotate\":%s,"
                           "\"rotation\":%d,\"knocks\":%u,\"shakes\":%u,\"pickups\":%u}",
                           b.g[0], b.g[1], b.g[2], b.still, b.asleep ? "true" : "false",
                           auto_rotate ? "true" : "false", face_view_rotation(), b.all_knocks, b.all_shakes,
                           b.all_pickups);
    return n < 0 ? 0 : (size_t) n < size ? (size_t) n : size - 1;
}
