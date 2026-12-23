# The screen's state on every device (ADR-012): awake, dimming, dark; who lights it, what holds it on. How the panel dims and
# goes dark is the device's, through standby_device_t
idf_component_register(SRCS standby.c
                       INCLUDE_DIRS include
                       PRIV_REQUIRES unit_base events face her net screen settings lvgl esp_http_server nvs_flash esp_timer freertos log)
