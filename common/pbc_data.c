/* pbc_data.c — see pbc_data.h. */
#include "pbc_data.h"
#include <stdlib.h>
#include <string.h>

#define MAGIC "#PodBridge "

void *(*pbc_alloc_big)(size_t n) = malloc;
void (*pbc_free_big)(void *p) = free;

void pbc_clean(char *s)
{
    for (char *p = s; *p; p++) if (*p == '\t' || *p == '\n' || *p == '\r') *p = ' ';
    size_t n = strlen(s), a = 0;
    while (n && s[n - 1] == ' ') s[--n] = 0;
    while (s[a] == ' ') a++;
    if (a) memmove(s, s + a, n - a + 1);
}

/* "#PodBridge songs 1..." -> does it name `kind`, version 1? Sets *rest to what follows. */
static bool header_ok(const char *line, const char *kind, const char **rest)
{
    size_t m = strlen(MAGIC), k = strlen(kind);
    if (strncmp(line, MAGIC, m) || strncmp(line + m, kind, k) || line[m + k] != ' ' || line[m + k + 1] != '1')
        return false;
    const char *r = line + m + k + 2;
    while (*r == '\t' || *r == ' ') r++;
    *rest = r;
    return true;
}

bool pbc_table_parse(pbc_table *t, char *buf, uint32_t len, int nf, const char *kind)
{
    memset(t, 0, sizeof *t);
    t->head = "";
    if (!buf) return false;
    buf[len] = 0;                         /* caller allocates len + 1 */
    t->buf = buf;
    t->nf = nf;
    if (len >= 3 && (uint8_t)buf[0] == 0xEF && (uint8_t)buf[1] == 0xBB && (uint8_t)buf[2] == 0xBF) buf += 3;
    int lines = 1;
    for (char *p = buf; *p; p++) if (*p == '\n') lines++;
    t->f = pbc_alloc_big((size_t)lines * (size_t)nf * sizeof *t->f);
    if (!t->f) { pbc_table_free(t); return false; }
    bool first = true, header_seen = false;
    char *p = buf;
    while (p && *p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = 0;
        size_t L = strlen(p);
        if (L && p[L - 1] == '\r') p[--L] = 0;
        if (first && p[0] == '#') {
            if (!header_ok(p, kind, &t->head)) { pbc_table_free(t); return false; }
            header_seen = true;
        } else if (L && p[0] != '#') {
            char **row = &t->f[t->nrows * nf];
            char *q = p;
            for (int k = 0; k < nf; k++) {
                row[k] = q ? q : "";
                if (q) {
                    char *tab = strchr(q, '\t');
                    if (tab && k < nf - 1) { *tab = 0; q = tab + 1; }
                    else q = NULL;
                }
            }
            t->nrows++;
        }
        first = false;
        p = nl ? nl + 1 : NULL;
    }
    if (!header_seen && t->nrows) { pbc_table_free(t); return false; }   /* not one of ours */
    return true;
}

const char *pbc_get(const pbc_table *t, int row, int field)
{
    if (!t->f || row < 0 || row >= t->nrows || field < 0 || field >= t->nf) return "";
    return t->f[row * t->nf + field];
}

void pbc_table_free(pbc_table *t)
{
    if (t->f) pbc_free_big(t->f);
    if (t->buf) pbc_free_big(t->buf);
    memset(t, 0, sizeof *t);
    t->head = "";
}

const char *pbc_status(const pbc_table *s, const char *key)
{
    for (int i = 0; i < s->nrows; i++) if (!strcmp(pbc_get(s, i, 0), key)) return pbc_get(s, i, 1);
    return "";
}

/* ---------------------------------------------------------------- changes */
const char *pbc_field(const char *line, int k, char *out, size_t cap)
{
    const char *p = line;
    for (int i = 0; i < k && p; i++) {
        p = strchr(p, '\t');
        if (p) p++;
    }
    if (!cap) return out;
    out[0] = 0;
    if (!p) return out;
    const char *e = strchr(p, '\t');
    size_t n = e ? (size_t)(e - p) : strlen(p);
    if (n >= cap) {
        n = cap - 1;
        while (n && ((uint8_t)p[n] & 0xC0) == 0x80) n--;   /* don't cut a UTF-8 character */
    }
    memcpy(out, p, n);
    out[n] = 0;
    return out;
}

bool pbc_is_playlist_kind(const char *kind) { return !strncmp(kind, "playlist-", 9); }

