# Sources by role (AGENTS.md): app wiring, board bring-up, shared helpers, services (no UI), the UI (its core and
# its views), test and diagnostic tools, generated fonts.
file(GLOB_RECURSE SRC_FILES "*.c" "*.cpp")  # a new file needs `idf.py reconfigure`
set(MAIN_INCLUDE_DIRS app board common services ui/core ui/views tools fonts skins)

set(ALL_DEPS
    freertos
    esp_timer
    esp_app_format
    esp_driver_gpio
    esp_driver_i2c
    esp_driver_spi
    esp_lcd
    esp_lcd_touch
    esp_lcd_sh8601
    esp_lcd_touch_ft3168
    lvgl
    esp_lvgl_port
    nvs_flash
    esp_partition
    espcoredump
    spi_flash
    esp_netif
    esp_event
    esp_wifi
    esp_http_server
    app_update
    mdns
    network_provisioning
    joltwallet__littlefs
    harness
    bno08x
    XPowersLib
)

idf_component_register(
    SRCS ${SRC_FILES}
    INCLUDE_DIRS ${MAIN_INCLUDE_DIRS}
    REQUIRES ${ALL_DEPS}
    EMBED_TXTFILES tools/chat_page.html tools/settings_page.html
                   ../../../harness/characters/claude_chan.md ../../../harness/characters/deepseek_chan.md
    # The skins' button trims (ADR-009, from the Open Weapon Mount Computer: skins/README.md)
    EMBED_FILES skins/claude_action.bin skins/claude_confirm.bin skins/claude_pressed.bin skins/deepseek_action.bin
                skins/deepseek_confirm.bin skins/deepseek_neutral.bin skins/deepseek_pressed.bin)

# Every call to LVGL's lock outside esp_lvgl_port goes through a check that names the task (ui/core/screen.c, ADR-010:
# only the screen's own task should take it)
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=lvgl_port_lock")

# Her face, baked by tools/face_bake/bake_board.py: `idf.py flash` writes it to the `face` partition when it is there
# (over Wi-Fi: POST it to the remote control's /face)
set(FACE_CHARACTER "xiaoman" CACHE STRING "The character whose face idf.py flash writes")
set(FACE_PACK "${CMAKE_SOURCE_DIR}/../../tools/face_bake/board/${FACE_CHARACTER}.bin")
if(EXISTS "${FACE_PACK}")
    esptool_py_flash_to_partition(flash "face" "${FACE_PACK}")
else()
    message(WARNING "No face at ${FACE_PACK}: run tools/face_bake/bake_board.py ${FACE_CHARACTER}")
endif()
