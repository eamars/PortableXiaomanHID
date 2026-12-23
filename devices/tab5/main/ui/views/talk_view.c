#include "talk_view.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "chat_feed.h"
#include "chinese.h"
#include "chinese_view.h"
#include "choices_view.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "fonts.h"
#include "her.h"
#include "her_face.h"
#include "history_view.h"
#include "keyboard.h"
#include "loader.h"
#include "look.h"
#include "pinyin.h"
#include "planes.h"
#include "power.h"
#include "questions.h"
#include "screen.h"
#include "words.h"

// Places and sizes as in the mockup (docs/developments_plans/ADR-015-tab5/mockup)
#define BOX_X 410
#define BOX_Y 430
#define BOX_W 846
#define BOX_H 200
#define BOX_RADIUS 18
#define WORDS_X 32
#define WORDS_Y 44
#define WORDS_W 724
#define WORDS_LINES 3                // more than that moves up inside the box, which keeps its size
#define TAG_X 436
#define TAG_Y 404
#define TAG_H 52
#define LINE_X 24
#define LINE_Y 646
#define LINE_W 1232
#define LINE_H 62
#define LINE_RADIUS 14
#define LINE_PAD 24
#define TYPED_X 74                  // after the language's sign
#define SIGN_X 16
#define SIGN_W 44
#define SIGN_H 40
#define CURSOR_W 3
#define DOT 14

#define KEYS_EVERY_MS 15
#define KEYS_AT_ONCE_MS 10
#define FEED_EVERY_MS 30
#define TOP_EVERY_MS 1000
#define DOTS_EVERY_MS 300
#define BLINK_MS 530

// Her words appear at this many letters a second, faster the more of them wait; a letter of Chinese counts as LETTERS_CJK
#define LETTERS_S 32
#define LETTERS_CJK 3
#define CATCH_UP_LETTERS 150        // this many waiting: twice as fast
#define LINGER_MS 1500              // an emotion stays while they are read
#define LINGER_LETTER_MS 25
#define LINGER_MAX_MS 6000

#define TYPED_MAX 1000              // bytes; the chat takes 2 KB
#define TYPED_ROOM (TYPED_MAX + PINYIN_WORDS_MAX)           // what was begun in pinyin before it was full still fits
#define TELL_LEFT 30                // letters: from here the line says how many more fit
#define SAY_MS 4000
#define BLANK_MAX 64
#define ASK_WAIT_MS 3000            // a question lets her finish what she is saying, but not for longer

static struct {
    lv_obj_t *box, *tag, *tag_text, *room, *words, *dots[3];
    uint32_t entry;                 // which of the chat's entries it shows
    bool any;
    uint32_t unheard;               // the chat's entries before this one were shown: seen again, they are there at once
    size_t said;                    // bytes of it shown
    float due;                      // letters due and not shown yet
    uint32_t last_ms, until;
    bool saying, lingering;
} box;

// Her question, or the answer you gave it, stands in the box in place of the chat's last words
#define NOT_THE_CHAT 0x80000000u    // its number among the entries, which are counted from 0
static struct {
    bool on;
    said_entry_t e;
    char text[QUESTION_TEXT];
    uint32_t number, since;         // the chat's entries from here on are newer
} aside;

static void hint_changed(void);

static struct {
    question_t q;
    bool open, asked, offered;      // there is one; it is or was in the box; its answers are on the screen
    uint32_t version;
} ask;

static struct {
    lv_obj_t *line, *room, *before, *pinyin, *cursor, *after, *hint, *sign, *sign_text;
    lv_timer_t *blink;
    char text[TYPED_ROOM + 1];
    lv_obj_t *note;                 // at its right end: how many more letters fit, or why Enter did nothing
    uint32_t busy_until;            // Enter was refused: she has too many messages waiting
    size_t at;                      // where the cursor is
} typed;

static lv_obj_t *clock_text, *battery_text, *menu;


