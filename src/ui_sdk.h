#pragma once

#include "starlight_internal.h"
#include "render/pixels.h"
#include "render/surface.h"

typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
} sl_ui_color_t;

typedef enum {
    SL_UI_COLOR_BG_CANVAS = 0,
    SL_UI_COLOR_BG_PANEL,
    SL_UI_COLOR_BG_CONTROL,
    SL_UI_COLOR_BG_CONTROL_HOVER,
    SL_UI_COLOR_BG_CONTROL_ACTIVE,
    SL_UI_COLOR_BORDER,
    SL_UI_COLOR_BORDER_FOCUS,
    SL_UI_COLOR_TEXT_PRIMARY,
    SL_UI_COLOR_TEXT_SECONDARY,
    SL_UI_COLOR_TEXT_DISABLED,
    SL_UI_COLOR_ACCENT,
    SL_UI_COLOR_ACCENT_HOVER,
    SL_UI_COLOR_ACCENT_ACTIVE,
    SL_UI_COLOR_DANGER,
    SL_UI_COLOR_SUCCESS,
    SL_UI_COLOR_WARNING,
    // Soft UI (theme.cfg: shadow_dark, shadow_light, neon).
    SL_UI_COLOR_SHADOW_DARK,
    SL_UI_COLOR_SHADOW_LIGHT,
    SL_UI_COLOR_NEON,
    SL_UI_COLOR_OUTLINE,      // theme.cfg outline: the line around surfaces without shadows
    SL_UI_COLOR_COUNT
} sl_ui_color_token_t;

typedef struct {
    sl_ui_color_t colors[SL_UI_COLOR_COUNT];
    uint8_t night;            // theme.cfg mode=night: night sprites and palette
} sl_ui_theme_t;

typedef struct {
    sl_ctx_t *ctx;
    const sl_window_t *win;
    uint32_t cursor_x;
    uint32_t cursor_y;
    uint8_t mouse_down;
    uint8_t mouse_pressed;
    uint8_t mouse_released;
    int32_t wheel_x;
    int32_t wheel_y;
    uint8_t wheel_consumed;
    uint32_t active_id;
    uint32_t focused_id;
    // The field with the keyboard as last drawn: its line with the caret
    // (asterisks for a password), for the keyboard on the screen's row.
    uint32_t field_line_id;
    char field_line[160];
    uint32_t field_line_caret;           // bytes into field_line
    // Text to put into the field with the keyboard at its caret, as a paste
    // without the clipboard (the dictation's, phase 7): taken at its next pass.
    char insert_text[1024];
    uint32_t insert_len;
    uint32_t clipboard_cmds;
    uint8_t shift_down;
    uint8_t caps_lock_on;
    uint8_t ctrl_down;
    uint8_t alt_down;
    uint8_t altgr_down;
    uint8_t super_down;
    uint32_t text_caret_id;
    uint32_t text_caret_pos;
    uint32_t text_select_id;
    uint32_t text_select_anchor_pos;
    uint32_t text_select_focus_pos;
    uint32_t text_input_scroll_col;
    uint32_t text_area_scroll_line;
    uint32_t text_area_scroll_col;
    uint32_t text_area_caret_seen;
    uint32_t text_area_scroll_owner;   // the text area the scroll above belongs to   // the caret as the last frame had it: the view follows only when it moves
    uint32_t select_open_id;
    uint8_t select_overlay_pending;
    uint32_t select_overlay_id;
    uint32_t select_overlay_x;
    uint32_t select_overlay_y;
    uint32_t select_overlay_w;
    uint32_t select_overlay_row_h;
    uint32_t select_overlay_start_idx;
    uint32_t select_overlay_visible_items;
    uint32_t select_overlay_option_count;
    uint32_t select_overlay_selected;
    const char *select_overlay_options_pipe;
    uint32_t select_scroll_idx;
    uint32_t font_px;
    const slsk_font_t *label_face;   // FACE: the skin font labels use (NULL: by font_px)
    // A text field's menu (release 0.14.0, phase 3): the right button on a
    // field opens it; the field does what was chosen on its next pass.
    uint8_t mouse_r_pressed;          // the right click (the button let go), set by the host after sl_ui_begin
    uint32_t field_menu_id;           // the field whose menu is open, 0: none
    uint32_t field_menu_anchor_x, field_menu_anchor_y;
    uint32_t field_menu_x, field_menu_y, field_menu_w, field_menu_h, field_menu_row_h;
    uint8_t field_menu_press;         // a press began inside it (its release chooses)
    uint32_t field_menu_pick;         // SL_UI_FMENU_* + 1 for the field to do, 0: nothing
    uint32_t field_menu_off;          // the options that cannot be chosen now (bit per option)
    uint32_t field_menu_app_pick;     // an option of the app's: its index + 1, for the host to send
    uint32_t field_menu_app_id;       // ... in this field
    // The app's own options for a field ("a|b"), NULL: none (the host knows them).
    const char *(*field_menu_app)(void *user, uint32_t id);
    void *field_menu_app_user;
    // A one-line field's hint, shown while it is empty and not focused (SLUI
    // SDK 1.0.14: "Cerca un'app"); the same user as field_menu_app.
    const char *(*field_hint)(void *user, uint32_t id);
    // A password field (SLUI SDK 1.0.16, PeOS 0.16.0): its text drawn as
    // asterisks, never copied to the clipboard; the same user as above.
    uint8_t (*field_secret)(void *user, uint32_t id);
    // A text area's extras (SLUI SDK 1.0.19, Voyager): SL_UI_TA_* flags of
    // the app's for it (0: none), and its marks (what a search found): n
    // ranges of bytes [start, end) in pairs, current the one shown first.
    // The same user as field_menu_app.
    uint32_t (*text_area_flags)(void *user, uint32_t id);
    uint32_t (*text_area_marks)(void *user, uint32_t id, const uint32_t **ranges, uint32_t *current);
    uint32_t text_area_mark_seen;     // the current mark's start the view was last brought to
    // A selection the app asked for (TEXT_SELECT): the area takes the
    // keyboard, selects [start, end) and shows it at its next pass.
    uint32_t text_area_select_id, text_area_select_start, text_area_select_end;
    struct peos_text_undo *undo;      // the history of the field with the caret (peos/text_undo.h, malloc'd)
    // SL_UI_TA_SELECT_ON_FOCUS: the field that had the keyboard at the end
    // of its last pass, its last press (for a double click) and what the
    // press does: 1 select all at the release (if not dragged), 2 a word
    // was selected (no drag until the release).
    uint32_t field_focus_seen;
    uint32_t field_click_id, field_click_x;
    uint64_t field_click_ns;
    uint8_t field_click_mode;
    uint32_t double_click_ms;         // the host's (0: 400)
    sl_ui_theme_t theme;
    uint8_t theme_initialized;
    uint32_t theme_version;
} sl_ui_ctx_t;

