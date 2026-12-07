/*
 * PodBridge Companion — remove songs, edit their details, and rename or delete playlists,
 * on an iPod whose library PodBridge manages.
 *
 * The iPod's library is two signed databases that PodBridge keeps on the PC side, so this
 * app doesn't touch them, or the song files. It writes what you want into a change list
 * (/Data/PodBridge/changes.tsv) and PodBridge applies it at the next sync, the same way it
 * applies changes you make in PodBridge itself:
 *
 *   Remove     the song comes off the iPod. The copy in the PodBridge library stays.
 *   Edit       the new details go into the song in the PodBridge library, and PodBridge
 *              puts the updated song back on the iPod.
 *   Playlists  renamed or deleted on the iPod; PodBridge's two-way playlist sync carries
 *              it into the library.
 *
 * What it lists comes from songs.tsv and playlists.tsv, which PodBridge writes at every
 * sync: what the Music app shows. Until a change is applied, it shows as waiting and can
 * be undone. File formats: common/pbc_data.h.
 */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "hb_sdk.h"
#include "hb_heap.h"
#include "hb_shared.h"
#include "hb_lv_surface.h"
#include "lvgl/lvgl.h"
#include "nanonet_client.h"
#include "nsp_util.h"
#include "nsp_file.h"
#include "nsp_ui.h"
#include "pbc_data.h"

#define DATA_DIR        "/Data/PodBridge"
#define SONGS_FILE      DATA_DIR "/songs.tsv"
#define PLAYLISTS_FILE  DATA_DIR "/playlists.tsv"
#define STATUS_FILE     DATA_DIR "/status.txt"
#define CHANGES_FILE    DATA_DIR "/changes.tsv"
#define PAGE            40
#define MAX_FILE        (8u * 1024u * 1024u)

enum { PG_SONGS, PG_PLAYLISTS, PG_WAITING, PG_N };

static pbc_table s_songs, s_pls, s_status;
static bool s_have_songs, s_bad_format;
static pbc_changes s_changes;

static void render_all(void);

/* ======================================================================= files */
static void *os_alloc(size_t n) { return hb_os_alloc((uint32_t)n); }
static void os_free(void *p) { hb_os_free(p); }

/* Whole file into a buffer from pbc_alloc_big (room for a NUL). NULL if missing. */
static char *read_file(const char *path, uint32_t *len)
{
    uint32_t n = hb_fs_size(path);
    if (!n || n > MAX_FILE) return NULL;
    char *b = pbc_alloc_big(n + 1);
    if (!b) return NULL;
    *len = hb_fs_read(path, b, n);
    b[*len] = 0;
    return b;
}

static bool load_table(pbc_table *t, const char *path, int nf, const char *kind)
{
    uint32_t len = 0;
    char *b = read_file(path, &len);
    if (!b) { memset(t, 0, sizeof *t); t->head = ""; return false; }
    if (!pbc_table_parse(t, b, len, nf, kind)) { s_bad_format = true; return false; }
    return true;
}

static void load_all(void)
{
    pbc_table_free(&s_songs);
    pbc_table_free(&s_pls);
    pbc_table_free(&s_status);
    pbc_changes_free(&s_changes);
    s_bad_format = false;
    s_have_songs = load_table(&s_songs, SONGS_FILE, PBC_SONG_FIELDS, "songs");
    load_table(&s_pls, PLAYLISTS_FILE, 3, "playlists");
    load_table(&s_status, STATUS_FILE, 2, "status");
    uint32_t len = 0;
    char *b = read_file(CHANGES_FILE, &len);
    if (b) {
        if (!pbc_changes_parse(&s_changes, b, len)) s_bad_format = true;
        pbc_free_big(b);
    }
}

/* Write the change list (or delete it when empty). */
static bool save_changes(void)
{
    if (!s_changes.n) return hb_fs_remove(CHANGES_FILE) || !hb_fs_exists(CHANGES_FILE);
    uint32_t len = 0;
    char *text = pbc_changes_serialize(&s_changes, &len);
    if (!text) return false;
    nsp_wfile *w = nsp_wopen(CHANGES_FILE);
    bool ok = w && nsp_write(w, text, len);
    if (w) { if (ok) ok = nsp_wclose(w); else nsp_wabort(w); }
    free(text);
    return ok;
}

