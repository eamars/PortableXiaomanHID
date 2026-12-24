// harness chat: talk to her on the computer. Her words stream; her face shows as text.
//
//   harness chat --settings harness/settings/local.json --data logs/harness/claude_chan
//                [--stats logs/harness/stats.jsonl] [--quiet SECONDS] [--budget TOKENS] [--faces FILE] [--wardrobe FILE]
//                [--picture JPEG]
//
// --faces: what her face can show, as her face pack lists it (tools/face_bake/animation.py NAME --faces); without it,
// the harness's own list. --wardrobe: her wardrobe, lines "<kind><TAB><name><TAB><what it is>" (ADR-013); what she
// puts on is shown as text, and she starts in the first outfit, nothing in her hair and no makeup.
// --picture: what her camera sees; a file that is not there stands for a camera she has no permission for yet.
//
// Lines starting with '/' are for the harness: /compact, /status, /wait SECONDS, /quit.
// Input can be typed or piped from a file (one message per line).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hx.h"

#define DIM "\x1b[2m"
#define CYAN "\x1b[36m"
#define YELLOW "\x1b[33m"
#define RESET "\x1b[0m"

static agent_t ag;
static FILE *stats_file;
static int mode;  // 0 nothing yet, 1 thinking, 2 her words

static void her(void) {
    if (mode != 2) printf("%s%s%s: ", mode ? RESET "\n" : "", "", ag.set.name);
    mode = 2;
}
static void ui_text(const char *s, size_t n) {
    her();
    fwrite(s, 1, n, stdout);
    fflush(stdout);
}
static void ui_thinking(const char *s, size_t n) {
    if (mode != 1) printf("%s%s(thinking) ", mode ? "\n" : "", DIM);
    mode = 1;
    fwrite(s, 1, n, stdout);
    fflush(stdout);
}
static void line_break(void) {
    if (mode) printf(RESET "\n");
    mode = 0;
}
static void ui_face(const char *e, const char *l) {
    line_break();
    printf(CYAN "[face: %s, looking %s]" RESET "\n", e, l);
}
static void ui_tool(const char *name, const char *input) {
    line_break();
    printf(CYAN "[%s %.200s%s]" RESET "\n", name, input, strlen(input) > 200 ? "..." : "");
}
// What streamed of her words was not kept: said so, as a terminal can't take it back
static void ui_retract(size_t n) {
    printf("\n[the last %zu bytes of her words were withdrawn]\n", n);
}

static void ui_note(const char *s) {
    line_break();
    printf(YELLOW "[harness] %s" RESET "\n", s);
}
static void ui_stats(const char *json) {
    if (stats_file) fprintf(stats_file, "%s\n", json), fflush(stats_file);
    line_break();
    char words[200];
    agent_stats_words(json, words, sizeof words);
    printf(DIM "[%s]" RESET "\n", words);
}

// ---- input: a thread reads lines, the main loop waits for one with a timeout
static HANDLE ready, taken;
static char line[8192];
static bool input_eof;

static DWORD WINAPI reader(LPVOID arg) {
    (void)arg;
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    DWORD m;
    bool console = GetConsoleMode(in, &m);
    for (;;) {
        bool ok;
        if (console) {
            WCHAR w[4096];
            DWORD got = 0;
            ok = ReadConsoleW(in, w, 4095, &got, NULL) && got;
            w[got] = 0;
            WideCharToMultiByte(CP_UTF8, 0, w, -1, line, sizeof line, NULL, NULL);
        } else {
            ok = fgets(line, sizeof line, stdin) != NULL;
        }
        if (!ok) input_eof = true;
        line[strcspn(line, "\r\n")] = 0;
        SetEvent(ready);
        if (input_eof) return 0;
        WaitForSingleObject(taken, INFINITE);
    }
}

