/* nsp_ui.c — see nsp_ui.h. */
#include "nsp_ui.h"
#include "hb_sdk.h"
#include <stddef.h>

lv_obj_t *ui_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, text);
    return l;
}

lv_obj_t *ui_wrap_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text)
{
    lv_obj_t *l = ui_label(parent, font, color, text);
    lv_obj_set_width(l, LV_PCT(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    return l;
}

lv_obj_t *ui_button(lv_obj_t *parent, const char *text, lv_event_cb_t cb, void *ud, int32_t w, int32_t h)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_color(b, lv_color_hex(C_SURFACE), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(C_LINE), LV_STATE_PRESSED);
    lv_obj_set_style_border_color(b, lv_color_hex(C_LINE), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_radius(b, 8, 0);
    lv_obj_set_style_pad_all(b, 2, 0);
    lv_obj_set_style_opa(b, LV_OPA_40, LV_STATE_DISABLED);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
    lv_obj_t *l = ui_label(b, &lv_font_montserrat_14, C_TEXT, text);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(l);
    return b;
}

void ui_button_text(lv_obj_t *b, const char *text) { lv_label_set_text(lv_obj_get_child(b, 0), text); }

static lv_obj_t *plain(lv_obj_t *parent)
{
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_set_style_bg_opa(c, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(c, 0, 0);
    lv_obj_set_style_radius(c, 0, 0);
    return c;
}

lv_obj_t *ui_column(lv_obj_t *parent)
{
    lv_obj_t *c = plain(parent);
    lv_obj_set_size(c, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_pad_all(c, 6, 0);
    lv_obj_set_style_pad_row(c, 6, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    return c;
}

lv_obj_t *ui_row(lv_obj_t *parent, int32_t h)
{
    lv_obj_t *r = plain(parent);
    lv_obj_set_size(r, LV_PCT(100), h);
    lv_obj_set_style_pad_all(r, 0, 0);
    lv_obj_set_style_pad_column(r, 4, 0);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
    return r;
}

lv_obj_t *ui_scroll_list(lv_obj_t *parent)
{
    lv_obj_t *l = plain(parent);
    lv_obj_set_width(l, LV_PCT(100));
    lv_obj_set_flex_grow(l, 1);
    lv_obj_set_style_pad_all(l, 0, 0);
    lv_obj_set_style_pad_row(l, 4, 0);
    lv_obj_set_flex_flow(l, LV_FLEX_FLOW_COLUMN);
    return l;
}

lv_obj_t *ui_list_row(lv_obj_t *list, const char *l1, const char *l2, lv_event_cb_t cb, int index)
{
    lv_obj_t *b = lv_obj_create(list);
    lv_obj_set_size(b, LV_PCT(100), 46);
    lv_obj_set_style_bg_color(b, lv_color_hex(C_SURFACE), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(C_LINE), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_radius(b, 6, 0);
    lv_obj_set_style_pad_all(b, 4, 0);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    if (cb) {
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)(intptr_t)index);
    } else {
        lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICKABLE);
    }
    lv_obj_t *a = ui_label(b, &lv_font_montserrat_16, C_TEXT, l1);
    /* LONG_DOT only truncates with "..." when the height is fixed; with an automatic height it wraps
     * onto extra lines that spill out of the row. One line each, so a long title or album ends in "..." */
    lv_obj_set_size(a, LV_PCT(100), lv_font_get_line_height(&lv_font_montserrat_16));
    lv_label_set_long_mode(a, LV_LABEL_LONG_DOT);
    lv_obj_t *c = ui_label(b, &lv_font_montserrat_14, C_DIM, l2);
    lv_obj_set_size(c, LV_PCT(100), lv_font_get_line_height(&lv_font_montserrat_14));
    lv_label_set_long_mode(c, LV_LABEL_LONG_DOT);
    lv_obj_align(c, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    return b;
}

/* ---------------------------------------------------------------- sheet */
static lv_obj_t *s_sheet;
static ui_sheet_fn s_sheet_fn;
static int s_sheet_index;

void ui_sheet_close(void)
{
    if (s_sheet) { lv_obj_delete(s_sheet); s_sheet = NULL; }
}

static void on_sheet(lv_event_t *e)
{
    int choice = (int)(intptr_t)lv_event_get_user_data(e);
    ui_sheet_fn fn = s_sheet_fn;
    int index = s_sheet_index;
    ui_sheet_close();                 /* before fn: it may open another sheet */
    if (choice >= 0 && fn) fn(choice, index);
}

void ui_sheet(const char *title, const char *sub, const char *const *actions, int n, ui_sheet_fn fn, int index)
{
    ui_sheet_close();
    ui_kb_hide();
    s_sheet_fn = fn;
    s_sheet_index = index;
    s_sheet = lv_obj_create(lv_screen_active());
    lv_obj_set_size(s_sheet, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_sheet, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s_sheet, LV_OPA_70, 0);
    lv_obj_set_style_border_width(s_sheet, 0, 0);
    lv_obj_set_style_radius(s_sheet, 0, 0);
    lv_obj_t *card = lv_obj_create(s_sheet);
    lv_obj_set_size(card, 224, LV_SIZE_CONTENT);
    lv_obj_align(card, LV_ALIGN_BOTTOM_MID, 0, -6);
    lv_obj_set_style_bg_color(card, lv_color_hex(C_SURFACE), 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, 8, 0);
    lv_obj_set_style_pad_row(card, 6, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    ui_wrap_label(card, &lv_font_montserrat_16, C_TEXT, title);
    if (sub && *sub) ui_wrap_label(card, &lv_font_montserrat_14, C_DIM, sub);
    for (int i = 0; i < n && i < 4; i++) ui_button(card, actions[i], on_sheet, (void *)(intptr_t)i, LV_PCT(100), 40);
    lv_obj_t *c = ui_button(card, "Cancel", on_sheet, (void *)(intptr_t)-1, LV_PCT(100), 36);
    lv_obj_set_style_bg_opa(c, LV_OPA_TRANSP, 0);
}

/* ---------------------------------------------------------------- keyboard */
static lv_obj_t *s_kb;
static void (*s_kb_done)(void);

void ui_kb_hide(void)
{
    if (s_kb) { lv_obj_delete(s_kb); s_kb = NULL; }
}

bool ui_kb_open(void) { return s_kb != NULL; }

static void on_kb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_READY && code != LV_EVENT_CANCEL) return;
    void (*done)(void) = s_kb_done;
    ui_kb_hide();
    if (code == LV_EVENT_READY && done) done();
}

static void on_ta_click(lv_event_t *e)
{
    lv_obj_t *ta = lv_event_get_target(e);
    ui_kb_hide();
    s_kb_done = (void (*)(void))lv_event_get_user_data(e);
    s_kb = lv_keyboard_create(lv_screen_active());
    lv_obj_set_size(s_kb, LV_PCT(100), 190);
    lv_obj_align(s_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(s_kb, ta);
    lv_obj_add_event_cb(s_kb, on_kb, LV_EVENT_ALL, NULL);
    lv_obj_scroll_to_view_recursive(ta, LV_ANIM_ON);
}

lv_obj_t *ui_text_input(lv_obj_t *parent, const char *placeholder, void (*done)(void))
{
    lv_obj_t *ta = lv_textarea_create(parent);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_placeholder_text(ta, placeholder);
    lv_obj_set_width(ta, LV_PCT(100));
    lv_obj_set_style_text_font(ta, &lv_font_montserrat_16, 0);
    lv_obj_set_style_bg_color(ta, lv_color_hex(C_SURFACE), 0);
    lv_obj_set_style_text_color(ta, lv_color_hex(C_TEXT), 0);
    lv_obj_set_style_border_color(ta, lv_color_hex(C_LINE), 0);
    lv_obj_add_event_cb(ta, on_ta_click, LV_EVENT_CLICKED, (void *)done);
    return ta;
}

/* ---------------------------------------------------------------- toast */
static lv_obj_t *s_toast;
static uint32_t s_toast_until;

void ui_toast_init(int32_t bottom_offset)
{
    s_toast = ui_label(lv_screen_active(), &lv_font_montserrat_14, C_TEXT, "");
    lv_obj_set_width(s_toast, 220);
    lv_label_set_long_mode(s_toast, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_bg_color(s_toast, lv_color_hex(0x1f2937), 0);
    lv_obj_set_style_bg_opa(s_toast, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s_toast, 8, 0);
    lv_obj_set_style_radius(s_toast, 8, 0);
    lv_obj_align(s_toast, LV_ALIGN_BOTTOM_MID, 0, -bottom_offset);
    lv_obj_add_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
}

void ui_toast(const char *msg)
{
    if (!s_toast) return;
    lv_label_set_text(s_toast, msg);
    lv_obj_remove_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_toast);
    s_toast_until = hb_time_uptime_ms() + 4000;
    if (!s_toast_until) s_toast_until = 1;
}

void ui_toast_tick(uint32_t now)
{
    if (s_toast_until && (int32_t)(now - s_toast_until) >= 0) {
        lv_obj_add_flag(s_toast, LV_OBJ_FLAG_HIDDEN);
        s_toast_until = 0;
    }
}
