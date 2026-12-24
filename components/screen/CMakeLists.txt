# The screen's one owner, its task, and what the rest asks of it (ADR-010); its picture for the remote control
idf_component_register(SRCS screen.c screen_shot.c display_stats.c lv_memory.c
                       INCLUDE_DIRS include
                       REQUIRES lvgl
                       PRIV_REQUIRES unit_base esp_lvgl_port esp_system esp_timer freertos log
                       WHOLE_ARCHIVE)      # LVGL finds its memory in lv_memory.c, which nothing else names
# Every call to LVGL's lock outside esp_lvgl_port goes through a check that names the task (screen.c): only the screen's
# own task should take it
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=lvgl_port_lock")