// Waits for a line; on a quiet timeout lets the agent compact. Returns false at the end of input.
static bool next_line(char *out, size_t n, bool echo) {
    for (;;) {
        int left = agent_quiet_left_s(&ag);
        DWORD wait = left < 0 ? INFINITE : (DWORD)left * 1000 + 50;
        if (WaitForSingleObject(ready, wait) == WAIT_OBJECT_0) {
            if (input_eof) return false;
            snprintf(out, n, "%s", line);
            SetEvent(taken);
            if (echo) printf("%s\n", out);
            return true;
        }
        agent_idle(&ag);
    }
}

static void wait_s(int s) {
    int64_t end = plat_ms() + (int64_t)s * 1000;
    while (plat_ms() < end) {
        int left = agent_quiet_left_s(&ag);
        int64_t until = end - plat_ms();
        if (left >= 0 && (int64_t)left * 1000 < until) until = (int64_t)left * 1000 + 50;
        Sleep((DWORD)(until > 0 ? until : 0));
        agent_idle(&ag);
    }
}

static char *faces_text, *wardrobe_text;
static char worn[3][32];            // outfit, accessory, makeup ("" for none)

static const char *ui_wardrobe(void) {
    return wardrobe_text;
}

static int kind_of(const char *kind) {
    return !strcmp(kind, "outfit") ? 0 : !strcmp(kind, "accessory") ? 1 : 2;
}

static bool ui_dress(const char *kind, const char *item, char *out, size_t n) {
    const int k = kind_of(kind);
    if (!strcmp(worn[k], !strcmp(item, "none") ? "" : item)) return snprintf(out, n, "you wear it already"), true;
    snprintf(worn[k], sizeof worn[k], "%s", !strcmp(item, "none") ? "" : item);
    printf("\x1b[35m[she wears: %s, %s, %s]\x1b[0m\n", worn[0], worn[1][0] ? worn[1] : "nothing in her hair",
           worn[2][0] ? worn[2] : "no makeup");
    snprintf(out, n, !strcmp(item, "none") ? "your %s taken off" : "%s put on", !strcmp(item, "none") ? kind : item);
    return true;
}

static void ui_worn(char *out, size_t n) {
    snprintf(out, n, "%s, %s%s, %s%s", worn[0], worn[1][0] ? worn[1] : "nothing in your hair", worn[1][0] ? " in your hair" : "",
             worn[2][0] ? worn[2] : "no makeup", worn[2][0] ? " makeup" : "");
}

// What the camera sees is a file: seen when it is there, refused as the device would when it is "ask" or "no"
static const char *picture_file;

static bool ui_see(const char *asking, void (*picture)(void *, const uint8_t *, size_t), void *ctx, char *out, size_t n) {
    static uint8_t jpeg[512 * 1024];
    FILE *f = fopen(picture_file, "rb");
    if (!f) {
        printf("\x1b[35m[asks to look: %s]\x1b[0m\n", asking);
        snprintf(out, n, "You have no permission yet. Your words are on the screen; the answer comes as something that "
                 "happens to you.");
        return true;
    }
    picture(ctx, jpeg, fread(jpeg, 1, sizeof jpeg, f));
    fclose(f);
    printf("\x1b[35m[looks through the camera]\x1b[0m\n");
    snprintf(out, n, "The picture is below.");
    return true;
}

static const char *ui_faces(void) {
    return faces_text;
}