/* Record a change, or say why it couldn't be. */
static void commit_change(const char *done_msg)
{
    if (save_changes()) ui_toast(done_msg);
    else ui_toast("Couldn't save the change list. Is the iPod full?");
    render_all();
}

/* Copy UTF-8 without cutting a character in half. */
static void copy_utf8(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
        while (n && ((uint8_t)src[n] & 0xc0) == 0x80) n--;
    }
    memcpy(dst, src, n);
    dst[n] = 0;
}

/* ======================================================================= songs */
static int *s_order, s_norder;          /* songs.tsv rows sorted by artist, album, title */
static int *s_view, s_nview, s_first;
static lv_obj_t *s_list, *s_msg, *s_filter, *s_prev, *s_next, *s_banner;
static lv_obj_t *s_page[PG_N], *s_nav[PG_N];
static int s_cur_page;

static const char *song_path(int row) { return pbc_get(&s_songs, row, PBC_S_PATH); }
static int song_change(int row) { return pbc_changes_find(&s_changes, song_path(row), false); }

static bool change_is(int ci, const char *kind)
{
    char k[32];
    return ci >= 0 && !strcmp(pbc_field(s_changes.lines[ci], 0, k, sizeof k), kind);
}

/* A song's field as it will be after its waiting edit (if any). */
static const char *song_field(int row, int field, char *buf, size_t cap)
{
    int ci = song_change(row);
    if (change_is(ci, "edit") && field != PBC_S_PATH) return pbc_field(s_changes.lines[ci], field + 1, buf, cap);
    copy_utf8(buf, cap, pbc_get(&s_songs, row, field));
    return buf;
}

static int cmp_rows(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    static const int keys[] = { PBC_S_ARTIST, PBC_S_ALBUM, PBC_S_TRACK, PBC_S_TITLE };
    for (unsigned k = 0; k < sizeof keys / sizeof keys[0]; k++) {
        const char *p = pbc_get(&s_songs, x, keys[k]), *q = pbc_get(&s_songs, y, keys[k]);
        int c = keys[k] == PBC_S_TRACK ? (int)nsp_atou(p) - (int)nsp_atou(q) : strcasecmp(p, q);
        if (c) return c;
    }
    return x - y;
}

static void songs_sort(void)
{
    free(s_order);
    s_norder = 0;
    s_order = malloc(sizeof(int) * (size_t)(s_songs.nrows ? s_songs.nrows : 1));
    if (!s_order) return;
    for (int i = 0; i < s_songs.nrows; i++) s_order[s_norder++] = i;
    qsort(s_order, (size_t)s_norder, sizeof *s_order, cmp_rows);
}

static void songs_refilter(void)
{
    const char *q = s_filter ? lv_textarea_get_text(s_filter) : "";
    free(s_view);
    s_view = malloc(sizeof(int) * (size_t)(s_norder ? s_norder : 1));
    s_nview = 0;
    if (!s_view) return;
    char a[200], b[200], c[200];
    for (int k = 0; k < s_norder; k++) {
        int r = s_order[k];
        if (!*q || strcasestr(song_field(r, PBC_S_TITLE, a, sizeof a), q) ||
            strcasestr(song_field(r, PBC_S_ARTIST, b, sizeof b), q) || strcasestr(song_field(r, PBC_S_ALBUM, c, sizeof c), q))
            s_view[s_nview++] = r;
    }
    if (s_first >= s_nview) s_first = 0;
}

static void on_song(lv_event_t *e);