static bool push_line(pbc_changes *c, char *line)
{
    if (c->n == c->cap) {
        int nc = c->cap ? c->cap * 2 : 16;
        char **nl = realloc(c->lines, (size_t)nc * sizeof *nl);
        if (!nl) return false;
        c->lines = nl;
        c->cap = nc;
    }
    c->lines[c->n++] = line;
    return true;
}

int pbc_changes_find(const pbc_changes *c, const char *key, bool playlist)
{
    char kind[32], k[512];
    for (int i = 0; i < c->n; i++) {
        pbc_field(c->lines[i], 0, kind, sizeof kind);
        if (pbc_is_playlist_kind(kind) != playlist) continue;
        if (!strcmp(pbc_field(c->lines[i], 1, k, sizeof k), key)) return i;
    }
    return -1;
}

void pbc_changes_remove(pbc_changes *c, int i)
{
    if (i < 0 || i >= c->n) return;
    free(c->lines[i]);
    memmove(&c->lines[i], &c->lines[i + 1], (size_t)(c->n - i - 1) * sizeof *c->lines);
    c->n--;
}

bool pbc_changes_parse(pbc_changes *c, const char *buf, uint32_t len)
{
    memset(c, 0, sizeof *c);
    const char *p = buf, *end = buf + len;
    if (len >= 3 && (uint8_t)p[0] == 0xEF && (uint8_t)p[1] == 0xBB && (uint8_t)p[2] == 0xBF) p += 3;
    bool first = true;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t L = nl ? (size_t)(nl - p) : (size_t)(end - p);
        if (L && p[L - 1] == '\r') L--;
        if (first && L && p[0] == '#') {
            char head[64];
            size_t h = L < sizeof head - 1 ? L : sizeof head - 1;
            memcpy(head, p, h);
            head[h] = 0;
            const char *rest;
            if (!header_ok(head, "changes", &rest)) { pbc_changes_free(c); return false; }
        } else if (L && p[0] != '#') {
            char *line = malloc(L + 1);
            if (!line) { pbc_changes_free(c); return false; }
            memcpy(line, p, L);
            line[L] = 0;
            char kind[32], key[512];
            pbc_field(line, 0, kind, sizeof kind);
            pbc_field(line, 1, key, sizeof key);
            int old = pbc_changes_find(c, key, pbc_is_playlist_kind(kind));   /* a later line wins */
            if (old >= 0) pbc_changes_remove(c, old);
            if (!push_line(c, line)) { free(line); pbc_changes_free(c); return false; }
        }
        first = false;
        if (!nl) break;
        p = nl + 1;
    }
    return true;
}

bool pbc_changes_set(pbc_changes *c, const char *kind, const char *key, const char *const *fields, int nfields)
{
    size_t len = strlen(kind) + 1 + strlen(key) + 1;
    for (int i = 0; i < nfields; i++) len += strlen(fields[i] ? fields[i] : "") + 1;
    char *line = malloc(len);
    if (!line) return false;
    char *q = line;
    const char *parts[2] = { kind, key };
    for (int i = 0; i < 2 + nfields; i++) {
        const char *s = i < 2 ? parts[i] : (fields[i - 2] ? fields[i - 2] : "");
        if (i) *q++ = '\t';
        size_t n = strlen(s);
        memcpy(q, s, n);
        for (size_t k = 0; k < n; k++) if (q[k] == '\t' || q[k] == '\n' || q[k] == '\r') q[k] = ' ';
        q += n;
    }
    *q = 0;
    int old = pbc_changes_find(c, key, pbc_is_playlist_kind(kind));
    if (old >= 0) {
        free(c->lines[old]);
        c->lines[old] = line;
        return true;
    }
    if (!push_line(c, line)) { free(line); return false; }
    return true;
}

char *pbc_changes_serialize(const pbc_changes *c, uint32_t *len)
{
    static const char head[] = "#PodBridge changes 1\n";
    size_t n = sizeof head - 1;
    for (int i = 0; i < c->n; i++) n += strlen(c->lines[i]) + 1;
    char *out = malloc(n + 1);
    if (!out) return NULL;
    char *q = out;
    memcpy(q, head, sizeof head - 1);
    q += sizeof head - 1;
    for (int i = 0; i < c->n; i++) {
        size_t L = strlen(c->lines[i]);
        memcpy(q, c->lines[i], L);
        q += L;
        *q++ = '\n';
    }
    *q = 0;
    *len = (uint32_t)n;
    return out;
}

void pbc_changes_free(pbc_changes *c)
{
    for (int i = 0; i < c->n; i++) free(c->lines[i]);
    free(c->lines);
    memset(c, 0, sizeof *c);
}
