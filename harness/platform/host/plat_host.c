// plat.h on Windows.
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "plat.h"

void *plat_alloc(size_t n) { return malloc(n); }
void plat_free(void *p) { free(p); }
// The computer's harness allocates on one thread (its other one only reads the keyboard)
size_t plat_count(size_t *counter, ptrdiff_t change) { return *counter += (size_t)change; }

int64_t plat_ms(void) { return (int64_t)GetTickCount64(); }
int64_t plat_epoch(void) { return (int64_t)time(NULL); }
void plat_sleep_ms(int ms) { Sleep((DWORD)ms); }

int64_t plat_cpu_ms(void) {
    FILETIME c, e, k, u;
    if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return 0;
    ULARGE_INTEGER kk = {.LowPart = k.dwLowDateTime, .HighPart = k.dwHighDateTime};
    ULARGE_INTEGER uu = {.LowPart = u.dwLowDateTime, .HighPart = u.dwHighDateTime};
    return (int64_t)((kk.QuadPart + uu.QuadPart) / 10000);
}

void plat_local_time(int64_t epoch, char *out, size_t n) {
    time_t t = (time_t)epoch;
    struct tm tm;
    localtime_s(&tm, &t);
    strftime(out, n, "%Y-%m-%d %H:%M, %A", &tm);
}

static bool wsa_up;

static char tcp_error[96];
const char *plat_tcp_error(void) { return tcp_error; }

// The computer's harness reaches the local engine: plain HTTP only
int plat_tcp_connect(const char *host, int port, bool tls) {
    if (tls) {
        snprintf(tcp_error, sizeof tcp_error, "HTTPS is on the unit only, not in the computer's harness");
        return -1;
    }
    snprintf(tcp_error, sizeof tcp_error, "no connection to %s:%d", host, port);
    if (!wsa_up) {
        WSADATA w;
        if (WSAStartup(MAKEWORD(2, 2), &w)) return -1;
        wsa_up = true;
    }
    char ps[16];
    snprintf(ps, sizeof ps, "%d", port);
    struct addrinfo hints = {0}, *res = NULL;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, ps, &hints, &res)) return -1;
    SOCKET s = INVALID_SOCKET;
    for (struct addrinfo *a = res; a; a = a->ai_next) {
        s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (s == INVALID_SOCKET) continue;
        if (!connect(s, a->ai_addr, (int)a->ai_addrlen)) break;
        closesocket(s);
        s = INVALID_SOCKET;
    }
    freeaddrinfo(res);
    if (s == INVALID_SOCKET) return -1;
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one);
    return (int)s;
}

int plat_tcp_send(int h, const void *p, size_t n) {
    const char *c = p;
    while (n) {
        int k = send((SOCKET)h, c, n > 65536 ? 65536 : (int)n, 0);
        if (k <= 0) return -1;
        c += k;
        n -= (size_t)k;
    }
    return 0;
}

int plat_tcp_recv(int h, void *p, size_t n, int timeout_ms) {
    DWORD t = (DWORD)timeout_ms;
    setsockopt((SOCKET)h, SOL_SOCKET, SO_RCVTIMEO, (const char *)&t, sizeof t);
    int k = recv((SOCKET)h, p, (int)n, 0);
    return k < 0 ? -1 : k;
}

void plat_tcp_close(int h) { closesocket((SOCKET)h); }

size_t plat_volume_bytes(const char *path) {
    (void)path;
    return (size_t)-1;
}

bool plat_mkdir(const char *path) { return CreateDirectoryA(path, NULL) || GetLastError() == ERROR_ALREADY_EXISTS; }
bool plat_remove_file(const char *path) { return DeleteFileA(path) != 0; }
bool plat_remove_dir(const char *path) { return RemoveDirectoryA(path) != 0; }
bool plat_rename(const char *from, const char *to) { return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING) != 0; }
// The computer's harness is stopped by its own user: nothing to wait for
void plat_writing(bool on) { (void)on; }
bool plat_writes_stop(int wait_ms) { (void)wait_ms; return true; }
// The computer's harness reads her key from her settings file
bool plat_secret(const char *name, char *out, size_t n) { (void)name; (void)out; (void)n; return false; }
bool plat_secret_set(const char *name, const char *value) { (void)name; (void)value; return false; }

bool plat_is_dir(const char *path) {
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

int plat_list_dir(const char *path, plat_dirent_t *out, int max) {
    char pat[400];
    snprintf(pat, sizeof pat, "%s/*", path);
    WIN32_FIND_DATAA d;
    HANDLE f = FindFirstFileA(pat, &d);
    if (f == INVALID_HANDLE_VALUE) return -1;
    int n = 0;
    do {
        if (!strcmp(d.cFileName, ".") || !strcmp(d.cFileName, "..")) continue;
        if (n >= max) break;
        snprintf(out[n].name, sizeof out[n].name, "%s", d.cFileName);
        out[n].dir = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        out[n].size = (long)d.nFileSizeLow;
        n++;
    } while (FindNextFileA(f, &d));
    FindClose(f);
    // sorted by name, so listings and searches come out the same each time
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && strcmp(out[j - 1].name, out[j].name) > 0; j--) {
            plat_dirent_t t = out[j];
            out[j] = out[j - 1];
            out[j - 1] = t;
        }
    return n;
}