int main(int argc, char **argv) {
    SetConsoleOutputCP(CP_UTF8);
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD m;
    if (GetConsoleMode(out, &m)) SetConsoleMode(out, m | ENABLE_VIRTUAL_TERMINAL_PROCESSING);

    const char *settings = NULL, *data = NULL, *stats = NULL, *faces = NULL, *wardrobe = NULL;
    int quiet = -1, budget = -1;
    if (argc < 2 || strcmp(argv[1], "chat")) {
        fprintf(stderr, "usage: harness chat --settings FILE --data FOLDER [--stats FILE] [--quiet S] [--budget TOKENS] "
                        "[--faces FILE] [--wardrobe FILE] [--picture JPEG]\n");
        return 2;
    }
    for (int i = 2; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--settings")) settings = argv[i + 1];
        else if (!strcmp(argv[i], "--data")) data = argv[i + 1];
        else if (!strcmp(argv[i], "--stats")) stats = argv[i + 1];
        else if (!strcmp(argv[i], "--quiet")) quiet = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--budget")) budget = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--faces")) faces = argv[i + 1];
        else if (!strcmp(argv[i], "--wardrobe")) wardrobe = argv[i + 1];
        else if (!strcmp(argv[i], "--picture")) picture_file = argv[i + 1];
        else return fprintf(stderr, "unknown option %s\n", argv[i]), 2;
    }
    if (!settings || !data) return fprintf(stderr, "--settings and --data are needed\n"), 2;
    if (stats) stats_file = fopen(stats, "ab");

    if (faces) {
        FILE *f = fopen(faces, "rb");
        if (!f) return fprintf(stderr, "can't open %s\n", faces), 1;
        static char text[8192];
        text[fread(text, 1, sizeof text - 1, f)] = '\0';
        fclose(f);
        faces_text = text;
    }
    if (wardrobe) {
        FILE *f = fopen(wardrobe, "rb");
        if (!f) return fprintf(stderr, "can't open %s\n", wardrobe), 1;
        static char text[4096];
        text[fread(text, 1, sizeof text - 1, f)] = '\0';
        fclose(f);
        wardrobe_text = text;
        sscanf(text, "outfit\t%31[^\t]", worn[0]);
    }
    hx_ui_t ui = {ui_text,   ui_thinking, ui_face,    ui_tool,     ui_note, ui_stats, NULL, ui_faces, NULL,
                  ui_retract, ui_wardrobe, ui_dress, ui_worn};
    if (picture_file) ui.see = ui_see;
    char err[300];
    if (!agent_open(&ag, settings, data, ui, err, sizeof err)) return fprintf(stderr, "%s\n", err), 1;
    if (quiet >= 0) ag.set.quiet_s = quiet;
    if (budget > 0) ag.set.budget = budget;
    if (quiet >= 0 || budget > 0) ui_note("for this run: quiet time and budget changed from the command line");
    agent_idle(&ag);  // quiet long enough while the harness was not running

    ready = CreateEventA(NULL, FALSE, FALSE, NULL);
    taken = CreateEventA(NULL, FALSE, FALSE, NULL);
    CreateThread(NULL, 0, reader, NULL, 0, NULL);
    bool piped = !GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &m);

    char msg[8192];
    for (;;) {
        printf("\nyou> ");
        fflush(stdout);
        if (!next_line(msg, sizeof msg, piped)) break;
        if (!msg[0]) continue;
        if (!strcmp(msg, "/quit")) break;
        if (!strcmp(msg, "/compact")) {
            agent_compact(&ag, "asked");
        } else if (!strncmp(msg, "/wait ", 6)) {
            wait_s(atoi(msg + 6));
        } else if (!strcmp(msg, "/status")) {
            printf("conversation %d, %ld tokens, quiet compaction in %d s; memory %zu KB now, %zu KB peak, cap %zu KB; "
                   "storage %zu of %zu KB%s%s\n",
                   ag.conv, ag.tokens, agent_quiet_left_s(&ag), hx_mem.now / 1024, hx_mem.peak / 1024, hx_mem.cap / 1024,
                   hx_store.used / 1024, hx_store.cap / 1024, ag.summed[0] ? "; last summed up: " : "", ag.summed);
        } else if (msg[0] == '/') {
            printf("harness commands: /compact, /status, /wait SECONDS, /quit\n");
        } else {
            if (!agent_turn(&ag, msg) && ag.placeholder[0]) printf("[in her place] %s\n", ag.placeholder);
            line_break();
            agent_after_turn(&ag);
        }
    }
    agent_close(&ag);
    if (stats_file) fclose(stats_file);
    return 0;
}
