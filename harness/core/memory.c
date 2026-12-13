// Her memory files: Anthropic's memory commands on /memories, kept in the data folder.
#include "hx.h"
#include <stdlib.h>
#include <string.h>

#define FILE_MAX (256 * 1024)

// "/memories/a/b.md" -> "memories/a/b.md". Names: letters, digits, '-', '_', '.'; no "..".
static bool rel_of(const char *path, char *rel, size_t n, buf_t *out) {
    if (!path) return buf_puts(out, "Give a path under /memories."), false;
    if (strncmp(path, "/memories", 9) || (path[9] && path[9] != '/')) {
        buf_printf(out, "\"%s\" is not under /memories.", path);
        return false;
    }
    const char *p = path + 9;
    while (*p == '/') p++;
    size_t len = strlen(p);
    while (len && p[len - 1] == '/') len--;
    if (len > 150) return buf_puts(out, "That path is too long."), false;
    const char *seg = p;
    for (size_t i = 0; len && i <= len; i++) {  // "/memories" itself has no parts to check
        char c = i < len ? p[i] : '/';
        if (c == '/') {
            size_t sl = (size_t)(p + i - seg);
            if (!sl || (sl == 2 && !strncmp(seg, "..", 2)) || (sl == 1 && *seg == '.')) {
                buf_printf(out, "\"%s\" has an empty, '.' or '..' part.", path);
                return false;
            }
            seg = p + i + 1;
        } else if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')) {
            buf_printf(out, "\"%s\": names use only letters, digits, '-', '_' and '.'.", path);
            return false;
        }
    }
    snprintf(rel, n, len ? "memories/%.*s" : "memories", (int)len, p);
    return true;
}

static bool is_dir(const char *rel) {
    char p[300];
    store_path(p, sizeof p, rel);
    return plat_is_dir(p);
}

static void make_parents(const char *rel) {
    char p[300];
    store_path(p, sizeof p, rel);
    for (char *s = p + strlen(hx_store.root) + 1; (s = strchr(s, '/')); s++) {
        *s = 0;
        plat_mkdir(p);
        *s = '/';
    }
}

static void list(const char *rel, int depth, buf_t *out, int *count) {
    char p[300];
    store_path(p, sizeof p, rel);
    int n;
    plat_dirent_t *ents = dir_list(p, &n);
    for (int i = 0; i < n; i++) {
        char sub[300];
        snprintf(sub, sizeof sub, "%s/%s", rel, ents[i].name);
        if (ents[i].dir) {
            buf_printf(out, "/%s/\n", sub);
            if (depth < 4) list(sub, depth + 1, out, count);
        } else {
            buf_printf(out, "/%s (%ld bytes)\n", sub, ents[i].size);
        }
        (*count)++;
    }
    hx_free(ents);
}

void memory_list(buf_t *out) {
    int count = 0;
    list("memories", 0, out, &count);
    if (!count) buf_puts(out, "(none yet)\n");
}

static void remove_tree(const char *rel) {
    char p[300];
    store_path(p, sizeof p, rel);
    int n;
    plat_dirent_t *ents = dir_list(p, &n);
    for (int i = 0; i < n; i++) {
        char sub[300];
        snprintf(sub, sizeof sub, "%s/%s", rel, ents[i].name);
        if (ents[i].dir) remove_tree(sub);
        else store_remove(sub);
    }
    hx_free(ents);
    plat_remove_dir(p);
}

static size_t count_of(const char *hay, const char *needle) {
    size_t c = 0, nl = strlen(needle);
    for (const char *s = hay; (s = strstr(s, needle)); s += nl) c++;
    return c;
}