typedef enum {
    SL_UI_STACK_HORIZONTAL = 0,
    SL_UI_STACK_VERTICAL = 1,
} sl_ui_stack_axis_t;

typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h;
    uint32_t spacing;
    uint32_t cursor;
    sl_ui_stack_axis_t axis;
} sl_ui_stack_t;

typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h;
    uint32_t cols;
    uint32_t rows;
    uint32_t gap_x;
    uint32_t gap_y;
    uint32_t cursor;
} sl_ui_grid_t;

typedef enum {
    SL_UI_STATE_NORMAL = 0,
    SL_UI_STATE_HOVER,
    SL_UI_STATE_ACTIVE,
    SL_UI_STATE_DISABLED,
    SL_UI_STATE_FOCUSED,
} sl_ui_control_state_t;

typedef enum {
    SL_UI_SURF_RAISED,      // controls at rest
    SL_UI_SURF_RAISED_HI,   // under the mouse
    SL_UI_SURF_INSET,       // pressed, fields, tracks
    SL_UI_SURF_FLAT,        // disabled
    SL_UI_SURF_NIGHT,       // the accent: on, filled, primary
    SL_UI_SURF_NIGHT_GLOW,  // the accent lit: a knob that is on
    SL_UI_SURF_NEON_DOT,    // a lit dot or bar in the neon accent (window dot, dock marks)
    SL_UI_SURF_NIGHT_FLAT,  // the accent with no shadow: the chosen segment
    SL_UI_SURF_NEON_HI,     // neon under the mouse: whiter, a wider glow (the = key)
    SL_UI_SURF_NEON_FLAT,   // neon with no glow: the = key pressed
    SL_UI_SURF_DROP_EDGE,   // where a drag lands: neon with a wide soft glow (under DROP_FILL, 2 px larger)
    SL_UI_SURF_DROP_FILL,   // ... and its inside: #EAF7FF by day, the night's control a little neon
    SL_UI_SURF_BAND,        // the rectangle that chooses: neon 14% inside, a 1.5 px neon edge, a soft glow
} sl_ui_surf_kind_t;
// The SURF command's kinds past those (SLUI SDK 1.0.31, design/pegasus-barra/):
// a menu's panel (by day pearl raised like a window, at night night with a
// neon hairline) and a group in it (by day inset, at night #1C2440).
#define SL_UI_SURF_PANEL 13u
#define SL_UI_SURF_PANEL_WELL 14u
// A dark card (SLUI SDK 1.0.41, phase 18 of docs/skin-colors-plan.md): the
// night card of an app (Monitor's processor, Eco's and Orfeus's bar), dark by
// day and at night, apart from the accent (night): a skin may colour the
// accent at night (Acciaio's red) without its cards. "control dark"; without
// it, as night.
#define SL_UI_SURF_DARK 15u

