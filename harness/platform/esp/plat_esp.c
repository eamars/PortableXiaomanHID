// plat.h on ESP-IDF: memory from PSRAM, lwIP sockets, files on the LittleFS partition, the clock from NTP.
#include <dirent.h>
#include <errno.h>
#include <netdb.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_littlefs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "plat.h"

void *plat_alloc(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
void plat_free(void *p) { heap_caps_free(p); }

int64_t plat_ms(void) { return esp_timer_get_time() / 1000; }
int64_t plat_epoch(void) { return (int64_t)time(NULL); }

// The calling task's own run time (FreeRTOS run-time statistics, in microseconds)
int64_t plat_cpu_ms(void) {
    TaskStatus_t st;
    vTaskGetInfo(xTaskGetCurrentTaskHandle(), &st, pdFALSE, eRunning);
    return (int64_t)(st.ulRunTimeCounter / 1000);
}

void plat_local_time(int64_t epoch, char *out, size_t n) {
    time_t t = (time_t)epoch;
    struct tm tm;
    localtime_r(&t, &tm);
    if (tm.tm_year + 1900 < 2025) {
        snprintf(out, n, "unknown (the device's clock is not set yet)");
        return;
    }
    strftime(out, n, "%Y-%m-%d %H:%M, %A", &tm);
}

int plat_tcp_connect(const char *host, int port) {
    char ps[16];
    snprintf(ps, sizeof ps, "%d", port);
    struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM}, *res = NULL;
    if (getaddrinfo(host, ps, &hints, &res) || !res) return -1;
    int s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s >= 0 && connect(s, res->ai_addr, res->ai_addrlen)) {
        close(s);
        s = -1;
    }
    freeaddrinfo(res);
    return s;
}

int plat_tcp_send(int h, const void *p, size_t n) {
    const char *c = p;
    while (n) {
        int k = send(h, c, n, 0);
        if (k <= 0) return -1;
        c += k;
        n -= (size_t)k;
    }
    return 0;
}

int plat_tcp_recv(int h, void *p, size_t n, int timeout_ms) {
    struct timeval tv = {.tv_sec = timeout_ms / 1000, .tv_usec = (timeout_ms % 1000) * 1000};
    setsockopt(h, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    int k = recv(h, p, n, 0);
    return k < 0 ? -1 : k;
}

void plat_tcp_close(int h) { close(h); }

// Her storage (the `harness` partition, the only volume), less room for the files beside her data and for LittleFS
// to write a changed block anew before freeing the old
size_t plat_volume_bytes(const char *path) {
    (void)path;
    size_t total = 0, used = 0;
    if (esp_littlefs_info("harness", &total, &used) != ESP_OK || total < 512 * 1024) return (size_t)-1;
    return total - 256 * 1024;
}

bool plat_mkdir(const char *path) { return mkdir(path, 0777) == 0 || errno == EEXIST; }
bool plat_remove_file(const char *path) { return unlink(path) == 0; }
bool plat_remove_dir(const char *path) { return rmdir(path) == 0; }
bool plat_rename(const char *from, const char *to) { return rename(from, to) == 0; }   // LittleFS replaces `to`

static portMUX_TYPE writes_lock = portMUX_INITIALIZER_UNLOCKED;
static int writes;          // changes in progress
static bool writes_held;    // the unit is going down: no change starts

void plat_writing(bool on) {
    for (;;) {
        portENTER_CRITICAL(&writes_lock);
        const bool go = !on || !writes_held;
        if (go) writes += on ? 1 : -1;
        portEXIT_CRITICAL(&writes_lock);
        if (go) return;
        vTaskDelay(portMAX_DELAY);
    }
}

bool plat_writes_stop(int wait_ms) {
    portENTER_CRITICAL(&writes_lock);
    writes_held = true;
    portEXIT_CRITICAL(&writes_lock);
    for (const int64_t end = plat_ms() + wait_ms; writes > 0 && plat_ms() < end;) vTaskDelay(pdMS_TO_TICKS(10));
    return writes == 0;
}

bool plat_is_dir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

int plat_list_dir(const char *path, plat_dirent_t *out, int max) {
    DIR *d = opendir(path);
    if (!d) return -1;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) && n < max) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char full[300];
        struct stat st;
        snprintf(full, sizeof full, "%s/%s", path, e->d_name);
        if (stat(full, &st)) continue;
        snprintf(out[n].name, sizeof out[n].name, "%s", e->d_name);
        out[n].dir = S_ISDIR(st.st_mode);
        out[n].size = (long)st.st_size;
        n++;
    }
    closedir(d);
    // sorted by name, so listings and searches come out the same each time
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && strcmp(out[j - 1].name, out[j].name) > 0; j--) {
            plat_dirent_t t = out[j];
            out[j] = out[j - 1];
            out[j - 1] = t;
        }
    return n;
}
