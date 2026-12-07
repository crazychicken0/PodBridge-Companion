/* nsp_util.c — see nsp_util.h. Plain C, no SDK calls except the file helpers. */
#include "nsp_util.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#ifndef NSP_HOST_TEST
#include "hb_sdk.h"
#endif

bool nsp_tsv_parse(nsp_tsv *t, const char *body, uint32_t len)
{
    memset(t, 0, sizeof *t);
    t->buf = malloc(len + 1);
    if (!t->buf) return false;
    memcpy(t->buf, body, len);
    t->buf[len] = 0;

    int lines = 0;
    for (uint32_t i = 0; i < len; i++) if (t->buf[i] == '\n') lines++;
    t->f = calloc((size_t)(lines + 1) * NSP_TSV_MAXF, sizeof(char *));
    if (!t->f) { free(t->buf); t->buf = NULL; return false; }

    char *p = t->buf, *line_end;
    int row = -1;
    while (*p) {
        line_end = strchr(p, '\n');
        if (line_end) *line_end = 0;
        size_t l = strlen(p);
        if (l && p[l - 1] == '\r') p[l - 1] = 0;
        char *fields[NSP_TSV_MAXF] = {0};
        int nf = 0;
        char *q = p;
        while (nf < NSP_TSV_MAXF) {
            fields[nf++] = q;
            char *tab = strchr(q, '\t');
            if (!tab) break;
            *tab = 0;
            q = tab + 1;
        }
        if (row < 0) {                                  /* header */
            t->ok = !strcmp(fields[0], "OK");
            for (int i = 0; i < 4; i++) t->head[i] = (i + 1 < nf) ? fields[i + 1] : "";
            if (!t->ok && strcmp(fields[0], "ERR")) {   /* neither: not our server */
                t->head[0] = "Unexpected reply from the server";
            }
        } else if (*p) {
            for (int i = 0; i < NSP_TSV_MAXF; i++) t->f[row * NSP_TSV_MAXF + i] = i < nf ? fields[i] : NULL;
            t->nrows = row + 1;
        } else {
            row--;                                      /* blank line: skip */
        }
        row++;
        if (!line_end) break;
        p = line_end + 1;
    }
    if (row < 0) { t->head[0] = "Empty reply from the server"; t->ok = false; }
    return true;
}

const char *nsp_tsv_get(const nsp_tsv *t, int row, int field)
{
    if (row < 0 || row >= t->nrows || field < 0 || field >= NSP_TSV_MAXF) return "";
    const char *s = t->f[row * NSP_TSV_MAXF + field];
    return s ? s : "";
}

void nsp_tsv_free(nsp_tsv *t)
{
    free(t->buf);
    free(t->f);
    memset(t, 0, sizeof *t);
}

void nsp_urlenc(char *out, size_t cap, const char *s)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    for (; *s && o + 4 < cap; s++) {
        unsigned char c = (unsigned char)*s;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out[o++] = (char)c;
        } else {
            out[o++] = '%';
            out[o++] = hex[c >> 4];
            out[o++] = hex[c & 15];
        }
    }
    out[o] = 0;
}

void nsp_fmt_time(char *out, size_t cap, uint32_t s)
{
    if (s >= 3600) snprintf(out, cap, "%lu:%02lu:%02lu", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60),
                            (unsigned long)(s % 60));
    else snprintf(out, cap, "%lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
}

uint32_t nsp_atou(const char *s)
{
    uint32_t v = 0;
    while (s && *s >= '0' && *s <= '9') v = v * 10u + (uint32_t)(*s++ - '0');
    return v;
}

#ifndef NSP_HOST_TEST
bool nsp_read_line(const char *path, char *out, size_t cap)
{
    if (cap < 2) return false;
    uint32_t n = hb_fs_read(path, out, (uint32_t)cap - 1);
    out[n] = 0;
    char *s = out;
    while (*s == ' ' || *s == '\t' || (unsigned char)*s == 0xEF || (unsigned char)*s == 0xBB ||
           (unsigned char)*s == 0xBF) s++;               /* spaces and a UTF-8 BOM */
    size_t l = strcspn(s, "\r\n");
    while (l && (s[l - 1] == ' ' || s[l - 1] == '\t')) l--;
    memmove(out, s, l);
    out[l] = 0;
    return l > 0;
}

bool nsp_write_line(const char *path, const char *line)
{
    char dir[128];
    const char *slash = strrchr(path, '/');
    if (slash && slash != path && (size_t)(slash - path) < sizeof dir) {
        memcpy(dir, path, (size_t)(slash - path));
        dir[slash - path] = 0;
        hb_fs_mkdir(dir);
    }
    char buf[300];
    int n = snprintf(buf, sizeof buf, "%s\n", line);
    return n > 0 && n < (int)sizeof buf && hb_fs_write(path, buf, (uint32_t)n);
}
#endif
