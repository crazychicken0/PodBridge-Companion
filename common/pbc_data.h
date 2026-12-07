/*
 * pbc_data.h — the files the PodBridge Companion app shares with PodBridge on the PC.
 *
 * All live in /Data/PodBridge on the iPod, UTF-8, one record per line, fields split by tabs,
 * and start with a "#PodBridge <kind> 1" header line. PodBridge writes the first three
 * at every sync; the Companion writes the last one.
 *
 *   songs.tsv      #PodBridge songs 1 \t <when synced>
 *                  path \t title \t artist \t album \t album artist \t genre \t year \t track \t track count
 *                  (path from the iPod's root: /iPod_Control/Music/F09/QAAN.mp3)
 *   playlists.tsv  #PodBridge playlists 1
 *                  id \t name \t song count
 *   status.txt     #PodBridge status 1
 *                  key \t value   (synced, applied, failed, error)
 *   changes.tsv    #PodBridge changes 1
 *                  remove \t path \t title \t artist
 *                  edit \t path \t title \t artist \t album \t album artist \t genre \t year \t track \t track count
 *                  playlist-rename \t id \t new name \t old name
 *                  playlist-delete \t id \t name
 *
 * changes.tsv holds at most one line per song path and one per playlist id: a newer change
 * to the same song or playlist replaces the older one. An edit line carries every field's
 * new value; an empty field (or 0 for numbers) clears that tag.
 *
 * Portable C (no SDK calls) so it is tested on the PC.
 */
#ifndef PBC_DATA_H
#define PBC_DATA_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define PBC_SONG_FIELDS 9
enum { PBC_S_PATH, PBC_S_TITLE, PBC_S_ARTIST, PBC_S_ALBUM, PBC_S_ALBUM_ARTIST, PBC_S_GENRE,
       PBC_S_YEAR, PBC_S_TRACK, PBC_S_TRACKS };

/* A parsed file. Owns `buf` (from malloc), split in place. */
typedef struct {
    char *buf;
    char **f;            /* nrows * nf field pointers; missing fields are "" */
    int nrows, nf;
    const char *head;    /* the header line's text after "#PodBridge <kind> 1", "" if none */
} pbc_table;

/* Allocator for the big blocks (file buffers, field tables): malloc/free unless the app
   points these at its own (the nano's malloc pools are small; its OS heap isn't). */
extern void *(*pbc_alloc_big)(size_t n);
extern void (*pbc_free_big)(void *p);

/* Parse `buf` (len bytes plus room for a NUL, from pbc_alloc_big; the table takes it over
   and frees it on failure too).
   Lines that are empty or start with '#' are skipped. False if the header's kind isn't
   `kind` (a file in a format this app doesn't know) or out of memory. */
bool pbc_table_parse(pbc_table *t, char *buf, uint32_t len, int nf, const char *kind);
const char *pbc_get(const pbc_table *t, int row, int field);
void pbc_table_free(pbc_table *t);

/* status.txt: value for a key ("" when absent). */
const char *pbc_status(const pbc_table *status, const char *key);

/* ---- the change list ---- */
typedef struct {
    char **lines;        /* malloc'd, without the newline */
    int n, cap;
} pbc_changes;

bool pbc_changes_parse(pbc_changes *c, const char *buf, uint32_t len);   /* false: unknown format */
/* Add a change, replacing any earlier one for the same song path / playlist id.
   `fields` are the values after kind and key; tabs and line breaks in them become spaces. */
bool pbc_changes_set(pbc_changes *c, const char *kind, const char *key, const char *const *fields, int nfields);
/* Index of the change for this song path (playlist = false) or playlist id, or -1. */
int  pbc_changes_find(const pbc_changes *c, const char *key, bool playlist);
void pbc_changes_remove(pbc_changes *c, int i);
/* The whole file, header included (malloc'd, NUL-terminated). */
char *pbc_changes_serialize(const pbc_changes *c, uint32_t *len);
void pbc_changes_free(pbc_changes *c);

/* Field k of a change line, copied into out ("" if missing). */
const char *pbc_field(const char *line, int k, char *out, size_t cap);
bool pbc_is_playlist_kind(const char *kind);

/* Replace tabs and line breaks with spaces and trim spaces at both ends, in place. */
void pbc_clean(char *s);

#endif
