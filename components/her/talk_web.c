#include "talk_web.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "her.h"
#include "hx.h"
#include "plat.h"
#include "plat_esp.h"
#include "questions.h"
#include "rtt.h"
#include "web.h"

#define TAG "TalkWeb"

#define CHAT_MAX 2048
#define FILE_PUT_MAX (2 * 1024 * 1024)   // her longest transcript, with room

// Her round trip, a record a line (ADR-012, rtt.h)
static esp_err_t rtt_get(httpd_req_t *req) {
    return web_lines_get(req, rtt_read, 24 * 1024, "application/x-ndjson; charset=utf-8", "X-Rtt-Next");
}


static esp_err_t her_get(httpd_req_t *req) {
    return web_reply(req, "200 OK", "text/plain", her_on() ? "on\n" : "off\n");
}


static esp_err_t her_post(httpd_req_t *req) {
    char on[4];
    if (!web_query(req, "on", on, sizeof(on))) {
        return web_reply(req, "400 Bad Request", "text/plain", "her?on=0|1\n");
    }
    her_set_on(on[0] != '0');
    return her_get(req);
}


// Her questions (ADR-010): asked by another agent, listed, answered from a browser or another agent
static esp_err_t ask_post(httpd_req_t *req) {
    EXT_RAM_BSS_ATTR static char body[1024];     // the HTTP server's task only
    if (!web_small_body(req, body, sizeof body)) {
        return web_reply(req, "400 Bad Request", "text/plain", "a JSON body of up to 1 KB\n");
    }
    jarena_t a = {0};
    const jv_t *in = json_parse(&a, body, strlen(body));
    const char *answers[QUESTION_ANSWERS];
    int n = 0;
    const jv_t *list = in ? jget(in, "answers") : NULL;
    bool ok = in != NULL && (list == NULL || list->t == J_ARR);
    for (const jv_t *k = list ? list->kid : NULL; ok && k != NULL; k = k->next) {
        ok = k->t == J_STR && n < QUESTION_ANSWERS;
        if (ok) answers[n++] = k->s;
    }
    char err[160] = "the body is not {\"question\":\"...\",\"answers\":[up to 4 strings],\"default\":\"one of them\","
                    "\"seconds\":N}";
    const uint32_t id = ok ? questions_ask(jstr(jget(in, "question"), NULL), answers, n, jstr(jget(in, "default"), NULL),
                                           (int) jnum(jget(in, "seconds"), 0), err, sizeof err) : 0;
    jarena_free(&a);
    if (id == 0) {
        strlcat(err, "\n", sizeof err);
        return web_reply(req, "400 Bad Request", "text/plain", err);
    }
    char out[32];
    snprintf(out, sizeof out, "{\"id\":%lu}\n", (unsigned long) id);
    return web_reply(req, "200 OK", "application/json", out);
}


static esp_err_t questions_get(httpd_req_t *req) {
    EXT_RAM_BSS_ATTR static char out[3072];      // the HTTP server's task only
    questions_json(out, sizeof out);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return web_reply(req, "200 OK", "application/json", out);
}


static esp_err_t answer_post(httpd_req_t *req) {
    char id[12], via[12] = "";
    EXT_RAM_BSS_ATTR static char body[QUESTION_TEXT];
    if (!web_query(req, "id", id, sizeof id) || !web_small_body(req, body, sizeof body)) {
        return web_reply(req, "400 Bad Request", "text/plain", "answer?id=N, the answer in the body (1 to 199 bytes)\n");
    }
    web_query(req, "via", via, sizeof via);
    char err[128];
    if (!questions_answer((uint32_t) strtoul(id, NULL, 10), body,
                          !strcmp(via, "browser") ? "in a browser" : "over the network", err, sizeof err)) {
        strlcat(err, "\n", sizeof err);
        return web_reply(req, "409 Conflict", "text/plain", err);
    }
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


// The chat page, her messages, the chat as it happens, the files of her storage
extern const char chat_page_start[] asm("_binary_chat_page_html_start");
extern const char chat_page_end[] asm("_binary_chat_page_html_end");

static esp_err_t chat_page_get(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, chat_page_start, chat_page_end - chat_page_start);
}


static esp_err_t chat_post(httpd_req_t *req) {
    char *text = web_message_body(req, CHAT_MAX, "a message of 1 to 2048 bytes\n");
    if (text == NULL) {
        return ESP_OK;
    }
    const bool queued = her_send(text);
    free(text);
    return queued ? web_reply(req, "200 OK", "text/plain", "ok\n")
                  : web_reply(req, "503 Service Unavailable", "text/plain", "She has too many messages waiting\n");
}


