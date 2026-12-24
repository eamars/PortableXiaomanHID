# Sources by role (AGENTS.md): app wiring, board bring-up, services, the UI's views, the remote control's own commands
file(GLOB_RECURSE SRC_FILES "*.c")  # a new file needs `idf.py reconfigure`
idf_component_register(
    SRCS ${SRC_FILES}
    INCLUDE_DIRS app board services ui/core ui/views tools
    REQUIRES unit_base screen net face events her settings standby harness pinyin
             lvgl m5stack_tab5 esp_lvgl_port esp_hosted esp_lcd esp_lcd_touch esp_io_expander esp_driver_ppa esp_driver_ledc esp_driver_gpio
             esp_driver_i2c esp_driver_jpeg esp_video esp_driver_usb_serial_jtag esp_driver_sdmmc fatfs esp_psram nvs_flash esp_netif esp_event esp_timer
             esp_app_format esp_http_server esp_system)