static void set_text(lv_obj_t *label, const char *text) {
    if (strcmp(lv_label_get_text(label), text)) {
        lv_label_set_text(label, text);
    }
}

static lv_obj_t *plain(lv_obj_t *parent) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_scrollable(o, false);
    return o;
}

static lv_obj_t *text(lv_obj_t *parent, text_size_t size, lv_color_t colour) {
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font(size), 0);
    lv_obj_set_style_text_color(l, colour, 0);
    lv_label_set_text(l, "");
    return l;
}

// A rounded shape hides her everywhere but at its corners: two rectangles
static void cover(plane_t across, plane_t down, int32_t x, int32_t y, int32_t w, int32_t h, int32_t radius) {
    const lv_area_t a = {x + radius, y, x + w - 1 - radius, y + h - 1}, b = {x, y + radius, x + w - 1, y + h - 1 - radius};
    planes_cover(across, &a);
    planes_cover(down, &b);
}

static size_t next_letter(const char *s, size_t at) {
    at++;
    while (((unsigned char) s[at] & 0xC0) == 0x80) {
        at++;
    }
    return at;
}

static size_t letter_before(const char *s, size_t at) {
    do {
        at--;
    } while (at > 0 && ((unsigned char) s[at] & 0xC0) == 0x80);
    return at;
}

static int letters(const char *s) {
    return (unsigned char) *s >= 0xE3 ? LETTERS_CJK : 1;        // its first byte: U+3000 and up
}


// ---- The box ----------------------------------------------------------------------------------------------------

static void show_words(const said_entry_t *e, bool fresh, int rows_under) {
    words_show(box.words, e->text, e->n, box.said, fresh, rows_under);
}


static void show_dots(bool on) {
    static uint32_t step;
    const int32_t y = words_bottom(box.words) + (font(TEXT_30)->line_height - DOT) / 2;
    step++;
    for (uint32_t i = 0; i < 3; i++) {
        lv_obj_set_hidden(box.dots[i], !on);
        if (on) {
            lv_obj_set_pos(box.dots[i], (int32_t) i * (DOT + 12), y);
            lv_obj_set_style_bg_opa(box.dots[i], (step + 2 - i) % 3 == 0 ? LV_OPA_COVER : (step + 2 - i) % 3 == 1 ? LV_OPA_60 : LV_OPA_30, 0);
        }
    }
}


// What the box shows: the last thing you or she said. While what you said has no answer, why: her engine cannot be reached,
// her agent is off; or, before anything was said, why she could not start
static bool find(uint32_t *which) {
    const uint32_t end = chat_feed_end();
    uint32_t note = end;
    for (uint32_t i = end; i > chat_feed_first(); i--) {
        const said_entry_t *e = chat_feed_at(i - 1);
        if (e->n == 0) {
            continue;
        }
        if (e->kind == SAID_NOTE) {
            if (i == end && strncmp(e->text, "Not started", 11) == 0) {
                *which = i - 1;
                return true;
            }
            if (note == end && e->text[0] != '/') {
                note = i - 1;
            }
            continue;
        }
        // Words with nothing in them to draw (an emoji alone) would leave the box empty
        const bool blank = e->n < BLANK_MAX && words_width(font(TEXT_30), e->text, e->n) == 0;
        if (!blank && (e->kind == SAID_YOU || (e->kind == SAID_HER && !e->withdrawn))) {
            *which = e->kind == SAID_YOU && note != end ? note : i - 1;
            return true;
        }
    }
    return false;
}


static void put_aside(said_t kind, const char *words) {
    snprintf(aside.text, sizeof aside.text, "%s", words);
    aside.e = (said_entry_t) {.kind = kind, .text = aside.text, .n = strlen(aside.text)};
    aside.number = NOT_THE_CHAT | (aside.number + 1);
    aside.since = chat_feed_end();
    aside.on = true;
}