// Soft UI surface (rendered once per size, then cached) and the label face,
// for Starlight's own popups, with the runtime theme.
void sl_ui_ctx_surface(sl_ctx_t *ctx, sl_ui_surf_kind_t kind, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                       uint32_t r);
const slsk_font_t *sl_ui_ctx_face(sl_ctx_t *ctx);   // NULL without the skin
// A ring as SLUI's (sl_ui_ring), for Starlight's own drawing.
void sl_ui_ctx_ring(sl_ctx_t *ctx, uint32_t x, uint32_t y, uint32_t size, uint32_t thick, uint32_t permille,
                    const uint8_t track[3], const uint8_t fill[3]);
uint32_t sl_ui_ctx_text_width(sl_ctx_t *ctx, const char *text);
// The mono face on fixed cells (the terminal): 0 without the skin.
int sl_ui_ctx_mono_cell(sl_ctx_t *ctx, uint32_t *cell_w, uint32_t *cell_h);
void sl_ui_ctx_mono_text(sl_ctx_t *ctx, uint32_t x, uint32_t y, const char *text, uint8_t r, uint8_t g, uint8_t b);

void sl_ui_begin(sl_ui_ctx_t *ui, sl_ctx_t *ctx, const sl_window_t *win,
                 uint32_t cursor_x, uint32_t cursor_y,
                 uint8_t mouse_down, uint8_t mouse_pressed, uint8_t mouse_released,
                 int32_t wheel_x, int32_t wheel_y,
                 uint32_t clipboard_cmds, uint8_t caps_lock_on);
