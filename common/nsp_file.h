/*
 * nsp_file.h — streaming file access on the nano 7G (firmware 1.1.2).
 *
 * The SDK's hb_fs_* reads whole files from the start and has a single streaming
 * writer. Songs are megabytes, so this goes to the firmware's own file objects:
 * sequential reads with seek, and any number of append writers. The function
 * addresses are the ones nanosync-core (nano7-untethered/music-sync, used by
 * Music Drop) found and uses for the same job.
 *
 * Not reentrant (the OS file layer isn't): call from the UI task only.
 */
#ifndef NSP_FILE_H
#define NSP_FILE_H
#include <stdint.h>
#include <stdbool.h>

typedef struct nsp_rfile nsp_rfile;
typedef struct nsp_wfile nsp_wfile;

nsp_rfile *nsp_ropen(const char *path);                 /* NULL if missing */
uint32_t   nsp_read(nsp_rfile *f, void *buf, uint32_t n); /* bytes read, 0 at end */
bool       nsp_seek(nsp_rfile *f, uint32_t pos);
void       nsp_rclose(nsp_rfile *f);

/* Create (replacing any existing file) and append. nsp_wclose flushes, sets the
   length and checks the size on disk; false means the file is not intact. */
nsp_wfile *nsp_wopen(const char *path);
bool       nsp_write(nsp_wfile *w, const void *data, uint32_t n);
uint32_t   nsp_wsize(const nsp_wfile *w);
bool       nsp_wclose(nsp_wfile *w);
/* Close and delete: for a download or edit that failed half-way. */
void       nsp_wabort(nsp_wfile *w);

/* mkdir -p of the folder part of `path` ("/Music/A/B/c.mp3" makes /Music/A/B). */
bool       nsp_mkdirs_for(const char *path);

/* Copy `n` bytes from the current position of `r` to `w` (n = UINT32_MAX: to the end). */
bool       nsp_copy(nsp_rfile *r, nsp_wfile *w, uint32_t n);

#endif
