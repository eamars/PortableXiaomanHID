# Her face (ADR-001, ADR-007): her pack, her layers composed into a frame, and her alive in it. Which layout and where on
# the screen is the device's
idf_component_register(SRCS face_pack.c face_layers.c planes.c her_face.c her_touch.c her_web.c
                       INCLUDE_DIRS include
                       REQUIRES lvgl
                       PRIV_REQUIRES unit_base screen events net esp_lvgl_port esp_http_server esp_partition esp_timer esp_hw_support nvs_flash freertos heap log)
