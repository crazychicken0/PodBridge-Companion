/* Host test for pbc_data.c (run by test_nano.py). Prints "ok" or the first failure. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pbc_data.h"

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)

static char *dup_buf(const char *s, uint32_t *len)
{
    *len = (uint32_t)strlen(s);
    char *b = pbc_alloc_big(*len + 1);
    memcpy(b, s, *len + 1);
    return b;
}

int main(void)
{
    uint32_t len;
    pbc_table t;

    /* songs.tsv: header, CRLF, BOM, short rows padded, UTF-8 kept */
    char *b = dup_buf("\xEF\xBB\xBF#PodBridge songs 1\t2026-12-07 14:30\r\n"
                      "/iPod_Control/Music/F09/QAAN.mp3\tTempo-Katana\tCamellia\tBeat Saber\t\tElectronic\t2019\t3\t12\r\n"
                      "/iPod_Control/Music/F01/ABCD.mp3\tÇa plane 日本\r\n\r\n", &len);
    CHECK(pbc_table_parse(&t, b, len, PBC_SONG_FIELDS, "songs"));
    CHECK(t.nrows == 2);
    CHECK(!strcmp(t.head, "2026-12-07 14:30"));
    CHECK(!strcmp(pbc_get(&t, 0, PBC_S_PATH), "/iPod_Control/Music/F09/QAAN.mp3"));
    CHECK(!strcmp(pbc_get(&t, 0, PBC_S_ALBUM_ARTIST), ""));
    CHECK(!strcmp(pbc_get(&t, 0, PBC_S_TRACKS), "12"));
    CHECK(!strcmp(pbc_get(&t, 1, PBC_S_TITLE), "Ça plane 日本"));
    CHECK(!strcmp(pbc_get(&t, 1, PBC_S_GENRE), ""));
    CHECK(!strcmp(pbc_get(&t, 5, 0), ""));
    pbc_table_free(&t);

    /* wrong kind / version is refused; an empty file is fine */
    b = dup_buf("#PodBridge playlists 1\nx\ty\t3\n", &len);
    CHECK(!pbc_table_parse(&t, b, len, PBC_SONG_FIELDS, "songs"));
    b = dup_buf("#PodBridge songs 2\nx\n", &len);
    CHECK(!pbc_table_parse(&t, b, len, PBC_SONG_FIELDS, "songs"));
    b = dup_buf("", &len);
    CHECK(pbc_table_parse(&t, b, len, 3, "playlists") && t.nrows == 0);
    pbc_table_free(&t);

    /* status.txt */
    b = dup_buf("#PodBridge status 1\nsynced\t2026-12-07 14:30\napplied\t3\nfailed\t1\nerror\tedit X: gone\n", &len);
    CHECK(pbc_table_parse(&t, b, len, 2, "status"));
    CHECK(!strcmp(pbc_status(&t, "applied"), "3"));
    CHECK(!strcmp(pbc_status(&t, "error"), "edit X: gone"));
    CHECK(!strcmp(pbc_status(&t, "nope"), ""));
    pbc_table_free(&t);

    /* changes: set, replace per song / playlist, clean tabs, serialize, parse back */
    pbc_changes c = {0};
    const char *rm[] = { "Tempo-Katana", "Camellia" };
    const char *ed[] = { "New\ttitle", "Camellia", "", "", "", "0", "3", "12" };
    const char *ren[] = { "Road trip", "Old name" };
    const char *pdel[] = { "Old name" };
    CHECK(pbc_changes_set(&c, "edit", "/iPod_Control/Music/F09/QAAN.mp3", ed, 8));
    CHECK(pbc_changes_set(&c, "playlist-rename", "123456789", ren, 2));
    CHECK(c.n == 2);
    CHECK(pbc_changes_set(&c, "remove", "/iPod_Control/Music/F09/QAAN.mp3", rm, 2));   /* replaces the edit */
    CHECK(c.n == 2);
    CHECK(pbc_changes_find(&c, "/iPod_Control/Music/F09/QAAN.mp3", false) == 0);
    CHECK(pbc_changes_find(&c, "123456789", true) == 1);
    CHECK(pbc_changes_find(&c, "123456789", false) == -1);
    CHECK(pbc_changes_set(&c, "playlist-delete", "123456789", pdel, 1));
    CHECK(c.n == 2);
    char f[64];
    CHECK(!strcmp(pbc_field(c.lines[1], 0, f, sizeof f), "playlist-delete"));
    CHECK(pbc_changes_set(&c, "edit", "/x.mp3", ed, 8));
    CHECK(!strcmp(pbc_field(c.lines[2], 2, f, sizeof f), "New title"));
    CHECK(!strcmp(pbc_field(c.lines[2], 9, f, sizeof f), "12"));
    CHECK(!strcmp(pbc_field(c.lines[2], 10, f, sizeof f), ""));

    char *out = pbc_changes_serialize(&c, &len);
    CHECK(out && !strncmp(out, "#PodBridge changes 1\n", 21));
    CHECK(strlen(out) == len);
    pbc_changes d;
    CHECK(pbc_changes_parse(&d, out, len));
    CHECK(d.n == 3);
    for (int i = 0; i < 3; i++) CHECK(!strcmp(d.lines[i], c.lines[i]));
    pbc_changes_remove(&d, 0);
    CHECK(d.n == 2 && pbc_changes_find(&d, "/x.mp3", false) == 1);
    pbc_changes_free(&d);
    free(out);
    pbc_changes_free(&c);

    /* duplicate keys in a file: the later line wins */
    const char *dupf = "#PodBridge changes 1\r\nedit\t/a.mp3\tA\nremove\t/a.mp3\tA\tB\n";
    CHECK(pbc_changes_parse(&d, dupf, (uint32_t)strlen(dupf)));
    CHECK(d.n == 1 && !strncmp(d.lines[0], "remove\t", 7));
    pbc_changes_free(&d);
    CHECK(!pbc_changes_parse(&d, "#PodBridge songs 1\n", 19));

    /* field copy doesn't split a UTF-8 character */
    CHECK(!strcmp(pbc_field("edit\t/p\t日本", 2, f, 5), "日"));

    char s[] = "\t a\tb \r\n";
    pbc_clean(s);
    CHECK(!strcmp(s, "a b"));
    printf("ok\n");
    return 0;
}
