#include "wifi.h"

#include <stdio.h>
#include <string.h>

#include "app_cfg.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"
#include "mdns.h"

#define TAG "WiFi"

#define RECONNECT_MS 2000

static esp_netif_t *sta_netif = NULL;
static volatile bool connected = false;
static TimerHandle_t reconnect_timer = NULL;


static void reconnect_cb(TimerHandle_t t) {
    (void) t;
    esp_wifi_connect();
}


static void event_cb(void *arg, esp_event_base_t base, int32_t id, void *data) {
    (void) arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *d = data;
        if (connected) {
            ESP_LOGW(TAG, "Disconnected (reason %d)", d->reason);
        }
        connected = false;
        xTimerStart(reconnect_timer, 0);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *ip = data;
        connected = true;
        ESP_LOGI(TAG, "Connected: http://" IPSTR "/ (" WIFI_HOSTNAME ".local)", IP2STR(&ip->ip_info.ip));
    }
}


esp_err_t wifi_init(void) {
    sta_netif = esp_netif_create_default_wifi_sta();
    ESP_RETURN_ON_ERROR(esp_netif_set_hostname(sta_netif, WIFI_HOSTNAME), TAG, "hostname");

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&cfg), TAG, "init");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_FLASH), TAG, "storage");

    wifi_config_t sta = {0};
    ESP_RETURN_ON_ERROR(esp_wifi_get_config(WIFI_IF_STA, &sta), TAG, "config");
    if (sta.sta.ssid[0] == '\0') {
        ESP_LOGE(TAG, "No Wi-Fi network stored: set one up with the Open Weapon Mount Computer's firmware first");
        return ESP_ERR_INVALID_STATE;
    }
    ESP_LOGI(TAG, "Network: %s", (const char *) sta.sta.ssid);

    reconnect_timer = xTimerCreate("wifi_retry", pdMS_TO_TICKS(RECONNECT_MS), pdFALSE, NULL, reconnect_cb);
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, event_cb, NULL), TAG, "events");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, event_cb, NULL), TAG, "events");

    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "mode");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start");
    // The remote control's answers and uploads come in at once, not at the next beacon
    esp_wifi_set_ps(WIFI_PS_NONE);

    ESP_RETURN_ON_ERROR(mdns_init(), TAG, "mDNS");
    mdns_hostname_set(WIFI_HOSTNAME);
    mdns_instance_name_set(WIFI_HOSTNAME);
    mdns_service_add(NULL, "_http", "_tcp", REMOTE_HTTP_PORT, NULL, 0);
    return ESP_OK;
}


bool wifi_connected(void) {
    return connected;
}


size_t wifi_status(char *buf, size_t size) {
    esp_netif_ip_info_t ip = {0};
    wifi_ap_record_t ap = {0};
    if (sta_netif != NULL) {
        esp_netif_get_ip_info(sta_netif, &ip);
    }
    const bool have_ap = connected && esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
    int n = snprintf(buf, size, "{\"connected\":%s,\"ip\":\"" IPSTR "\",\"rssi\":%d}",
                     connected ? "true" : "false", IP2STR(&ip.ip), have_ap ? ap.rssi : 0);
    return n < (int) size ? (size_t) n : size - 1;
}