// Her open question, as it comes and goes
static void look_for_question(void) {
    const uint32_t v = questions_version();
    if (v != ask.version) {
        ask.version = v;
        const uint32_t was = ask.open ? ask.q.id : 0;
        ask.open = questions_first(&ask.q);
        if (was != 0 && (!ask.open || ask.q.id != was)) {
            aside.on = aside.on && aside.e.kind == SAID_YOU;    // over: its answer may stand there, itself not
            ask.asked = ask.offered = false;
            box.unheard = chat_feed_end();                      // what she said beside it is no news any more
            choices_view_show(NULL);
            hint_changed();
        }
    }
    const int64_t open_ms = ask.open ? ask.q.seconds * 1000 - (ask.q.deadline_us - esp_timer_get_time()) / 1000 : 0;
    if (ask.open && !ask.asked && (!box.saying || open_ms > ASK_WAIT_MS)) {
        ask.asked = true;
        put_aside(SAID_HER, ask.q.text);
        hint_changed();
    }
}


// What the box shows now, and its number; NULL: nothing yet. What you say to her takes the place of her question, what she
// says that of the answer you gave
static const said_entry_t *current(uint32_t *which) {
    uint32_t i;
    const bool found = find(&i);
    if (aside.on && found && i >= aside.since && (aside.e.kind == SAID_YOU || chat_feed_at(i)->kind == SAID_YOU)) {
        aside.on = false;
    }
    *which = aside.on ? aside.number : found ? i : 0;
    return aside.on ? &aside.e : found ? chat_feed_at(i) : NULL;
}


static bool answered(const char *words) {
    char err[96];
    const bool taken = questions_answer(ask.q.id, words, "on the screen", err, sizeof err);
    if (taken) {
        put_aside(SAID_YOU, words);
    }
    return taken;
}

static void picked(const char *words) {
    answered(words);
}


// Whether her question can be read and answered on this screen: asked before it is put there. The asker may have stopped
// waiting when this runs, so what it finds goes back with it
typedef struct {
    const question_t *q;
    int lines, too_long;            // the question's lines, and the answer that is too long; -1: none
} fit_t;

static void try_fit(void *arg) {
    fit_t *f = arg;
    const lv_font_t *big = font(TEXT_30);
    lv_obj_t *trial = words_create(lv_layer_top(), big, C_TEXT, WORDS_W, 0);
    lv_obj_set_hidden(trial, true);
    words_show(trial, f->q->text, strlen(f->q->text), strlen(f->q->text), true, 0);
    f->lines = (int) (words_bottom(trial) / big->line_height);
    lv_obj_delete(trial);
    for (int i = f->q->n - 1; i >= 0; i--) {
        f->too_long = choices_view_fits(f->q->answers[i]) ? f->too_long : i;
    }
}

static bool question_fits(const question_t *q, char *err, size_t err_size) {
    fit_t f = {.q = q, .too_long = -1};
    if (!screen_run_wait(try_fit, &f, sizeof f, 2000)) {
        return true;                                    // the screen too busy to measure: taken
    }
    if (f.lines > WORDS_LINES) {
        snprintf(err, err_size, "the question takes %d lines on the screen and %d fit: shorten it", f.lines, WORDS_LINES);
    } else if (f.too_long >= 0) {
        snprintf(err, err_size, "the answer \"%s\" is too long for its button: one line of about 35 letters fits", q->answers[f.too_long]);
    }
    return f.lines <= WORDS_LINES && f.too_long < 0;
}


