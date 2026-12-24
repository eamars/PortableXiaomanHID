#include "chat_feed.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "her.h"

#define KEPT 200

static said_entry_t kept[KEPT];
static uint32_t first, end;
static size_t from;                 // where in the chat's text the next read starts
static char *line;                  // the line being read, not whole yet
static size_t line_n, line_cap;

// What that line, shown before it is whole, did to the entries: taken back when more of it comes
static struct {
    bool any, added;
    size_t n;
} shown;


uint32_t chat_feed_first(void) { return first; }
uint32_t chat_feed_end(void) { return end; }
const said_entry_t *chat_feed_at(uint32_t i) { return i >= first && i < end ? &kept[i % KEPT] : NULL; }


static bool room(char **p, size_t *cap, size_t n) {
    if (n <= *cap) {
        return true;
    }
    char *more = heap_caps_realloc(*p, n * 2, MALLOC_CAP_SPIRAM);
    if (more == NULL) {
        return false;
    }
    *p = more;
    *cap = n * 2;
    return true;
}


static said_entry_t *last(void) {
    return end > first ? &kept[(end - 1) % KEPT] : NULL;
}

static void add_text(said_entry_t *e, const char *s, size_t n) {
    if (room(&e->text, &e->cap, e->n + n + 1)) {
        memcpy(e->text + e->n, s, n);
        e->n += n;
        e->text[e->n] = '\0';
    }
}

static void add(said_t kind, const char *s, size_t n) {
    if (end - first == KEPT) {
        first++;
    }
    said_entry_t *e = &kept[end % KEPT];
    e->kind = kind;
    e->withdrawn = false;
    e->n = 0;
    end++;
    add_text(e, s, n);
}


static void capital(said_entry_t *e) {
    if (e->n > 0) {
        e->text[0] = (char) toupper((unsigned char) e->text[0]);
    }
}


static bool starts(const char *s, size_t n, const char *with) {
    const size_t k = strlen(with);
    return n >= k && memcmp(s, with, k) == 0;
}

// Whether the line may yet turn out to start with it
static bool may_start(const char *s, size_t n, const char *with) {
    return n < strlen(with) && memcmp(s, with, n) == 0;
}


// A line, or as much of it as there is (whole false), into the entries. False if that is too little to tell what it is
static bool take(const char *s, size_t n, bool whole) {
    static const char YOU[] = "you> ", THINKING[] = "(thinking) ", HAPPENED[] = "[device] Something happened to you: at ",
                      INSTEAD[] = "[in her place] ", HARNESS[] = "[harness] ";
    char name[40];
    her_setting("name", name, sizeof name - 2);
    strcat(name, ": ");
    if (!whole && (s[0] == '[' || may_start(s, n, YOU) || may_start(s, n, THINKING) || may_start(s, n, name))) {
        return false;
    }
    said_entry_t *e = last();
    if (starts(s, n, YOU)) {
        // A command (/reload) is for her harness, not something said to her
        add(s[sizeof YOU - 1] == '/' ? SAID_NOTE : SAID_YOU, s + sizeof YOU - 1, n - (sizeof YOU - 1));
    } else if (starts(s, n, THINKING)) {
        s += sizeof THINKING - 1;
        n -= sizeof THINKING - 1;
        if (n == 0) {
            return true;
        }
        if (e != NULL && e->kind == SAID_THINKING) {
            add_text(e, "\n", 1);
            add_text(e, s, n);
        } else {
            add(SAID_THINKING, s, n);
        }
    } else if (starts(s, n, name)) {
        add(SAID_HER, s + strlen(name), n - strlen(name));
    } else if (starts(s, n, INSTEAD)) {
        add(SAID_HER, s + sizeof INSTEAD - 1, n - (sizeof INSTEAD - 1));
    } else if (starts(s, n, HAPPENED)) {
        add(SAID_HAPPENED, s + sizeof HAPPENED - 1, n - (sizeof HAPPENED - 1));
    } else if (starts(s, n, HARNESS)) {
        add(SAID_NOTE, s + sizeof HARNESS - 1, n - (sizeof HARNESS - 1));
        capital(last());
    } else if (s[0] == '[' && n > 2) {
        if (isdigit((unsigned char) s[1]) || starts(s, n, "[face {")) {
            return true;                                // what a request cost: the page's; and her face is told in words next
        }
        if (starts(s, n, "[the words above were withdrawn")) {
            for (uint32_t i = end; i > first; i--) {
                if (kept[(i - 1) % KEPT].kind == SAID_HER) {
                    kept[(i - 1) % KEPT].withdrawn = true;
                    break;
                }
            }
        }
        if (starts(s, n, "[she let it pass")) {         // what she wrote before she did is not said
            for (uint32_t i = end; i > first; i--) {
                said_entry_t *of = &kept[(i - 1) % KEPT];
                if (of->kind == SAID_YOU || of->kind == SAID_HAPPENED) {
                    break;
                }
                of->withdrawn |= of->kind == SAID_HER;
            }
        }
        add(SAID_TOOL, s + 1, n - 1 - (s[n - 1] == ']'));
        capital(last());
    } else if (e != NULL && (e->kind == SAID_HER || e->kind == SAID_YOU)) {
        add_text(e, "\n", 1);
        add_text(e, s, n);
    } else {
        add(SAID_HER, s, n);                            // the start of her words, no longer kept
    }
    return true;
}


bool chat_feed_poll(void) {
    static char got[2048];
    bool any = false;
    for (;;) {
        size_t next;
        const size_t n = her_chat_read(from, got, sizeof got, &next);
        from = next;
        if (n == 0) {
            return any;
        }
        any = true;
        if (shown.any) {                                // what was shown of the line comes again with the rest of it
            if (shown.added) {
                end--;
            } else {
                last()->n = shown.n;
                last()->text[shown.n] = '\0';
            }
            shown.any = false;
        }
        for (size_t i = 0; i < n; i++) {
            if (got[i] != '\n') {
                if (room(&line, &line_cap, line_n + 1)) {
                    line[line_n++] = got[i];
                }
            } else {
                if (line_n > 0) {
                    take(line, line_n, true);
                }
                line_n = 0;
            }
        }
        if (line_n > 0) {
            const uint32_t before = end;
            const size_t n_before = last() != NULL ? last()->n : 0;
            if (take(line, line_n, false)) {
                shown.any = true;
                shown.added = end != before;
                shown.n = n_before;
            }
        }
    }
}
