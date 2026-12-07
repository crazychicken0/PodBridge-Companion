/* nsp_ui.h — LVGL bits from NanoSpotify (github.com/crazychicken0/NanoSpotify) (240 x 432, dark). */
#ifndef NSP_UI_H
#define NSP_UI_H
#include <stdint.h>
#include <stdbool.h>
#include "lvgl/lvgl.h"

#define C_BG      0x0b0f14
#define C_SURFACE 0x161b22
#define C_LINE    0x262c36
#define C_TEXT    0xe5e7eb
#define C_DIM     0x9ca3af
#define C_ACCENT  0x1db954
#define C_WARN    0xf59e0b
#define C_BAD     0xef4444

lv_obj_t *ui_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text);
lv_obj_t *ui_wrap_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text);
lv_obj_t *ui_button(lv_obj_t *parent, const char *text, lv_event_cb_t cb, void *ud, int32_t w, int32_t h);
void      ui_button_text(lv_obj_t *b, const char *text);
lv_obj_t *ui_column(lv_obj_t *parent);                 /* full-size flex column, transparent */
lv_obj_t *ui_row(lv_obj_t *parent, int32_t h);         /* full-width flex row, transparent */
lv_obj_t *ui_scroll_list(lv_obj_t *parent);            /* grows to fill a column */
/* Two-line list row; cb gets `index` as user data. */
lv_obj_t *ui_list_row(lv_obj_t *list, const char *l1, const char *l2, lv_event_cb_t cb, int index);

/* Choice sheet: title, optional subtitle, up to 4 actions and Cancel.
   fn(choice, index) runs for an action (not for Cancel). */
typedef void (*ui_sheet_fn)(int choice, int index);
void ui_sheet(const char *title, const char *sub, const char *const *actions, int n, ui_sheet_fn fn, int index);
void ui_sheet_close(void);

/* One-line text field; tapping it opens the keyboard, Enter calls done (may be NULL). */
lv_obj_t *ui_text_input(lv_obj_t *parent, const char *placeholder, void (*done)(void));
void      ui_kb_hide(void);
bool      ui_kb_open(void);

/* A short message near the bottom of the screen for a few seconds. */
void ui_toast_init(int32_t bottom_offset);
void ui_toast(const char *msg);
void ui_toast_tick(uint32_t now_ms);

#endif
