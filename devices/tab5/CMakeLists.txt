# The M5Stack Tab5 (ADR-015): her on its 1280 x 720 screen, with its keyboard, her files on its SD card. One of this
# repository's devices, each its own ESP-IDF project under devices/.
cmake_minimum_required(VERSION 3.22)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components")
idf_build_set_property(MINIMAL_BUILD ON)
if(CMAKE_HOST_WIN32)
    set(CMAKE_NINJA_FORCE_RESPONSE_FILE ON)     # a compile's command line has a limit on Windows
endif()
project(XiaomanTab5)

# Her application as one file for the card's apps/ folder, which the Tab5's loader lists and loads (Xiaoman.bin): the
# partition table, which slot starts, the application. The loader passes over a file's bootloader, so there is none
idf_build_get_property(build_dir BUILD_DIR)
idf_build_get_property(python PYTHON)
add_custom_command(OUTPUT "${build_dir}/Xiaoman.bin"
    COMMAND ${python} -m esptool --chip esp32p4 merge-bin -o "${build_dir}/Xiaoman.bin"
            0x8000 "${build_dir}/partition_table/partition-table.bin" 0xf000 "${build_dir}/ota_data_initial.bin"
            0x20000 "${build_dir}/XiaomanTab5.bin"
    DEPENDS "${build_dir}/.bin_timestamp" partition_table_bin blank_ota_data
    COMMENT "Her application for the card: Xiaoman.bin" VERBATIM)
add_custom_target(card_app ALL DEPENDS "${build_dir}/Xiaoman.bin")
add_dependencies(card_app gen_project_binary)

# Never flashed by cable: that would put ESP-IDF's bootloader in place of the Tab5's own, which starts the loader
add_custom_target(not_by_cable
    COMMAND ${CMAKE_COMMAND} -E echo "The Tab5 is not flashed by cable: its bootloader is not this project's. Use Wi-Fi (tools/remote/xh.py ota), or put build/Xiaoman.bin in the card's apps folder and choose it in Applications."
    COMMAND ${CMAKE_COMMAND} -E false VERBATIM)
foreach(t flash app-flash bootloader-flash encrypted-flash)
    if(TARGET ${t})
        add_dependencies(${t} not_by_cable)
    endif()
endforeach()
