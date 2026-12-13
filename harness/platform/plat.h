// What the harness's core needs from the system it runs on: memory, time, TCP, files.
// One implementation per platform: platform/host (Windows, the computer's harness) and platform/esp (the unit).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

void *plat_alloc(size_t n);
void plat_free(void *p);
// Adds to a counter that more than one task changes (the count of the harness's memory); returns its new value
size_t plat_count(size_t *counter, ptrdiff_t change);

int64_t plat_ms(void);        // monotonic milliseconds
int64_t plat_epoch(void);     // seconds since 1970
int64_t plat_cpu_ms(void);    // CPU time this process has used
void plat_sleep_ms(int ms);
// Local wall-clock time, e.g. "2026-12-10 19:40, Thursday".
void plat_local_time(int64_t epoch, char *out, size_t n);

// TCP, or TLS over it (HTTPS: the server's certificate checked against the platform's trusted roots). connect
// returns a handle >= 0, or -1 with why in plat_tcp_error (-2: trying again won't help, as an untrusted certificate). send sends all or returns -1.
// recv returns bytes read, 0 at the end of the stream, -1 on error or timeout.
int plat_tcp_connect(const char *host, int port, bool tls);
const char *plat_tcp_error(void);   // why the last connect failed, in words
int plat_tcp_send(int h, const void *p, size_t n);
int plat_tcp_recv(int h, void *p, size_t n, int timeout_ms);
void plat_tcp_close(int h);

// Files and folders, by path (the core uses stdio for reading and writing them).
typedef struct {
    char name[96];
    bool dir;
    long size;
} plat_dirent_t;
bool plat_mkdir(const char *path);           // true if it exists afterwards
bool plat_remove_file(const char *path);
bool plat_remove_dir(const char *path);      // an empty folder
bool plat_rename(const char *from, const char *to);   // replaces `to` if it is there, in one step
bool plat_is_dir(const char *path);
// The most the volume holding `path` can store, in bytes (SIZE_MAX if there is no fixed limit).
size_t plat_volume_bytes(const char *path);
// Fills up to max entries (no "." or ".."); returns the count, or -1 if the folder can't be read.
int plat_list_dir(const char *path, plat_dirent_t *out, int max);
// Her storage being changed: on before a change, off after. A restart or power off waits for the changes in progress
// (plat_writes_stop), so none is cut part way by a button (ADR-010)
void plat_writing(bool on);
// Secrets the platform keeps apart from the files: her engines' keys on the unit, one per host, named "key:<host>"
// (ADR-011). Read: false if there is none. Set: an empty value removes it.
bool plat_secret(const char *name, char *out, size_t n);
bool plat_secret_set(const char *name, const char *value);
// Waits for the changes in progress, at most wait_ms, and holds any new one from then on: the unit is going down.
// False if one was still going at the end of the wait
bool plat_writes_stop(int wait_ms);
