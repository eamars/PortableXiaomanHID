// plat.h on ESP-IDF: memory from PSRAM, lwIP sockets, files on the device's storage (LittleFS or a FAT card), the clock from NTP.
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
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_tls.h"
#include "esp_crt_bundle.h"
#include "mbedtls/x509.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "plat.h"
#include "plat_esp.h"

void *plat_alloc(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
void plat_free(void *p) { heap_caps_free(p); }
size_t plat_count(size_t *counter, ptrdiff_t change) {
    return __atomic_add_fetch(counter, (size_t)change, __ATOMIC_RELAXED);
}

int64_t plat_ms(void) { return esp_timer_get_time() / 1000; }
int64_t plat_epoch(void) { return (int64_t)time(NULL); }
void plat_sleep_ms(int ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }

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

// A handle is a slot: a plain socket, or TLS over one (esp-tls, the certificate bundle: ADR-011). Her task alone
// opens connections, one at a time
#define CONNS 2
static struct {
    bool used;
    int sock;
    esp_tls_t *tls;
} conns[CONNS];
static char tcp_error[96];

const char *plat_tcp_error(void) { return tcp_error; }

// A request goes out in several writes, and its end is a small one: sent at once, not held until the engine's
// computer acknowledges the write before it (which it may put off 200 ms), as the computer's harness sends too
static void send_at_once(int fd) {
    const int on = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
}

int plat_tcp_connect(const char *host, int port, bool tls) {
    int slot = -1;
    for (int i = 0; i < CONNS && slot < 0; i++)
        if (!conns[i].used) slot = i;
    if (slot < 0) {
        snprintf(tcp_error, sizeof tcp_error, "too many connections open");
        return -1;
    }
    if (tls) {
        esp_tls_cfg_t cfg = {.crt_bundle_attach = esp_crt_bundle_attach, .timeout_ms = 20000};
        esp_tls_t *t = esp_tls_init();
        if (!t) {
            snprintf(tcp_error, sizeof tcp_error, "no memory for HTTPS");
            return -1;
        }
        if (esp_tls_conn_new_sync(host, (int)strlen(host), port, &cfg, t) != 1) {
            esp_tls_error_handle_t e = NULL;
            int code = 0, flags = 0;
            if (esp_tls_get_error_handle(t, &e) == ESP_OK && e) esp_tls_get_and_clear_last_error(e, &code, &flags);
            // esp-tls keeps mbedTLS's error as a positive number
            const bool cert = flags || code == -MBEDTLS_ERR_X509_CERT_VERIFY_FAILED;
            snprintf(tcp_error, sizeof tcp_error, "HTTPS to %s:%d failed: %s", host, port,
                     cert ? "its certificate is not one the unit trusts" : "no connection, or no handshake");
            esp_tls_conn_destroy(t);
            return cert ? -2 : -1;
        }
        int fd = -1;
        esp_tls_get_conn_sockfd(t, &fd);
        send_at_once(fd);
        conns[slot].used = true;
        conns[slot].sock = fd;
        conns[slot].tls = t;
        return slot;
    }
    char ps[16];
    snprintf(ps, sizeof ps, "%d", port);
    struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM}, *res = NULL;
    if (getaddrinfo(host, ps, &hints, &res) || !res) {
        snprintf(tcp_error, sizeof tcp_error, "no address for %s", host);
        return -1;
    }
    int s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s >= 0 && connect(s, res->ai_addr, res->ai_addrlen)) {
        close(s);
        s = -1;
    }
    freeaddrinfo(res);
    if (s < 0) {
        snprintf(tcp_error, sizeof tcp_error, "no connection to %s:%d", host, port);
        return -1;
    }
    send_at_once(s);
    conns[slot].used = true;
    conns[slot].sock = s;
    conns[slot].tls = NULL;
    return slot;
}

int plat_tcp_send(int h, const void *p, size_t n) {
    if (h < 0 || h >= CONNS || !conns[h].used) return -1;
    const char *c = p;
    while (n) {
        int k = conns[h].tls ? (int)esp_tls_conn_write(conns[h].tls, c, n) : send(conns[h].sock, c, n, 0);
        if (conns[h].tls && (k == ESP_TLS_ERR_SSL_WANT_READ || k == ESP_TLS_ERR_SSL_WANT_WRITE)) continue;
        if (k <= 0) return -1;
        c += k;
        n -= (size_t)k;
    }
    return 0;
}

