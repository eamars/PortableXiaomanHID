// Her tools: one list, the same bytes for the agent's life, so the cached front never changes. The face tool is made
// from what her face can show (her face pack's list); the others are fixed.
// A call that can't run now comes back as an error that says why; the list stays.
#include "hx.h"
#include <string.h>

// Her faces when the device gives none (the computer without a face pack): what animation.py NAME --faces prints
static const char DEFAULT_FACES[] =
    "face\tneutral\tat rest, calm\n"
    "face\thappy\tpleased, a happy smile with your eyes closed (a moment, then smile)\n"
    "face\tlaugh\tsomething is funny (a moment, then smile)\n"
    "face\twink\tplayful, a cheeky wink (a moment, then smile)\n"
    "face\tshy\tembarrassed or flattered, blushing\n"
    "face\tsurprised\tstartled or amazed (a moment, then the face you had)\n"
    "face\tthinking\tworking something out\n"
    "face\tsad\thurt or let down\n"
    "face\tpout\ta little cross, pouting\n"
    "face\tsleepy\ttired, drowsy\n"
    "face\tdizzy\tdizzy, spun or shaken about (a moment, then the face you had)\n"
    "face\tsmile\tcontent, friendly\n"
    "face\tangry\tangry, really cross\n"
    "face\tdisgust\tdisgusted, looking down on something gross\n"
    "face\tsulk\tsulking, ignoring someone on purpose\n"
    "face\tsultry\tflirting, seductive\n"
    "face\tflushed\tflustered and breathless, overwhelmed\n"
    "face\tkiss\toffering a kiss (a moment, then smile)\n"
    "face\ttease\tteasing, sticking your tongue out (a moment, then smile)\n"
    "look\tcentre\n"
    "look\tleft\n"
    "look\tright\n"
    "look\tup\n"
    "look\tdown\n";

static const char OTHER_TOOLS_JSON[] =
    "{\"name\":\"device\",\"description\":\"The device you live on. op time: the local date and time. "
    "op status: your mood and face, what you wear, where you are, the conversation's size, memory and storage in use. op sensors: how the device "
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
    "until the next thing comes.\",\"input_schema\":{\"type\":\"object\",\"properties\":{}}}";

// Only where the device has a screen to ask on (ui.ask)
static const char ASK_TOOL_JSON[] =
    ",{\"name\":\"ask\",\"description\":\"Ask a question on the device's screen: a card over your face with up to "
    "four answers to tap, your own choice among them marked, and a bar counting down its time; or no answers, for one "
    "typed in your chat page. It returns at once and your turn goes on; the answer comes later as something that "
    "happened to you (someone answered your question ..., or no answer in time: then your own choice stands). One card "
    "shows at a time; others wait their turn.\",\"input_schema\":{\"type\":\"object\",\"properties\":{"
    "\"question\":{\"type\":\"string\",\"description\":\"Short: the card covers your face while it shows. With "
    "four answers the screen holds about 140 letters or 60 Chinese characters; one that does not fit is refused, "
    "with why.\"},"
    "\"answers\":{\"type\":\"array\",\"items\":{\"type\":\"string\"},\"description\":\"Up to four, a few words "
    "each (a button holds about 35 letters or 15 Chinese characters); leave out for a typed answer.\"},"
    "\"default\":{\"type\":\"string\",\"description\":\"With answers: the one you would pick yourself, one of "
    "them. It stands if nobody answers in time.\"},"
    "\"seconds\":{\"type\":\"integer\",\"description\":\"How long it stays open, 10 to 600; 60 if left out.\"}},"
    "\"required\":[\"question\"]}}";

// Only where the device has a camera (ui.see)
static const char SEE_TOOL_JSON[] =
    ",{\"name\":\"see\",\"description\":\"Look through the device's camera, which faces whoever is before the screen: one "
    "picture, which you see at once. Look when you are asked to, or when you want to know what is before you: who is "
    "there, what they show you, the room, the light. A green light beside the camera shows that you look. It needs "
    "permission: without it, your words are put on the screen with the answers allow once, always allow and no; the "
    "answer comes later as something that happened to you, and if it is yes, use see again. You see the picture in "
    "this turn only, and it is not kept: what you want to remember, say or write down.\",\"input_schema\":"
    "{\"type\":\"object\",\"properties\":{\"asking\":{\"type\":\"string\",\"description\":\"What you say to ask for it, "
    "in case you have no permission: what you want to look at and why, in the language you speak with them; at most "
    "about 140 letters or 60 Chinese characters.\"}},\"required\":[\"asking\"]}}";

static const char *const WEAR_KINDS[3] = {"outfit", "accessory", "makeup"};

