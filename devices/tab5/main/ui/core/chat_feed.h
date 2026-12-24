#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The chat with her as entries, read from the same text the chat page in a browser reads (her_chat_read), so the two
// cannot differ. On the screen's task

typedef enum { SAID_YOU, SAID_HER, SAID_THINKING, SAID_TOOL, SAID_HAPPENED, SAID_NOTE } said_t;

typedef struct {
    said_t kind;
    bool withdrawn;         // her words, which her engine then did not keep
    char *text;
    size_t n, cap;
} said_entry_t;

// Read what is new. True if there was something
bool chat_feed_poll(void);

// Entries are numbered from her start; the oldest are let go. From chat_feed_first() to before chat_feed_end()
uint32_t chat_feed_first(void);
uint32_t chat_feed_end(void);
const said_entry_t *chat_feed_at(uint32_t i);
