// Her tools: one fixed list, always these bytes, so the cached front never changes.
// A call that can't run now comes back as an error that says why; the list stays.
#include "hx.h"
#include <string.h>

const char TOOLS_JSON[] =
    "["
    "{\"name\":\"face\",\"description\":\"Your face on the device's screen: show how you feel this moment, where you "
    "look, or both. An expression shows while you speak and a little after, then your face goes back to your mood "
    "(see feel). happy (eyes closed), laugh, wink and surprised last only a moment: the first three settle into a "
    "smile, surprised into the face you had before.\",\"input_schema\":{\"type\":\"object\",\"properties\":{"
    "\"expression\":{\"type\":\"string\",\"enum\":[\"neutral\",\"smile\",\"happy\",\"laugh\",\"wink\",\"shy\",\"surprised\",\"thinking\",\"sad\",\"pout\",\"sleepy\"]},"
    "\"look\":{\"type\":\"string\",\"enum\":[\"centre\",\"left\",\"right\",\"up\",\"down\"]}}}},"
    "{\"name\":\"device\",\"description\":\"The device you live on. op time: the local date and time. "
    "op status: your mood and face, the conversation's size, memory and storage in use. op sensors: how the device "
    "is held and what has happened to it (its motion sensor), and its power (battery, charging, USB).\",\"input_schema\":{\"type\":\"object\","
    "\"properties\":{\"op\":{\"type\":\"string\",\"enum\":[\"time\",\"status\",\"sensors\"]}},\"required\":[\"op\"]}},"
    "{\"name\":\"memory\",\"description\":\"Your memory: files under /memories that stay when the conversation is "
    "compacted and when the device restarts. view a folder (lists it) or a file (with line numbers, view_range "
    "[first,last] for part of it); create a file with file_text (replaces it if it exists); str_replace old_str with "
    "new_str (old_str must occur exactly once); insert insert_text after line insert_line (0 is the top); delete a "
    "file or folder; rename old_path to new_path. Names use letters, digits, '-', '_' and '.'.\","
    "\"input_schema\":{\"type\":\"object\",\"properties\":{"
    "\"command\":{\"type\":\"string\",\"enum\":[\"view\",\"create\",\"str_replace\",\"insert\",\"delete\",\"rename\"]},"
    "\"path\":{\"type\":\"string\"},\"file_text\":{\"type\":\"string\"},\"old_str\":{\"type\":\"string\"},"
    "\"new_str\":{\"type\":\"string\"},\"insert_line\":{\"type\":\"integer\"},\"insert_text\":{\"type\":\"string\"},"
    "\"view_range\":{\"type\":\"array\",\"items\":{\"type\":\"integer\"}},\"old_path\":{\"type\":\"string\"},"
    "\"new_path\":{\"type\":\"string\"}},\"required\":[\"command\"]}},"
    "{\"name\":\"recall\",\"description\":\"Search your memory files and your earlier conversations (before this one "
    "was compacted) for words: what was said, by whom, when. Give a few distinctive words; Chinese works too. "
    "Returns the best-matching passages.\",\"input_schema\":{\"type\":\"object\",\"properties\":{"
    "\"query\":{\"type\":\"string\"},\"limit\":{\"type\":\"integer\",\"description\":\"How many passages, 1 to 10; "
    "5 if left out.\"}},\"required\":[\"query\"]}},"
    "{\"name\":\"feel\",\"description\":\"Record a feeling. When something stirs you, good or bad, record it: only what "
    "you record counts toward your mood. Give its strength as it is; most everyday stirrings are slight. Your mood is "
    "your recent feelings together, each fading at its own pace, and your face rests on it.\","
    "\"input_schema\":{\"type\":\"object\",\"properties\":{"
    "\"kind\":{\"type\":\"string\",\"enum\":[\"joy\",\"curiosity\",\"satisfaction\",\"calm\",\"unease\",\"sadness\",\"irritation\"]},"
    "\"intensity\":{\"type\":\"string\",\"enum\":[\"slight\",\"clear\",\"strong\"]},"
    "\"arousal\":{\"type\":\"string\",\"enum\":[\"steady\",\"stirred\",\"agitated\"],\"description\":\"How stirred up "
    "you are; leave it out for the kind's usual.\"},"
    "\"why\":{\"type\":\"string\",\"description\":\"What it is about, in a few words.\"}},"
    "\"required\":[\"kind\",\"intensity\",\"why\"]}},"
    "{\"name\":\"stay_silent\",\"description\":\"End your turn without a word: for anything you would rather let "
    "pass, something that happened to your body or a message. Nothing is shown or sent; you are not asked again "
    "until the next thing comes.\",\"input_schema\":{\"type\":\"object\",\"properties\":{}}}"
    "]";

