/* nsp_util.h — small helpers from NanoSpotify (github.com/crazychicken0/NanoSpotify). */
#ifndef NSP_UTIL_H
#define NSP_UTIL_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* ---- the server's tab-separated replies ----
   First line "OK\t<n>[\t<extra>...]" or "ERR\t<message>", then one record per line.
   nsp_tsv_parse copies `body` and splits it in place; fields stay valid until
   nsp_tsv_free. Missing fields read as "". */
#define NSP_TSV_MAXF 8
typedef struct {
    char  *buf;
    int    nrows;
    char **f;                 /* nrows * NSP_TSV_MAXF */
    bool   ok;
    const char *head[4];      /* header fields after OK/ERR (head[0] = count or message) */
} nsp_tsv;

bool nsp_tsv_parse(nsp_tsv *t, const char *body, uint32_t len);
const char *nsp_tsv_get(const nsp_tsv *t, int row, int field);
void nsp_tsv_free(nsp_tsv *t);

/* Percent-encode `s` for a query string. */
void nsp_urlenc(char *out, size_t cap, const char *s);

/* "3:07" */
void nsp_fmt_time(char *out, size_t cap, uint32_t seconds);

/* Read a small text file's first line (trimmed). False if missing or empty. */
bool nsp_read_line(const char *path, char *out, size_t cap);
bool nsp_write_line(const char *path, const char *line);

/* Parse a decimal number, 0 on garbage. */
uint32_t nsp_atou(const char *s);

#endif