static void show_entry(uint32_t which, const said_entry_t *e) {
    char name[40] = "";
    // The first thing shown is from before: there at once, not said again
    const bool saying = e->kind == SAID_HER && box.any && which >= box.unheard;
    if (which < NOT_THE_CHAT) {
        box.unheard = LV_MAX(box.unheard, which + 1);
    }
    box.entry = which;
    box.any = true;
    box.said = saying ? 0 : e->n;
    box.due = 0;
    lv_obj_set_hidden(box.box, false);
    cover(PLANE_BOX, PLANE_BOX_SIDES, BOX_X, BOX_Y, BOX_W, BOX_H, BOX_RADIUS);
    if (e->kind == SAID_HER) {
        her_setting("name", name, sizeof name);
        if (saying) {
            box.saying = true;
            her_face_talking(true);
        }
    } else if (e->kind == SAID_YOU) {
        strcpy(name, "You");
    }
    lv_obj_set_hidden(box.tag, name[0] == '\0');
    lv_label_set_text(box.tag_text, name);
    lv_obj_set_style_bg_color(box.tag, e->kind == SAID_HER ? look_her_colour() : C_YOU, 0);
    show_words(e, true, 0);
}


static void stop_saying(uint32_t now) {
    if (box.saying) {
        box.saying = false;
        her_face_talking(false);
        const uint32_t linger = LINGER_MS + LINGER_LETTER_MS * (uint32_t) box.said / 2;
        box.until = now + (linger < LINGER_MAX_MS ? linger : LINGER_MAX_MS);
        box.lingering = true;
    }
}


static void box_tick(uint32_t now) {
    static uint32_t dots_ms;
    uint32_t which;
    chat_feed_poll();
    look_for_question();
    const said_entry_t *e = current(&which);
    if (e == NULL) {
        return;
    }
    if (!box.any || which != box.entry) {
        stop_saying(now);
        show_entry(which, e);
        dots_ms = now - DOTS_EVERY_MS;
    }
    if (ask.asked && !ask.offered && (box.entry != aside.number || box.said == e->n)) {     // once it has been read out
        ask.offered = true;
        choices_view_show(&ask.q);
        questions_seen(ask.q.id);
    }
    if (e->kind != SAID_HER) {
        const bool waiting = her_busy();
        box.said = e->n;
        show_words(e, false, waiting ? 1 : 0);
        if (now - dots_ms >= DOTS_EVERY_MS) {
            dots_ms = now;
            show_dots(waiting);
        }
        return;
    }
    show_dots(false);
    if (box.said > e->n) {
        box.said = e->n;
    }
    if (box.said < e->n) {
        float waiting = 0;
        for (size_t i = box.said; i < e->n; i = next_letter(e->text, i)) {
            waiting += letters(e->text + i);
        }
        box.due += (float) (now - box.last_ms) / 1000 * LETTERS_S * (1 + waiting / CATCH_UP_LETTERS);
        const size_t before = box.said;
        while (box.said < e->n && box.due >= letters(e->text + box.said)) {
            box.due -= letters(e->text + box.said);
            box.said = next_letter(e->text, box.said);
        }
        if (box.said != before) {
            if (!box.saying) {                          // more of them, after a wait
                box.saying = true;
                her_face_talking(true);
            }
        }
    } else {
        box.due = 0;
        stop_saying(now);
    }
    show_words(e, false, 0);                            // also with no new letter: the text may have moved in memory
}


bool talk_view_saying(void) {
    return box.saying;
}


// ---- The line you type in ----------------------------------------------------------------------------------------

// What is to be said at the line's end; the room for the letters is less by that
static void show_note(void) {
    const int left = LV_MAX(0, (TYPED_MAX - (int) strlen(typed.text)) / (chinese_on() ? 3 : 1));
    char s[48] = "";
    if (typed.busy_until != 0) {
        snprintf(s, sizeof s, "Not sent yet: she is busy");
    } else if (left == 0) {
        snprintf(s, sizeof s, "Full");
    } else if (left <= TELL_LEFT) {
        snprintf(s, sizeof s, "%d left", left);
    }
    set_text(typed.note, s);
    lv_obj_set_style_text_color(typed.note, left == 0 || typed.busy_until != 0 ? C_WARNING : C_HINT, 0);
    const int32_t w = s[0] != '\0' ? words_width(font(TEXT_22), s, strlen(s)) + 20 : 0;
    lv_obj_set_width(typed.room, LINE_W - TYPED_X - LINE_PAD - w);
}


