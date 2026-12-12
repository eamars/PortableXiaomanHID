#pragma once
#include "hx.h"

typedef struct {
    int sock;
    char rb[4096];          // the body as read (chunks taken apart)
    size_t rpos, rlen;
    char nb[4096];          // a chunked body as it arrives
    size_t npos, nlen;
    long chunk_left;        // bytes left in the chunk being read; -1 before its size line
    int status;
    bool chunked, eof, failed;
    int timeout_ms;
    int retry_after_s;      // the server's Retry-After, 0 if none
    size_t sent;
} http_t;

// Connects (over TLS for HTTPS) and sends the request line and headers (each extra header ends in "\r\n").
bool http_open(http_t *h, const char *host, int port, bool tls, const char *path, const char *headers, size_t body_len);
bool http_send(http_t *h, const void *p, size_t n);
// Reads the status line and headers: the status, -1 if there is none. A chunked body is read as one.
int http_response(http_t *h);
bool http_line(http_t *h, buf_t *line);  // false at the end of the body
void http_body(http_t *h, buf_t *out, size_t max);
void http_close(http_t *h);
