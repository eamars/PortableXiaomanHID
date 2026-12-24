# The agent harness (harness/, ADR-002): its portable core and its ESP-IDF layer
set(H ${CMAKE_CURRENT_LIST_DIR}/../../harness)
idf_component_register(
    SRCS ${H}/core/util.c ${H}/core/http.c ${H}/core/agent.c ${H}/core/tools.c ${H}/core/memory.c ${H}/core/recall.c ${H}/core/mood.c
         ${H}/platform/esp/plat_esp.c
    INCLUDE_DIRS ${H}/core ${H}/platform ${H}/platform/esp
    PRIV_REQUIRES esp_timer freertos lwip heap log esp-tls mbedtls nvs_flash)
# Its buffers are bounded on purpose: a long name is cut, never overrun
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-format-truncation)