static esp_err_t chat_log_get(httpd_req_t *req) {
    char from_s[16];
    const size_t from = web_query(req, "from", from_s, sizeof(from_s)) ? strtoul(from_s, NULL, 10) : 0;
    char *buf = malloc(WEB_CHUNK);
    if (buf == NULL) {
        return httpd_resp_send_500(req);
    }
    size_t next;
    const size_t n = her_chat_read(from, buf, WEB_CHUNK, &next);
    char next_s[16];
    snprintf(next_s, sizeof(next_s), "%u", (unsigned) next);
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "X-Chat-Next", next_s);
    httpd_resp_set_hdr(req, "X-Busy", her_busy() ? "1" : "0");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    const esp_err_t ret = httpd_resp_send(req, buf, n);
    free(buf);
    return ret;
}


// A path under her storage: letters, digits, '-', '_', '.', '/'; no "..", not absolute
static bool her_path(httpd_req_t *req, char *full, size_t size) {
    char rel[96];
    if (!web_query(req, "path", rel, sizeof(rel)) || !rel[0] || rel[0] == '/' || strstr(rel, "..")) {
        return false;
    }
    for (const char *c = rel; *c; c++) {
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || strchr("-_./", *c))) {
            return false;
        }
    }
    snprintf(full, size, "%s/%s", her_storage(), rel);
    return true;
}


// Every file of her storage, as JSON: [{"path":"settings.json","size":512},...], folders walked to a depth of 4
static size_t list_files(char *dir, size_t dir_len, char *out, size_t at, size_t size, int depth) {
    DIR *d = opendir(dir);
    if (d == NULL) {
        return at;
    }
    struct dirent *e;
    while ((e = readdir(d)) != NULL && at < size - 160) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || dir_len + 2 + strlen(e->d_name) >= 160) {
            continue;
        }
        snprintf(dir + dir_len, 160 - dir_len, "/%s", e->d_name);
        struct stat st;
        if (stat(dir, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                if (depth < 4) {
                    at = list_files(dir, strlen(dir), out, at, size, depth + 1);
                }
            } else {
                at += snprintf(out + at, size - at, "%s{\"path\":\"%s\",\"size\":%ld}", at > 1 ? "," : "",
                               dir + strlen(her_storage()) + 1, (long) st.st_size);
            }
        }
        dir[dir_len] = '\0';
    }
    closedir(d);
    return at;
}

static esp_err_t files_get(httpd_req_t *req) {
    const size_t size = 32 * 1024;
    char *out = malloc(size);
    char dir[160];
    snprintf(dir, sizeof dir, "%s", her_storage());
    if (out == NULL) {
        return httpd_resp_send_500(req);
    }
    out[0] = '[';
    size_t at = list_files(dir, strlen(dir), out, 1, size, 0);
    snprintf(out + at, size - at, "]");
    const esp_err_t ret = web_reply_json(req, out);
    free(out);
    return ret;
}


static esp_err_t file_get(httpd_req_t *req) {
    char path[128];
    if (!her_path(req, path, sizeof(path))) {
        return web_reply(req, "400 Bad Request", "text/plain", "path=a file under her storage, e.g. settings.json\n");
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return web_reply(req, "404 Not Found", "text/plain", "no such file\n");
    }
    char *buf = malloc(WEB_CHUNK);
    if (buf == NULL) {
        fclose(f);
        return httpd_resp_send_500(req);
    }
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    esp_err_t ret = ESP_OK;
    size_t n;
    while (ret == ESP_OK && (n = fread(buf, 1, WEB_CHUNK, f)) > 0) {
        ret = httpd_resp_send_chunk(req, buf, n);
    }
    fclose(f);
    free(buf);
    return ret == ESP_OK ? httpd_resp_send_chunk(req, NULL, 0) : ret;
}


static esp_err_t file_sink(void *ctx, const void *data, size_t len) {
    return fwrite(data, 1, len, (FILE *) ctx) == len ? ESP_OK : ESP_FAIL;
}