// Only the letters in view go to the labels: a long line laid out whole at every key would keep the screen waiting
static void put_part(lv_obj_t *label, const char *s, size_t n) {
    static char part[TYPED_ROOM + 1];
    memcpy(part, s, n);
    part[n] = '\0';
    set_text(label, part);
}


static void line_changed(void) {
    static int32_t from;                                // how far a long line is moved to the left
    const lv_font_t *f = font(TEXT_30);
    const char *s = typed.text;
    const size_t n = strlen(s);
    // What is typed in pinyin, not picked yet, stands at the cursor, underlined
    char pinyin[PINYIN_WORDS_MAX];
    pinyin_line(pinyin, sizeof pinyin);
    set_text(typed.pinyin, pinyin);
    lv_obj_set_hidden(typed.hint, n > 0 || pinyin[0] != '\0');
    show_note();
    lv_obj_update_layout(typed.room);
    const int32_t room = lv_obj_get_width(typed.room) - CURSOR_W - 1;
    const int32_t before_w = words_width(f, s, typed.at), w = before_w + words_width(f, pinyin, strlen(pinyin));
    int32_t after_w, left_out;
    const size_t after_n = words_fit(f, s + typed.at, n - typed.at, room, &after_w);
    from = LV_CLAMP(0, from, LV_MAX(0, w + after_w - room));    // no empty room at its end while there is more at its start
    from = LV_CLAMP(w - room, from, w);
    const size_t start = words_fit(f, s, typed.at, from, &left_out);
    put_part(typed.before, s + start, typed.at - start);
    put_part(typed.after, s + typed.at, after_n);
    lv_obj_set_x(typed.before, left_out - from);
    lv_obj_set_x(typed.pinyin, before_w - from);
    lv_obj_set_x(typed.cursor, w - from);
    lv_obj_set_x(typed.after, w - from + CURSOR_W);
    lv_obj_set_hidden(typed.cursor, false);             // lit while you type
    lv_timer_reset(typed.blink);
}


static void insert(const char *words) {
    const size_t n = strlen(typed.text), more = strlen(words);
    if (n + more <= TYPED_ROOM) {
        memmove(typed.text + typed.at + more, typed.text + typed.at, n - typed.at + 1);
        memcpy(typed.text + typed.at, words, more);
        typed.at += more;
    }
    line_changed();
}


static void show_language(void) {
    const bool chinese = chinese_on();
    lv_obj_set_hidden(typed.sign, !chinese_ready());        // no dictionary: English is all there is
    set_text(typed.sign_text, chinese ? "中" : "En");
    lv_obj_set_style_bg_color(typed.sign, chinese ? C_CURSOR : C_SIGN_OFF, 0);
    lv_obj_set_style_text_color(typed.sign_text, chinese ? C_TEXT : C_LINE_TEXT, 0);
}

static void hint_changed(void) {
    set_text(typed.hint, ask.asked && ask.q.n == 0 ? "Your answer" : "Say something");
}

static void language_changed(void) {
    show_language();
    line_changed();
}

static void tap_language(lv_event_t *e) {
    (void) e;
    chinese_view_switch();
}