bool memory_command(const jv_t *in, buf_t *out) {
    const char *cmd = jstr(jget(in, "command"), "");
    char rel[200];
    buf_t file = {0};
    bool ok = false;

    if (!strcmp(cmd, "view")) {
        const char *path = jstr(jget(in, "path"), "/memories");
        if (!rel_of(path, rel, sizeof rel, out)) return false;
        if (is_dir(rel)) {
            int count = 0;
            buf_printf(out, "%s:\n", path);
            list(rel, 0, out, &count);
            if (!count) buf_puts(out, "(empty)\n");
            return true;
        }
        if (!store_read(rel, &file, FILE_MAX)) {
            buf_printf(out, "%s doesn't exist (or is over 256 KB).", path);
            return false;
        }
        const jv_t *vr = jget(in, "view_range");
        int first = 1, last = 1 << 30;
        if (vr && vr->t == J_ARR && vr->n == 2) {
            first = (int)jnum(vr->kid, 1);
            last = (int)jnum(vr->kid->next, -1);
            if (last < 0) last = 1 << 30;
        }
        int line = 1;
        for (const char *s = file.p; *s; line++) {
            const char *e = strchr(s, '\n');
            size_t n = e ? (size_t)(e - s) : strlen(s);
            if (line >= first && line <= last) buf_printf(out, "%6d\t%.*s\n", line, (int)n, s);
            s += n + (e ? 1 : 0);
        }
        if (!file.n) buf_puts(out, "(empty file)\n");
        ok = true;
    } else if (!strcmp(cmd, "create")) {
        const char *path = jstr(jget(in, "path"), NULL), *text = jstr(jget(in, "file_text"), NULL);
        if (!text) return buf_puts(out, "create needs file_text."), false;
        if (!rel_of(path, rel, sizeof rel, out)) return false;
        if (!strcmp(rel, "memories") || is_dir(rel)) return buf_printf(out, "%s is a folder.", path), false;
        make_parents(rel);
        ok = store_write(rel, text, strlen(text));
        buf_printf(out, ok ? "Wrote %s (%zu bytes)." : "Couldn't write %s: storage is full.", path, strlen(text));
    } else if (!strcmp(cmd, "str_replace")) {
        const char *path = jstr(jget(in, "path"), NULL), *old = jstr(jget(in, "old_str"), NULL), *nw = jstr(jget(in, "new_str"), "");
        if (!old || !*old) return buf_puts(out, "str_replace needs old_str."), false;
        if (!rel_of(path, rel, sizeof rel, out)) return false;
        if (!store_read(rel, &file, FILE_MAX)) return buf_printf(out, "%s doesn't exist.", path), false;
        size_t c = count_of(file.p, old);
        if (c != 1) {
            buf_printf(out, "old_str occurs %zu times in %s; it must occur exactly once.", c, path);
        } else {
            const char *at = strstr(file.p, old);
            buf_t nb = {0};
            buf_put(&nb, file.p, (size_t)(at - file.p));
            buf_puts(&nb, nw);
            buf_puts(&nb, at + strlen(old));
            ok = !nb.oom && store_write(rel, nb.p, nb.n);
            buf_printf(out, ok ? "Replaced it in %s." : "Couldn't write %s.", path);
            buf_free(&nb);
        }
    } else if (!strcmp(cmd, "insert")) {
        const char *path = jstr(jget(in, "path"), NULL), *text = jstr(jget(in, "insert_text"), NULL);
        const jv_t *ln = jget(in, "insert_line");
        if (!text || !ln) return buf_puts(out, "insert needs insert_line and insert_text."), false;
        if (!rel_of(path, rel, sizeof rel, out)) return false;
        if (!store_read(rel, &file, FILE_MAX)) return buf_printf(out, "%s doesn't exist.", path), false;
        int after = (int)jnum(ln, 0), line = 0;
        const char *s = file.p;
        while (line < after && *s) {
            const char *e = strchr(s, '\n');
            s = e ? e + 1 : s + strlen(s);
            line++;
        }
        if (line < after) {
            buf_printf(out, "%s has %d lines; insert_line %d is past its end.", path, line, after);
        } else {
            buf_t nb = {0};
            buf_put(&nb, file.p, (size_t)(s - file.p));
            if (nb.n && nb.p[nb.n - 1] != '\n') buf_put(&nb, "\n", 1);
            buf_puts(&nb, text);
            if (text[0] && text[strlen(text) - 1] != '\n' && *s) buf_put(&nb, "\n", 1);
            buf_puts(&nb, s);
            ok = !nb.oom && store_write(rel, nb.p, nb.n);
            buf_printf(out, ok ? "Inserted it in %s after line %d." : "Couldn't write %s.", path, after);
            buf_free(&nb);
        }
    } else if (!strcmp(cmd, "delete")) {
        const char *path = jstr(jget(in, "path"), NULL);
        if (!rel_of(path, rel, sizeof rel, out)) return false;
        if (!strcmp(rel, "memories")) return buf_puts(out, "/memories itself can't be deleted."), false;
        if (is_dir(rel)) remove_tree(rel), ok = true;
        else ok = store_remove(rel);
        buf_printf(out, ok ? "Deleted %s." : "%s doesn't exist.", path);
    } else if (!strcmp(cmd, "rename")) {
        char rel2[200];
        const char *from = jstr(jget(in, "old_path"), NULL), *to = jstr(jget(in, "new_path"), NULL);
        if (!rel_of(from, rel, sizeof rel, out) || !rel_of(to, rel2, sizeof rel2, out)) return false;
        if (store_size(rel2) >= 0 || is_dir(rel2)) return buf_printf(out, "%s already exists.", to), false;
        make_parents(rel2);
        ok = store_rename(rel, rel2);
        buf_printf(out, ok ? "Renamed %s to %s." : "Couldn't rename %s (does it exist?).", from, to);
    } else {
        buf_printf(out, "No command \"%s\": use view, create, str_replace, insert, delete or rename.", cmd);
    }
    buf_free(&file);
    return ok;
}