static esp_err_t file_delete(httpd_req_t *req) {
    char path[128];
    if (!her_path(req, path, sizeof(path))) {
        return web_reply(req, "400 Bad Request", "text/plain", "path=a file under her storage\n");
    }
    plat_writing(true);     // a restart waits for it (ADR-010)
    const bool ok = unlink(path) == 0;
    plat_writing(false);
    if (!ok) {
        return web_reply(req, "404 Not Found", "text/plain", "no such file\n");
    }
    ESP_LOGI(TAG, "File deleted: %s", path);
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t file_put(httpd_req_t *req) {
    char path[128], tmp[sizeof path + sizeof PLAT_NEW];
    if (!her_path(req, path, sizeof(path)) || req->content_len > FILE_PUT_MAX) {
        return web_reply(req, "400 Bad Request", "text/plain", "path=a file under her storage, up to 2 MB\n");
    }
    for (char *slash = strchr(path + strlen(her_storage()) + 1, '/'); slash != NULL; slash = strchr(slash + 1, '/')) {
        *slash = '\0';     // its folders, made as needed
        mkdir(path, 0777);
        *slash = '/';
    }
    snprintf(tmp, sizeof(tmp), "%s" PLAT_NEW, path);
    FILE *f = fopen(tmp, "wb");
    if (f == NULL) {
        return web_reply(req, "500 Internal Server Error", "text/plain", "can't write there (is her storage mounted?)\n");
    }
    esp_err_t ret = web_receive(req, file_sink, f);
    fclose(f);
    if (ret == ESP_OK) {
        plat_writing(true);     // a restart waits for it (ADR-010)
        ret = plat_rename(tmp, path) ? ESP_OK : ESP_FAIL;
        plat_writing(false);
    }
    if (ret != ESP_OK) {
        remove(tmp);
        return web_reply(req, "500 Internal Server Error", "text/plain", "the upload failed\n");
    }
    ESP_LOGI(TAG, "File written: %s (%u bytes)", path, (unsigned) req->content_len);
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


static const char HELP[] =
    "GET  /rtt?from=N                her round trip, a JSON line per turn of hers: ms from what started it (an event,\n"
    "                                a chat message) to her turn, her engine's first token, and each thing she showed\n"
    "                                (think: the thinking face, face: her own, words: the bubble) asked, applied and\n"
    "                                first drawn; came, written, said: her words, the\n"
    "                                first and the last from her engine and the last printed; dark: the screen was dark then (header X-Rtt-Next)\n"
    "POST /ask                       a question on her screen, body JSON {\"question\":\"Tea or coffee?\",\"answers\":\n"
    "                                [\"tea\",\"coffee\"],\"default\":\"tea\",\"seconds\":60}: up to 4 answers to tap\n"
    "                                (none: typed in the chat page), the default standing if nobody answers in time,\n"
    "                                open 10-600 s; returns {\"id\":N} at once, the answer comes in /events\n"
    "GET  /questions                 the open questions, as JSON\n"
    "POST /answer?id=N               answers one, the answer in the body\n"
    "POST /her?on=0                  her own agent off: nothing on the unit answers her events or the chat, for\n"
    "                                another agent to drive her (on=1: on again; kept across restarts). GET: on or off\n"
    "GET  /chat                      a page to talk to her (her agent harness)\n"
    "POST /chat                      the body is a message for her, or /status, /compact, /reload\n"
    "GET  /chat/log?from=N           the chat from position N (headers X-Chat-Next, X-Busy)\n"
    "GET  /file?path=settings.json   a file of her storage (/h): her settings, data/conv/000001.jsonl, ...\n"
    "PUT  /file?path=settings.json   the body replaces that file (up to 2 MB; its folders are made)\n"
    "DELETE /file?path=...           removes that file\n"
    "GET  /files                     every file of her storage, with its size, as JSON\n";

esp_err_t talk_web_start(void) {
    static const httpd_uri_t URIS[] = {
        {.uri = "/rtt", .method = HTTP_GET, .handler = rtt_get},
        {.uri = "/ask", .method = HTTP_POST, .handler = ask_post},
        {.uri = "/questions", .method = HTTP_GET, .handler = questions_get},
        {.uri = "/answer", .method = HTTP_POST, .handler = answer_post},
        {.uri = "/her", .method = HTTP_GET, .handler = her_get},
        {.uri = "/her", .method = HTTP_POST, .handler = her_post},
        {.uri = "/chat", .method = HTTP_GET, .handler = chat_page_get},
        {.uri = "/chat", .method = HTTP_POST, .handler = chat_post},
        {.uri = "/chat/log", .method = HTTP_GET, .handler = chat_log_get},
        {.uri = "/file", .method = HTTP_GET, .handler = file_get},
        {.uri = "/files", .method = HTTP_GET, .handler = files_get},
        {.uri = "/file", .method = HTTP_PUT, .handler = file_put},
        {.uri = "/file", .method = HTTP_DELETE, .handler = file_delete},
    };
    return web_add(URIS, sizeof URIS / sizeof URIS[0], HELP);
}
