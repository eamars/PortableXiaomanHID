# A device on the network: Wi-Fi and its set-up, the web interface every device serves, a new firmware's trial
idf_component_register(SRCS wifi.c web.c firmware.c
                       INCLUDE_DIRS include
                       REQUIRES esp_http_server lvgl
                       PRIV_REQUIRES unit_base screen esp_lvgl_port esp_wifi esp_netif esp_event mdns network_provisioning
                                     nvs_flash app_update esp_app_format esp_timer esp_system esp_partition freertos heap log)
