#include "camera.h"

#include <fcntl.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "bsp/esp-bsp.h"
#include "driver/i2c_master.h"
#include "driver/jpeg_encode.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_video_device.h"
#include "esp_video_init.h"
#include "esp_video_ioctl.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "linux/videodev2.h"
#include "shared_cfg.h"

#define BUFFERS 2
#define SETTLE 30          // pictures let go by while it finds the light and the white, at 30 a second
#define WAIT_MS 2000       // a camera that sends nothing for this long is not there
#define QUALITY 85
#define STACK 6144
#define SENSOR 0x36        // its SC202CS, on the board's I2C bus
#define SENSOR_HZ 400000
#define BLACK_HIGH 0x3907  // what the sensor adds to every pixel, of 1023, in two registers

static const char TAG[] = "camera";
static StaticSemaphore_t memory;
static SemaphoreHandle_t one;
static bool (*show_on)(bool on);
static int core;             // the one that started the screen

typedef struct {
    bool small;
    uint8_t *jpeg;
    size_t size;
    camera_took_t took;
    esp_err_t ret;
    TaskHandle_t asker;
} job_t;


static esp_err_t encode(uint8_t *picture, int w, int h, uint8_t **jpeg, size_t *size) {
    jpeg_encoder_handle_t encoder;
    const jpeg_encode_engine_cfg_t engine = {.timeout_ms = 500};
    ESP_RETURN_ON_ERROR(jpeg_new_encoder_engine(&engine, &encoder), TAG, "no JPEG encoder");
    const jpeg_encode_memory_alloc_cfg_t out = {.buffer_direction = JPEG_ENC_ALLOC_OUTPUT_BUFFER};
    size_t room;
    *jpeg = jpeg_alloc_encoder_mem((size_t) w * h, &out, &room);
    const jpeg_encode_cfg_t cfg = {
        .width = w, .height = h, .src_type = JPEG_ENCODE_IN_FORMAT_RGB565, .sub_sample = JPEG_DOWN_SAMPLING_YUV420,
        .image_quality = QUALITY,
    };
    uint32_t made = 0;
    esp_err_t ret = *jpeg ? jpeg_encoder_process(encoder, &cfg, picture, (uint32_t) w * h * 2, *jpeg, room, &made) : ESP_ERR_NO_MEM;
    jpeg_del_encoder_engine(encoder);
    if (ret != ESP_OK) {
        free(*jpeg);
        *jpeg = NULL;
    }
    *size = made;
    return ret;
}


// Half as wide and high, in its own place: each four pixels their mean
static void halve(uint16_t *px, int w, int h) {
    uint16_t *to = px;
    for (int y = 0; y < h; y += 2) {
        for (int x = 0; x < w; x += 2) {
            const uint16_t *a = px + y * w + x, four[4] = {a[0], a[1], a[w], a[w + 1]};
            unsigned r = 0, g = 0, b = 0;
            for (int i = 0; i < 4; i++) {
                r += four[i] >> 11, g += four[i] >> 5 & 63, b += four[i] & 31;
            }
            *to++ = (uint16_t) ((r + 2) / 4 << 11 | (g + 2) / 4 << 5 | (b + 2) / 4);
        }
    }
}


// Black is 0. The driver has the sensor add 65 of 1023 to every pixel for the chip to take off again, and below revision 3.0 the
// chip cannot: blacks came out grey, and violet by the white balance. Once it streams, as starting writes the registers
static esp_err_t black_is_black(void) {
    i2c_master_dev_handle_t sensor;
    const i2c_device_config_t cfg = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = SENSOR, .scl_speed_hz = SENSOR_HZ};
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bsp_i2c_get_handle(), &cfg, &sensor), TAG, "no way to its sensor");
    esp_err_t ret = ESP_OK;
    for (int i = 0; i < 2 && ret == ESP_OK; i++) {
        const uint8_t set[] = {(BLACK_HIGH + i) >> 8, (BLACK_HIGH + i) & 0xff, 0};
        ret = i2c_master_transmit(sensor, set, sizeof set, 100);
    }
    i2c_master_bus_rm_device(sensor);
    return ret;
}


