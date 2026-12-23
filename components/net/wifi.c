#include "wifi.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "shared_cfg.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "mdns.h"
#include "network_provisioning/manager.h"
#include "network_provisioning/scheme_softap.h"
#include "nvs.h"
#include "soc/soc_caps.h"
#include "web.h"

#define TAG "WiFi"

#define RECONNECT_MS 2000
#define NVS_NAMESPACE "wifi"
#define NVS_ON "on"

static esp_netif_t *sta_netif = NULL;
static char number[8];
static char name[24];
static char setup_name[24];     // the access point a phone joins to set the unit up: XIAOMAN_<n>
static char pop[9];             // its proof of possession, new at each start, in the QR code
static volatile bool connected = false;
static volatile bool setting_up = false;   // waiting for a network from the provisioning app
static volatile bool setup_failed = false; // the last network given could not be joined
static bool on = true;
static TimerHandle_t reconnect_timer = NULL;


static void reconnect_cb(TimerHandle_t t) {
    (void) t;
    if (on && !setting_up) {
        esp_wifi_connect();
    }
}


static void event_cb(void *arg, esp_event_base_t base, int32_t id, void *data) {
    (void) arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START && !setting_up) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *d = data;
        if (connected) {
            ESP_LOGW(TAG, "Disconnected (reason %d)", d->reason);
        }
        connected = false;
        if (!setting_up) {   // while set-up runs, its manager tries the network it was given
            xTimerStart(reconnect_timer, 0);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *ip = data;
        connected = true;
        ESP_LOGI(TAG, "Connected: http://" IPSTR "/ (%s.local)", IP2STR(&ip->ip_info.ip), wifi_name());
    } else if (base == NETWORK_PROV_EVENT) {
        switch (id) {
            case NETWORK_PROV_START:
                ESP_LOGI(TAG, "Waiting for set-up: access point %s", setup_name);
                break;
            case NETWORK_PROV_WIFI_CRED_RECV:
                ESP_LOGI(TAG, "Set-up: network %s received", (const char *) ((wifi_sta_config_t *) data)->ssid);
                setup_failed = false;
                break;
            case NETWORK_PROV_WIFI_CRED_FAIL:
                ESP_LOGW(TAG, "Set-up: could not join it (%s)", *(network_prov_wifi_sta_fail_reason_t *) data ==
                         NETWORK_PROV_WIFI_STA_AUTH_ERROR ? "wrong password" : "network not found");
                setup_failed = true;
                network_prov_mgr_reset_wifi_sm_state_on_failure();   // the app may send it again
                break;
            case NETWORK_PROV_WIFI_CRED_SUCCESS:
                ESP_LOGI(TAG, "Set-up: joined");
                break;
            case NETWORK_PROV_END:
                setting_up = false;
                network_prov_mgr_deinit();
                ESP_LOGI(TAG, "Set-up done");
                break;
            default:
                break;
        }
    }
}


const char *wifi_unit_number(void) {
    if (!number[0]) {
        uint8_t mac[6] = {0};
#if SOC_BT_SUPPORTED
        esp_read_mac(mac, ESP_MAC_BT);
#else   // a chip with no radio of its own (the Tab5's) has no Bluetooth address: its factory address
        esp_read_mac(mac, ESP_MAC_EFUSE_FACTORY);
#endif
        snprintf(number, sizeof(number), "%07" PRIu32, ((uint32_t) mac[3] << 16 | mac[4] << 8 | mac[5]) % 10000000);
    }
    return number;
}


const char *wifi_name(void) {
    if (!name[0]) {
        snprintf(name, sizeof(name), WIFI_HOSTNAME_PREFIX "%s", wifi_unit_number());
    }
    return name;
}


static void load_on(void) {
    nvs_handle_t h;
    uint8_t v = 1;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, NVS_ON, &v);
        nvs_close(h);
    }
    on = v != 0;
}


// Set-up as the Open Weapon Mount Computer's (its ADR-013): Espressif's SoftAP provisioning, security 1, the phone
// app reading the QR code. The manager runs only while the unit waits for a network
static esp_err_t start_setup(void) {
    for (size_t i = 0; i < sizeof(pop) - 1; i++) {
        pop[i] = '0' + esp_random() % 10;
    }
    pop[sizeof(pop) - 1] = '\0';
    setting_up = true;
    esp_netif_create_default_wifi_ap();   // its access point, only while it is set up
    network_prov_scheme_softap_set_httpd_handle(web_server());   // its pages on the remote control's server
    return network_prov_mgr_start_provisioning(NETWORK_PROV_SECURITY_1, pop, setup_name, NULL);
}


