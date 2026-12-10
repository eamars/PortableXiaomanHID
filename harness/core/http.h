#pragma once
#include "hx.h"

typedef struct {
    int sock;
    char rb[4096];
    size_t rpos, rlen;
    int status;
    bool chunked, eof, failed;
    int timeout_ms;
    size_t sent;
} http_t;

// Connects and sends the request line and headers (each extra header ends in "\r\n").
bool http_open(http_t *h, const char *host, int port, const char *path, const char *headers, size_t body_len);
bool http_send(http_t *h, const void *p, size_t n);
// Reads the status line and headers: the status, -1 if there is none, -2 for a chunked body.
int http_response(http_t *h);
bool http_line(http_t *h, buf_t *line);  // false at the end of the body
void http_body(http_t *h, buf_t *out, size_t max);
void http_close(http_t *h);