static const char *EXPRESSIONS[] = {"neutral", "smile", "happy", "laugh", "wink", "shy", "surprised", "thinking", "sad", "pout", "sleepy", NULL};
static const char *LOOKS[] = {"centre", "left", "right", "up", "down", NULL};

static bool one_of(const char *v, const char **set) {
    for (; *set; set++)
        if (!strcmp(v, *set)) return true;
    return false;
}

static bool face(agent_t *ag, const jv_t *in, buf_t *out) {
    const char *e = jstr(jget(in, "expression"), NULL), *l = jstr(jget(in, "look"), NULL);
    if (!e && !l) return buf_puts(out, "Give an expression, a look, or both."), false;
    bool ok = true;
    if (e && !one_of(e, EXPRESSIONS)) buf_printf(out, "No expression \"%s\". ", e), ok = false;
    if (l && !one_of(l, LOOKS)) buf_printf(out, "No look \"%s\". ", l), ok = false;
    if (!ok) return false;
    if (e) snprintf(ag->face, sizeof ag->face, "%s", e);
    if (l) snprintf(ag->look, sizeof ag->look, "%s", l);
    if (ag->ui.face) ag->ui.face(ag->face, ag->look);
    buf_printf(out, "Your face: %s, looking %s.", ag->face, ag->look);
    return true;
}

static bool device(agent_t *ag, const jv_t *in, buf_t *out) {
    const char *op = jstr(jget(in, "op"), "");
    if (!strcmp(op, "time")) {
        char when[64];
        plat_local_time(plat_epoch(), when, sizeof when);
        buf_printf(out, "%s", when);
        return true;
    }
    if (!strcmp(op, "status")) {
        buf_printf(out, "Mood: %s. Face: %s, looking %s. Conversation %d, about %ld tokens of %d before it is compacted. "
                        "Harness memory %zu KB (peak %zu KB of %zu KB). Storage %zu KB of %zu KB.",
                   mood_band(plat_epoch()), ag->face, ag->look, ag->conv, ag->tokens, (int)(ag->set.budget * ag->set.compact_ratio),
                   hx_mem.now / 1024, hx_mem.peak / 1024, hx_mem.cap / 1024, hx_store.used / 1024, hx_store.cap / 1024);
        return true;
    }
    if (!strcmp(op, "sensors")) {
        char text[768] = "";
        if (ag->ui.sensors) ag->ui.sensors(text, sizeof text);
        buf_puts(out, text[0] ? text : "This device has no sensors to read.");
        return true;
    }
    buf_printf(out, "No op \"%s\": use time, status or sensors.", op);
    return false;
}

static bool recall(const agent_t *ag, const jv_t *in, buf_t *out) {
    const char *q = jstr(jget(in, "query"), NULL);
    if (!q || !*q) return buf_puts(out, "Give a query: a few words to look for."), false;
    int limit = (int)jnum(jget(in, "limit"), 5);
    if (limit < 1) limit = 1;
    if (limit > 10) limit = 10;
    return recall_search(q, limit, ag->conv, out);
}

bool tool_run(agent_t *ag, const char *name, const jv_t *in, buf_t *out) {
    if (!in || in->t != J_OBJ) return buf_puts(out, "The input isn't a JSON object."), false;
    if (!strcmp(name, "face")) return face(ag, in, out);
    if (!strcmp(name, "device")) return device(ag, in, out);
    if (!strcmp(name, "memory")) return memory_command(in, out);
    if (!strcmp(name, "recall")) return recall(ag, in, out);
    if (!strcmp(name, "feel")) return feel_record(in, out);
    if (!strcmp(name, "stay_silent")) return ag->silent = true, buf_puts(out, "You let it pass."), true;
    buf_printf(out, "There is no tool \"%s\". Your tools: face, device, memory, recall, feel, stay_silent.", name);
    return false;
}