// The options of a text field's menu, in their order.
enum {
    SL_UI_FMENU_UNDO, SL_UI_FMENU_REDO, SL_UI_FMENU_CUT, SL_UI_FMENU_COPY, SL_UI_FMENU_PASTE,
    SL_UI_FMENU_PASTE_FROM, SL_UI_FMENU_DELETE, SL_UI_FMENU_SELECT_ALL, SL_UI_FMENU_COUNT
};
// Before the controls of a frame: the open field menu takes the mouse and Esc.
void sl_ui_field_menu_input(sl_ui_ctx_t *ui, const peos_input_event_t *events, uint8_t event_count);
// Whether a field menu is open, and where (for the host's hover and damage).
uint8_t sl_ui_field_menu_rect(const sl_ui_ctx_t *ui, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);
// What the context keeps that is not its own memory (the undo history).
void sl_ui_free(sl_ui_ctx_t *ui);
void sl_ui_theme_set_default(sl_ui_theme_t *theme);
void sl_ui_theme_set_night(sl_ui_theme_t *theme);
// The runtime theme as Starlight's own drawing uses it: a colour, the mode,
// and a version that changes on every reload (cached lookups compare it).
const sl_ui_color_t *sl_ui_runtime_color(sl_ui_color_token_t token);
// The outline around surfaces: the theme's outline alpha times how faint the shadows are.
uint8_t sl_ui_outline_alpha(const sl_ui_color_t *outline, const sl_ui_color_t *dark, const sl_ui_color_t *light);
uint8_t sl_ui_runtime_night(void);
uint32_t sl_ui_runtime_version(void);
void sl_ui_runtime_touch(void);   // the version moves on (the skin baked again)
// 1 when the skin changed since *seen (the theme's version), and *seen takes
// the new one: what a module keeps from the skin (fonts, masks, sprites) it
// looks up again. A theme's skin over the main one has its own fonts and
// masks too (docs/skin-colors-plan.md, phase 8), and the one before it is
// freed at the change after: a pointer kept longer points at freed memory.
static inline int sl_skin_stale(uint32_t *seen) {
    uint32_t v = sl_ui_runtime_version();
    if (*seen == v) return 0;
    *seen = v;
    return 1;
}
// A surface of Starlight's own by name (docs/skin-colors-plan.md, phase
// 14): when the skin has "control NAME" (NAME-n at night first), *st becomes
// it with the theme's colours; else *st (the code's, soft's) stays.
void sl_skin_style_init(const sl_skin_t *skin);
// 1 if the skin had it.
int sl_skin_style(const char *name, sl_surf_style_t *st);
// The text on an accent surface (SL_UI_SURF_NIGHT and its kinds): the
// theme's neon, or the skin's "control night-text" (white on Acciaio's red
// at night), as the SLUI's primary button.
void sl_ui_night_ink(uint8_t rgb[3]);
// The veil under a dialog, the guide, a window's dialog: a dark neutral
// (#0B1020), or the skin's "control veil": never the accent, which a theme
// may colour (Acciaio's red at night made it orange).
void sl_ui_veil_rgb(uint8_t rgb[3]);
// A colour of Starlight's own texts by name (phase 17): the fill of the
// skin's "control NAME" (NAME-n at night first) into rgb, else rgb stays
// (the code's). NAME a string literal, as sl_skin_style's.
void sl_skin_ink(const char *name, uint8_t rgb[3]);
void sl_ui_theme_apply(sl_ui_ctx_t *ui, const sl_ui_theme_t *theme);
void sl_ui_theme_reset(sl_ui_ctx_t *ui);
void sl_ui_theme_set_accent(sl_ui_ctx_t *ui, uint8_t r, uint8_t g, uint8_t b);
void sl_ui_theme_set_accent_a(sl_ui_ctx_t *ui, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
const sl_ui_color_t *sl_ui_theme_color(const sl_ui_ctx_t *ui, sl_ui_color_token_t token);
void sl_ui_theme_runtime_set(const sl_ui_theme_t *theme);
void sl_ui_theme_runtime_get(sl_ui_theme_t *out);
void sl_ui_set_font_px(sl_ui_ctx_t *ui, uint32_t font_px);
uint32_t sl_ui_get_font_px(const sl_ui_ctx_t *ui);

void sl_ui_label(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, const char *text,
                 sl_ui_color_token_t token);
void sl_ui_label_rgb(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, const char *text,
                     uint8_t r, uint8_t g, uint8_t b);

uint8_t sl_ui_button(sl_ui_ctx_t *ui, uint32_t id,
                     uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                     const char *text);
uint8_t sl_ui_button_state(sl_ui_ctx_t *ui, uint32_t id,
                           uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                           const char *text, uint8_t enabled);

// The primary button of a group: night, its label in the neon accent.
uint8_t sl_ui_button_primary_state(sl_ui_ctx_t *ui, uint32_t id,
                                   uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                   const char *text, uint8_t enabled);
// The lit key of a group (the = of the Calculator): neon, its label night.
uint8_t sl_ui_button_neon_state(sl_ui_ctx_t *ui, uint32_t id,
                                uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                const char *text, uint8_t enabled);
// A link: accent text, its hover tone and a line under it under the mouse.
uint8_t sl_ui_link_state(sl_ui_ctx_t *ui, uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                         const char *text, uint8_t enabled);
// A tab of a row of tabs (SLUI SDK 1.0.30, design/pegasus-barra/): a pill,
// its title on the left (cut with an ellipsis), the open one night with a
// neon dot, the others raised (higher under the mouse), a x at the right.
// 1: the tab clicked; 2: its x.
uint8_t sl_ui_tab_state(sl_ui_ctx_t *ui, uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                        const char *text, uint8_t current, uint8_t enabled);
// An item of a menu's panel (SLUI SDK 1.0.31, Pegasus's plancia,
// design/pegasus-barra/): a row (text on the left, a shortcut in mono on the
// right), a tile (its label under the app's 22 px icon), a round button (the
// app's icon in it), a row in the danger colour (its text centred), a
// switch (a label and the switch at the right), the bar's button while its
// panel is open. By day raised, higher under the mouse; at night #1C2440,
// under the mouse #26305A with a neon hairline. flags: SL_UI_MENU_CHOSEN
// (the app's keyboard choice, drawn as under the mouse), SL_UI_MENU_ON (a
// switch that is on). 1 on a click.
enum { SL_UI_MENU_ROW, SL_UI_MENU_TILE, SL_UI_MENU_ROUND, SL_UI_MENU_DANGER, SL_UI_MENU_SWITCH, SL_UI_MENU_OPEN };
#define SL_UI_MENU_CHOSEN 1u
#define SL_UI_MENU_ON 2u
uint8_t sl_ui_menu_item_state(sl_ui_ctx_t *ui, uint32_t id, uint32_t kind, uint32_t x, uint32_t y, uint32_t w,
                              uint32_t h, const char *text, const char *hint, uint32_t flags, uint8_t enabled);
// A colour to choose (the accents): a round raised button with a dot of
// r,g,b in it, larger and glowing when chosen. 1 on a click.
uint8_t sl_ui_swatch_state(sl_ui_ctx_t *ui, uint32_t id, uint32_t x, uint32_t y, uint32_t size,
                           uint8_t r, uint8_t g, uint8_t b, uint8_t chosen, uint8_t enabled);
// A segmented control: options_pipe "A|B|C" side by side on a raised pill,
// the chosen one night. 1 when a click chose another one.
uint8_t sl_ui_segment_state(sl_ui_ctx_t *ui, uint32_t id,
                            uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                            uint32_t option_count, uint32_t *selected,
                            const char *options_pipe, uint8_t enabled);

uint8_t sl_ui_slider_u32(sl_ui_ctx_t *ui, uint32_t id,
                         uint32_t x, uint32_t y, uint32_t w,
                         uint32_t min_v, uint32_t max_v, uint32_t *value);
uint8_t sl_ui_slider_u32_state(sl_ui_ctx_t *ui, uint32_t id,
                               uint32_t x, uint32_t y, uint32_t w,
                               uint32_t min_v, uint32_t max_v, uint32_t *value,
                               uint8_t enabled);

uint8_t sl_ui_toggle(sl_ui_ctx_t *ui, uint32_t id,
                     uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                     uint8_t *value, const char *text);
uint8_t sl_ui_toggle_state(sl_ui_ctx_t *ui, uint32_t id,
                           uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                           uint8_t *value, const char *text, uint8_t enabled);

uint8_t sl_ui_select_cycle(sl_ui_ctx_t *ui, uint32_t id,
                           uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                           uint32_t option_count, uint32_t *selected,
                           const char *current_text,
                           const char *options_pipe);
uint8_t sl_ui_select_cycle_state(sl_ui_ctx_t *ui, uint32_t id,
                                 uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                 uint32_t option_count, uint32_t *selected,
                                 const char *current_text, const char *options_pipe,
                                 uint8_t enabled);
uint8_t sl_ui_select_cycle_state_ex(sl_ui_ctx_t *ui, uint32_t id,
                                    uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                    uint32_t option_count, uint32_t *selected,
                                    const char *current_text, const char *options_pipe,
                                    const peos_input_event_t *events, uint8_t event_count,
                                    uint8_t enabled);

uint8_t sl_ui_text_input(sl_ui_ctx_t *ui, uint32_t id,
                         uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                         char *text, uint32_t text_cap,
                         const peos_input_event_t *events, uint8_t event_count);
uint8_t sl_ui_text_input_state(sl_ui_ctx_t *ui, uint32_t id,
                               uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                               char *text, uint32_t text_cap,
                               const peos_input_event_t *events, uint8_t event_count,
                               uint8_t enabled);
uint8_t sl_ui_text_area(sl_ui_ctx_t *ui, uint32_t id,
                        uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                        char *text, uint32_t text_cap,
                        const peos_input_event_t *events, uint8_t event_count);
// sl_ui_ctx_t.text_area_flags
#define SL_UI_TA_LINE_NUMBERS 1u   // the lines' numbers in a column on the left
#define SL_UI_TA_CURRENT_LINE 2u   // the caret's line marked while it has the keyboard
#define SL_UI_TA_CARET_EVENTS 4u   // the app is told where the caret is (TEXT_CARET)
// A one-line field as a browser's address bar (SLUI SDK 1.0.32, Pegasus): a
// click into it while it does not have the keyboard selects all its text
// (typing replaces it); a click while it has it places the caret; a double
// click selects a word; a press dragged selects from where it began.
#define SL_UI_TA_SELECT_ON_FOCUS 8u
// The mono cells, one fixed width for each character (SLUI SDK 1.0.43): an
// editor of code; without it a field is in the interface's face
// (docs/skin-colors-plan.md, phase 19, step 9).
#define SL_UI_TA_MONO 16u

uint8_t sl_ui_text_area_state(sl_ui_ctx_t *ui, uint32_t id,
                              uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                              char *text, uint32_t text_cap,
                              const peos_input_event_t *events, uint8_t event_count,
                              uint8_t enabled);
// The row of the focused text area (at x y w h, with text) its caret is on,
// if typing typed letters and erasing erased of them there changes nothing
// else: no selection, no lines joined, no scrolling. Its top and height;
// 0 if more than that changes. The caret's blink: typed and erased 0.
int sl_ui_text_area_caret_row(const sl_ui_ctx_t *ui, uint32_t id,
                              uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                              const char *text, uint32_t typed, uint32_t erased,
                              uint32_t *row_y, uint32_t *row_h);

uint8_t sl_ui_scroll_v(sl_ui_ctx_t *ui, uint32_t id,
                       uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                       uint32_t content_h, uint32_t *offset,
                       uint32_t hit_x, uint32_t hit_y, uint32_t hit_w, uint32_t hit_h);
uint8_t sl_ui_scroll_v_state(sl_ui_ctx_t *ui, uint32_t id,
                             uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                             uint32_t content_h, uint32_t *offset,
                             uint32_t hit_x, uint32_t hit_y, uint32_t hit_w, uint32_t hit_h,
                             uint8_t enabled);

void sl_ui_image_rgba(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                      const uint8_t *rgba, uint32_t src_w, uint32_t src_h, uint32_t src_stride);
void sl_ui_image(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                 const sl_image_t *image);
void sl_ui_rect(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                sl_ui_color_token_t token);
void sl_ui_rect_a(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                  sl_ui_color_token_t token, uint8_t a);
void sl_ui_rect_rgb(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                    uint8_t r, uint8_t g, uint8_t b);
void sl_ui_rect_a_rgb(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                      uint8_t r, uint8_t g, uint8_t b, uint8_t a);
void sl_ui_separator(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w);
uint8_t sl_ui_list_item(sl_ui_ctx_t *ui, uint32_t id,
                        uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                        const char *title, const char *subtitle, uint8_t enabled);

void sl_ui_stack_begin(sl_ui_stack_t *stack,
                       uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                       sl_ui_stack_axis_t axis, uint32_t spacing);

uint8_t sl_ui_stack_next(sl_ui_stack_t *stack, uint32_t primary_size,
                         uint32_t *out_x, uint32_t *out_y,
                         uint32_t *out_w, uint32_t *out_h);

void sl_ui_grid_begin(sl_ui_grid_t *grid,
                      uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                      uint32_t cols, uint32_t rows,
                      uint32_t gap_x, uint32_t gap_y);

uint8_t sl_ui_grid_cell(const sl_ui_grid_t *grid, uint32_t col, uint32_t row,
                        uint32_t *out_x, uint32_t *out_y,
                        uint32_t *out_w, uint32_t *out_h);

uint8_t sl_ui_grid_next(sl_ui_grid_t *grid,
                        uint32_t *out_x, uint32_t *out_y,
                        uint32_t *out_w, uint32_t *out_h);

void sl_ui_draw_overlays(sl_ui_ctx_t *ui);

// What the apps draw beyond the controls (SLUI SURF, FACE, LABELA, RING,
// GRAPH): a soft surface of any size, labels in a face of the skin ("mono-24",
// "ui-30-light"; NULL or "" back to the size's), aligned at x (0 left, 1
// centre, 2 right), a ring filled to permille from the top, and a graph of
// values 0..1000 (an area under a line).
void sl_ui_soft_surface(sl_ui_ctx_t *ui, uint32_t kind, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t r);
void sl_ui_set_label_face(sl_ui_ctx_t *ui, const char *name);
uint32_t sl_ui_label_width(sl_ui_ctx_t *ui, const char *text);
// The box of a label's text drawn at (x, y): w wide, from y + top (above y
// for a face's tall letters) for h. For a frame's damage.
void sl_ui_label_box(sl_ui_ctx_t *ui, const char *text, uint32_t *w, int32_t *top, uint32_t *h);
// How far past a control its shadow reaches: the widest is RAISED_HI, 4 px
// away and blurred 10 (16 px of blur, see surface.c), so 20; a little more.
#define SL_UI_SHADOW_REACH 24u
void sl_ui_ring(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t size, uint32_t thick, uint32_t permille,
                const uint8_t track[3], const uint8_t fill[3]);
void sl_ui_graph(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                 const uint16_t *values, uint32_t count, const uint8_t line[3], const uint8_t fill[4]);