static void line_key(uint32_t key) {
    char *s = typed.text;
    const size_t n = strlen(s);
    if (key == KEY_LANGUAGE) {
        chinese_view_switch();
        return;
    }
    if (n >= TYPED_MAX && key >= ' ' && key < 127 && !pinyin_typing()) {
        return;                                         // full, and says so
    }
    if (chinese_on() && chinese_view_key(key)) {
        return;
    }
    if (n == 0 && choices_view_key(key)) {
        return;
    }
    if (key == LV_KEY_ENTER) {
        while (*s == ' ') {
            s++;
        }
        if (*s != '\0') {
            // A question without choices takes what is typed as its answer
            if ((ask.asked && ask.q.n == 0 && strlen(s) < QUESTION_TEXT && answered(s)) || her_send(s)) {
                typed.text[0] = '\0';
                typed.at = 0;
                typed.busy_until = 0;
            } else {                                    // she has too many waiting: kept in the line
                typed.busy_until = lv_tick_get() + SAY_MS;
            }
        }
    } else if (key == LV_KEY_BACKSPACE && typed.at > 0) {
        const size_t to = letter_before(s, typed.at);
        memmove(s + to, s + typed.at, n - typed.at + 1);
        typed.at = to;
    } else if (key == LV_KEY_DEL && typed.at < n) {
        const size_t to = next_letter(s, typed.at);
        memmove(s + typed.at, s + to, n - to + 1);
    } else if (key == LV_KEY_LEFT && typed.at > 0) {
        typed.at = letter_before(s, typed.at);
    } else if (key == LV_KEY_RIGHT && typed.at < n) {
        typed.at = next_letter(s, typed.at);
    } else if (key == LV_KEY_UP) {
        history_view_open();
    } else if (key >= ' ' && key < 127) {
        insert((const char[2]) {(char) key, '\0'});
        return;
    } else {
        return;
    }
    line_changed();
}


static void take_keys(lv_timer_t *t) {
    (void) t;
    uint32_t key;
    const uint32_t start = lv_tick_get();               // however many there are, the screen is drawn between them
    while (lv_tick_elaps(start) < KEYS_AT_ONCE_MS && !chinese_busy() && keyboard_next(&key)) {
        key &= ~KEY_HELD;
        chinese_typed();
        if (history_view_shown()) {
            history_view_key(key);
        } else {
            line_key(key);
        }
    }
}


static void blink(lv_timer_t *t) {
    (void) t;
    if (!history_view_shown()) {
        lv_obj_set_hidden(typed.cursor, !lv_obj_is_hidden(typed.cursor));
    }
}


// ---- The top: the time, the battery, the menu -------------------------------------------------------------------

static void top(lv_timer_t *t) {
    (void) t;
    char s[16] = "";
    const time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    if (tm.tm_year + 1900 >= 2025) {                    // not before the network told the time
        strftime(s, sizeof s, "%H:%M", &tm);
    }
    set_text(clock_text, s);
    battery_t b;
    s[0] = '\0';
    if (power_battery(&b)) {
        snprintf(s, sizeof s, "%d%%", b.percent);
    }
    set_text(battery_text, s);
    if (typed.busy_until != 0 && (int32_t) (lv_tick_get() - typed.busy_until) >= 0) {
        typed.busy_until = 0;
        line_changed();
    }
    if (chinese_ready() == lv_obj_is_hidden(typed.sign)) {      // its dictionary has been read
        show_language();
    }
}


static void toggle_menu(lv_event_t *e) {
    (void) e;
    lv_obj_set_hidden(menu, !lv_obj_is_hidden(menu));
}

static void open_applications(lv_event_t *e) {
    (void) e;
    loader_ask();
    esp_restart();
}

static void open_history(lv_event_t *e) {
    (void) e;
    history_view_open();
}


// ---- Made -------------------------------------------------------------------------------------------------------