static void songs_render(void)
{
    if (!s_list) return;
    lv_obj_clean(s_list);
    songs_refilter();
    char msg[120];
    if (!s_have_songs) snprintf(msg, sizeof msg, "No song list yet.");
    else if (!s_norder) snprintf(msg, sizeof msg, "PodBridge says this iPod has no songs.");
    else if (!s_nview) snprintf(msg, sizeof msg, "Nothing matches.");
    else snprintf(msg, sizeof msg, "%d-%d of %d songs", s_first + 1, s_first + PAGE < s_nview ? s_first + PAGE : s_nview, s_nview);
    lv_label_set_text(s_msg, msg);
    for (int k = s_first; k < s_nview && k < s_first + PAGE; k++) {
        int r = s_view[k], ci = song_change(r);
        char t[220], ar[200], al[200], l1[240], l2[420];
        song_field(r, PBC_S_TITLE, t, sizeof t);
        song_field(r, PBC_S_ARTIST, ar, sizeof ar);
        song_field(r, PBC_S_ALBUM, al, sizeof al);
        snprintf(l1, sizeof l1, "%s%s", change_is(ci, "remove") ? LV_SYMBOL_TRASH " " : change_is(ci, "edit") ? LV_SYMBOL_EDIT " " : "", t);
        snprintf(l2, sizeof l2, "%s%s%s", *ar ? ar : "Unknown artist", *al ? " - " : "", al);
        lv_obj_t *row = ui_list_row(s_list, l1, l2, on_song, r);
        if (ci >= 0) lv_obj_set_style_text_color(lv_obj_get_child(row, 0), lv_color_hex(C_WARN), 0);
    }
    if (s_first > 0) lv_obj_remove_state(s_prev, LV_STATE_DISABLED); else lv_obj_add_state(s_prev, LV_STATE_DISABLED);
    if (s_first + PAGE < s_nview) lv_obj_remove_state(s_next, LV_STATE_DISABLED); else lv_obj_add_state(s_next, LV_STATE_DISABLED);
    lv_obj_scroll_to_y(s_list, 0, LV_ANIM_OFF);
}

/* ---------------------------------------------------------------- remove */
static void do_remove(int choice, int row)
{
    (void)choice;
    /* the song's current name, not a waiting edit's, so PodBridge's log reads right */
    const char *f[2] = { pbc_get(&s_songs, row, PBC_S_TITLE), pbc_get(&s_songs, row, PBC_S_ARTIST) };
    if (!pbc_changes_set(&s_changes, "remove", song_path(row), f, 2)) { ui_toast("Out of memory."); return; }
    commit_change("Will be removed at the next PodBridge sync.");
}

static void ask_remove(int row)
{
    char title[260], t[220];
    snprintf(title, sizeof title, "Remove \"%s\"?", song_field(row, PBC_S_TITLE, t, sizeof t));
    static const char *const acts[] = { LV_SYMBOL_TRASH " Remove at next sync" };
    ui_sheet(title, "PodBridge takes it off the iPod the next time you plug the iPod into your PC. "
                    "The copy in your PodBridge library stays. Until then it still plays.",
             acts, 1, do_remove, row);
}

/* ---------------------------------------------------------------- edit */
#define NFIELDS 8
static const char *const k_field_names[NFIELDS] = { "Title", "Artist", "Album", "Album artist", "Genre", "Year",
                                                     "Track number", "Number of tracks" };
static struct { lv_obj_t *page, *ta[NFIELDS]; int row; } E;

static void edit_close(void)
{
    ui_kb_hide();
    if (E.page) { lv_obj_delete(E.page); E.page = NULL; }
}

static void edit_save(void)
{
    if (!E.page) return;
    char v[NFIELDS][200];
    const char *f[NFIELDS];
    for (int k = 0; k < NFIELDS; k++) {
        copy_utf8(v[k], sizeof v[k], lv_textarea_get_text(E.ta[k]));
        pbc_clean(v[k]);
        f[k] = v[k];
    }
    if (!*v[0]) { ui_toast("A song needs a title."); return; }
    uint32_t year = nsp_atou(v[5]), tr = nsp_atou(v[6]), trs = nsp_atou(v[7]);
    if (year > 9999 || tr > 999 || trs > 999) { ui_toast("That number is too big."); return; }
    /* unchanged? then there's nothing to send (and any waiting edit is dropped) */
    bool same = true;
    for (int k = 0; k < NFIELDS && same; k++) {
        const char *cur = pbc_get(&s_songs, E.row, k + 1);
        if (k >= 5) same = nsp_atou(cur) == nsp_atou(v[k]);
        else same = !strcmp(cur, v[k]);
    }
    int ci = song_change(E.row);
    edit_close();
    if (same) {
        if (change_is(ci, "edit")) { pbc_changes_remove(&s_changes, ci); commit_change("No changes left for this song."); }
        else ui_toast("Nothing changed.");
        return;
    }
    if (!pbc_changes_set(&s_changes, "edit", song_path(E.row), f, NFIELDS)) { ui_toast("Out of memory."); return; }
    commit_change("Saved. PodBridge updates the song in your library and on the iPod at the next sync.");
}