int plat_tcp_recv(int h, void *p, size_t n, int timeout_ms) {
    if (h < 0 || h >= CONNS || !conns[h].used) return -1;
    struct timeval tv = {.tv_sec = timeout_ms / 1000, .tv_usec = (timeout_ms % 1000) * 1000};
    setsockopt(conns[h].sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    int k = conns[h].tls ? (int)esp_tls_conn_read(conns[h].tls, p, n) : recv(conns[h].sock, p, n, 0);
    return k < 0 ? -1 : k;
}

void plat_tcp_close(int h) {
    if (h < 0 || h >= CONNS || !conns[h].used) return;
    if (conns[h].tls) esp_tls_conn_destroy(conns[h].tls);
    else close(conns[h].sock);
    conns[h].used = false;
}

static size_t (*volume_bytes)(void);
void plat_volume_is(size_t (*bytes)(void)) { volume_bytes = bytes; }
size_t plat_volume_bytes(const char *path) {
    (void)path;
    return volume_bytes ? volume_bytes() : (size_t)-1;
}

bool plat_mkdir(const char *path) { return mkdir(path, 0777) == 0 || errno == EEXIST; }
bool plat_remove_file(const char *path) { return unlink(path) == 0; }
bool plat_remove_dir(const char *path) { return rmdir(path) == 0; }

#define OLD ".old~"

// Not while another task has the file open (LittleFS says EBUSY, FAT EACCES): a reader (her settings read at a reload,
// the remote control's /file) holds it for milliseconds, so the change waits for it, up to 2 s
static bool rename_free(const char *from, const char *to) {
    for (int waited = 0;; waited += 10) {
        if (rename(from, to) == 0) return true;
        if ((errno != EBUSY && errno != EACCES) || waited >= 2000) return false;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

// LittleFS replaces `to` in one step. FAT refuses (EEXIST): the old file steps aside first, and is there until the new
// one has its place. The old one aside means the new one is whole: what plat_finish_changes goes by
bool plat_rename(const char *from, const char *to) {
    if (rename_free(from, to)) return true;
    if (errno != EEXIST) return false;
    char old[320];
    snprintf(old, sizeof old, "%s" OLD, to);
    unlink(old);
    if (!rename_free(to, old)) return false;
    if (!rename_free(from, to)) {
        rename(old, to);
        return false;
    }
    unlink(old);
    return true;
}

static bool there(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}

// Of the file `path`, whose new or old one was found beside it (not inlined: finish_in, which calls itself, would hold
// its names once a level)
static __attribute__((noinline)) void finish_change(const char *path) {
    char coming[320], old[320];
    snprintf(coming, sizeof coming, "%s" PLAT_NEW, path);
    snprintf(old, sizeof old, "%s" OLD, path);
    if (!there(path) && there(old)) rename(there(coming) ? coming : old, path);
    unlink(coming);             // cut while it was written, if it is still there: the file is as it was before
    unlink(old);
    ESP_LOGW("plat", "%s: a change cut short, %s", path, there(path) ? "settled" : "undone");
}

// `path` holds the folder's name, and room for the names in it
static void finish_in(char *path, size_t size) {
    const size_t len = strlen(path);
    char found[128];
    do {                        // one at a time, the folder read anew: it has changed
        found[0] = 0;
        DIR *d = opendir(path);
        for (struct dirent *e = d ? readdir(d) : NULL; e && !found[0]; e = readdir(d)) {
            const size_t n = strlen(e->d_name);
            const bool half = n > 5 && (!strcmp(e->d_name + n - 5, PLAT_NEW) || !strcmp(e->d_name + n - 5, OLD));
            if (half && n < sizeof found) snprintf(found, sizeof found, "%.*s", (int)n - 5, e->d_name);
        }
        if (d) closedir(d);
        if (found[0]) {
            snprintf(path + len, size - len, "/%s", found);
            finish_change(path);
            path[len] = 0;
        }
    } while (found[0]);
    DIR *d = opendir(path);
    for (struct dirent *e = d ? readdir(d) : NULL; e; e = readdir(d)) {
        if (e->d_type != DT_DIR || e->d_name[0] == '.' || len + strlen(e->d_name) + 2 > size) continue;
        snprintf(path + len, size - len, "/%s", e->d_name);
        finish_in(path, size);
        path[len] = 0;
    }
    if (d) closedir(d);
}

void plat_finish_changes(const char *root) {
    char path[300];
    snprintf(path, sizeof path, "%s", root);
    finish_in(path, sizeof path);
}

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

// Her engines' keys, in NVS (namespace "her"), never in her storage, which the remote control reads. An NVS key's
// name holds 15 letters: a secret's name is kept as "k" and its FNV-1a hash
static void secret_nvs_name(const char *name, char out[16]) {
    uint32_t h = 2166136261u;
    for (const char *c = name; *c; c++) h = (h ^ (uint8_t)*c) * 16777619u;
    snprintf(out, 16, "k%08lx", (unsigned long)h);
}

bool plat_secret(const char *name, char *out, size_t n) {
    char key[16];
    secret_nvs_name(name, key);
    nvs_handle_t nv;
    if (nvs_open("her", NVS_READONLY, &nv) != ESP_OK) return false;
    size_t len = n;
    const bool ok = nvs_get_str(nv, key, out, &len) == ESP_OK && out[0];
    nvs_close(nv);
    return ok;
}

bool plat_secret_set(const char *name, const char *value) {
    char key[16];
    secret_nvs_name(name, key);
    nvs_handle_t nv;
    esp_err_t e = nvs_open("her", NVS_READWRITE, &nv);
    if (e != ESP_OK) return false;
    e = value[0] ? nvs_set_str(nv, key, value) : nvs_erase_key(nv, key);
    if (e == ESP_ERR_NVS_NOT_FOUND) e = ESP_OK;   // removed already
    if (e == ESP_OK) e = nvs_commit(nv);
    nvs_close(nv);
    return e == ESP_OK;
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
