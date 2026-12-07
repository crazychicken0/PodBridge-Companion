/* nsp_file.c — see nsp_file.h. */
#include "nsp_file.h"
#include "hb_sdk.h"
#include "hb_heap.h"
#include <string.h>

/* Firmware file object (RetailOS 1.1.2, 39A10023). Addresses as used by
   nano7-untethered/music-sync/csrc/ns_fs_nano.c. */
#define FOBJ_SIZE        0x60
#define FOBJ_CACHE_BYTES 0x1010
#define FS_MAIN_VOLUME   0
#define FS_IO_CHUNK      0x40000u

typedef void (*fobj_open_fn) (void *o, const char *path, int read_only, int volume, uint32_t a4, uint32_t a5, void *cache);
typedef void (*fobj_close_fn)(void *o);
typedef int  (*fobj_ready_fn)(void *o);
typedef int  (*fobj_read_fn) (void *o, uint32_t n, void *buf, uint32_t *got);
typedef int  (*fobj_write_fn)(void *o, uint32_t n, const void *buf, uint32_t *put);
typedef int  (*fobj_trunc_fn)(void *o, uint32_t len);
typedef int  (*fobj_sync_fn) (void *o);
typedef int  (*fobj_seek_fn) (void *o, int unused, uint64_t pos, int whence);
#define FOBJ_OPEN  ((fobj_open_fn) (0x084137a8u | 1u))
#define FOBJ_CLOSE ((fobj_close_fn)(0x08423be0u | 1u))
#define FOBJ_READY ((fobj_ready_fn)(0x08417e18u | 1u))
#define FOBJ_READ  ((fobj_read_fn) (0x0841cddcu | 1u))
#define FOBJ_WRITE ((fobj_write_fn)(0x0841ba42u | 1u))
#define FOBJ_TRUNC ((fobj_trunc_fn)(0x0841b09eu | 1u))
#define FOBJ_SYNC  ((fobj_sync_fn) (0x0840718cu | 1u))
#define FOBJ_SEEK  ((fobj_seek_fn) (0x0841448au | 1u))

typedef struct {
    uint8_t obj[FOBJ_SIZE] __attribute__((aligned(8)));
    uint8_t cache[FOBJ_CACHE_BYTES] __attribute__((aligned(32)));
} fobj_mem;

struct nsp_rfile { fobj_mem *m; uint32_t pos; };

#define WBUF (32u * 1024u)
struct nsp_wfile { fobj_mem *m; uint32_t put, nbuf; bool bad; uint8_t *buf; char path[256]; };

static fobj_mem *fobj_open(const char *path, bool write)
{
    fobj_mem *m = hb_os_alloc(sizeof *m);
    if (!m) return NULL;
    memset(m, 0, sizeof *m);
    FOBJ_OPEN(m->obj, path, write ? 0 : 1, FS_MAIN_VOLUME, 0x1000, 1, m->cache);
    if (FOBJ_READY(m->obj)) return m;
    FOBJ_CLOSE(m->obj);
    hb_os_free(m);
    return NULL;
}

nsp_rfile *nsp_ropen(const char *path)
{
    fobj_mem *m = fobj_open(path, false);
    if (!m) return NULL;
    nsp_rfile *f = hb_os_alloc(sizeof *f);
    if (!f) { FOBJ_CLOSE(m->obj); hb_os_free(m); return NULL; }
    f->m = m;
    f->pos = 0;
    return f;
}

uint32_t nsp_read(nsp_rfile *f, void *buf, uint32_t n)
{
    uint32_t total = 0;
    uint8_t *p = buf;
    while (n) {
        uint32_t chunk = n > FS_IO_CHUNK ? FS_IO_CHUNK : n, got = 0;
        if (FOBJ_READ(f->m->obj, chunk, p, &got) != 0 || got == 0) break;  /* short reads are normal */
        p += got; n -= got; total += got;
    }
    f->pos += total;
    return total;
}

bool nsp_seek(nsp_rfile *f, uint32_t pos)
{
    if (FOBJ_SEEK(f->m->obj, 0, (uint64_t)pos, 0) != 0) return false;
    f->pos = pos;
    return true;
}

