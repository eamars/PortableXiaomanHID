# Her agent on a device (ADR-003): her harness run as a task, her questions, her round trip, and the web interface to talk
# to her. What only the device knows (her storage, where her words go, her body) it supplies in her_device_t
idf_component_register(SRCS her.c questions.c pace.c rtt.c talk_web.c
                       INCLUDE_DIRS include
                       PRIV_REQUIRES unit_base events face net harness esp_http_server nvs_flash esp_netif esp_event esp_timer
                                     esp_system freertos heap log
                       EMBED_TXTFILES chat_page.html
                                      ../../harness/characters/claude_chan.md ../../harness/characters/deepseek_chan.md
                                      ../../harness/characters/xiaoman.md)