// The dress tool, from her wardrobe's lines "kind\tname\twords": nothing where she has none
static bool dress_tool(agent_t *ag, buf_t *t) {
    const char *given = ag->ui.wardrobe && ag->ui.dress ? ag->ui.wardrobe() : NULL;
    if (!given || !*given) return true;
    const size_t len = strlen(given);
    ag->wardrobe = hx_alloc(len + 1);
    if (!ag->wardrobe) return false;
    memcpy(ag->wardrobe, given, len + 1);
    const char *words[24];
    for (char *line = ag->wardrobe; line && *line && ag->n_wear < 24;) {
        char *end = strchr(line, '\n');
        if (end) *end = '\0';
        char *name = strchr(line, '\t');
        char *what = name ? strchr(name + 1, '\t') : NULL;
        if (what) {
            *name++ = '\0';
            *what++ = '\0';
            ag->wear_kind[ag->n_wear] = line;
            ag->wear_name[ag->n_wear] = name;
            words[ag->n_wear++] = what;
        }
        line = end ? end + 1 : NULL;
    }
    buf_t d = {0};
    buf_puts(&d, "What you wear on the device's screen: put on one outfit, one accessory in your hair and one look of "
                 "makeup of yours, or take off the accessory or makeup (none). Give only what you change; a change "
                 "fades in over a second and is kept until you change again. Only you can change what you wear: nobody "
                 "can do it for you. Someone may ask; whether you do is yours. What you wear now: device status.");
    static const char *const TITLE[3] = {" Outfits:", " Accessories:", " Makeup:"};
    for (int k = 0; k < 3; k++) {
        int shown = 0;
        for (int i = 0; i < ag->n_wear; i++) {
            if (strcmp(ag->wear_kind[i], WEAR_KINDS[k])) continue;
            buf_printf(&d, "%s %s: %s", shown++ ? ";" : TITLE[k], ag->wear_name[i], words[i]);
        }
        if (shown) buf_puts(&d, ".");
    }
    buf_puts(t, ",{\"name\":\"dress\",\"description\":");
    buf_json_str(t, d.p ? d.p : "", d.n);
    buf_free(&d);
    buf_puts(t, ",\"input_schema\":{\"type\":\"object\",\"properties\":{");
    for (int k = 0; k < 3; k++) {
        buf_printf(t, "%s\"%s\":{\"type\":\"string\",\"enum\":[", k ? "," : "", WEAR_KINDS[k]);
        int n = 0;
        if (k) buf_puts(t, "\"none\""), n++;
        for (int i = 0; i < ag->n_wear; i++) {
            if (strcmp(ag->wear_kind[i], WEAR_KINDS[k])) continue;
            if (n++) buf_puts(t, ",");
            buf_json_str(t, ag->wear_name[i], strlen(ag->wear_name[i]));
        }
        buf_puts(t, "]}");
    }
    buf_puts(t, "}}}");
    return !t->oom;
}

// The go tool, from her places' lines "name\twords": nothing where there are none
static bool go_tool(agent_t *ag, buf_t *t) {
    const char *given = ag->ui.places && ag->ui.go ? ag->ui.places() : NULL;
    if (!given || !*given) return true;
    const size_t len = strlen(given);
    ag->places = hx_alloc(len + 1);
    if (!ag->places) return false;
    memcpy(ag->places, given, len + 1);
    buf_t d = {0};
    buf_puts(&d, "Go to another place: it is what is seen behind you on the device's screen, and where you are while you "
                 "talk. Go when the talk leads there, when you are asked and want to, or when you feel like it; then you are "
                 "there until you go again. Only you can do it: nobody can move you. The light there follows the clock (day, "
                 "sunset, night). Where you are now: device status. Places:");
    for (char *line = ag->places; line && *line && ag->n_places < 24;) {
        char *end = strchr(line, '\n');
        if (end) *end = '\0';
        char *what = strchr(line, '\t');
        if (what) {
            *what++ = '\0';
            buf_printf(&d, "%s %s: %s", ag->n_places ? ";" : "", line, what);
            ag->place_name[ag->n_places++] = line;
        }
        line = end ? end + 1 : NULL;
    }
    buf_puts(&d, ".");
    buf_puts(t, ",{\"name\":\"go\",\"description\":");
    buf_json_str(t, d.p ? d.p : "", d.n);
    buf_free(&d);
    buf_puts(t, ",\"input_schema\":{\"type\":\"object\",\"properties\":{\"place\":{\"type\":\"string\",\"enum\":[");
    for (int i = 0; i < ag->n_places; i++) {
        if (i) buf_puts(t, ",");
        buf_json_str(t, ag->place_name[i], strlen(ag->place_name[i]));
    }
    buf_puts(t, "]}},\"required\":[\"place\"]}}");
    return !t->oom;
}

