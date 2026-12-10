# The harness on the computer (Windows, MSVC). The core is the same code the unit will build.
cmake_minimum_required(VERSION 3.20)
project(harness C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(harness
    core/util.c core/http.c core/agent.c core/tools.c core/memory.c core/recall.c core/mood.c
    platform/host/plat_host.c
    host/main.c)
target_include_directories(harness PRIVATE core platform)
target_compile_definitions(harness PRIVATE _CRT_SECURE_NO_WARNINGS)
target_compile_options(harness PRIVATE /utf-8 /W4 /wd4100 /wd4996 /wd4200)
target_link_libraries(harness PRIVATE ws2_32)
