# Her settings (ADR-009): one table for the pages on a device and the page in a browser, and the task that makes every change.
# Her own and the Wi-Fi's are here; the pages only a device has it supplies in settings_device_t
idf_component_register(SRCS settings.c settings_web.c
                       INCLUDE_DIRS include
                       REQUIRES esp_http_server
                       PRIV_REQUIRES unit_base face her net harness esp_app_format freertos heap log
                       EMBED_TXTFILES settings_page.html)