static void make_box(lv_obj_t *screen) {
    box.box = plain(screen);
    lv_obj_set_pos(box.box, BOX_X, BOX_Y);
    lv_obj_set_size(box.box, BOX_W, BOX_H);
    lv_obj_set_style_radius(box.box, BOX_RADIUS, 0);
    lv_obj_set_style_bg_color(box.box, C_BOX, 0);
    lv_obj_set_style_bg_opa(box.box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(box.box, C_BOX_EDGE, 0);
    lv_obj_set_style_border_width(box.box, 1, 0);
    lv_obj_set_clickable(box.box, true);
    lv_obj_add_event_cb(box.box, open_history, LV_EVENT_CLICKED, NULL);
    lv_obj_set_hidden(box.box, true);
    box.room = plain(box.box);
    lv_obj_set_clickable(box.room, false);
    lv_obj_set_pos(box.room, WORDS_X, WORDS_Y);
    lv_obj_set_size(box.room, WORDS_W + 3, WORDS_LINES * font(TEXT_30)->line_height);
    box.words = words_create(box.room, font(TEXT_30), C_TEXT, WORDS_W, WORDS_LINES);
    for (int i = 0; i < 3; i++) {
        box.dots[i] = plain(box.room);
        lv_obj_set_size(box.dots[i], DOT, DOT);
        lv_obj_set_style_radius(box.dots[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(box.dots[i], C_TEXT, 0);
        lv_obj_set_hidden(box.dots[i], true);
    }
    lv_obj_t *log = lv_label_create(box.box);
    lv_obj_set_style_text_font(log, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(log, C_TEXT, 0);
    lv_label_set_text(log, LV_SYMBOL_LIST);
    lv_obj_align(log, LV_ALIGN_BOTTOM_RIGHT, -24, -18);

    box.tag = plain(screen);
    lv_obj_set_pos(box.tag, TAG_X, TAG_Y);
    lv_obj_set_size(box.tag, LV_SIZE_CONTENT, TAG_H);
    lv_obj_set_style_pad_hor(box.tag, 26, 0);
    lv_obj_set_style_radius(box.tag, 12, 0);
    lv_obj_set_style_bg_opa(box.tag, LV_OPA_COVER, 0);
    lv_obj_set_hidden(box.tag, true);
    box.tag_text = text(box.tag, TEXT_26, C_TEXT);
    lv_obj_align(box.tag_text, LV_ALIGN_LEFT_MID, 0, 0);
}


static void make_line(lv_obj_t *screen) {
    lv_obj_t *line = typed.line = plain(screen);
    lv_obj_set_pos(line, LINE_X, LINE_Y);
    lv_obj_set_size(line, LINE_W, LINE_H);
    lv_obj_set_style_radius(line, LINE_RADIUS, 0);
    lv_obj_set_style_bg_color(line, C_LINE, 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
    const int32_t h = font(TEXT_30)->line_height;
    typed.room = plain(line);
    lv_obj_set_pos(typed.room, TYPED_X, (LINE_H - h) / 2);
    lv_obj_set_size(typed.room, LINE_W - TYPED_X - LINE_PAD, h);
    typed.hint = text(typed.room, TEXT_30, C_HINT);
    lv_obj_set_x(typed.hint, CURSOR_W + 5);
    lv_label_set_text(typed.hint, "Say something");
    typed.before = text(typed.room, TEXT_30, C_LINE_TEXT);
    typed.after = text(typed.room, TEXT_30, C_LINE_TEXT);
    typed.pinyin = text(typed.room, TEXT_30, C_CURSOR);
    lv_obj_set_style_text_decor(typed.pinyin, LV_TEXT_DECOR_UNDERLINE, 0);
    typed.note = text(line, TEXT_22, C_HINT);
    lv_obj_align(typed.note, LV_ALIGN_RIGHT_MID, -LINE_PAD, 0);
    typed.sign = plain(line);
    lv_obj_set_pos(typed.sign, SIGN_X, (LINE_H - SIGN_H) / 2);
    lv_obj_set_size(typed.sign, SIGN_W, SIGN_H);
    lv_obj_set_ext_click_area(typed.sign, 14);
    lv_obj_set_style_radius(typed.sign, 8, 0);
    lv_obj_set_style_bg_opa(typed.sign, LV_OPA_COVER, 0);
    lv_obj_set_clickable(typed.sign, true);
    lv_obj_add_event_cb(typed.sign, tap_language, LV_EVENT_CLICKED, NULL);
    typed.sign_text = text(typed.sign, TEXT_22, C_TEXT);
    lv_obj_center(typed.sign_text);
    typed.cursor = plain(typed.room);
    lv_obj_set_pos(typed.cursor, 0, 6);
    lv_obj_set_size(typed.cursor, CURSOR_W, h - 12);
    lv_obj_set_style_bg_color(typed.cursor, C_CURSOR, 0);
    lv_obj_set_style_bg_opa(typed.cursor, LV_OPA_COVER, 0);
    cover(PLANE_LINE, PLANE_LINE_SIDES, LINE_X, LINE_Y, LINE_W, LINE_H, LINE_RADIUS);
}


static void make_top(lv_obj_t *screen) {
    lv_obj_t *gear = plain(screen);
    lv_obj_set_size(gear, 88, 72);
    lv_obj_align(gear, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_set_clickable(gear, true);
    lv_obj_add_event_cb(gear, toggle_menu, LV_EVENT_CLICKED, NULL);
    lv_obj_t *sign = lv_label_create(gear);
    lv_obj_set_style_text_font(sign, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(sign, C_TEXT, 0);
    lv_label_set_text(sign, LV_SYMBOL_SETTINGS);
    lv_obj_center(sign);
    battery_text = text(screen, TEXT_22, C_TEXT);
    lv_obj_align(battery_text, LV_ALIGN_TOP_RIGHT, -90, 20);
    clock_text = text(screen, TEXT_22, C_TEXT);
    lv_obj_align(clock_text, LV_ALIGN_TOP_RIGHT, -164, 20);

    menu = plain(screen);
    lv_obj_set_size(menu, 280, 84);
    lv_obj_align(menu, LV_ALIGN_TOP_RIGHT, -24, 72);
    lv_obj_set_style_radius(menu, BOX_RADIUS, 0);
    lv_obj_set_style_bg_color(menu, C_BOX, 0);
    lv_obj_set_style_bg_opa(menu, LV_OPA_COVER, 0);
    lv_obj_set_clickable(menu, true);
    lv_obj_add_event_cb(menu, open_applications, LV_EVENT_CLICKED, NULL);
    lv_obj_center(text(menu, TEXT_26, C_TEXT));
    lv_label_set_text(lv_obj_get_child(menu, 0), "Applications");
    lv_obj_set_hidden(menu, true);
}


int talk_view_over(lv_area_t *out) {
    int n = 0;
    lv_obj_t *const over[TALK_OVER_MAX] = {box.box, box.tag, typed.line, chinese_view_bar(), choices_view_area()};
    for (int i = 0; i < TALK_OVER_MAX; i++) {
        if (!lv_obj_is_hidden(over[i])) {
            lv_obj_get_coords(over[i], &out[n++]);
        }
    }
    return n;
}


void talk_view_create(lv_obj_t *screen) {
    make_box(screen);
    make_line(screen);
    choices_view_create(screen, picked);
    questions_set_fit_check(question_fits);
    chinese_view_create(screen, insert, language_changed);
    make_top(screen);
    history_view_create(screen);
    language_changed();
    top(NULL);
    lv_timer_create(take_keys, KEYS_EVERY_MS, NULL);
    typed.blink = lv_timer_create(blink, BLINK_MS, NULL);
    lv_timer_create(top, TOP_EVERY_MS, NULL);
    box.last_ms = lv_tick_get();
}


bool talk_view_tick(uint32_t now) {
    if (now - box.last_ms >= FEED_EVERY_MS) {
        box_tick(now);
        box.last_ms = now;
        history_view_tick();
    }
    if (box.saying) {
        her_face_talk(now);
    } else if (box.lingering && (int32_t) (now - box.until) >= 0) {
        box.lingering = false;
        her_face_spoke(now);
    }
    return box.saying || box.lingering;
}
