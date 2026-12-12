// A small HTTP/1.1 client: one request per connection, the body sent in pieces,
// the response read line by line (for server-sent events) or whole.
#include "http.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

// A header's name, any case
static bool header_is(const char *line, const char *name) {
    for (; *name; line++, name++)
        if (tolower((unsigned char)*line) != tolower((unsigned char)*name)) return false;
    return true;
}

static int net(http_t *h, char *p, size_t n) {
    int k = plat_tcp_recv(h->sock, p, n, h->timeout_ms);
    if (k <= 0) {
        h->eof = true;
        if (k < 0) h->failed = true;
        return 0;
    }
    return k;
}

// One byte of a chunked body as it arrives; -1 at its end
static int nbyte(http_t *h) {
    if (h->npos == h->nlen) {
        int k = h->eof ? 0 : net(h, h->nb, sizeof h->nb);
        if (k <= 0) return -1;
        h->npos = 0;
        h->nlen = (size_t)k;
    }
    return (unsigned char)h->nb[h->npos++];
}

// A chunk's size line ("1a2b;ext\r\n"); false at the end of the body
static bool chunk_size(http_t *h) {
    long size = 0;
    bool digits = false, ext = false;
    for (int c; (c = nbyte(h)) >= 0;) {
        if (c == '\n') {
            if (!digits) continue;     // the CRLF after the chunk before
            h->chunk_left = size;
            return size > 0;           // the last chunk is "0"; its trailers are not read
        }
        if (c == ';') ext = true;
        if (ext || c == '\r') continue;
        int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (v < 0) return false;
        size = size * 16 + v;
        digits = true;
    }
    return false;
}

static int fill(http_t *h) {
    if (!h->chunked) {
        if (h->eof) return 0;
        int k = net(h, h->rb, sizeof h->rb);
        if (k <= 0) return 0;
        h->rpos = 0;
        h->rlen = (size_t)k;
        return k;
    }
    // Chunked: the chunks' bytes into rb, their size lines left out
    if (h->chunk_left == 0) return 0;
    if (h->chunk_left < 0 && !chunk_size(h)) {
        h->chunk_left = 0;
        return 0;
    }
    size_t n = 0;
    while (n < sizeof h->rb && h->chunk_left > 0) {
        if (h->npos == h->nlen && n > 0) break;    // give what there is: an event may be waiting on it
        int c = nbyte(h);
        if (c < 0) break;
        h->rb[n++] = (char)c;
        if (--h->chunk_left == 0) h->chunk_left = -1;
    }
    if (n == 0) return 0;
    h->rpos = 0;
    h->rlen = n;
    return (int)n;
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

bool http_open(http_t *h, const char *host, int port, bool tls, const char *path, const char *headers, size_t body_len) {
    memset(h, 0, sizeof *h);
    h->timeout_ms = 300000;
    h->chunk_left = -1;
    h->sock = plat_tcp_connect(host, port, tls);
    if (h->sock < 0) return false;
    char hostport[120];     // the port only when it is not the scheme's own
    if (port == (tls ? 443 : 80)) snprintf(hostport, sizeof hostport, "%s", host);
    else snprintf(hostport, sizeof hostport, "%s:%d", host, port);
    buf_t req = {0};
    buf_printf(&req,
               "POST %s HTTP/1.1\r\nHost: %s\r\nContent-Type: application/json\r\n"
               "Content-Length: %zu\r\nConnection: close\r\n%s\r\n",
               path, hostport, body_len, headers);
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
    bool chunked = false;
    while (raw_line(h, &line) && line.n) {
        if (header_is(line.p, "Transfer-Encoding:") && strstr(line.p, "chunked")) chunked = true;
        if (header_is(line.p, "Retry-After:")) h->retry_after_s = atoi(line.p + 12);
    }
    buf_free(&line);
    // A chunked body (the cloud engines'; the local engine answers HTTP/1.0 without chunks): what is left of the
    // read goes to the chunk reader
    if (chunked) {
        h->chunked = true;
        size_t left = h->rlen - h->rpos;     // fits: nb is as large as rb
        memcpy(h->nb, h->rb + h->rpos, left);
        h->npos = 0;
        h->nlen = left;
        h->rpos = h->rlen = 0;
    }
    return h->status;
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