static esp_err_t take(int fd, bool small, uint8_t **jpeg, size_t *size, camera_took_t *took, int64_t began) {
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    struct v4l2_format format = {.type = type};
    ESP_RETURN_ON_FALSE(ioctl(fd, VIDIOC_G_FMT, &format) == 0, ESP_FAIL, TAG, "no format");
    format.fmt.pix.pixelformat = V4L2_PIX_FMT_RGB565;
    ESP_RETURN_ON_FALSE(ioctl(fd, VIDIOC_S_FMT, &format) == 0, ESP_FAIL, TAG, "it does not give RGB565");
    took->width = format.fmt.pix.width, took->height = format.fmt.pix.height;
    const struct timeval wait = {.tv_sec = WAIT_MS / 1000, .tv_usec = WAIT_MS % 1000 * 1000};
    ESP_RETURN_ON_FALSE(ioctl(fd, VIDIOC_S_DQBUF_TIMEOUT, &wait) == 0, ESP_FAIL, TAG, "no time limit");

    struct v4l2_requestbuffers req = {.count = BUFFERS, .type = type, .memory = V4L2_MEMORY_MMAP};
    ESP_RETURN_ON_FALSE(ioctl(fd, VIDIOC_REQBUFS, &req) == 0, ESP_ERR_NO_MEM, TAG, "no room for its pictures");
    uint8_t *pictures[BUFFERS];
    for (int i = 0; i < BUFFERS; i++) {
        struct v4l2_buffer b = {.type = type, .memory = V4L2_MEMORY_MMAP, .index = i};
        ESP_RETURN_ON_FALSE(ioctl(fd, VIDIOC_QUERYBUF, &b) == 0, ESP_FAIL, TAG, "no picture %d", i);
        pictures[i] = mmap(NULL, b.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, b.m.offset);
        ESP_RETURN_ON_FALSE(pictures[i] && ioctl(fd, VIDIOC_QBUF, &b) == 0, ESP_FAIL, TAG, "picture %d not given", i);
    }
    ESP_RETURN_ON_FALSE(ioctl(fd, VIDIOC_STREAMON, &type) == 0, ESP_FAIL, TAG, "it does not start");
    esp_err_t ret = black_is_black();
    for (int n = 0; n <= SETTLE && ret == ESP_OK; n++) {
        struct v4l2_buffer b = {.type = type, .memory = V4L2_MEMORY_MMAP};
        if (ioctl(fd, VIDIOC_DQBUF, &b) != 0) {
            ESP_LOGE(TAG, "nothing came after %d pictures", n);
            ret = ESP_ERR_TIMEOUT;
            break;
        }
        if (n == 0) {
            took->first_ms = (esp_timer_get_time() - began) / 1000;
        }
        if (n == SETTLE) {
            if (small) {
                halve((uint16_t *) pictures[b.index], took->width, took->height);
                took->width /= 2, took->height /= 2;
            }
            ret = encode(pictures[b.index], took->width, took->height, jpeg, size);
        }
        ioctl(fd, VIDIOC_QBUF, &b);
    }
    ioctl(fd, VIDIOC_STREAMOFF, &type);
    return ret;
}


void camera_start(bool (*shown)(bool on)) {
    show_on = shown;
    core = xPortGetCoreID();
    one = xSemaphoreCreateMutexStatic(&memory);
}


static void picture(void *arg) {
    job_t *job = arg;
    const int64_t began = esp_timer_get_time();
    job->ret = bsp_camera_start(NULL);
    if (job->ret == ESP_OK) {
        job->took.start_ms = (esp_timer_get_time() - began) / 1000;
        const int fd = open(BSP_CAMERA_DEVICE, O_RDONLY);
        job->ret = fd >= 0 ? take(fd, job->small, &job->jpeg, &job->size, &job->took, began) : ESP_ERR_NOT_FOUND;
        if (fd >= 0) {
            close(fd);
        }
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_video_deinit());
    }
    ESP_ERROR_CHECK_WITHOUT_ABORT(bsp_feature_enable(BSP_FEATURE_CAMERA, false));
    job->took.take_ms = (esp_timer_get_time() - began) / 1000;
    xTaskNotifyGive(job->asker);
    vTaskDelete(NULL);
}


esp_err_t camera_take(bool small, uint8_t **jpeg, size_t *size, camera_took_t *took) {
    job_t job = {.small = small, .asker = xTaskGetCurrentTaskHandle(), .ret = ESP_ERR_NO_MEM};
    if (!one) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(one, portMAX_DELAY);
    if (!show_on(true)) {
        ESP_LOGE(TAG, "its light on the screen could not be shown: no picture");
        job.ret = ESP_ERR_TIMEOUT;
    // The camera and the screen share one interrupt line, which takes a request only from the core that started the screen
    } else if (xTaskCreatePinnedToCore(picture, "camera", STACK, &job, PRIO_REMOTE, NULL, core) == pdPASS) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
    show_on(false);
    const camera_took_t *t = &job.took;
    ESP_LOGI(TAG, "%s: %d x %d, %u bytes, on after %lu ms, first picture %lu ms, done %lu ms", esp_err_to_name(job.ret), t->width,
             t->height, (unsigned) job.size, (unsigned long) t->start_ms, (unsigned long) t->first_ms, (unsigned long) t->take_ms);
    xSemaphoreGive(one);
    *jpeg = job.jpeg, *size = job.size, *took = job.took;
    return job.ret;
}