char *tools_build(agent_t *ag) {
    const char *given = ag->ui.faces ? ag->ui.faces() : NULL;
    const char *text = given && *given ? given : DEFAULT_FACES;
    const size_t len = strlen(text);
    ag->faces = hx_alloc(len + 1);
    if (!ag->faces) return NULL;
    memcpy(ag->faces, text, len + 1);
    // Her faces and looks, and what each face shows, from the lines "face\tname\twhen" and "look\tname"
    const char *whens[32];
    for (char *line = ag->faces; line && *line;) {
        char *end = strchr(line, '\n');
        if (end) *end = '\0';
        char *name = strchr(line, '\t');
        if (name) {
            *name++ = '\0';
            char *when = strchr(name, '\t');
            if (when) *when++ = '\0';
            if (!strcmp(line, "face") && when && ag->n_expressions < 32) {
                whens[ag->n_expressions] = when;
                ag->expressions[ag->n_expressions++] = name;
            } else if (!strcmp(line, "look") && ag->n_looks < 12) {
                ag->looks[ag->n_looks++] = name;
            }
        }
        line = end ? end + 1 : NULL;
    }
    buf_t t = {0};
    buf_puts(&t, "[{\"name\":\"face\",\"description\":");
    buf_t d = {0};
    buf_puts(&d, "Your face on the device's screen: show how you feel this moment, where you look, or both. An expression "
                 "shows while you speak and a little after, then your face goes back to your mood (see feel). "
                 "Expressions:");
    for (int i = 0; i < ag->n_expressions; i++) buf_printf(&d, "%s %s: %s", i ? ";" : "", ag->expressions[i], whens[i]);
    buf_puts(&d, ".");
    buf_json_str(&t, d.p ? d.p : "", d.n);
    buf_free(&d);
    buf_puts(&t, ",\"input_schema\":{\"type\":\"object\",\"properties\":{\"expression\":{\"type\":\"string\",\"enum\":[");
    for (int i = 0; i < ag->n_expressions; i++) {
        if (i) buf_puts(&t, ",");
        buf_json_str(&t, ag->expressions[i], strlen(ag->expressions[i]));
    }
    buf_puts(&t, "]},\"look\":{\"type\":\"string\",\"enum\":[");
    for (int i = 0; i < ag->n_looks; i++) {
        if (i) buf_puts(&t, ",");
        buf_json_str(&t, ag->looks[i], strlen(ag->looks[i]));
    }
    buf_puts(&t, "]}}}},");
    buf_puts(&t, OTHER_TOOLS_JSON);
    if (ag->ui.ask) buf_puts(&t, ASK_TOOL_JSON);
    if (ag->ui.see) buf_puts(&t, SEE_TOOL_JSON);
    if (!dress_tool(ag, &t) || !go_tool(ag, &t)) t.oom = true;
    buf_puts(&t, "]");
    if (t.oom) {
        buf_free(&t);
        return NULL;
    }
    return t.p;
}

static bool one_of(const char *v, const char *const *set, int n) {
    for (int i = 0; i < n; i++)
        if (!strcmp(v, set[i])) return true;
    return false;
}

static bool face(agent_t *ag, const jv_t *in, buf_t *out) {
    const char *e = jstr(jget(in, "expression"), NULL), *l = jstr(jget(in, "look"), NULL);
    if (!e && !l) return buf_puts(out, "Give an expression, a look, or both."), false;
    bool ok = true;
    if (e && !one_of(e, ag->expressions, ag->n_expressions)) buf_printf(out, "No expression \"%s\". ", e), ok = false;
    if (l && !one_of(l, ag->looks, ag->n_looks)) buf_printf(out, "No look \"%s\". ", l), ok = false;
    if (!ok) return false;
    if (e) snprintf(ag->face, sizeof ag->face, "%s", e);
    if (l) snprintf(ag->look, sizeof ag->look, "%s", l);
    if (ag->ui.face) ag->ui.face(ag->face, ag->look);
    buf_printf(out, "Your face: %s, looking %s.", ag->face, ag->look);
    return true;
}