void nsp_rclose(nsp_rfile *f)
{
    if (!f) return;
    FOBJ_CLOSE(f->m->obj);
    hb_os_free(f->m);
    hb_os_free(f);
}

nsp_wfile *nsp_wopen(const char *path)
{
    if (strlen(path) >= sizeof ((nsp_wfile *)0)->path) return NULL;
    /* Truncating to a shorter length doesn't take on this file system: start fresh. */
    if (hb_fs_exists(path)) hb_fs_remove(path);
    fobj_mem *m = fobj_open(path, true);
    if (!m) return NULL;
    nsp_wfile *w = hb_os_alloc(sizeof *w);
    if (!w) { FOBJ_CLOSE(m->obj); hb_os_free(m); return NULL; }
    memset(w, 0, sizeof *w);
    w->m = m;
    strcpy(w->path, path);
    w->buf = hb_os_alloc(WBUF);           /* NULL: unbuffered, still correct */
    return w;
}

static bool raw_write(nsp_wfile *w, const uint8_t *p, uint32_t n)
{
    while (n) {
        uint32_t chunk = n > FS_IO_CHUNK ? FS_IO_CHUNK : n, put = 0;
        if (FOBJ_WRITE(w->m->obj, chunk, p, &put) != 0 || put != chunk) return false;
        p += chunk; n -= chunk;
    }
    return true;
}

static bool flush(nsp_wfile *w)
{
    if (w->nbuf && !w->bad && !raw_write(w, w->buf, w->nbuf)) w->bad = true;
    w->nbuf = 0;
    return !w->bad;
}

bool nsp_write(nsp_wfile *w, const void *data, uint32_t n)
{
    const uint8_t *p = data;
    if (w->bad) return false;
    w->put += n;
    if (!w->buf) {                         /* the firmware is slow per call: batch when we can */
        if (!raw_write(w, p, n)) w->bad = true;
        return !w->bad;
    }
    while (n) {
        uint32_t k = WBUF - w->nbuf;
        if (k > n) k = n;
        memcpy(w->buf + w->nbuf, p, k);
        w->nbuf += k; p += k; n -= k;
        if (w->nbuf == WBUF && !flush(w)) return false;
    }
    return true;
}

uint32_t nsp_wsize(const nsp_wfile *w) { return w->put; }

static void wfree(nsp_wfile *w)
{
    if (w->buf) hb_os_free(w->buf);
    hb_os_free(w->m);
    hb_os_free(w);
}

bool nsp_wclose(nsp_wfile *w)
{
    if (!w) return false;
    bool ok = flush(w);
    FOBJ_TRUNC(w->m->obj, w->put);
    FOBJ_SYNC(w->m->obj);
    FOBJ_CLOSE(w->m->obj);
    ok = ok && hb_fs_size(w->path) == w->put && (w->put || hb_fs_exists(w->path));
    wfree(w);
    return ok;
}

void nsp_wabort(nsp_wfile *w)
{
    if (!w) return;
    char path[sizeof w->path];
    strcpy(path, w->path);
    FOBJ_CLOSE(w->m->obj);
    wfree(w);
    hb_fs_remove(path);
}

bool nsp_mkdirs_for(const char *path)
{
    char dir[256];
    const char *slash = strrchr(path, '/');
    if (!slash || slash == path) return true;
    uint32_t n = (uint32_t)(slash - path);
    if (n >= sizeof dir) return false;
    memcpy(dir, path, n);
    dir[n] = 0;
    return hb_fs_mkdir(dir);
}

bool nsp_copy(nsp_rfile *r, nsp_wfile *w, uint32_t n)
{
    enum { BUF = 64 * 1024 };
    uint8_t *buf = hb_os_alloc(BUF);
    if (!buf) return false;
    bool to_end = n == UINT32_MAX, ok = true;
    while (n) {
        uint32_t got = nsp_read(r, buf, n > BUF ? BUF : n);
        if (!got) { ok = to_end; break; }          /* end of file: fine only when copying to the end */
        if (!nsp_write(w, buf, got)) { ok = false; break; }
        if (!to_end) n -= got;
    }
    hb_os_free(buf);
    return ok;
}
