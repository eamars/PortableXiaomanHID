#pragma once

#include <stdbool.h>

#include "esp_http_server.h"

// Typing Chinese (ADR-015): the pinyin engine with its dictionary from the card, what it learns kept there, and whether the
// line takes Chinese or English, kept across restarts. Without the dictionary there is only English
void chinese_start(void);
bool chinese_ready(void);

bool chinese_on(void);
void chinese_switch(void);

// A key was typed: what was learned is written once none has been for a while. Meanwhile (about a second) the engine cannot be
// asked: keys wait
void chinese_typed(void);
bool chinese_busy(void);

// POST /pinyin: the dictionary, onto the card
esp_err_t chinese_post(httpd_req_t *req);
