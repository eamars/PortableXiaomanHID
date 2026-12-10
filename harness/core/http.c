// A small HTTP/1.1 client: one request per connection, the body sent in pieces,
// the response read line by line (for server-sent events) or whole.
#include "http.h"
#include <stdlib.h>
#include <string.h>

static int fill(http_t *h) {
    if (h->eof) return 0;
    int k = plat_tcp_recv(h->sock, h->rb, sizeof h->rb, h->timeout_ms);
    if (k <= 0) {
        h->eof = true;
        if (k < 0) h->failed = true;
        return 0;
    }
    h->rpos = 0;
    h->rlen = (size_t)k;
    return k;
}

static bool raw_line(http_t *h, buf_t *line) {
    buf_reset(line);
    for (;;) {
        if (h->rpos == h->rlen && !fill(h)) return line->n > 0;
        char *s = h->rb + h->rpos;
        char *nl = memchr(s, '\n', h->rlen - h->rpos);
        size_t k = nl ? (size_t)(nl - s) : h->rlen - h->rpos;
        buf_put(line, s, k);
        h->rpos += k + (nl ? 1 : 0);
        if (nl) break;
    }
    if (line->n && line->p[line->n - 1] == '\r') line->p[--line->n] = 0;
    return true;
}

bool http_open(http_t *h, const char *host, int port, const char *path, const char *headers, size_t body_len) {
    memset(h, 0, sizeof *h);
    h->timeout_ms = 300000;
    h->sock = plat_tcp_connect(host, port);
    if (h->sock < 0) return false;
    buf_t req = {0};
    buf_printf(&req,
               "POST %s HTTP/1.1\r\nHost: %s:%d\r\nContent-Type: application/json\r\n"
               "Content-Length: %zu\r\nConnection: close\r\n%s\r\n",
               path, host, port, body_len, headers);
    bool ok = !req.oom && plat_tcp_send(h->sock, req.p, req.n) == 0;
    buf_free(&req);
    if (!ok) http_close(h);
    return ok;
}

bool http_send(http_t *h, const void *p, size_t n) {
    if (h->sock < 0 || plat_tcp_send(h->sock, p, n) != 0) return false;
    h->sent += n;
    return true;
}

int http_response(http_t *h) {
    buf_t line = {0};
    if (!raw_line(h, &line) || strncmp(line.p, "HTTP/", 5)) {
        buf_free(&line);
        return -1;
    }
    const char *sp = strchr(line.p, ' ');
    h->status = sp ? atoi(sp + 1) : -1;
    while (raw_line(h, &line) && line.n) {
        if (!strncmp(line.p, "Transfer-Encoding:", 18) && strstr(line.p, "chunked")) h->chunked = true;
    }
    buf_free(&line);
    // The local engine answers HTTP/1.0 without chunks. Claude's chunked answers come with its ADR.
    return h->chunked ? -2 : h->status;
}

bool http_line(http_t *h, buf_t *line) { return raw_line(h, line); }

void http_body(http_t *h, buf_t *out, size_t max) {
    buf_reset(out);
    for (;;) {
        if (h->rpos < h->rlen) {
            size_t k = h->rlen - h->rpos;
            if (out->n + k > max) k = max - out->n;
            buf_put(out, h->rb + h->rpos, k);
            h->rpos = h->rlen;
            if (out->n >= max) return;
        }
        if (!fill(h)) return;
    }
}

void http_close(http_t *h) {
    if (h->sock >= 0) plat_tcp_close(h->sock);
    h->sock = -1;
}