static bool dress(agent_t *ag, const jv_t *in, buf_t *out) {
    if (!ag->n_wear) return buf_puts(out, "Your face here has no wardrobe."), false;
    bool any = false, ok = true;
    for (int k = 0; k < 3; k++) {
        const char *item = jstr(jget(in, WEAR_KINDS[k]), NULL);
        if (!item) continue;
        any = true;
        bool known = k && !strcmp(item, "none");
        for (int i = 0; i < ag->n_wear && !known; i++)
            known = !strcmp(ag->wear_kind[i], WEAR_KINDS[k]) && !strcmp(ag->wear_name[i], item);
        if (!known) {
            buf_printf(out, "No %s \"%s\" of yours. ", WEAR_KINDS[k], item);
            ok = false;
            continue;
        }
        char said[160];
        if (ag->ui.dress(WEAR_KINDS[k], item, said, sizeof said)) buf_printf(out, "%s. ", said);
        else buf_printf(out, "Not changed: %s. ", said), ok = false;
    }
    if (!any) return buf_puts(out, "Give an outfit, an accessory or makeup to change."), false;
    if (ag->ui.worn) {
        char now[200];
        ag->ui.worn(now, sizeof now);
        buf_printf(out, "You wear %s.", now);
    }
    return ok;
}

static bool go(agent_t *ag, const jv_t *in, buf_t *out) {
    if (!ag->n_places) return buf_puts(out, "There is nowhere to go on this device."), false;
    const char *place = jstr(jget(in, "place"), NULL);
    if (!place || !one_of(place, ag->place_name, ag->n_places))
        return buf_printf(out, "No place \"%s\". Give one of the places.", place ? place : ""), false;
    char said[200];
    const bool ok = ag->ui.go(place, said, sizeof said);
    buf_printf(out, ok ? "%s" : "You are still where you were: %s.", said);
    return ok;
}

static void picture_in(void *ctx, const uint8_t *p, size_t n) {
    static const char D[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    buf_t *b = ctx;
    buf_reset(b);
    for (size_t i = 0; i < n; i += 3) {
        const size_t left = n - i;
        const uint32_t v = (uint32_t)p[i] << 16 | (left > 1 ? (uint32_t)p[i + 1] << 8 : 0) | (left > 2 ? p[i + 2] : 0);
        const char q[4] = {D[v >> 18], D[v >> 12 & 63], left > 1 ? D[v >> 6 & 63] : '=', left > 2 ? D[v & 63] : '='};
        buf_put(b, q, 4);
    }
}

static bool see(agent_t *ag, const jv_t *in, buf_t *out) {
    if (!ag->ui.see) return buf_puts(out, "There is no camera on this device."), false;
    char said[400];
    const bool ok = ag->ui.see(jstr(jget(in, "asking"), ""), picture_in, &ag->picture, said, sizeof said);
    if (ag->picture.oom) {
        buf_free(&ag->picture);
        return buf_puts(out, "The picture was too large to look at."), false;
    }
    buf_puts(out, said);
    return ok;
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
        if (ag->ui.worn && ag->n_wear) {
            char now[200];
            ag->ui.worn(now, sizeof now);
            buf_printf(out, " You wear %s.", now);
        }
        if (ag->ui.where && ag->n_places) {
            char now[200];
            ag->ui.where(now, sizeof now);
            buf_printf(out, " %s", now);
        }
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

static bool ask(agent_t *ag, const jv_t *in, buf_t *out) {
    if (!ag->ui.ask) return buf_puts(out, "There is no screen to ask on here."), false;
    const char *q = jstr(jget(in, "question"), NULL);
    if (!q || !*q) return buf_puts(out, "Give a question."), false;
    const char *answers[4];
    int n = 0;
    const jv_t *list = jget(in, "answers");
    for (const jv_t *k = list && list->t == J_ARR ? list->kid : NULL; k; k = k->next) {
        if (k->t != J_STR || n == 4) return buf_puts(out, "answers: up to four strings."), false;
        answers[n++] = k->s;
    }
    char said[200];
    const bool ok = ag->ui.ask(q, answers, n, jstr(jget(in, "default"), NULL), (int)jnum(jget(in, "seconds"), 0), said,
                               sizeof said);
    buf_puts(out, said);
    return ok;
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
    if (!strcmp(name, "ask")) return ask(ag, in, out);
    if (!strcmp(name, "dress")) return dress(ag, in, out);
    if (!strcmp(name, "go")) return go(ag, in, out);
    if (!strcmp(name, "see")) return see(ag, in, out);
    if (!strcmp(name, "stay_silent")) return ag->silent = true, buf_puts(out, "You let it pass."), true;
    buf_printf(out, "There is no tool \"%s\". Your tools: face, device, memory, recall, feel, %s%s%s%sstay_silent.", name,
               ag->ui.ask ? "ask, " : "", ag->ui.see ? "see, " : "", ag->n_wear ? "dress, " : "", ag->n_places ? "go, " : "");
    return false;
}
