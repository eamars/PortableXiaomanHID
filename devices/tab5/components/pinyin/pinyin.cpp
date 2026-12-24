#include "pinyin.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include "pinyinime.h"

using namespace ime_pinyin;

#define LETTERS_MAX 36              // the engine searches 39 at most
#define SYLLABLES_MAX 9             // and reads this many
#define FRONT 5

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static bool ready, picked_last, learned_more;
static char letters[LETTERS_MAX + 1];
static size_t n;
static size_t offers;                // how many candidates the engine has. Asked past them, it gives the first again, or an old one

struct Locked {
    Locked() { pthread_mutex_lock(&lock); }
    ~Locked() { pthread_mutex_unlock(&lock); }
};


static size_t put_utf8(char *out, size_t size, size_t at, const char16 *s, size_t count) {
    for (; *s != 0 && count > 0 && at + 4 <= size; s++, count--) {
        const unsigned c = *s;
        if (c < 0x80) {
            out[at++] = (char) c;
        } else if (c < 0x800) {
            out[at++] = (char) (0xC0 | c >> 6);
            out[at++] = (char) (0x80 | (c & 63));
        } else {
            out[at++] = (char) (0xE0 | c >> 12);
            out[at++] = (char) (0x80 | (c >> 6 & 63));
            out[at++] = (char) (0x80 | (c & 63));
        }
    }
    out[at] = '\0';
    return at;
}


// How many of the letters the engine could read as pinyin; the rest follow them as they are
static size_t read_letters() {
    size_t read = 0;
    im_get_sps_str(&read);
    return read < n ? read : n;
}

static void search() {
    if (n > 0) {
        offers = im_search(letters, n);
    }
    // The engine keeps only what it could read: undoing a pick, it takes any other letter for a fault of its own, and stops
    const size_t read = n > 0 ? read_letters() : 0;
    if (read == 0) {
        im_reset_search();
    } else if (read < n) {
        offers = im_search(letters, read);
    }
}


bool pinyin_open(const char *dictionary, const char *learned) {
    Locked l;
    if (!ready && im_open_decoder(dictionary, learned)) {
        im_set_max_lens(LETTERS_MAX, LETTERS_MAX);
        im_reset_search();
        ready = true;
    }
    return ready;
}


bool pinyin_ready(void) {
    return ready;
}


// The first words of what is being typed, out of it: not the last syllable, which the next letters may still change
static void take_front(char *out, size_t size) {
    const uint16 *start;
    const size_t syllables = im_get_spl_start_pos(start), fixed = im_get_fixed_len();
    size_t take = syllables > FRONT ? FRONT : syllables > 0 ? syllables - 1 : 0;
    take = take < fixed ? fixed : take;
    char16 words[LETTERS_MAX + 1];
    if (read_letters() == 0 || take == 0 || im_get_candidate(0, words, LETTERS_MAX + 1) == NULL) {
        snprintf(out, size, "%s", letters);             // no pinyin: as it was typed
        n = 0;
        letters[0] = '\0';
    } else {
        put_utf8(out, size, 0, words, take);
        const size_t from = start[take];
        memmove(letters, letters + from, n - from + 1);
        n -= from;
    }
    im_reset_search();
    search();
}


void pinyin_add(char c, char *out, size_t size) {
    Locked l;
    out[0] = '\0';
    if (!ready) {
        return;
    }
    if (n == LETTERS_MAX) {
        take_front(out, size);
    }
    letters[n++] = c;
    letters[n] = '\0';
    picked_last = false;
    search();
    const uint16 *start;
    if (out[0] == '\0' && read_letters() < n && im_get_spl_start_pos(start) >= SYLLABLES_MAX) {
        take_front(out, size);
    }
}


void pinyin_back(void) {
    Locked l;
    if (n == 0) {
        return;
    }
    if (picked_last && im_get_fixed_len() > 0) {
        offers = im_cancel_last_choice();
        picked_last = im_get_fixed_len() > 0;
        return;
    }
    const size_t read = read_letters();
    letters[--n] = '\0';
    if (n == 0) {
        im_reset_search();
    } else if (read > n) {
        offers = im_delsearch(n, false, false); // the picks before it stay
    }
    picked_last = false;
}


void pinyin_clear(void) {
    Locked l;
    n = 0;
    letters[0] = '\0';
    picked_last = false;
    if (ready) {
        im_reset_search();
    }
}


bool pinyin_typing(void) {
    return n > 0;
}


void pinyin_line(char *out, size_t size) {
    Locked l;
    out[0] = '\0';
    if (n == 0) {
        return;
    }
    size_t at = 0;
    const size_t fixed = im_get_fixed_len(), read = read_letters();
    const uint16 *start;
    const size_t syllables = im_get_spl_start_pos(start);
    char16 words[LETTERS_MAX + 1];
    if (fixed > 0 && im_get_candidate(0, words, LETTERS_MAX + 1) != NULL) {
        at = put_utf8(out, size, at, words, fixed);
    }
    for (size_t i = fixed; i < syllables && read > 0; i++) {
        const size_t from = start[i], to = start[i + 1];
        if (to > read || at + (to - from) + 2 > size) {
            break;
        }
        memcpy(out + at, letters + from, to - from);
        at += to - from;
        if ((i + 1 < syllables || read < n) && out[at - 1] != '\'') {
            out[at++] = ' ';
        }
    }
    const size_t rest = n - read;
    if (at + rest + 1 <= size) {
        memcpy(out + at, letters + read, rest);
        at += rest;
    }
    out[at] = '\0';
}


void pinyin_letters(char *out, size_t size) {
    Locked l;
    snprintf(out, size, "%s", letters);
}


bool pinyin_candidate(int i, char *out, size_t size) {
    Locked l;
    char16 words[LETTERS_MAX + 1];
    if (n == 0 || read_letters() == 0 || i < 0 || (size_t) i >= offers || im_get_candidate((size_t) i, words, LETTERS_MAX + 1) == NULL || words[0] == 0) {
        return false;
    }
    // The first is the whole of it, with what was picked already: only what is left to pick is offered
    const size_t fixed = i == 0 ? im_get_fixed_len() : 0;
    put_utf8(out, size, 0, words + fixed, LETTERS_MAX);
    return out[0] != '\0';
}


bool pinyin_pick(int i, char *out, size_t size) {
    Locked l;
    out[0] = '\0';
    const size_t read = read_letters();
    if (n == 0 || read == 0) {
        return false;
    }
    offers = im_choose((size_t) i);
    picked_last = learned_more = true;
    const uint16 *start;
    if (im_get_fixed_len() < im_get_spl_start_pos(start)) {
        return false;
    }
    char16 words[LETTERS_MAX + 1];
    if (im_get_candidate(0, words, LETTERS_MAX + 1) != NULL) {
        put_utf8(out, size, 0, words, LETTERS_MAX);
    }
    memmove(letters, letters + read, n - read + 1);
    n -= read;
    picked_last = false;
    im_reset_search();
    search();
    return true;
}


bool pinyin_save(void) {
    Locked l;
    if (!ready || !learned_more) {
        return false;
    }
    im_flush_cache();
    learned_more = false;
    return true;
}