esp_err_t wifi_init(void) {
    snprintf(setup_name, sizeof(setup_name), WIFI_SETUP_AP_PREFIX "%s", wifi_unit_number());
    load_on();
    sta_netif = esp_netif_create_default_wifi_sta();
    ESP_RETURN_ON_ERROR(esp_netif_set_hostname(sta_netif, wifi_name()), TAG, "hostname");

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&cfg), TAG, "init");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_FLASH), TAG, "storage");

    reconnect_timer = xTimerCreate("wifi_retry", pdMS_TO_TICKS(RECONNECT_MS), pdFALSE, NULL, reconnect_cb);
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, event_cb, NULL), TAG, "events");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, event_cb, NULL), TAG, "events");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(NETWORK_PROV_EVENT, ESP_EVENT_ANY_ID, event_cb, NULL), TAG,
                        "events");

    const network_prov_mgr_config_t prov = {
        .network_prov_wifi_conn_cfg = {.wifi_conn_attempts = 5},
        .scheme = network_prov_scheme_softap,
        .scheme_event_handler = NETWORK_PROV_EVENT_HANDLER_NONE,
    };
    ESP_RETURN_ON_ERROR(network_prov_mgr_init(prov), TAG, "provisioning");
    bool provisioned = false;
    network_prov_mgr_is_wifi_provisioned(&provisioned);

    ESP_RETURN_ON_ERROR(mdns_init(), TAG, "mDNS");
    mdns_hostname_set(wifi_name());
    mdns_instance_name_set(wifi_name());
    mdns_service_add(NULL, "_http", "_tcp", REMOTE_HTTP_PORT, NULL, 0);
    // Her own service type, for xh.py find: every unit on the network, whatever else serves HTTP there
    mdns_service_add(NULL, "_xiaoman", "_tcp", REMOTE_HTTP_PORT, NULL, 0);

    if (!provisioned) {
        ESP_LOGI(TAG, "No network stored: set-up by the QR code (access point %s)", setup_name);
        ESP_RETURN_ON_ERROR(start_setup(), TAG, "set-up");
    } else {
        network_prov_mgr_deinit();
        wifi_config_t sta = {0};
        esp_wifi_get_config(WIFI_IF_STA, &sta);
        ESP_LOGI(TAG, "Network: %s%s", (const char *) sta.sta.ssid, on ? "" : " (Wi-Fi off)");
        ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "mode");
        if (on) {
            ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start");
        }
    }
    // The remote control's answers and uploads come in at once, not at the next beacon
    esp_wifi_set_ps(WIFI_PS_NONE);
    return ESP_OK;
}


bool wifi_connected(void) {
    return connected;
}


bool wifi_setting_up(void) {
    return setting_up;
}


void wifi_setup_code(char *buf, size_t size) {
    // The provisioning app's QR format, as the Open Weapon Mount Computer shows it
    snprintf(buf, size, "{\"ver\":\"v1\",\"name\":\"%s\",\"pop\":\"%s\",\"transport\":\"softap\"}", setup_name, pop);
}


const char *wifi_setup_name(void) {
    return setup_name;
}


void wifi_state(char *buf, size_t size) {
    wifi_config_t sta = {0};
    esp_wifi_get_config(WIFI_IF_STA, &sta);
    const char *ssid = (const char *) sta.sta.ssid;
    if (setting_up) {
        snprintf(buf, size, setup_failed ? "Could not join that network: set up again" : "Waiting for set-up");
    } else if (!on) {
        snprintf(buf, size, "Off");
    } else if (connected) {
        snprintf(buf, size, "Connected to %s", ssid);
    } else {
        snprintf(buf, size, "Connecting to %s", ssid);
    }
}


void wifi_address(char *buf, size_t size) {
    esp_netif_ip_info_t ip = {0};
    if (connected && sta_netif != NULL && esp_netif_get_ip_info(sta_netif, &ip) == ESP_OK) {
        snprintf(buf, size, IPSTR, IP2STR(&ip.ip));
    } else {
        snprintf(buf, size, "none");
    }
}


bool wifi_on(void) {
    return on;
}


void wifi_set_on(bool want) {
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, NVS_ON, want);
        nvs_commit(h);
        nvs_close(h);
    }
    if (want == on || setting_up) {
        on = want;
        return;
    }
    on = want;
    if (want) {
        esp_wifi_start();   // its STA_START connects
    } else {
        connected = false;
        esp_wifi_stop();
    }
}


static void forget_task(void *arg) {
    (void) arg;
    vTaskDelay(pdMS_TO_TICKS(500));   // the answer gets out first
    esp_wifi_restore();               // the network the driver keeps, and its other stored settings
    esp_restart();
}


void wifi_forget(void) {
    ESP_LOGW(TAG, "Forgetting the network; restarting into set-up");
    xTaskCreate(forget_task, "wifi_forget", 3072, NULL, 5, NULL);
}


size_t wifi_status(char *buf, size_t size) {
    esp_netif_ip_info_t ip = {0};
    wifi_ap_record_t ap = {0};
    if (sta_netif != NULL) {
        esp_netif_get_ip_info(sta_netif, &ip);
    }
    const bool have_ap = connected && esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
    int n = snprintf(buf, size, "{\"name\":\"%s\",\"connected\":%s,\"setting_up\":%s,\"on\":%s,\"ip\":\"" IPSTR
                     "\",\"rssi\":%d}", wifi_name(), connected ? "true" : "false", setting_up ? "true" : "false",
                     on ? "true" : "false", IP2STR(&ip.ip), have_ap ? ap.rssi : 0);
    return n < (int) size ? (size_t) n : size - 1;
}