static void on_edit_save(lv_event_t *e) { (void)e; edit_save(); }
static void on_edit_cancel(lv_event_t *e) { (void)e; edit_close(); }

static void edit_open(int row)
{
    E.row = row;
    E.page = lv_obj_create(lv_screen_active());
    lv_obj_set_size(E.page, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(E.page, lv_color_hex(C_BG), 0);
    lv_obj_set_style_border_width(E.page, 0, 0);
    lv_obj_set_style_radius(E.page, 0, 0);
    lv_obj_set_style_pad_all(E.page, 8, 0);
    lv_obj_set_style_pad_row(E.page, 4, 0);
    lv_obj_set_style_pad_bottom(E.page, 200, 0);              /* room to scroll fields above the keyboard */
    lv_obj_set_flex_flow(E.page, LV_FLEX_FLOW_COLUMN);
    ui_label(E.page, &lv_font_montserrat_16, C_ACCENT, "Edit details");
    ui_wrap_label(E.page, &lv_font_montserrat_14, C_DIM,
                  "PodBridge writes these into the song in your library on the PC, then updates the iPod's copy.");
    lv_obj_t *btns = ui_row(E.page, 40);
    ui_button(btns, LV_SYMBOL_SAVE " Save", on_edit_save, NULL, 108, 36);
    ui_button(btns, "Cancel", on_edit_cancel, NULL, 108, 36);
    for (int k = 0; k < NFIELDS; k++) {
        char cur[200];
        song_field(row, k + 1, cur, sizeof cur);
        if (k >= 5 && nsp_atou(cur) == 0) cur[0] = 0;
        ui_label(E.page, &lv_font_montserrat_14, C_DIM, k_field_names[k]);
        E.ta[k] = ui_text_input(E.page, "", NULL);
        lv_textarea_set_max_length(E.ta[k], k >= 5 ? 4 : 120);
        if (k >= 5) lv_textarea_set_accepted_chars(E.ta[k], "0123456789");
        lv_textarea_set_text(E.ta[k], cur);
    }
}

/* ---------------------------------------------------------------- the song sheet */
enum { A_EDIT, A_REMOVE, A_UNDO };
static int s_acts[4];

static void song_action(int choice, int row)
{
    if (choice < 0 || choice > 3) return;
    switch (s_acts[choice]) {
    case A_EDIT: edit_open(row); break;
    case A_REMOVE: ask_remove(row); break;
    case A_UNDO: {
        int ci = song_change(row);
        if (ci >= 0) { pbc_changes_remove(&s_changes, ci); commit_change("Undone."); }
        break;
    }
    }
}

static void on_song(lv_event_t *e)
{
    int row = (int)(intptr_t)lv_event_get_user_data(e);
    if (row < 0 || row >= s_songs.nrows) return;
    int ci = song_change(row);
    char t[220], ar[200], al[200], sub[600];
    song_field(row, PBC_S_TITLE, t, sizeof t);
    snprintf(sub, sizeof sub, "%s - %s%s", song_field(row, PBC_S_ARTIST, ar, sizeof ar), song_field(row, PBC_S_ALBUM, al, sizeof al),
             change_is(ci, "remove") ? "\nWaiting: removed at the next PodBridge sync."
             : change_is(ci, "edit") ? "\nWaiting: new details go in at the next PodBridge sync." : "");
    static const char *names[4];
    int n = 0;
    if (change_is(ci, "remove")) {
        names[n] = LV_SYMBOL_LOOP " Keep it (undo)"; s_acts[n++] = A_UNDO;
    } else {
        names[n] = LV_SYMBOL_EDIT " Edit details"; s_acts[n++] = A_EDIT;
        if (ci >= 0) { names[n] = LV_SYMBOL_LOOP " Undo edit"; s_acts[n++] = A_UNDO; }
        names[n] = LV_SYMBOL_TRASH " Remove from iPod"; s_acts[n++] = A_REMOVE;
    }
    ui_sheet(t, sub, names, n, song_action, row);
}

static void on_filter_done(void) { s_first = 0; songs_render(); }
static void on_prev(lv_event_t *e) { (void)e; if (s_first >= PAGE) { s_first -= PAGE; songs_render(); } }
static void on_next(lv_event_t *e) { (void)e; if (s_first + PAGE < s_nview) { s_first += PAGE; songs_render(); } }

static void build_songs(lv_obj_t *p)
{
    s_filter = ui_text_input(p, LV_SYMBOL_EYE_OPEN " Filter songs", on_filter_done);
    lv_obj_t *row = ui_row(p, 34);
    s_prev = ui_button(row, LV_SYMBOL_LEFT, on_prev, NULL, 44, 32);
    s_next = ui_button(row, LV_SYMBOL_RIGHT, on_next, NULL, 44, 32);
    s_msg = ui_label(p, &lv_font_montserrat_14, C_DIM, "");
    s_list = ui_scroll_list(p);
}

/* ======================================================================= playlists */
static lv_obj_t *s_pl_list, *s_pl_msg;
static struct { lv_obj_t *page, *ta; int row; } R;

static const char *pl_id(int row) { return pbc_get(&s_pls, row, 0); }
static int pl_change(int row) { return pbc_changes_find(&s_changes, pl_id(row), true); }

static const char *pl_name(int row, char *buf, size_t cap)
{
    int ci = pl_change(row);
    if (change_is(ci, "playlist-rename")) return pbc_field(s_changes.lines[ci], 2, buf, cap);
    copy_utf8(buf, cap, pbc_get(&s_pls, row, 1));
    return buf;
}

static void rename_close(void)
{
    ui_kb_hide();
    if (R.page) { lv_obj_delete(R.page); R.page = NULL; }
}

static void rename_save(void)
{
    if (!R.page) return;
    char name[200];
    copy_utf8(name, sizeof name, lv_textarea_get_text(R.ta));
    pbc_clean(name);
    int row = R.row;
    rename_close();
    if (!*name) { ui_toast("Type a name first."); return; }
    const char *old = pbc_get(&s_pls, row, 1);
    int ci = pl_change(row);
    if (!strcmp(name, old)) {
        if (ci >= 0) { pbc_changes_remove(&s_changes, ci); commit_change("Back to its old name."); }
        return;
    }
    const char *f[2] = { name, old };
    if (!pbc_changes_set(&s_changes, "playlist-rename", pl_id(row), f, 2)) { ui_toast("Out of memory."); return; }
    commit_change("Renamed at the next PodBridge sync.");
}

static void on_rename_save(lv_event_t *e) { (void)e; rename_save(); }
static void on_rename_cancel(lv_event_t *e) { (void)e; rename_close(); }

static void rename_open(int row)
{
    char cur[200];
    R.row = row;
    R.page = lv_obj_create(lv_screen_active());
    lv_obj_set_size(R.page, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(R.page, lv_color_hex(C_BG), 0);
    lv_obj_set_style_border_width(R.page, 0, 0);
    lv_obj_set_style_radius(R.page, 0, 0);
    lv_obj_set_style_pad_all(R.page, 8, 0);
    lv_obj_set_style_pad_row(R.page, 8, 0);
    lv_obj_set_flex_flow(R.page, LV_FLEX_FLOW_COLUMN);
    ui_label(R.page, &lv_font_montserrat_16, C_ACCENT, "Rename playlist");
    R.ta = ui_text_input(R.page, "Playlist name", rename_save);
    lv_textarea_set_max_length(R.ta, 60);
    lv_textarea_set_text(R.ta, pl_name(row, cur, sizeof cur));
    lv_obj_t *btns = ui_row(R.page, 40);
    ui_button(btns, LV_SYMBOL_SAVE " Save", on_rename_save, NULL, 108, 36);
    ui_button(btns, "Cancel", on_rename_cancel, NULL, 108, 36);
    lv_obj_send_event(R.ta, LV_EVENT_CLICKED, NULL);            /* open the keyboard */
}

static void pl_delete(int choice, int row)
{
    (void)choice;
    const char *f[1] = { pbc_get(&s_pls, row, 1) };
    if (!pbc_changes_set(&s_changes, "playlist-delete", pl_id(row), f, 1)) { ui_toast("Out of memory."); return; }
    commit_change("Deleted at the next PodBridge sync. Its songs stay.");
}

static int s_pl_acts[3];
enum { P_RENAME, P_DELETE, P_UNDO };

static void pl_action(int choice, int row)
{
    if (choice < 0 || choice > 2) return;
    switch (s_pl_acts[choice]) {
    case P_RENAME: rename_open(row); break;
    case P_DELETE: {
        char title[260], nm[200];
        snprintf(title, sizeof title, "Delete playlist \"%s\"?", pl_name(row, nm, sizeof nm));
        static const char *const del[] = { LV_SYMBOL_TRASH " Delete at next sync" };
        ui_sheet(title, "PodBridge deletes it on the iPod and in your library at the next sync. Its songs stay.",
                 del, 1, pl_delete, row);
        break;
    }
    case P_UNDO: {
        int ci = pl_change(row);
        if (ci >= 0) { pbc_changes_remove(&s_changes, ci); commit_change("Undone."); }
        break;
    }
    }
}

static void on_pl(lv_event_t *e)
{
    int row = (int)(intptr_t)lv_event_get_user_data(e);
    if (row < 0 || row >= s_pls.nrows) return;
    int ci = pl_change(row);
    char nm[200];
    static const char *names[3];
    int n = 0;
    if (change_is(ci, "playlist-delete")) {
        names[n] = LV_SYMBOL_LOOP " Keep it (undo)"; s_pl_acts[n++] = P_UNDO;
    } else {
        names[n] = LV_SYMBOL_EDIT " Rename"; s_pl_acts[n++] = P_RENAME;
        if (ci >= 0) { names[n] = LV_SYMBOL_LOOP " Undo rename"; s_pl_acts[n++] = P_UNDO; }
        names[n] = LV_SYMBOL_TRASH " Delete playlist"; s_pl_acts[n++] = P_DELETE;
    }
    ui_sheet(pl_name(row, nm, sizeof nm), ci >= 0 ? "Waiting for the next PodBridge sync." : NULL, names, n, pl_action, row);
}

static void playlists_render(void)
{
    if (!s_pl_list) return;
    lv_obj_clean(s_pl_list);
    lv_label_set_text(s_pl_msg, s_pls.nrows ? "Tap a playlist to rename or delete it."
                               : s_have_songs ? "No playlists on this iPod." : "No playlist list yet.");
    for (int r = 0; r < s_pls.nrows; r++) {
        int ci = pl_change(r);
        char nm[200], l1[220], l2[40];
        unsigned cnt = (unsigned)nsp_atou(pbc_get(&s_pls, r, 2));
        snprintf(l1, sizeof l1, "%s%s", change_is(ci, "playlist-delete") ? LV_SYMBOL_TRASH " " : ci >= 0 ? LV_SYMBOL_EDIT " " : "",
                 pl_name(r, nm, sizeof nm));
        snprintf(l2, sizeof l2, "%u song%s", cnt, cnt == 1 ? "" : "s");
        lv_obj_t *row = ui_list_row(s_pl_list, l1, l2, on_pl, r);
        if (ci >= 0) lv_obj_set_style_text_color(lv_obj_get_child(row, 0), lv_color_hex(C_WARN), 0);
    }
}

static void build_playlists(lv_obj_t *p)
{
    s_pl_msg = ui_wrap_label(p, &lv_font_montserrat_14, C_DIM, "");
    s_pl_list = ui_scroll_list(p);
    ui_wrap_label(p, &lv_font_montserrat_14, C_DIM, "Smart and Genius playlists aren't listed.");
}

/* ======================================================================= waiting */
static lv_obj_t *s_w_list, *s_w_msg;

static void w_undo(int choice, int i)
{
    (void)choice;
    if (i < 0 || i >= s_changes.n) return;
    pbc_changes_remove(&s_changes, i);
    commit_change("Undone.");
}

static void on_w(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= s_changes.n) return;
    static const char *const acts[] = { LV_SYMBOL_LOOP " Undo this change" };
    ui_sheet("Undo this change?", "It hasn't reached the iPod's library yet, so undoing it changes nothing there.",
             acts, 1, w_undo, i);
}

static void describe(const char *line, char *l1, size_t c1, char *l2, size_t c2)
{
    char kind[32], a[200], b[200], c[200];
    pbc_field(line, 0, kind, sizeof kind);
    if (!strcmp(kind, "remove")) {
        snprintf(l1, c1, LV_SYMBOL_TRASH " Remove: %s", pbc_field(line, 2, a, sizeof a));
        snprintf(l2, c2, "%s", pbc_field(line, 3, b, sizeof b));
    } else if (!strcmp(kind, "edit")) {
        snprintf(l1, c1, LV_SYMBOL_EDIT " Edit: %s", pbc_field(line, 2, a, sizeof a));
        snprintf(l2, c2, "%s - %s", pbc_field(line, 3, b, sizeof b), pbc_field(line, 4, c, sizeof c));
    } else if (!strcmp(kind, "playlist-rename")) {
        snprintf(l1, c1, LV_SYMBOL_EDIT " Rename playlist: %s", pbc_field(line, 2, a, sizeof a));
        snprintf(l2, c2, "was %s", pbc_field(line, 3, b, sizeof b));
    } else if (!strcmp(kind, "playlist-delete")) {
        snprintf(l1, c1, LV_SYMBOL_TRASH " Delete playlist: %s", pbc_field(line, 2, a, sizeof a));
        l2[0] = 0;
    } else {
        snprintf(l1, c1, "%s", kind);
        snprintf(l2, c2, "%s", pbc_field(line, 1, a, sizeof a));
    }
}

static void waiting_render(void)
{
    if (!s_w_list) return;
    lv_obj_clean(s_w_list);
    char m[300];
    snprintf(m, sizeof m, "%s", s_changes.n ? "PodBridge applies these the next time you plug the iPod into your PC. "
                                              "Tap one to undo it."
                                            : "Nothing waiting.");
    lv_label_set_text(s_w_msg, m);
    for (int i = 0; i < s_changes.n; i++) {
        char l1[260], l2[420];
        describe(s_changes.lines[i], l1, sizeof l1, l2, sizeof l2);
        ui_list_row(s_w_list, l1, l2, on_w, i);
    }
    /* what went wrong last time, from PodBridge's status.txt */
    for (int r = 0; r < s_status.nrows; r++) {
        if (strcmp(pbc_get(&s_status, r, 0), "error")) continue;
        lv_obj_t *row = ui_list_row(s_w_list, LV_SYMBOL_WARNING " Not applied last sync", pbc_get(&s_status, r, 1), NULL, -1);
        lv_obj_set_style_text_color(lv_obj_get_child(row, 0), lv_color_hex(C_BAD), 0);
    }
}

static void build_waiting(lv_obj_t *p)
{
    s_w_msg = ui_wrap_label(p, &lv_font_montserrat_14, C_DIM, "");
    s_w_list = ui_scroll_list(p);
}

/* ======================================================================= banner, pages */
static void banner_render(void)
{
    char m[260];
    uint32_t color = C_DIM;
    if (s_bad_format) {
        snprintf(m, sizeof m, "PodBridge's files on this iPod are in a newer format. Update this app.");
        color = C_BAD;
    } else if (!s_have_songs) {
        snprintf(m, sizeof m, "Plug this iPod into your PC with PodBridge running. After that sync, its songs show here.");
        color = C_WARN;
    } else if (s_changes.n) {
        snprintf(m, sizeof m, "%d change%s waiting for PodBridge. Plug the iPod into your PC to apply %s.",
                 s_changes.n, s_changes.n == 1 ? "" : "s", s_changes.n == 1 ? "it" : "them");
        color = C_WARN;
    } else {
        const char *when = pbc_status(&s_status, "synced");
        const char *failed = pbc_status(&s_status, "failed");
        if (nsp_atou(failed)) {
            snprintf(m, sizeof m, "%s change%s couldn't be applied at the last sync: see Waiting.", failed,
                     nsp_atou(failed) == 1 ? "" : "s");
            color = C_BAD;
        } else {
            snprintf(m, sizeof m, "Changes you make here are applied by PodBridge on your PC. Last sync: %s.",
                     *when ? when : *s_songs.head ? s_songs.head : "unknown");
        }
    }
    lv_label_set_text(s_banner, m);
    lv_obj_set_style_text_color(s_banner, lv_color_hex(color), 0);
    char w[24];
    snprintf(w, sizeof w, LV_SYMBOL_BELL "\nWaiting%s", s_changes.n ? " *" : "");
    ui_button_text(s_nav[PG_WAITING], w);
}

static void render_all(void)
{
    banner_render();
    songs_render();
    playlists_render();
    waiting_render();
}

static void show_page(int pg)
{
    ui_kb_hide();
    ui_sheet_close();
    for (int i = 0; i < PG_N; i++) {
        if (i == pg) lv_obj_remove_flag(s_page[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(s_page[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_color(s_nav[i], lv_color_hex(i == pg ? C_LINE : C_BG), 0);
    }
    s_cur_page = pg;
}

static void on_nav(lv_event_t *e)
{
    if (E.page || R.page) return;
    show_page((int)(intptr_t)lv_event_get_user_data(e));
}

static void on_frame(void) { ui_toast_tick(hb_time_uptime_ms()); }

static int app_prepare_unload(void)
{
    pbc_table_free(&s_songs);              /* OS-heap blocks: give them back */
    pbc_table_free(&s_pls);
    pbc_table_free(&s_status);
    nano_malloc_release_all();
    return 1;
}

void lv_app_main(void)
{
    nanonet_app_heap_init();                       /* malloc pools (no network used) */
    hb_shared->prepare_unload = app_prepare_unload;
    pbc_alloc_big = os_alloc;
    pbc_free_big = os_free;
    hb_fs_mkdir(DATA_DIR);
    load_all();
    songs_sort();

    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(C_BG), 0);
    lv_obj_set_style_text_color(scr, lv_color_hex(C_TEXT), 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *hdr = ui_label(scr, &lv_font_montserrat_16, C_ACCENT, "PodBridge Companion");
    lv_obj_set_pos(hdr, 8, 6);
    s_banner = ui_wrap_label(scr, &lv_font_montserrat_14, C_DIM, "");
    lv_obj_set_width(s_banner, HB_SCREEN_W - 16);
    lv_obj_set_pos(s_banner, 8, 28);

    const int top = 86, nav_h = 48;
    lv_obj_t *area = lv_obj_create(scr);
    lv_obj_set_size(area, HB_SCREEN_W, HB_SCREEN_H - top - nav_h);
    lv_obj_set_pos(area, 0, top);
    lv_obj_set_style_bg_opa(area, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(area, 0, 0);
    lv_obj_set_style_pad_all(area, 0, 0);
    lv_obj_remove_flag(area, LV_OBJ_FLAG_SCROLLABLE);
    for (int i = 0; i < PG_N; i++) s_page[i] = ui_column(area);
    build_songs(s_page[PG_SONGS]);
    build_playlists(s_page[PG_PLAYLISTS]);
    build_waiting(s_page[PG_WAITING]);

    static const char *const names[PG_N] = { LV_SYMBOL_AUDIO "\nSongs", LV_SYMBOL_LIST "\nPlaylists",
                                             LV_SYMBOL_BELL "\nWaiting" };
    for (int i = 0; i < PG_N; i++) {
        s_nav[i] = ui_button(scr, names[i], on_nav, (void *)(intptr_t)i, HB_SCREEN_W / PG_N, nav_h);
        lv_obj_set_pos(s_nav[i], i * (HB_SCREEN_W / PG_N), HB_SCREEN_H - nav_h);
        lv_obj_set_style_radius(s_nav[i], 0, 0);
        lv_obj_set_style_border_width(s_nav[i], 0, 0);
        lv_obj_set_style_text_align(lv_obj_get_child(s_nav[i], 0), LV_TEXT_ALIGN_CENTER, 0);
    }
    ui_toast_init(nav_h + 8);

    render_all();
    show_page(PG_SONGS);
    hb_lv_set_frame_cb(on_frame);
}
