#include "app_host.h"
#include "app_log.h"
#include "starlight_internal.h"
#include "context_menu_renderer.h"
#include "keyboard_layout.h"
#include "orbit_text_layout.h"
#include "i18n.h"
#include "ui_sdk.h"
#include "clipboard.h"
#include "given.h"
#include "pick.h"
#include "peos/path_rules.h"
#include "file_drag.h"
#include "gamepad.h"
#include "capture.h"
#include "clip_share.h"
#include "gesture.h"
#include "render/image_decode.h"
#include "render/blit.h"
#include "render/pixels.h"
#include "render/skin.h"
#include "peos/orbitfb.h"
#include "peos/capability.h"
#include "peos/lang.h"
#include "peos/shortcuts.h"
#include "peos/gesture.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ORBIT_TERMINAL_COPY_MAX (4u << 20)   // one copy from a terminal
#define ORBIT_MAX_LINES 5000u          // the scrollback: older lines are dropped
#define ORBIT_LINE_MAX_CHARS 16384u    // a longer line goes on in the next one
#define ORBIT_PROTO_LINE_MAX_CHARS (16u * 1024u * 1024u)   // a protocol line (@SLUI ...) may carry a whole file: a text area
#define ORBIT_DRAW_ROW_CHARS 512u
#define ORBIT_PENDING_LINE_INITIAL_CHARS 256u
#define ORBIT_TITLE_CHARS 64u
#define ORBIT_EXEC_CHARS 160u
#define ORBIT_OPEN_HOLD_NS 500000000ull   // an app started with a file: its body waits for it at most this long
#define ORBIT_ARGS_CHARS 160u
#define ORBIT_KEY_BACKSPACE PEOS_KEY_BACKSPACE
#define ORBIT_APP_INITIAL_CAP 8u
#define ORBIT_MAX_POLL_READS 32u
#define ORBIT_POLL_INTERVAL_ACTIVE_NS 2000000ull
#define ORBIT_POLL_INTERVAL_BUSY_NS   4000000ull
#define ORBIT_POLL_INTERVAL_IDLE_NS  16000000ull
#define ORBIT_UI_CMD_SOFT_CHUNK 64u
// A window being resized tells its app the new size at most this often.
#define SL_RESIZE_EVENT_NS 80000000ull
#define ORBIT_UI_CMD_HARD_MAX 1024u
#define ORBIT_SLUI_PROTO_VERSION 1u
#define ORBIT_FB_MAX_WIDTH 4096u
#define ORBIT_FB_MAX_HEIGHT 4096u
#define ORBIT_FB_MAX_BYTES (32u * 1024u * 1024u)
#define ORBIT_FB_SHM_BYTES (4u * 1024u * 1024u)
#define ORBIT_FB_FORMAT_XRGB8888 PEOS_ORBITFB_FORMAT_XRGB8888
#define ORBIT_FB_FORMAT_RGB565 PEOS_ORBITFB_FORMAT_RGB565

static uint32_t g_orbit_rgb565_lut[65536];
static uint8_t g_orbit_rgb565_lut_ready = 0u;
static uint32_t *g_orbit_xmap = NULL;
static size_t g_orbit_xmap_cap = 0u;

#define ORBIT_SLUI_CAP_LABEL        (1u << 0)
#define ORBIT_SLUI_CAP_BUTTON       (1u << 1)
#define ORBIT_SLUI_CAP_SLIDER       (1u << 2)
#define ORBIT_SLUI_CAP_EVENT_BUTTON (1u << 3)
#define ORBIT_SLUI_CAP_EVENT_SLIDER (1u << 4)
#define ORBIT_SLUI_CAP_IMAGE_FILE   (1u << 5)
#define ORBIT_SLUI_CAP_TOGGLE       (1u << 6)
#define ORBIT_SLUI_CAP_SELECT       (1u << 7)
#define ORBIT_SLUI_CAP_TEXT_INPUT   (1u << 8)
#define ORBIT_SLUI_CAP_SCROLL_V     (1u << 9)
#define ORBIT_SLUI_CAP_EVENT_TOGGLE     (1u << 10)
#define ORBIT_SLUI_CAP_EVENT_SELECT     (1u << 11)
#define ORBIT_SLUI_CAP_EVENT_TEXT_INPUT (1u << 12)
#define ORBIT_SLUI_CAP_EVENT_SCROLL_V   (1u << 13)
#define ORBIT_SLUI_CAP_CLIP             (1u << 14)
#define ORBIT_SLUI_CAP_SEPARATOR        (1u << 15)
#define ORBIT_SLUI_CAP_LIST_ITEM        (1u << 16)
#define ORBIT_SLUI_CAP_DISABLED_STATE   (1u << 17)
#define ORBIT_SLUI_CAP_RECT             (1u << 18)
#define ORBIT_SLUI_CAP_RECT_ALPHA       (1u << 19)
#define ORBIT_SLUI_CAP_TEXT_AREA        (1u << 20)
#define ORBIT_SLUI_CAP_EVENT_TEXT_AREA  (1u << 21)
#define ORBIT_SLUI_CAP_EVENT_KEYBOARD   (1u << 22)
#define ORBIT_SLUI_CAP_THEME_TOKENS     (1u << 23)
#define ORBIT_SLUI_CAP_GRADIENT_2D      (1u << 24)
#define ORBIT_SLUI_CAP_PANEL_INPUT      (1u << 25)
#define ORBIT_SLUI_CAP_FONT_SIZE        (1u << 26)
#define ORBIT_SLUI_CAP_EVENT_DOUBLE_CLICK (1u << 27)
#define ORBIT_SLUI_CAP_CONTEXT_MENU       (1u << 28)
#define ORBIT_SLUI_CAP_EVENT_CONTEXT_MENU (1u << 29)
#define ORBIT_SLUI_CAP_FOCUS              (1u << 30)
#define ORBIT_SLUI_CAP_SOFT_CONTROLS      (1u << 31)

#define ORBIT_UI_DOUBLE_CLICK_MS_DEFAULT 300u
#define ORBIT_UI_DOUBLE_CLICK_MS_MIN      80u
#define ORBIT_UI_DOUBLE_CLICK_MS_MAX      1000u

#define ORBIT_SLUI_ERR_MALFORMED   100u
#define ORBIT_SLUI_ERR_HELLO       101u
#define ORBIT_SLUI_ERR_LABEL       110u
#define ORBIT_SLUI_ERR_BUTTON      111u
#define ORBIT_SLUI_ERR_SLIDER      112u
#define ORBIT_SLUI_ERR_IMAGE_FILE  113u
#define ORBIT_SLUI_ERR_TOGGLE      114u
#define ORBIT_SLUI_ERR_SELECT      115u
#define ORBIT_SLUI_ERR_TEXT_INPUT  116u
#define ORBIT_SLUI_ERR_SCROLL_V    117u
#define ORBIT_SLUI_ERR_CLIP        118u
#define ORBIT_SLUI_ERR_SEPARATOR   119u
#define ORBIT_SLUI_ERR_LIST_ITEM   120u
#define ORBIT_SLUI_ERR_RECT        121u
#define ORBIT_SLUI_ERR_RECTA       122u
#define ORBIT_SLUI_ERR_TEXT_AREA   123u
#define ORBIT_SLUI_ERR_GRAD2D      124u
#define ORBIT_SLUI_ERR_PANEL       125u
#define ORBIT_SLUI_ERR_FONT        126u
#define ORBIT_SLUI_ERR_CONTEXT     127u
#define ORBIT_SLUI_ERR_UNKNOWN_CMD 199u
#define ORBIT_SLUI_ERR_CMD_LIMIT   200u

typedef enum {
    ORBIT_UI_CMD_NONE = 0,
    ORBIT_UI_CMD_LABEL = 1,
    ORBIT_UI_CMD_BUTTON = 2,
    ORBIT_UI_CMD_SLIDER = 3,
    ORBIT_UI_CMD_IMAGE_FILE = 4,
    ORBIT_UI_CMD_TOGGLE = 5,
    ORBIT_UI_CMD_SELECT = 6,
    ORBIT_UI_CMD_TEXT_INPUT = 7,
    ORBIT_UI_CMD_SCROLL_V = 8,
    ORBIT_UI_CMD_CLIP_PUSH = 9,
    ORBIT_UI_CMD_CLIP_POP = 10,
    ORBIT_UI_CMD_SEPARATOR = 11,
    ORBIT_UI_CMD_LIST_ITEM = 12,
    ORBIT_UI_CMD_RECT = 13,
    ORBIT_UI_CMD_RECTA = 14,
    ORBIT_UI_CMD_TEXT_AREA = 15,
    ORBIT_UI_CMD_LABEL_THEME = 16,
    ORBIT_UI_CMD_RECT_THEME = 17,
    ORBIT_UI_CMD_RECTA_THEME = 18,
    ORBIT_UI_CMD_GRAD2D = 19,
    ORBIT_UI_CMD_PANEL = 20,
    ORBIT_UI_CMD_FONT_SIZE = 21,
    ORBIT_UI_CMD_CONTEXT_MENU = 22,
    ORBIT_UI_CMD_SEGMENT = 23,
    ORBIT_UI_CMD_SWATCH = 24,
    ORBIT_UI_CMD_SURF = 25,      // SURF kind x y w h r: a soft surface
    ORBIT_UI_CMD_FACE = 26,      // FACE name: the skin font of the labels after it
    ORBIT_UI_CMD_RING = 27,      // RING x y size thick permille tr tg tb fr fg fb
    ORBIT_UI_CMD_GRAPH = 28,     // GRAPH x y w h lr lg lb fr fg fb fa v1 v2 ...
    ORBIT_UI_CMD_VEIL = 29,      // VEIL alpha: night over the whole window, title bar included
    ORBIT_UI_CMD_PIXELS = 30,    // PIXELS x y w h sx sy: the app's surface from sx,sy, at x,y
    ORBIT_UI_CMD_TEXT_MENU = 31, // TEXT_MENU field options: the app's options in a field's menu (value: the field)
    ORBIT_UI_CMD_TEXT_HINT = 32, // TEXT_HINT field text: shown in the empty field (value: the field)
    ORBIT_UI_CMD_TEXT_SECRET = 33, // TEXT_SECRET field: a password field, asterisks (value: the field)
    ORBIT_UI_CMD_TOOLTIP = 34,   // TOOLTIP id text: a tip under the control id when the mouse rests on it
    ORBIT_UI_CMD_TEXT_OPTS = 35, // TEXT_OPTS id flags: a text area's extras (value: the area, x: SL_UI_TA_*)
    ORBIT_UI_CMD_TEXT_MARKS = 36, // TEXT_MARKS id current n s e ...: what a search found in it (value: the area)
    ORBIT_UI_CMD_TIP_ZONE = 37,  // TIP_ZONE x y w h text: a tip over a part of the app's own pixels (id: its key)
    ORBIT_UI_CMD_PRESS_ZONE = 38, // PRESS_ZONE x y w h: a press there on no control is the app's (POINTER events)
    ORBIT_UI_CMD_TAB = 39,       // TAB id close_id x y w h current enabled text: a tab (value: close_id, primary: current)
    ORBIT_UI_CMD_MENU_ITEM = 40, // MENU_ITEM id kind x y w h flags enabled text|hint: a menu panel's item (min_v: kind, max_v: flags)
    ORBIT_UI_CMD_GESTURE = 41,   // GESTURE x y w h style r g b shape: a gesture's drawing (value: style)
} orbit_ui_cmd_type_t;

#define ORBIT_TIP_ZONE_KEY 0x7E000000u   // TIP_ZONE n has the id KEY + n

typedef struct {
    uint8_t type;
    uint32_t id;
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h;
    uint32_t min_v;
    uint32_t max_v;
    uint32_t value;
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
    uint8_t grad[4][4];
    char *text;
    size_t text_cap;
    sl_image_t image;
    uint8_t image_loaded;
    uint8_t image_failed;
    uint8_t enabled;
    uint8_t primary;            // BUTTONP: 1 the night button of its group, 2 the neon key, 3 a link
    uint8_t align;              // LABELA/LABELAT: 0 left of x, 1 centred on it, 2 right of it
    // The clip it is drawn in (the CLIP_PUSHes around it, made one at
    // COMMIT): the mouse finds it only there. A row of a list scrolled half
    // out of its column took the clicks over the header (2026-12-02).
    uint8_t has_clip;
    uint32_t clip_x, clip_y, clip_w, clip_h;
} orbit_ui_cmd_t;

typedef struct {
    uint8_t enabled;
    uint8_t mouse_down;
    uint8_t mouse_pressed;
    uint8_t mouse_released;
    uint8_t mouse_r_down;
    uint8_t mouse_r_pressed;
    uint8_t mouse_r_released;
    int32_t mouse_wheel_x;
    int32_t mouse_wheel_y;
    uint32_t clipboard_cmds;
    uint8_t key_event_count;
    uint8_t committed;
    // The last text of the field being edited that Starlight sent to the app
    // and the app has not yet given back (hash, 0 = none), and since when.
    uint32_t pending_text_hash;
    uint64_t pending_text_ns;
    sl_ui_ctx_t ui;
    peos_input_event_t key_events[16];
    orbit_ui_cmd_t *cmds;
    size_t cmd_count;
    size_t cmd_cap;
    orbit_ui_cmd_t *staged_cmds;
    size_t staged_count;
    size_t staged_cap;
    uint8_t staged_enabled;
    uint8_t cmd_limit_reached;
    uint8_t hello_seen;
    uint8_t host_hello_sent;
    uint32_t sent_body_w, sent_body_h;   // the body size the app was last told (RESIZE)
    uint32_t sent_screen_w, sent_screen_h;   // the screen size the app was last told (SCREEN)
    uint32_t pending_body_w, pending_body_h;   // a newer size, not sent yet (too soon after the last)
    uint8_t resize_pending;
    uint8_t veil_drawn;         // a VEIL was in the last frame: its title bar must be repainted
    uint64_t resize_sent_ns;
    uint8_t dup_warned;                  // two controls with one id: said once
    uint8_t client_proto_ver;
    uint32_t client_caps_mask;
    uint8_t key_down[256];
    uint32_t active_panel_id;
    uint32_t hover_cmd_id;
    uint32_t hover_cmd_x;
    uint32_t hover_cmd_y;
    uint32_t hover_cmd_w;
    uint32_t hover_cmd_h;
    uint32_t nav_focus_id;
    uint8_t keyboard_nav_active;
    uint32_t double_click_ms;
    uint32_t last_click_id;
    uint64_t last_click_ns;
    uint8_t theme_override_enabled;
    sl_ui_theme_t theme_override;
    uint32_t context_open_id;
    uint32_t context_open_anchor_x;
    uint32_t context_open_anchor_y;
    uint32_t context_popup_x;
    uint32_t context_popup_y;
    uint32_t context_popup_w;
    uint32_t context_popup_h;
    uint32_t context_popup_row_h;
    uint32_t context_popup_visible;   // the rows it shows at once
    uint32_t context_scroll_idx;
    uint32_t context_ask_id;          // HOST CONTEXT_OPEN: opened once its options came
    uint32_t context_ask_x;
    uint32_t context_ask_y;
} orbit_ui_state_t;

typedef struct {
    uint8_t enabled;
    char title[ORBIT_TITLE_CHARS];
    char exec_path[ORBIT_EXEC_CHARS];
    char exec_args[ORBIT_ARGS_CHARS];
    char bundle_dir[ORBIT_EXEC_CHARS];   // for the app's languages ("" if none)
    uint8_t caps_restrict;
    uint64_t caps_mask;
    uint8_t paths_restrict;
    uint32_t path_count;
    peos_path_grant_t paths[PEOS_PATH_MAX_GRANTS];
    // A file to give the app (SLUI SDK 1.0.12, "EVENT OPEN_FILE") once it
    // said hello: from another app's OPEN_FILE.
    char open_file[PEOS_PATH_MAX];
    uint8_t open_pending;
    char open_lend[PEOS_PATH_MAX_PREFIX];   // that file, to lend it when it listens ("" no)
    uint8_t widget;      // a widget on the desktop, not the app's window
    uint8_t copy;        // another window of an app whose first one is in its own slot
    uint8_t own;         // one the app opened itself ("HOST NEW_WINDOW"): it ends with its program
} orbit_slot_cfg_t;

typedef struct {
    uint8_t active;
    uint8_t receiving;
    uint8_t discard;
    uint32_t width;
    uint32_t height;
    uint32_t pitch;
    uint8_t format;
    uint8_t pixels_owned;
    uint8_t *pixels;
    size_t pixels_len;
    size_t pixels_cap;
    uint64_t shared_id;
    uint8_t *shared_base;
    size_t shared_len;
    peos_orbitfb_shm_t *shared_header;
    uint32_t pending_width;
    uint32_t pending_height;
    uint32_t pending_pitch;
    uint8_t pending_format;
    size_t pending_len;
    size_t pending_off;
} orbit_surface_t;

// An SLUI app's own pixels beside its controls (release 0.11.0, phase 3:
// the browser's page). "@SLUI HOST SURFACE w h" asks for it: Starlight makes
// shared memory of XRGB8888 rows, lets the app map it and answers "@SLUI
// HOST SURFACE id len w h pitch". PIXELS in a frame shows a part of it;
// "@SLUI HOST PIXELS_DAMAGE x y w h" says it changed, between frames.
typedef struct {
    uint64_t shm_id;
    uint8_t *base;
    size_t len;
    uint32_t w, h, pitch;
    // Where the last frame showed them on the screen, for the mouse
    // (SLUI SDK 1.0.8: "@SLUI EVENT POINTER kind x y buttons mods wheel").
    int32_t view_x, view_y;
    uint32_t view_w, view_h;
    uint8_t shown;          // a PIXELS command in the last frame
    uint8_t captured;       // pressed inside: followed until let go
    uint8_t focused;        // pressed inside last: typing goes to them ("CHAR")
    int32_t last_x, last_y;
    uint32_t last_buttons;
    uint8_t cursor;         // the pointer over them (SLUI SDK 1.0.9 "HOST CURSOR"): 0 arrow, 1 hand, 2 text, 3 none (1.0.15)
    // What changed in the body since the window last asked, x0 y0 x1 y1 from
    // its corner: "HOST PIXELS_DAMAGE x y w h", the commands a frame changed,
    // the field being typed in. It may reach past the body (a shadow).
    uint8_t damaged;
    int32_t dmg[4];
    uint8_t quiet_line;     // the line just read draws nothing (or only this damage)
    uint8_t other_line;     // a line that was not quiet, since the last poll: the whole window again
} orbit_pixels_t;

typedef struct {
    char *text;
    uint32_t len;
} orbit_line_t;

typedef struct {
    orbit_line_t *lines;        // a ring of ORBIT_MAX_LINES, allocated at the first line
    size_t line_head;
    size_t line_count;
    uint32_t rows_cols;         // rows_total counts the rows of the lines at this width
    size_t rows_total;
    size_t scroll_back;         // rows scrolled up from the bottom (0: follows the output)
    uint8_t new_output;         // output came while scrolled up: the pill shows
    uint8_t scroll_drag;        // the scrollbar thumb is held
    uint32_t drag_grab_y;       // where in the thumb it was taken
    uint32_t view_rows;         // the last drawing: rows shown, the bar and the pill
    uint32_t bar_x, bar_y, bar_w, bar_h;
    uint32_t thumb_y, thumb_h;
    uint32_t pill_x, pill_y, pill_w, pill_h;
    // The text chosen with the mouse, from one place to the other: rows of the
    // whole output * rows_cols + the column. sel_on: 1 pressed, 2 dragged.
    uint32_t text_x, text_y, cell_w, cell_h;   // the last drawing: where the text is
    size_t view_start;                         // and its first row
    size_t sel_from, sel_to;
    uint8_t sel_on, sel_held;
    char *pending_line;
    size_t pending_len;
    size_t pending_cap;
    size_t pending_cursor;      // the column the next character goes to
    char *clip;                 // text the app copies, as it comes ("HOST CLIPBOARD_PART")
    uint32_t clip_len, clip_cap;
    uint8_t shift_down;
    uint8_t caps_lock_on;
    uint8_t ctrl_down;
    uint8_t alt_down;
    uint8_t altgr_down;
    uint8_t super_down;
    uint8_t initialized;
    int64_t child_pid;
    orbit_pixels_t pixels;
    // Rows a drag can start from (SLUI SDK 1.0.22, "HOST DRAG_ROWS first
    // count"): a press on one of these list items and a move of a few pixels
    // with the button held sends "EVENT DRAG_BEGIN id mods" once, and the
    // row's click is cancelled; the app answers with DRAG_FILE (Curiosity).
    uint32_t drag_first, drag_count;
    uint8_t drag_armed, drag_sent;
    uint32_t drag_px, drag_py;
    // A press on no control inside a PRESS_ZONE (SLUI SDK 1.0.26: Curiosity's
    // rectangle): the mouse goes to the app as POINTER events, from the
    // body's top left, until the left button is let go, also outside.
    uint8_t press_captured;
    uint32_t press_body_x, press_body_y;
    int32_t press_last_x, press_last_y;
    uint8_t ended;              // the app was ended from outside: close its window
    // An app that ended with an error (docs/system-apps-ux-plan.md, Starlight
    // large 4): a card says so, with Reopen and Close; what it wrote is in
    // the log (every line of an app goes there).
    uint8_t crashed;
    // Work not saved (SLUI SDK 1.0.18, "HOST CLOSE_GUARD"): closing the window
    // asks the app (EVENT CLOSE_REQUEST) instead of ending it. An app that does
    // not answer (no frame) within ORBIT_CLOSE_FORCE_NS is closed at the next try.
    uint8_t close_guard;
    char widget_opens[PEOS_PATH_MAX];   // "HOST WIDGET_OPENS file" (SLUI SDK 1.0.46): what a click on the widget opens
    uint8_t close_window_asked; // "HOST CLOSE_WINDOW": the window this app opened closes, at the next round
    uint8_t minimize_asked;     // "HOST MINIMIZE" (SLUI SDK 1.0.23): its window to the dock, at the next round
    uint32_t caret_sent_id, caret_sent_pos, caret_sent_anchor;   // the last TEXT_CARET told
    // The tip of the control under the mouse (SLUI SDK 1.0.18, TOOLTIP):
    // shown after ORBIT_TIP_DELAY_NS still on it, at tip[] in the body.
    uint32_t tip_hover;
    uint32_t tip_zone;          // the TIP_ZONE under the mouse (its key), or 0
    uint64_t tip_since_ns;
    uint8_t tip_shown, tip_off;
    int32_t tip[4];
    uint8_t close_answered;
    // Started to open a file: the file goes with the host's hello, and the
    // frames the app drew before reading it (its first, sent with its
    // hello: an empty window) are not shown. open_hold counts the COMMITs
    // still to come before the body shows, at most until open_hold_until.
    uint8_t open_hold;
    uint64_t open_hold_until;
    uint64_t close_req_ns;
    uint32_t crash_btn_y, crash_reopen_x, crash_close_x, crash_btn_w;
    uint8_t veil_changed;       // a VEIL came or went: all of the window to the screen (next tick)
    uint8_t veil_next;          // the frame just committed: its VEIL's alpha (0 none)
    uint8_t veil_set;           // ... different from the one drawn: the window takes it before drawing
    uint8_t body_changed;       // a select or menu opened or closed while drawing: the body again (next tick)
    // The user on this app (docs/release-1.0.0-plan.md, phase 21, hole F):
    // when they last acted on it, and last gave it a paste.
    uint64_t gesture_ns, paste_ns;
    uint64_t clip_refused_log_ns;   // the last line in the log of a clipboard not given
    uint32_t clip_refused;          // how many since that line
    uint64_t open_refused_ns;       // the user said no to an app it wanted opened
    // The folders its process may use, as the kernel was told at its start
    // and since (scoped 0: no limits, the terminal of before the catalog).
    uint8_t scoped;
    uint32_t scope_n;
    peos_path_grant_t scope[PEOS_PATH_MAX_GRANTS];
    uint8_t gesture_record;     // "HOST GESTURE_RECORD 1" (SLUI SDK 1.0.35): its gestures come to it, not done
    uint8_t many_windows;       // "HOST MANY_WINDOWS 1" (SLUI SDK 1.0.49): it can be open more than once
    int64_t child_stdin_fd;
    int64_t child_stdout_fd;
    uint64_t out_ended_ns;      // its output closed (a big program still ending): no longer waited for, 0 while open
    uint64_t next_poll_ns;
    uint8_t enabled;
    char title[ORBIT_TITLE_CHARS];
    char exec_path[ORBIT_EXEC_CHARS];
    char exec_args[ORBIT_ARGS_CHARS];
    char bundle_dir[ORBIT_EXEC_CHARS];
    size_t slot_index;
    orbit_ui_state_t ui;
    orbit_surface_t surface;
    uint8_t esc_active;
    uint8_t csi_active;
    char csi_buf[16];
    size_t csi_len;
} orbit_shell_t;

static orbit_shell_t **g_orbit = NULL;
static app_instance_t **g_orbit_app = NULL;
static orbit_slot_cfg_t *g_orbit_cfg = NULL;
static size_t g_orbit_slot_count = 0u;
static size_t g_orbit_slot_cap = 0u;
static uint8_t g_orbit_cfg_init = 0u;
static uint32_t g_orbit_double_click_ms = ORBIT_UI_DOUBLE_CLICK_MS_DEFAULT;
// The desktop, as the last tick gave it (screen capture lists and copies the frame).
static sl_ctx_t *g_host_ctx = NULL;
static uint8_t g_reload_display_requested = 0u;
static uint8_t g_reload_theme_requested = 0u;
static uint8_t g_open_app_requested = 0u;
static void *g_new_window_by = NULL;          // "HOST NEW_WINDOW": the app that asked, until the next round
static char g_new_window_word[128], g_new_window_title[64];
static void *g_open_app_by = NULL;             // the app that asked, NULL: Starlight itself
static char g_open_app_bundle_path[256];
static char g_open_app_file[PEOS_PATH_MAX];   // with OPEN_FILE: what the app is to open ("" for none)
// The language apps get (Technical Alpha plan, phase 4): sl_app_host_set_language.
static char g_orbit_lang[PEOS_LANG_CODE_MAX] = PEOS_LANG_FALLBACK;

static int orbit_pending_line_reserve(orbit_shell_t *shell, size_t need_cap) {
    if (!shell) return 0;
    if (need_cap == 0u) need_cap = 1u;
    if (shell->pending_cap >= need_cap && shell->pending_line) return 1;

    size_t cap = shell->pending_cap;
    if (cap < ORBIT_PENDING_LINE_INITIAL_CHARS) cap = ORBIT_PENDING_LINE_INITIAL_CHARS;
    while (cap < need_cap) {
        if (cap > (SIZE_MAX / 2u)) {
            cap = need_cap;
            break;
        }
        cap *= 2u;
    }

    char *buf = (char *)realloc(shell->pending_line, cap);
    if (!buf) return 0;
    shell->pending_line = buf;
    shell->pending_cap = cap;
    if (shell->pending_len >= shell->pending_cap) shell->pending_len = shell->pending_cap - 1u;
    shell->pending_line[shell->pending_len] = '\0';
    return 1;
}

static void orbit_pending_line_reset(orbit_shell_t *shell) {
    if (!shell) return;
    shell->pending_len = 0u;
    shell->pending_cursor = 0u;
    if (shell->pending_line && shell->pending_cap > 0u) {
        shell->pending_line[0] = '\0';
    }
}

static void orbit_pending_line_free(orbit_shell_t *shell) {
    if (!shell) return;
    if (shell->pending_line) {
        free(shell->pending_line);
        shell->pending_line = NULL;
    }
    shell->pending_cap = 0u;
    shell->pending_len = 0u;
    free(shell->clip);   // a copy that never ended
    shell->clip = NULL;
    shell->clip_len = shell->clip_cap = 0u;
}

// ------------------------------------------------------------ the clipboard
//
// SLUI SDK 1.0.9: an app copies with "@SLUI HOST CLIPBOARD_PART <text>"
// lines (a line is at most ORBIT_LINE_MAX_CHARS) and one "CLIPBOARD_COPY
// <text>" that ends it; "CLIPBOARD_GET" asks for the clipboard's text, which
// comes back as "@SLUI EVENT CLIPBOARD <text>". Text is escaped as in
// TEXT_AREA (\\ \n \r \t).

#define ORBIT_CLIP_MAX 65535u   // the clipboard's own limit

static void orbit_clip_append(orbit_shell_t *shell, const char *src) {
    for (size_t i = 0u; src && src[i] && shell->clip_len < ORBIT_CLIP_MAX; i++) {
        char c = src[i];
        if (c == '\\' && src[i + 1]) {
            char n = src[++i];
            c = n == 'n' ? '\n' : n == 'r' ? '\r' : n == 't' ? '\t' : n;
        }
        if (shell->clip_len + 2u > shell->clip_cap) {
            uint32_t cap = shell->clip_cap ? shell->clip_cap * 2u : 1024u;
            char *nb = (char *)realloc(shell->clip, cap);
            if (!nb) return;
            shell->clip = nb;
            shell->clip_cap = cap;
        }
        shell->clip[shell->clip_len++] = c;
    }
    if (shell->clip) shell->clip[shell->clip_len] = '\0';
}

// The rest of a line, a text: escaped, and the line's end.
static void orbit_lend_real(orbit_shell_t *shell, const char *file, const char *real);

static void orbit_send_escaped_line(orbit_shell_t *shell, const char *path) {
    for (size_t i = 0u; path[i]; i++) {
        char c = path[i];
        if (c == '\\') (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "\\\\", 2u);
        else if (c == '\n') (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "\\n", 2u);
        else if (c == '\r') (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "\\r", 2u);
        else if (c == '\t') (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "\\t", 2u);
        else (void)peos_fwrite((uint64_t)shell->child_stdin_fd, &c, 1u);
    }
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "\n", 1u);
}

static void orbit_send_ui_event_open_file(orbit_shell_t *shell, const char *path) {
    if (!shell || shell->child_stdin_fd < 0 || !path) return;
    const char *prefix = "@SLUI EVENT OPEN_FILE ";
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, prefix, peos_strlen(prefix));
    orbit_send_escaped_line(shell, path);
}

// DROP_FILE i n x y path: a file dragged here from another app (SLUI SDK 1.0.21).
static uint32_t orbit_mod_mask(const orbit_shell_t *shell);

// DRAG_BEGIN id mods: a drag starts from the row id (see drag_first).
static void orbit_send_ui_event_drag_begin(orbit_shell_t *shell, uint32_t id) {
    if (!shell || shell->child_stdin_fd < 0) return;
    char msg[64];
    int n = snprintf(msg, sizeof(msg), "@SLUI EVENT DRAG_BEGIN %u %u\n", (unsigned)id, (unsigned)orbit_mod_mask(shell));
    if (n > 0) (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, (size_t)n);
}

static void orbit_send_ui_event_drop_file(orbit_shell_t *shell, uint32_t i, uint32_t n, uint32_t x, uint32_t y,
                                          const char *path) {
    if (!shell || shell->child_stdin_fd < 0 || !path) return;
    char head[80];
    int hn = snprintf(head, sizeof(head), "@SLUI EVENT DROP_FILE %u %u %u %u ", (unsigned)i, (unsigned)n, (unsigned)x,
                      (unsigned)y);
    if (hn <= 0) return;
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, head, (size_t)hn);
    for (size_t k = 0u; path[k]; k++) {
        char c = path[k];
        if (c == '\\') (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "\\\\", 2u);
        else if (c == '\n') (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "\\n", 2u);
        else if (c == '\r') (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "\\r", 2u);
        else if (c == '\t') (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "\\t", 2u);
        else (void)peos_fwrite((uint64_t)shell->child_stdin_fd, &c, 1u);
    }
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "\n", 1u);
}

// The clipboard is the user's (a password goes through it): an app gets what
// it holds only while its window is the one in front, and only just after the
// user acted on it. A paste given by Starlight (Caps+S, the clipboard
// manager) is the clearest of these: a slow app has longer to ask for it.
#define ORBIT_CLIP_GESTURE_NS 1500000000ull   // a key or a click: about a second, and room for a slow app
#define ORBIT_CLIP_PASTE_NS   5000000000ull
#define ORBIT_CLIP_LOG_NS    10000000000ull   // one line in the log at most this often, for each app

static int orbit_in_front(const orbit_shell_t *shell) {
    const sl_window_t *front = sl_window_get_focused();
    return front && !front->minimized && front->task && front->task->userdata == shell &&
           shell->slot_index < g_orbit_slot_count && !g_orbit_cfg[shell->slot_index].widget;
}

// The user acted on it a moment ago.
static int orbit_just_used(const orbit_shell_t *shell) {
    return shell->gesture_ns && peos_time_ns() - shell->gesture_ns <= ORBIT_CLIP_GESTURE_NS;
}

static int orbit_clipboard_allowed(orbit_shell_t *shell) {
    int in_front = orbit_in_front(shell);
    uint64_t now = peos_time_ns();
    if (in_front && (orbit_just_used(shell) || (shell->paste_ns && now - shell->paste_ns <= ORBIT_CLIP_PASTE_NS))) return 1;
    shell->clip_refused++;
    if (!shell->clip_refused_log_ns || now - shell->clip_refused_log_ns >= ORBIT_CLIP_LOG_NS) {
        printf("starlight: clipboard not given to \"%s\": %s (%u times)\n", shell->title,
               in_front ? "the user did nothing there" : "not the window in front", (unsigned)shell->clip_refused);
        shell->clip_refused_log_ns = now;
        shell->clip_refused = 0u;
    }
    return 0;
}

// given 0: as if it were empty (the app is never left waiting).
static void orbit_send_ui_event_clipboard(orbit_shell_t *shell, int given) {
    if (!shell || shell->child_stdin_fd < 0) return;
    uint32_t len = 0u;
    const char *text = given ? sl_clipboard_current_text(&len) : NULL;
    const char *prefix = "@SLUI EVENT CLIPBOARD ";
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, prefix, peos_strlen(prefix));
    for (uint32_t i = 0u; text && i < len; i++) {
        char c = text[i];
        if (c == '\\') (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "\\\\", 2u);
        else if (c == '\n') (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "\\n", 2u);
        else if (c == '\r') (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "\\r", 2u);
        else if (c == '\t') (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "\\t", 2u);
        else if (c) (void)peos_fwrite((uint64_t)shell->child_stdin_fd, &c, 1u);
    }
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "\n", 1u);
}

static void orbit_surface_reset(orbit_shell_t *shell) {
    if (!shell) return;
    if (!shell->surface.pixels_owned) {
        shell->surface.pixels = NULL;
        shell->surface.pixels_cap = 0u;
    }
    shell->surface.active = 0u;
    shell->surface.receiving = 0u;
    shell->surface.discard = 0u;
    shell->surface.width = 0u;
    shell->surface.height = 0u;
    shell->surface.pitch = 0u;
    shell->surface.format = 0u;
    shell->surface.pixels_len = 0u;
    shell->surface.pending_width = 0u;
    shell->surface.pending_height = 0u;
    shell->surface.pending_pitch = 0u;
    shell->surface.pending_format = 0u;
    shell->surface.pending_len = 0u;
    shell->surface.pending_off = 0u;
}

static void orbit_surface_free(orbit_shell_t *shell) {
    if (!shell) return;
    if (shell->surface.pixels_owned && shell->surface.pixels) {
        free(shell->surface.pixels);
    }
    if (shell->surface.shared_base && shell->surface.shared_len) {
        (void)peos_munmap((uint64_t)(uintptr_t)shell->surface.shared_base,
                           (uint64_t)shell->surface.shared_len);
    }
    shell->surface.pixels = NULL;
    shell->surface.pixels_cap = 0u;
    shell->surface.pixels_owned = 0u;
    shell->surface.shared_base = NULL;
    shell->surface.shared_len = 0u;
    shell->surface.shared_header = NULL;
    orbit_surface_reset(shell);
}

static void orbit_pixels_free(orbit_shell_t *shell) {
    orbit_pixels_t *px = &shell->pixels;
    if (px->base && px->len) (void)peos_munmap((uint64_t)(uintptr_t)px->base, (uint64_t)px->len);
    if (px->shm_id) (void)peos_shm_destroy(px->shm_id);
    peos_memset(px, 0, sizeof(*px));
}

static void orbit_surface_destroy_shared_object(orbit_shell_t *shell) {
    if (!shell) return;
    orbit_pixels_free(shell);
    uint64_t id = shell->surface.shared_id;
    orbit_surface_free(shell);
    if (id != 0u) {
        (void)peos_shm_destroy(id);
    }
    shell->surface.shared_id = 0u;
}

static void orbit_copy_str(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0u) return;
    if (!src) src = "";
    size_t i = 0u;
    while (i + 1u < cap && src[i]) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static int orbit_cmd_text_reserve(orbit_ui_cmd_t *cmd, size_t need_cap) {
    if (!cmd) return 0;
    if (need_cap == 0u) need_cap = 1u;
    if (cmd->text && cmd->text_cap >= need_cap) return 1;
    size_t cap = cmd->text_cap;
    if (cap < 32u) cap = 32u;
    while (cap < need_cap) {
        if (cap > (SIZE_MAX / 2u)) {
            cap = need_cap;
            break;
        }
        cap *= 2u;
    }
    char *grown = (char *)realloc(cmd->text, cap);
    if (!grown) return 0;
    cmd->text = grown;
    cmd->text_cap = cap;
    return 1;
}

static void orbit_cmd_text_free(orbit_ui_cmd_t *cmd) {
    if (!cmd) return;
    if (cmd->text) {
        free(cmd->text);
        cmd->text = NULL;
    }
    cmd->text_cap = 0u;
}

static int orbit_cmd_set_text_raw(orbit_ui_cmd_t *cmd, const char *src) {
    if (!cmd) return 0;
    if (!src) src = "";
    size_t n = peos_strlen(src);
    if (!orbit_cmd_text_reserve(cmd, n + 1u)) return 0;
    if (n > 0u) peos_memcpy(cmd->text, src, n);
    cmd->text[n] = '\0';
    return 1;
}

static int orbit_cmd_set_text_unescaped(orbit_ui_cmd_t *cmd, const char *src) {
    if (!cmd) return 0;
    if (!src) src = "";
    size_t si = 0u;
    size_t out_n = 0u;
    while (src[si]) {
        char c = src[si++];
        if (c == '\\' && src[si]) si++;
        out_n++;
    }
    if (!orbit_cmd_text_reserve(cmd, out_n + 1u)) return 0;
    si = 0u;
    size_t di = 0u;
    while (src[si]) {
        char c = src[si++];
        if (c == '\\' && src[si]) {
            char n = src[si++];
            if (n == 'n') c = '\n';
            else if (n == 'r') c = '\r';
            else if (n == 't') c = '\t';
            else if (n == '\\') c = '\\';
            else c = n;
        }
        cmd->text[di++] = c;
    }
    cmd->text[di] = '\0';
    return 1;
}

static uint8_t orbit_u8_clamp(uint32_t v) {
    return (uint8_t)((v > 255u) ? 255u : v);
}

static uint32_t orbit_double_click_ms_clamp(uint32_t v) {
    if (v < ORBIT_UI_DOUBLE_CLICK_MS_MIN) return ORBIT_UI_DOUBLE_CLICK_MS_MIN;
    if (v > ORBIT_UI_DOUBLE_CLICK_MS_MAX) return ORBIT_UI_DOUBLE_CLICK_MS_MAX;
    return v;
}

static void orbit_theme_override_set_accent(orbit_shell_t *shell, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (!shell) return;
    sl_ui_theme_runtime_get(&shell->ui.theme_override);
    shell->ui.theme_override.colors[SL_UI_COLOR_ACCENT].r = r;
    shell->ui.theme_override.colors[SL_UI_COLOR_ACCENT].g = g;
    shell->ui.theme_override.colors[SL_UI_COLOR_ACCENT].b = b;
    shell->ui.theme_override.colors[SL_UI_COLOR_ACCENT].a = a;
    shell->ui.theme_override.colors[SL_UI_COLOR_ACCENT_HOVER].r = orbit_u8_clamp((uint32_t)r + 28u);
    shell->ui.theme_override.colors[SL_UI_COLOR_ACCENT_HOVER].g = orbit_u8_clamp((uint32_t)g + 28u);
    shell->ui.theme_override.colors[SL_UI_COLOR_ACCENT_HOVER].b = orbit_u8_clamp((uint32_t)b + 28u);
    shell->ui.theme_override.colors[SL_UI_COLOR_ACCENT_HOVER].a = a;
    shell->ui.theme_override.colors[SL_UI_COLOR_ACCENT_ACTIVE].r = (uint8_t)((r > 24u) ? (r - 24u) : 0u);
    shell->ui.theme_override.colors[SL_UI_COLOR_ACCENT_ACTIVE].g = (uint8_t)((g > 24u) ? (g - 24u) : 0u);
    shell->ui.theme_override.colors[SL_UI_COLOR_ACCENT_ACTIVE].b = (uint8_t)((b > 24u) ? (b - 24u) : 0u);
    shell->ui.theme_override.colors[SL_UI_COLOR_ACCENT_ACTIVE].a = a;
    shell->ui.theme_override_enabled = 1u;
    shell->ui.ui.theme_initialized = 0u;
}

static const char *orbit_skip_spaces(const char *s) {
    while (s && (*s == ' ' || *s == '\t')) s++;
    return s;
}

static int orbit_parse_u32(const char **ps, uint32_t *out) {
    if (!ps || !*ps || !out) return 0;
    const char *s = orbit_skip_spaces(*ps);
    if (!s || *s < '0' || *s > '9') return 0;
    uint64_t v = 0u;
    while (*s >= '0' && *s <= '9') {
        v = v * 10u + (uint64_t)(*s - '0');
        if (v > 0xFFFFFFFFu) return 0;
        s++;
    }
    *out = (uint32_t)v;
    *ps = s;
    return 1;
}

static int orbit_parse_size(const char **ps, size_t *out) {
    if (!ps || !*ps || !out) return 0;
    const char *s = orbit_skip_spaces(*ps);
    if (!s || *s < '0' || *s > '9') return 0;
    size_t v = 0u;
    while (*s >= '0' && *s <= '9') {
        size_t digit = (size_t)(*s - '0');
        if (v > ((SIZE_MAX - digit) / 10u)) return 0;
        v = (v * 10u) + digit;
        s++;
    }
    *out = v;
    *ps = s;
    return 1;
}

static int orbit_token_is(const char *tok, size_t tok_len, const char *lit) {
    if (!tok || !lit) return 0;
    size_t i = 0u;
    while (i < tok_len && lit[i]) {
        if (tok[i] != lit[i]) return 0;
        i++;
    }
    return (i == tok_len && lit[i] == '\0') ? 1 : 0;
}

static int orbit_next_token(const char **ps, const char **tok, size_t *tok_len) {
    if (!ps || !*ps || !tok || !tok_len) return 0;
    const char *s = orbit_skip_spaces(*ps);
    if (!s || *s == '\0') return 0;
    const char *start = s;
    while (*s && *s != ' ' && *s != '\t') s++;
    *tok = start;
    *tok_len = (size_t)(s - start);
    *ps = s;
    return (*tok_len > 0u) ? 1 : 0;
}

static uint32_t orbit_parse_cap_token(const char *tok, size_t tok_len) {
    if (orbit_token_is(tok, tok_len, "LABEL")) return ORBIT_SLUI_CAP_LABEL;
    if (orbit_token_is(tok, tok_len, "BUTTON")) return ORBIT_SLUI_CAP_BUTTON;
    if (orbit_token_is(tok, tok_len, "SLIDER")) return ORBIT_SLUI_CAP_SLIDER;
    if (orbit_token_is(tok, tok_len, "EVENT_BUTTON")) return ORBIT_SLUI_CAP_EVENT_BUTTON;
    if (orbit_token_is(tok, tok_len, "EVENT_SLIDER")) return ORBIT_SLUI_CAP_EVENT_SLIDER;
    if (orbit_token_is(tok, tok_len, "IMAGE_FILE")) return ORBIT_SLUI_CAP_IMAGE_FILE;
    if (orbit_token_is(tok, tok_len, "TOGGLE")) return ORBIT_SLUI_CAP_TOGGLE;
    if (orbit_token_is(tok, tok_len, "SELECT")) return ORBIT_SLUI_CAP_SELECT;
    if (orbit_token_is(tok, tok_len, "TEXT_INPUT")) return ORBIT_SLUI_CAP_TEXT_INPUT;
    if (orbit_token_is(tok, tok_len, "SCROLL_V")) return ORBIT_SLUI_CAP_SCROLL_V;
    if (orbit_token_is(tok, tok_len, "EVENT_TOGGLE")) return ORBIT_SLUI_CAP_EVENT_TOGGLE;
    if (orbit_token_is(tok, tok_len, "EVENT_SELECT")) return ORBIT_SLUI_CAP_EVENT_SELECT;
    if (orbit_token_is(tok, tok_len, "EVENT_TEXT_INPUT")) return ORBIT_SLUI_CAP_EVENT_TEXT_INPUT;
    if (orbit_token_is(tok, tok_len, "EVENT_SCROLL_V")) return ORBIT_SLUI_CAP_EVENT_SCROLL_V;
    if (orbit_token_is(tok, tok_len, "CLIP")) return ORBIT_SLUI_CAP_CLIP;
    if (orbit_token_is(tok, tok_len, "SEPARATOR")) return ORBIT_SLUI_CAP_SEPARATOR;
    if (orbit_token_is(tok, tok_len, "LIST_ITEM")) return ORBIT_SLUI_CAP_LIST_ITEM;
    if (orbit_token_is(tok, tok_len, "DISABLED_STATE")) return ORBIT_SLUI_CAP_DISABLED_STATE;
    if (orbit_token_is(tok, tok_len, "RECT")) return ORBIT_SLUI_CAP_RECT;
    if (orbit_token_is(tok, tok_len, "RECT_ALPHA")) return ORBIT_SLUI_CAP_RECT_ALPHA;
    if (orbit_token_is(tok, tok_len, "TEXT_AREA")) return ORBIT_SLUI_CAP_TEXT_AREA;
    if (orbit_token_is(tok, tok_len, "EVENT_TEXT_AREA")) return ORBIT_SLUI_CAP_EVENT_TEXT_AREA;
    if (orbit_token_is(tok, tok_len, "EVENT_KEYBOARD")) return ORBIT_SLUI_CAP_EVENT_KEYBOARD;
    if (orbit_token_is(tok, tok_len, "THEME_TOKENS")) return ORBIT_SLUI_CAP_THEME_TOKENS;
    if (orbit_token_is(tok, tok_len, "GRADIENT_2D")) return ORBIT_SLUI_CAP_GRADIENT_2D;
    if (orbit_token_is(tok, tok_len, "PANEL_INPUT")) return ORBIT_SLUI_CAP_PANEL_INPUT;
    if (orbit_token_is(tok, tok_len, "FONT_SIZE")) return ORBIT_SLUI_CAP_FONT_SIZE;
    if (orbit_token_is(tok, tok_len, "EVENT_DOUBLE_CLICK")) return ORBIT_SLUI_CAP_EVENT_DOUBLE_CLICK;
    if (orbit_token_is(tok, tok_len, "CONTEXT_MENU")) return ORBIT_SLUI_CAP_CONTEXT_MENU;
    if (orbit_token_is(tok, tok_len, "EVENT_CONTEXT_MENU")) return ORBIT_SLUI_CAP_EVENT_CONTEXT_MENU;
    if (orbit_token_is(tok, tok_len, "FOCUS")) return ORBIT_SLUI_CAP_FOCUS;
    if (orbit_token_is(tok, tok_len, "SOFT_CONTROLS")) return ORBIT_SLUI_CAP_SOFT_CONTROLS;
    return 0u;
}

static void orbit_send_ui_error(orbit_shell_t *shell, uint32_t code, const char *msg) {
    if (!shell || shell->child_stdin_fd < 0) return;
    if (!msg) msg = "protocol_error";

    char out[192];
    size_t n = 0u;
    const char *prefix = "@SLUI ERROR ";
    while (prefix[n] && n + 1u < sizeof(out)) {
        out[n] = prefix[n];
        n++;
    }

    char num[16];
    size_t m = 0u;
    if (code == 0u) {
        num[m++] = '0';
    } else {
        uint32_t v = code;
        char rev[16];
        size_t r = 0u;
        while (v > 0u && r < sizeof(rev)) {
            rev[r++] = (char)('0' + (v % 10u));
            v /= 10u;
        }
        while (r > 0u && m < sizeof(num)) num[m++] = rev[--r];
    }

    for (size_t i = 0u; i < m && n + 1u < sizeof(out); i++) out[n++] = num[i];
    if (n + 1u < sizeof(out)) out[n++] = ' ';
    for (size_t i = 0u; msg[i] && n + 1u < sizeof(out); i++) out[n++] = msg[i];
    if (n + 1u < sizeof(out)) out[n++] = '\n';

    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, out, n);
}

// "@SLUI HOST LANG <code> <bundle>": the language, and where the app's
// resources/<code>/ folders are ("-" without a bundle). Only to SLUI apps:
// before the host's hello, and again when the language changes.
static uint8_t g_orbit_classic;   // the regular shortcuts chosen
static void orbit_send_host_lang(orbit_shell_t *shell) {
    if (!shell || shell->child_stdin_fd < 0) return;
    char msg[96 + ORBIT_EXEC_CHARS];
    // The shortcuts after the language, in one write (SLUI SDK 1.0.47): the app
    // that waits for its sentences has both; an older SDK does not know the second.
    int n = snprintf(msg, sizeof(msg), "@SLUI HOST LANG %s %s\n@SLUI HOST SHORTCUTS %s\n", g_orbit_lang,
                     shell->bundle_dir[0] ? shell->bundle_dir : "-",
                     g_orbit_classic ? PEOS_SHORTCUTS_CLASSIC : PEOS_SHORTCUTS_PEOS);
    if (n <= 0 || (size_t)n >= sizeof(msg)) return;
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, (size_t)n);
}

static void orbit_send_host_hello(orbit_shell_t *shell) {
    if (!shell || shell->child_stdin_fd < 0) return;
    const char *msg =
        "@SLUI HOST HELLO 1 CAPS LABEL BUTTON SLIDER IMAGE_FILE TOGGLE SELECT TEXT_INPUT TEXT_AREA SCROLL_V CLIP SEPARATOR LIST_ITEM DISABLED_STATE RECT RECT_ALPHA EVENT_BUTTON EVENT_SLIDER EVENT_TOGGLE EVENT_SELECT EVENT_TEXT_INPUT EVENT_TEXT_AREA EVENT_SCROLL_V EVENT_KEYBOARD THEME_TOKENS GRADIENT_2D PANEL_INPUT FONT_SIZE EVENT_DOUBLE_CLICK CONTEXT_MENU EVENT_CONTEXT_MENU FOCUS SOFT_CONTROLS LABELW PIXELS_ALPHA\n";
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, peos_strlen(msg));
    shell->ui.host_hello_sent = 1u;
}

// "@SLUI EVENT ACTIVE active minimized" (SLUI SDK 1.0.29): to a SLUI app
// that said hello; at its hello the state of now.
static void orbit_send_active(orbit_shell_t *shell, int active, int minimized) {
    if (!shell || shell->child_stdin_fd < 0 || !shell->ui.host_hello_sent) return;
    char msg[40];
    int n = snprintf(msg, sizeof(msg), "@SLUI EVENT ACTIVE %d %d\n", active ? 1 : 0, minimized ? 1 : 0);
    if (n > 0 && (size_t)n < sizeof(msg)) (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, (size_t)n);
}

// The window lost the keyboard with a modifier held (Alt+Tab, Ctrl and a click
// elsewhere): its release goes to another window, so it is let go here.
static void orbit_send_ui_event_key(orbit_shell_t *shell, const char *kind, uint16_t code, uint32_t mods);
static void orbit_send_fb_key(orbit_shell_t *shell, uint16_t code, uint8_t pressed);
static void orbit_release_modifiers(orbit_shell_t *shell) {
    if (!shell || !shell->initialized) return;
    static const uint16_t codes[4] = { PEOS_KEY_LSHIFT, PEOS_KEY_LCTRL, PEOS_KEY_LALT, PEOS_KEY_LSUPER_NORM };
    uint8_t *const held[4] = { &shell->shift_down, &shell->ctrl_down, &shell->alt_down, &shell->super_down };
    for (uint32_t i = 0u; i < 4u; i++) {
        if (!*held[i]) continue;
        *held[i] = 0u;
        shell->ui.key_down[codes[i]] = 0u;
        if (shell->ui.enabled && shell->ui.committed) orbit_send_ui_event_key(shell, "KEY_UP", codes[i], orbit_mod_mask(shell));
        else if (shell->surface.active) orbit_send_fb_key(shell, codes[i], 0u);
    }
    shell->ui.ui.shift_down = shell->ui.ui.ctrl_down = shell->ui.ui.alt_down = shell->ui.ui.super_down = 0u;
}

void sl_app_host_release_modifiers(void *userdata) {
    orbit_release_modifiers((orbit_shell_t *)userdata);
}

static void orbit_on_active(void *userdata, int active, int minimized) {
    if (!active) orbit_release_modifiers((orbit_shell_t *)userdata);
    orbit_send_active((orbit_shell_t *)userdata, active, minimized);
    // After the ACTIVE line: a window that goes gets its controllers released.
    sl_gamepad_app_active(userdata, active);
}

// A game controller's line (gamepad.c, SLUI SDK 1.0.33): to a SLUI app that said hello.
void sl_app_host_gamepad_line(void *app, const char *line, size_t len) {
    orbit_shell_t *shell = (orbit_shell_t *)app;
    if (!shell || shell->child_stdin_fd < 0 || !shell->ui.host_hello_sent || !line || !len) return;
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, line, len);
}

// A screen capture's line (capture.c, SLUI SDK 1.0.34): to a SLUI app that said hello.
void sl_app_host_line(void *app, const char *line, size_t len) {
    sl_app_host_gamepad_line(app, line, len);
}

int64_t sl_app_host_pid(const void *app) {
    const orbit_shell_t *shell = (const orbit_shell_t *)app;
    return shell ? shell->child_pid : -1;
}

static void orbit_send_fb_host_windowed(orbit_shell_t *shell) {
    if (!shell || shell->child_stdin_fd < 0) return;
    static const char msg[] = "@ORBITFB HOST WINDOWED\n";
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, sizeof(msg) - 1u);
}

static void orbit_send_fb_key(orbit_shell_t *shell, uint16_t code, uint8_t pressed) {
    if (!shell || shell->child_stdin_fd < 0) return;
    char msg[64];
    int n = snprintf(msg, sizeof(msg), "@ORBITFB KEY %u %u\n",
                     (unsigned)code, pressed ? 1u : 0u);
    if (n <= 0 || (size_t)n >= sizeof(msg)) return;
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, (size_t)n);
}

static int orbit_surface_setup_shared(orbit_shell_t *shell) {
    if (!shell) return 0;
    if (shell->surface.shared_base && shell->surface.shared_header) return 1;

    peos_shm_map_t map;
    if (shell->surface.shared_id != 0u) {
        if (peos_shm_map(shell->surface.shared_id, &map) == 0 && map.addr != 0u &&
            map.len >= PEOS_ORBITFB_SHM_HEADER_BYTES + 2u * 4096u) {
            shell->surface.shared_base = (uint8_t *)(uintptr_t)map.addr;
            shell->surface.shared_len = (size_t)map.len;
            shell->surface.shared_header = (peos_orbitfb_shm_t *)(void *)shell->surface.shared_base;
            return 1;
        }
        shell->surface.shared_id = 0u;
    }

    int64_t id = peos_shm_create(ORBIT_FB_SHM_BYTES);
    if (id <= 0) return 0;

    if (peos_shm_map((uint64_t)id, &map) != 0 || map.addr == 0u ||
        map.len < PEOS_ORBITFB_SHM_HEADER_BYTES + 2u * 4096u) {
        (void)peos_shm_destroy((uint64_t)id);
        return 0;
    }

    shell->surface.shared_id = (uint64_t)id;
    shell->surface.shared_base = (uint8_t *)(uintptr_t)map.addr;
    shell->surface.shared_len = (size_t)map.len;
    shell->surface.shared_header = (peos_orbitfb_shm_t *)(void *)shell->surface.shared_base;

    peos_memset(shell->surface.shared_base, 0, PEOS_ORBITFB_SHM_HEADER_BYTES);
    shell->surface.shared_header->magic = PEOS_ORBITFB_SHM_MAGIC;
    shell->surface.shared_header->version = PEOS_ORBITFB_SHM_VERSION;
    shell->surface.shared_header->slot_count = PEOS_ORBITFB_SHM_SLOTS;
    shell->surface.shared_header->slot_size =
        (uint32_t)((shell->surface.shared_len - PEOS_ORBITFB_SHM_HEADER_BYTES) /
                   PEOS_ORBITFB_SHM_SLOTS);
    return 1;
}

static void orbit_send_fb_host_shared(orbit_shell_t *shell) {
    if (!shell || shell->child_stdin_fd < 0) return;
    if (!orbit_surface_setup_shared(shell)) {
        orbit_send_fb_host_windowed(shell);
        return;
    }

    // Only the child running in this Orbit window (and what it spawns) may map it.
    if (shell->child_pid <= 0 ||
        peos_shm_allow(shell->surface.shared_id, (uint64_t)shell->child_pid) != 0) {
        orbit_send_fb_host_windowed(shell);
        return;
    }

    char msg[96];
    int n = snprintf(msg, sizeof(msg), "@ORBITFB HOST SHM %llu %llu\n",
                     (unsigned long long)shell->surface.shared_id,
                     (unsigned long long)shell->surface.shared_len);
    if (n <= 0 || (size_t)n >= sizeof(msg)) {
        orbit_send_fb_host_windowed(shell);
        return;
    }
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, (size_t)n);
}

static int orbit_surface_reserve(orbit_shell_t *shell, size_t need) {
    if (!shell) return 0;
    if (need == 0u) return 0;
    if (need > ORBIT_FB_MAX_BYTES) return 0;
    if (shell->surface.pixels && !shell->surface.pixels_owned) {
        shell->surface.pixels = NULL;
        shell->surface.pixels_cap = 0u;
    }
    if (shell->surface.pixels && shell->surface.pixels_cap >= need) return 1;
    uint8_t *buf = (uint8_t *)realloc(shell->surface.pixels, need);
    if (!buf) return 0;
    shell->surface.pixels = buf;
    shell->surface.pixels_cap = need;
    shell->surface.pixels_owned = 1u;
    return 1;
}

// "@SLUI HOST SURFACE w h": shared memory for w x h XRGB8888 pixels, mapped
// here and by the app alone; the same one again if it is big enough. The
// answer "@SLUI HOST SURFACE id len w h pitch", or "... 0 0 0 0 0" (no room).
#define ORBIT_PIXELS_MAX_BYTES (64u << 20)

static void orbit_pixels_request(orbit_shell_t *shell, uint32_t w, uint32_t h) {
    orbit_pixels_t *px = &shell->pixels;
    uint64_t need = (uint64_t)w * h * 4u;
    char msg[128];
    if (w == 0u || h == 0u || w > 8192u || h > 8192u || need > ORBIT_PIXELS_MAX_BYTES || shell->child_pid <= 0) {
        orbit_pixels_free(shell);
        snprintf(msg, sizeof(msg), "@SLUI HOST SURFACE 0 0 0 0 0\n");
    } else {
        // The pixels have the keyboard from the start when no control has
        // it, as if the body had been clicked (Eco: F2 and the name typed
        // right after opening it from the dock); a larger surface keeps it.
        uint8_t focused = px->base ? px->focused : (uint8_t)(shell->ui.ui.focused_id == 0u);
        if (!px->base || px->len < need) {
            uint8_t cursor = px->cursor;   // the pointer asked for stays (a game gone full screen)
            orbit_pixels_free(shell);
            px->focused = focused;
            px->cursor = cursor;
            int64_t id = peos_shm_create(need);
            peos_shm_map_t map;
            if (id > 0 && peos_shm_map((uint64_t)id, &map) == 0 && map.addr && map.len >= need &&
                peos_shm_allow((uint64_t)id, (uint64_t)shell->child_pid) == 0) {
                px->shm_id = (uint64_t)id;
                px->base = (uint8_t *)(uintptr_t)map.addr;
                px->len = (size_t)map.len;
            } else if (id > 0) {
                (void)peos_shm_destroy((uint64_t)id);
            }
        }
        if (px->base) {
            px->w = w;
            px->h = h;
            px->pitch = w * 4u;
            snprintf(msg, sizeof(msg), "@SLUI HOST SURFACE %llu %llu %u %u %u\n", (unsigned long long)px->shm_id,
                     (unsigned long long)px->len, (unsigned)w, (unsigned)h, (unsigned)px->pitch);
        } else {
            snprintf(msg, sizeof(msg), "@SLUI HOST SURFACE 0 0 0 0 0\n");
        }
    }
    if (shell->child_stdin_fd >= 0) (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, peos_strlen(msg));
}

static int orbit_fb_handle_line(orbit_shell_t *shell, const char *line) {
    if (!shell || !line) return 0;
    const char *p = line;
    const char *token = "@ORBITFB";
    size_t pos = 0u;
    uint8_t found = 0u;
    while (p[pos]) {
        size_t i = 0u;
        while (token[i] && p[pos + i] == token[i]) i++;
        if (token[i] == '\0') {
            p = p + pos + i;
            found = 1u;
            break;
        }
        pos++;
    }
    if (!found) return 0;

    if (*p == ':') p++;
    p = orbit_skip_spaces(p);

    const char *cmd_tok = NULL;
    size_t cmd_len = 0u;
    if (!orbit_next_token(&p, &cmd_tok, &cmd_len)) return 1;

    if (orbit_token_is(cmd_tok, cmd_len, "HELLO")) {
        orbit_send_fb_host_shared(shell);
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "PRESENT")) {
        uint32_t seq = 0u;
        (void)orbit_parse_u32(&p, &seq);
        (void)seq;

        peos_orbitfb_shm_t *shm = shell->surface.shared_header;
        if (!shm || !shell->surface.shared_base ||
            shm->magic != PEOS_ORBITFB_SHM_MAGIC ||
            shm->version != PEOS_ORBITFB_SHM_VERSION ||
            shm->slot_count == 0u ||
            shm->slot_count > PEOS_ORBITFB_SHM_SLOTS) {
            orbit_surface_reset(shell);
            return 1;
        }

        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        uint32_t slot = shm->ready_slot;
        uint32_t slot_size = shm->slot_size;
        uint32_t w = shm->width;
        uint32_t h = shm->height;
        uint32_t pitch = shm->pitch;
        uint32_t format = shm->format;
        uint32_t bytespp = (format == ORBIT_FB_FORMAT_RGB565) ? 2u : 4u;
        size_t len = (size_t)pitch * (size_t)h;
        size_t offset = PEOS_ORBITFB_SHM_HEADER_BYTES + (size_t)slot * (size_t)slot_size;

        if (format != ORBIT_FB_FORMAT_RGB565 && format != ORBIT_FB_FORMAT_XRGB8888) {
            orbit_surface_reset(shell);
            return 1;
        }
        if (slot >= shm->slot_count ||
            w == 0u || h == 0u ||
            w > ORBIT_FB_MAX_WIDTH || h > ORBIT_FB_MAX_HEIGHT ||
            pitch < w * bytespp ||
            len == 0u || len > slot_size ||
            offset > shell->surface.shared_len ||
            len > shell->surface.shared_len - offset) {
            orbit_surface_reset(shell);
            return 1;
        }

        if (shell->surface.pixels_owned && shell->surface.pixels) {
            free(shell->surface.pixels);
        }
        shell->surface.pixels_owned = 0u;
        shell->surface.pixels = shell->surface.shared_base + offset;
        shell->surface.pixels_cap = 0u;
        shell->surface.pixels_len = len;
        shell->surface.width = w;
        shell->surface.height = h;
        shell->surface.pitch = pitch;
        shell->surface.format = (uint8_t)format;
        shell->surface.receiving = 0u;
        shell->surface.discard = 0u;
        shell->surface.active = 1u;
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "FRAME")) {
        const char *fmt_tok = NULL;
        size_t fmt_len = 0u;
        uint32_t w = 0u, h = 0u, pitch = 0u;
        uint8_t format = 0u;
        uint32_t bytespp = 0u;
        size_t len = 0u;
        if (!orbit_next_token(&p, &fmt_tok, &fmt_len) ||
            !orbit_parse_u32(&p, &w) ||
            !orbit_parse_u32(&p, &h) ||
            !orbit_parse_u32(&p, &pitch) ||
            !orbit_parse_size(&p, &len)) {
            orbit_surface_reset(shell);
            return 1;
        }
        if (orbit_token_is(fmt_tok, fmt_len, "XRGB8888")) {
            format = ORBIT_FB_FORMAT_XRGB8888;
            bytespp = 4u;
        } else if (orbit_token_is(fmt_tok, fmt_len, "RGB565")) {
            format = ORBIT_FB_FORMAT_RGB565;
            bytespp = 2u;
        } else {
            orbit_surface_reset(shell);
            return 1;
        }

        if (w == 0u || h == 0u ||
            w > ORBIT_FB_MAX_WIDTH || h > ORBIT_FB_MAX_HEIGHT ||
            pitch < (w * bytespp) || len == 0u ||
            len > ORBIT_FB_MAX_BYTES ||
            len != ((size_t)pitch * (size_t)h)) {
            orbit_surface_reset(shell);
            shell->surface.discard = 1u;
            shell->surface.pending_len = len;
            shell->surface.pending_off = 0u;
            return 1;
        }

        if (!orbit_surface_reserve(shell, len)) {
            orbit_surface_reset(shell);
            shell->surface.discard = 1u;
            shell->surface.pending_len = len;
            shell->surface.pending_off = 0u;
            return 1;
        }

        shell->surface.receiving = 1u;
        shell->surface.discard = 0u;
        shell->surface.pending_width = w;
        shell->surface.pending_height = h;
        shell->surface.pending_pitch = pitch;
        shell->surface.pending_format = format;
        shell->surface.pending_len = len;
        shell->surface.pending_off = 0u;
        return 1;
    }

    return 1;
}

// Pictures of the apps (IMAGE_FILE): decoded once, made the size they are
// shown at, and kept (the last ORBIT_IMG_CACHE). An app sends its frame
// again at every step of a scroll: a folder of wallpapers was decoded whole
// at every one of them (phase 3, "Choose a file").
#define ORBIT_IMG_CACHE 64u
// The file looked at again (has it changed?) at most this often: a stat at
// every frame of an app went to the disk for each of its icons (the XFS
// driver has no inode cache), 50 000 inode reads every 10 s while Pegasus
// drew an animation (2026-11-29).
#define ORBIT_IMG_RECHECK_NS 1000000000ull
typedef struct {
    char path[PEOS_PATH_MAX];
    uint32_t w, h;          // the size asked
    uint64_t mtime_ns;      // the file's, when it was read
    uint64_t checked_ns;    // when its mtime was last looked at
    uint64_t used;
    uint8_t failed;
    sl_image_t img;         // w x h (or smaller, when the file is)
} orbit_img_entry_t;
static orbit_img_entry_t g_img_cache[ORBIT_IMG_CACHE];
static uint64_t g_img_tick;

// src (its best level not smaller than w x h) averaged down to w x h,
// covering it: the middle of a picture of another shape, not stretched (a
// photo's thumbnail in Curiosity; docs/system-apps-ux-plan.md, phase 5).
static int orbit_img_shrink(const sl_image_t *src, uint32_t w, uint32_t h, sl_image_t *out) {
    const uint8_t *data = src->data;
    uint32_t sw = src->width, sh = src->height, ss = src->stride;
    for (uint32_t i = 0u; i < src->mip_count && i < SL_IMAGE_MIP_MAX; i++) {   // a smaller start, as big as needed
        if (src->mip_width[i] < w || src->mip_height[i] < h || !src->mip_data[i]) break;
        data = src->mip_data[i], sw = src->mip_width[i], sh = src->mip_height[i], ss = src->mip_stride[i];
    }
    if (!data || !sw || !sh || ss < sw * 4u) return 0;
    // the part of the same shape as the box, in the middle
    uint32_t cx = 0u, cy = 0u, cw = sw, ch = sh;
    if ((uint64_t)sw * h > (uint64_t)sh * w) {
        cw = (uint32_t)((uint64_t)sh * w / h);
        if (!cw) cw = 1u;
        cx = (sw - cw) / 2u;
    } else if ((uint64_t)sw * h < (uint64_t)sh * w) {
        ch = (uint32_t)((uint64_t)sw * h / w);
        if (!ch) ch = 1u;
        cy = (sh - ch) / 2u;
    }
    data += (size_t)cy * ss + (size_t)cx * 4u;
    sw = cw, sh = ch;
    if (w > sw || h > sh) w = sw, h = sh;   // smaller than the box: its own pixels, enlarged when drawn
    uint8_t *px = (uint8_t *)malloc((size_t)w * h * 4u);
    if (!px) return 0;
    for (uint32_t y = 0u; y < h; y++) {
        uint32_t y0 = (uint32_t)((uint64_t)y * sh / h), y1 = (uint32_t)((uint64_t)(y + 1u) * sh / h);
        if (y1 <= y0) y1 = y0 + 1u;
        for (uint32_t x = 0u; x < w; x++) {
            uint32_t x0 = (uint32_t)((uint64_t)x * sw / w), x1 = (uint32_t)((uint64_t)(x + 1u) * sw / w);
            if (x1 <= x0) x1 = x0 + 1u;
            uint32_t acc[4] = { 0u, 0u, 0u, 0u }, n = 0u;
            for (uint32_t yy = y0; yy < y1; yy++) {
                const uint8_t *row = data + (size_t)yy * ss + (size_t)x0 * 4u;
                for (uint32_t xx = x0; xx < x1; xx++, row += 4) {
                    acc[0] += row[0], acc[1] += row[1], acc[2] += row[2], acc[3] += row[3];
                    n++;
                }
            }
            uint8_t *d = px + ((size_t)y * w + x) * 4u;
            for (int c = 0; c < 4; c++) d[c] = (uint8_t)(acc[c] / n);
        }
    }
    peos_memset(out, 0, sizeof(*out));
    out->width = w;
    out->height = h;
    out->channels = 4u;
    out->stride = w * 4u;
    out->data = px;
    return 1;
}

// The picture of path at w x h: from the cache, or read now. NULL if it cannot be read.
static const sl_image_t *orbit_img_get(const char *path, uint32_t w, uint32_t h, int *failed_now) {
    *failed_now = 0;
    if (!path || !path[0] || !w || !h || strlen(path) >= sizeof(g_img_cache[0].path)) return NULL;
    uint64_t now = peos_time_ns();
    orbit_img_entry_t *slot = &g_img_cache[0], *have = NULL;
    for (uint32_t i = 0u; i < ORBIT_IMG_CACHE && !have; i++) {
        orbit_img_entry_t *e = &g_img_cache[i];
        if (e->path[0] && e->w == w && e->h == h && !strcmp(e->path, path)) have = e;
        else if (!e->path[0] || e->used < slot->used) slot = e;   // a free one, or the oldest
    }
    if (have && now - have->checked_ns < ORBIT_IMG_RECHECK_NS) {   // looked at a moment ago
        have->used = ++g_img_tick;
        return have->failed ? NULL : &have->img;
    }
    peos_stat_t st;
    uint64_t mtime = (int64_t)peos_stat(path, strlen(path), &st, sizeof(st)) >= 0 ? st.mtime_ns : 0u;
    if (have && have->mtime_ns == mtime) {   // the same file
        have->checked_ns = now;
        have->used = ++g_img_tick;
        return have->failed ? NULL : &have->img;
    }
    if (have) slot = have;   // changed: read again where it was
    else
        for (uint32_t i = 0u; i < ORBIT_IMG_CACHE; i++)   // a free slot before an old one
            if (!g_img_cache[i].path[0]) {
                slot = &g_img_cache[i];
                break;
            }
    if (slot->img.data) sl_image_free(&slot->img);
    peos_memset(slot, 0, sizeof(*slot));
    snprintf(slot->path, sizeof(slot->path), "%s", path);
    slot->w = w, slot->h = h, slot->mtime_ns = mtime, slot->checked_ns = now, slot->used = ++g_img_tick;
    sl_image_t full;
    peos_memset(&full, 0, sizeof(full));
    if (!sl_decode_image_file(path, &full)) {
        slot->failed = 1u;
        *failed_now = 1;
        return NULL;
    }
    if (!orbit_img_shrink(&full, w, h, &slot->img)) {
        slot->img = full;   // could not shrink it: as it is
        return &slot->img;
    }
    sl_image_free(&full);
    return &slot->img;
}

static void orbit_ui_cmd_release(orbit_ui_cmd_t *cmd) {
    if (!cmd) return;
    orbit_cmd_text_free(cmd);
    if (cmd->image.data) {
        sl_image_free(&cmd->image);
    }
    cmd->image_loaded = 0u;
    cmd->image_failed = 0u;
}

static void orbit_ui_cmd_release_array(orbit_ui_cmd_t *cmds, size_t count) {
    if (!cmds) return;
    for (size_t i = 0u; i < count; i++) {
        orbit_ui_cmd_release(&cmds[i]);
    }
}

static int orbit_ui_cmd_reserve(orbit_ui_cmd_t **arr, size_t *cap, size_t need) {
    if (!arr || !cap) return 0;
    if (need <= *cap) return 1;
    if (need > ORBIT_UI_CMD_HARD_MAX) return 0;

    size_t new_cap = *cap;
    if (new_cap == 0u) new_cap = ORBIT_UI_CMD_SOFT_CHUNK;
    while (new_cap < need && new_cap < ORBIT_UI_CMD_HARD_MAX) {
        if (new_cap > ORBIT_UI_CMD_HARD_MAX - ORBIT_UI_CMD_SOFT_CHUNK) {
            new_cap = ORBIT_UI_CMD_HARD_MAX;
        } else {
            new_cap += ORBIT_UI_CMD_SOFT_CHUNK;
        }
    }
    if (new_cap < need) return 0;

    orbit_ui_cmd_t *grown = (orbit_ui_cmd_t *)realloc(*arr, new_cap * sizeof(orbit_ui_cmd_t));
    if (!grown) return 0;
    *arr = grown;
    *cap = new_cap;
    return 1;
}

static void orbit_ui_storage_free(orbit_ui_state_t *ui) {
    if (!ui) return;
    sl_ui_free(&ui->ui);   // a text field's undo history
    ui->ui.field_menu_id = 0u;
    orbit_ui_cmd_release_array(ui->cmds, ui->cmd_count);
    orbit_ui_cmd_release_array(ui->staged_cmds, ui->staged_count);
    if (ui->cmds) free(ui->cmds);
    if (ui->staged_cmds) free(ui->staged_cmds);
    ui->cmds = NULL;
    ui->cmd_count = 0u;
    ui->cmd_cap = 0u;
    ui->staged_cmds = NULL;
    ui->staged_count = 0u;
    ui->staged_cap = 0u;
    ui->cmd_limit_reached = 0u;
}

static void orbit_ui_clear(orbit_shell_t *shell) {
    if (!shell) return;
    orbit_ui_cmd_release_array(shell->ui.staged_cmds, shell->ui.staged_count);
    shell->ui.staged_enabled = 1u;
    shell->ui.staged_count = 0u;
    shell->ui.cmd_limit_reached = 0u;
}

static orbit_ui_cmd_t *orbit_ui_next_cmd(orbit_shell_t *shell, uint8_t type) {
    if (!shell) return NULL;
    shell->ui.staged_enabled = 1u;
    if (shell->ui.staged_count >= ORBIT_UI_CMD_HARD_MAX) {
        if (!shell->ui.cmd_limit_reached) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "command_limit_reached");
            shell->ui.cmd_limit_reached = 1u;
        }
        return NULL;
    }
    if (!orbit_ui_cmd_reserve(&shell->ui.staged_cmds, &shell->ui.staged_cap, shell->ui.staged_count + 1u)) {
        if (!shell->ui.cmd_limit_reached) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "command_buffer_alloc_failed");
            shell->ui.cmd_limit_reached = 1u;
        }
        return NULL;
    }
    orbit_ui_cmd_t *cmd = &shell->ui.staged_cmds[shell->ui.staged_count++];
    peos_memset(cmd, 0, sizeof(*cmd));
    shell->pixels.quiet_line = 1u;   // staged: what changes is told at COMMIT
    cmd->type = type;
    cmd->enabled = 1u;
    return cmd;
}

static int orbit_ui_cmd_is_interactive(const orbit_ui_cmd_t *cmd);

// The point in the box, whose corner may be negative (a row half above the window).
static int orbit_point_in(uint32_t px, uint32_t py, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    int64_t dx = (int64_t)(int32_t)px - (int32_t)x, dy = (int64_t)(int32_t)py - (int32_t)y;
    return dx >= 0 && dy >= 0 && dx < (int64_t)w && dy < (int64_t)h;
}

// What an app asks for, within reason: a size of four thousand million pixels
// had the desktop drawing for minutes, every other app with it (1.0.0, phase
// 21, tests/fuzz/starlight.c). A corner may be negative (a row half above).
#define ORBIT_UI_SIZE_MAX 65536u
#define ORBIT_UI_POS_MAX (1 << 20)
static uint32_t orbit_ui_pos(uint32_t v) {
    int32_t i = (int32_t)v;
    return (uint32_t)(i > ORBIT_UI_POS_MAX ? ORBIT_UI_POS_MAX : i < -ORBIT_UI_POS_MAX ? -ORBIT_UI_POS_MAX : i);
}
static void orbit_ui_cmd_bound(orbit_ui_cmd_t *cmds, size_t n) {
    for (size_t i = 0u; cmds && i < n; i++) {
        cmds[i].x = orbit_ui_pos(cmds[i].x);
        cmds[i].y = orbit_ui_pos(cmds[i].y);
        if (cmds[i].w > ORBIT_UI_SIZE_MAX) cmds[i].w = ORBIT_UI_SIZE_MAX;
        if (cmds[i].h > ORBIT_UI_SIZE_MAX) cmds[i].h = ORBIT_UI_SIZE_MAX;
    }
}

// Each command's clip: the CLIP_PUSHes open around it, one inside the other.
#define ORBIT_CLIP_DEPTH 16u
static void orbit_ui_cmd_clips(orbit_ui_cmd_t *cmds, size_t n) {
    uint32_t sx[ORBIT_CLIP_DEPTH], sy[ORBIT_CLIP_DEPTH], sw[ORBIT_CLIP_DEPTH], sh[ORBIT_CLIP_DEPTH];
    uint32_t depth = 0u, over = 0u;   // over: pushes past the stack (their clip not kept)
    for (size_t i = 0u; cmds && i < n; i++) {
        orbit_ui_cmd_t *c = &cmds[i];
        if (c->type == ORBIT_UI_CMD_CLIP_PUSH) {
            if (depth == ORBIT_CLIP_DEPTH) { over++; continue; }
            uint64_t x0 = c->x, y0 = c->y, x1 = (uint64_t)c->x + c->w, y1 = (uint64_t)c->y + c->h;
            if (depth) {   // inside the one around it
                uint64_t px1 = (uint64_t)sx[depth - 1u] + sw[depth - 1u], py1 = (uint64_t)sy[depth - 1u] + sh[depth - 1u];
                if (x0 < sx[depth - 1u]) x0 = sx[depth - 1u];
                if (y0 < sy[depth - 1u]) y0 = sy[depth - 1u];
                if (x1 > px1) x1 = px1;
                if (y1 > py1) y1 = py1;
                if (x1 < x0) x1 = x0;
                if (y1 < y0) y1 = y0;
            }
            sx[depth] = (uint32_t)x0;
            sy[depth] = (uint32_t)y0;
            sw[depth] = (uint32_t)(x1 - x0);
            sh[depth] = (uint32_t)(y1 - y0);
            depth++;
            continue;
        }
        if (c->type == ORBIT_UI_CMD_CLIP_POP) {
            if (over) over--;
            else if (depth) depth--;
            continue;
        }
        c->has_clip = depth != 0u;
        if (depth) {
            c->clip_x = sx[depth - 1u];
            c->clip_y = sy[depth - 1u];
            c->clip_w = sw[depth - 1u];
            c->clip_h = sh[depth - 1u];
        }
    }
}

// Two controls with one id share the press: the first one drawn takes the
// click and the other never sees it (only the keyboard reaches it). Said
// once per app in the log, for whoever writes it.
static void orbit_ui_warn_duplicate_ids(orbit_shell_t *shell) {
    if (shell->ui.dup_warned) return;
    for (size_t i = 0u; i < shell->ui.cmd_count; i++) {
        const orbit_ui_cmd_t *a = &shell->ui.cmds[i];
        if (!a->id || !orbit_ui_cmd_is_interactive(a)) continue;
        for (size_t k = i + 1u; k < shell->ui.cmd_count; k++) {
            const orbit_ui_cmd_t *b = &shell->ui.cmds[k];
            if (b->id != a->id || !orbit_ui_cmd_is_interactive(b)) continue;
            printf("starlight: %s: two controls with id %u (a click reaches only the first)\n", shell->title,
                   (unsigned)a->id);
            shell->ui.dup_warned = 1u;
            return;
        }
    }
}

static void orbit_send_ui_event_button(orbit_shell_t *shell, uint32_t id) {
    if (!shell || shell->child_stdin_fd < 0) return;
    char msg[48];
    size_t n = 0u;
    const char *prefix = "@SLUI EVENT BUTTON ";
    while (prefix[n] && n + 1u < sizeof(msg)) {
        msg[n] = prefix[n];
        n++;
    }
    char num[16];
    size_t m = 0u;
    uint32_t v = id;
    if (v == 0u) {
        num[m++] = '0';
    } else {
        char rev[16];
        size_t r = 0u;
        while (v > 0u && r < sizeof(rev)) {
            rev[r++] = (char)('0' + (v % 10u));
            v /= 10u;
        }
        while (r > 0u && m < sizeof(num)) num[m++] = rev[--r];
    }
    for (size_t i = 0u; i < m && n + 1u < sizeof(msg); i++) msg[n++] = num[i];
    if (n + 1u < sizeof(msg)) msg[n++] = '\n';
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, n);
}

static void orbit_send_ui_event_double_click(orbit_shell_t *shell, uint32_t id) {
    if (!shell || shell->child_stdin_fd < 0) return;
    char msg[64];
    size_t n = 0u;
    const char *prefix = "@SLUI EVENT DOUBLE_CLICK ";
    while (prefix[n] && n + 1u < sizeof(msg)) {
        msg[n] = prefix[n];
        n++;
    }
    char num[16];
    size_t m = 0u;
    uint32_t v = id;
    if (v == 0u) {
        num[m++] = '0';
    } else {
        char rev[16];
        size_t r = 0u;
        while (v > 0u && r < sizeof(rev)) {
            rev[r++] = (char)('0' + (v % 10u));
            v /= 10u;
        }
        while (r > 0u && m < sizeof(num)) num[m++] = rev[--r];
    }
    for (size_t i = 0u; i < m && n + 1u < sizeof(msg); i++) msg[n++] = num[i];
    if (n + 1u < sizeof(msg)) msg[n++] = '\n';
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, n);
}

static void orbit_emit_click_events(orbit_shell_t *shell, uint32_t id, uint8_t is_pointer_click) {
    if (!shell) return;
    orbit_send_ui_event_button(shell, id);
    if (!is_pointer_click) return;

    uint64_t now_ns = peos_time_ns();
    uint64_t delta_ns = now_ns - shell->ui.last_click_ns;
    uint64_t threshold_ns = (uint64_t)shell->ui.double_click_ms * 1000000ull;
    if (shell->ui.last_click_id == id && shell->ui.last_click_ns != 0ull && delta_ns <= threshold_ns) {
        orbit_send_ui_event_double_click(shell, id);
        shell->ui.last_click_id = 0u;
        shell->ui.last_click_ns = 0ull;
    } else {
        shell->ui.last_click_id = id;
        shell->ui.last_click_ns = now_ns;
    }
}

static void orbit_send_ui_event_slider(orbit_shell_t *shell, uint32_t id, uint32_t value) {
    if (!shell || shell->child_stdin_fd < 0) return;
    char msg[64];
    size_t n = 0u;
    const char *prefix = "@SLUI EVENT SLIDER ";
    while (prefix[n] && n + 1u < sizeof(msg)) {
        msg[n] = prefix[n];
        n++;
    }

    char a[16];
    size_t an = 0u;
    uint32_t va = id;
    if (va == 0u) a[an++] = '0';
    else {
        char rev[16]; size_t r = 0u;
        while (va > 0u && r < sizeof(rev)) { rev[r++] = (char)('0' + (va % 10u)); va /= 10u; }
        while (r > 0u && an < sizeof(a)) a[an++] = rev[--r];
    }
    for (size_t i = 0u; i < an && n + 1u < sizeof(msg); i++) msg[n++] = a[i];
    if (n + 1u < sizeof(msg)) msg[n++] = ' ';

    char b[16];
    size_t bn = 0u;
    uint32_t vb = value;
    if (vb == 0u) b[bn++] = '0';
    else {
        char rev[16]; size_t r = 0u;
        while (vb > 0u && r < sizeof(rev)) { rev[r++] = (char)('0' + (vb % 10u)); vb /= 10u; }
        while (r > 0u && bn < sizeof(b)) b[bn++] = rev[--r];
    }
    for (size_t i = 0u; i < bn && n + 1u < sizeof(msg); i++) msg[n++] = b[i];
    if (n + 1u < sizeof(msg)) msg[n++] = '\n';

    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, n);
}

static void orbit_send_ui_event_toggle(orbit_shell_t *shell, uint32_t id, uint32_t value) {
    if (!shell || shell->child_stdin_fd < 0) return;
    char msg[64];
    size_t n = 0u;
    const char *prefix = "@SLUI EVENT TOGGLE ";
    while (prefix[n] && n + 1u < sizeof(msg)) msg[n] = prefix[n], n++;

    char a[16];
    size_t an = 0u;
    uint32_t va = id;
    if (va == 0u) a[an++] = '0';
    else {
        char rev[16]; size_t r = 0u;
        while (va > 0u && r < sizeof(rev)) { rev[r++] = (char)('0' + (va % 10u)); va /= 10u; }
        while (r > 0u && an < sizeof(a)) a[an++] = rev[--r];
    }
    for (size_t i = 0u; i < an && n + 1u < sizeof(msg); i++) msg[n++] = a[i];
    if (n + 1u < sizeof(msg)) msg[n++] = ' ';

    char b[16];
    size_t bn = 0u;
    uint32_t vb = value;
    if (vb == 0u) b[bn++] = '0';
    else {
        char rev[16]; size_t r = 0u;
        while (vb > 0u && r < sizeof(rev)) { rev[r++] = (char)('0' + (vb % 10u)); vb /= 10u; }
        while (r > 0u && bn < sizeof(b)) b[bn++] = rev[--r];
    }
    for (size_t i = 0u; i < bn && n + 1u < sizeof(msg); i++) msg[n++] = b[i];
    if (n + 1u < sizeof(msg)) msg[n++] = '\n';
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, n);
}

static void orbit_send_ui_event_select(orbit_shell_t *shell, uint32_t id, uint32_t value) {
    if (!shell || shell->child_stdin_fd < 0) return;
    char msg[64];
    size_t n = 0u;
    const char *prefix = "@SLUI EVENT SELECT ";
    while (prefix[n] && n + 1u < sizeof(msg)) msg[n] = prefix[n], n++;

    char a[16];
    size_t an = 0u;
    uint32_t va = id;
    if (va == 0u) a[an++] = '0';
    else {
        char rev[16]; size_t r = 0u;
        while (va > 0u && r < sizeof(rev)) { rev[r++] = (char)('0' + (va % 10u)); va /= 10u; }
        while (r > 0u && an < sizeof(a)) a[an++] = rev[--r];
    }
    for (size_t i = 0u; i < an && n + 1u < sizeof(msg); i++) msg[n++] = a[i];
    if (n + 1u < sizeof(msg)) msg[n++] = ' ';

    char b[16];
    size_t bn = 0u;
    uint32_t vb = value;
    if (vb == 0u) b[bn++] = '0';
    else {
        char rev[16]; size_t r = 0u;
        while (vb > 0u && r < sizeof(rev)) { rev[r++] = (char)('0' + (vb % 10u)); vb /= 10u; }
        while (r > 0u && bn < sizeof(b)) b[bn++] = rev[--r];
    }
    for (size_t i = 0u; i < bn && n + 1u < sizeof(msg); i++) msg[n++] = b[i];
    if (n + 1u < sizeof(msg)) msg[n++] = '\n';
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, n);
}

// RESIZE w h: the app's body is this big now; it lays itself out again.
static void orbit_send_ui_event_resize(orbit_shell_t *shell, uint32_t w, uint32_t h) {
    if (!shell || shell->child_stdin_fd < 0) return;
    char msg[64];
    size_t n = 0u;
    const char *prefix = "@SLUI EVENT RESIZE ";
    while (prefix[n] && n + 1u < sizeof(msg)) msg[n] = prefix[n], n++;
    uint32_t v[2] = { w, h };
    for (int k = 0; k < 2; k++) {
        char rev[16];
        size_t r = 0u;
        uint32_t x = v[k];
        do { rev[r++] = (char)('0' + (x % 10u)); x /= 10u; } while (x > 0u && r < sizeof(rev));
        while (r > 0u && n + 1u < sizeof(msg)) msg[n++] = rev[--r];
        if (n + 1u < sizeof(msg)) msg[n++] = k == 0 ? ' ' : '\n';
    }
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, n);
}

// SCREEN w h: the screen is this big, in the windows' (logical) pixels
// (SLUI SDK 1.0.39): a browser's page asks it (screen.width). Only the
// size: nothing of what is on it.
static void orbit_send_ui_event_screen(orbit_shell_t *shell, uint32_t w, uint32_t h) {
    if (!shell || shell->child_stdin_fd < 0) return;
    char msg[64];
    int n = snprintf(msg, sizeof(msg), "@SLUI EVENT SCREEN %u %u\n", (unsigned)w, (unsigned)h);
    if (n > 0) (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, (size_t)n);
}

// TEXT_MENU field index: an option of the app's in a text field's menu.
static void orbit_send_ui_event_text_menu(orbit_shell_t *shell, uint32_t id, uint32_t index) {
    if (!shell || shell->child_stdin_fd < 0) return;
    char msg[64];
    int n = snprintf(msg, sizeof(msg), "@SLUI EVENT TEXT_MENU %u %u\n", (unsigned)id, (unsigned)index);
    if (n > 0) (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, (size_t)n);
}

static const char *orbit_text_menu_options(void *user, uint32_t id) {
    const orbit_shell_t *shell = (const orbit_shell_t *)user;
    for (size_t i = 0u; shell && shell->ui.cmds && i < shell->ui.cmd_count; i++) {
        const orbit_ui_cmd_t *cmd = &shell->ui.cmds[i];
        if (cmd->type == ORBIT_UI_CMD_TEXT_MENU && cmd->value == id) return cmd->text;
    }
    return NULL;
}

static uint32_t orbit_text_area_flags(void *user, uint32_t id) {
    const orbit_shell_t *shell = (const orbit_shell_t *)user;
    for (size_t i = 0u; shell && shell->ui.cmds && i < shell->ui.cmd_count; i++) {
        const orbit_ui_cmd_t *cmd = &shell->ui.cmds[i];
        if (cmd->type == ORBIT_UI_CMD_TEXT_OPTS && cmd->value == id) return cmd->x;
    }
    return 0u;
}

// "current n s e s e ...": at most ORBIT_TEXT_MARKS_MAX ranges.
#define ORBIT_TEXT_MARKS_MAX 256u
static uint32_t orbit_text_area_marks(void *user, uint32_t id, const uint32_t **ranges, uint32_t *current) {
    static uint32_t buf[2u * ORBIT_TEXT_MARKS_MAX];
    const orbit_shell_t *shell = (const orbit_shell_t *)user;
    for (size_t i = 0u; shell && shell->ui.cmds && i < shell->ui.cmd_count; i++) {
        const orbit_ui_cmd_t *cmd = &shell->ui.cmds[i];
        if (cmd->type != ORBIT_UI_CMD_TEXT_MARKS || cmd->value != id || !cmd->text) continue;
        const char *q = cmd->text;
        uint32_t cur = 0u, n = 0u;
        if (!orbit_parse_u32(&q, &cur) || !orbit_parse_u32(&q, &n)) return 0u;
        if (n > ORBIT_TEXT_MARKS_MAX) n = ORBIT_TEXT_MARKS_MAX;
        uint32_t k = 0u;
        for (; k < n; k++)
            if (!orbit_parse_u32(&q, &buf[2u * k]) || !orbit_parse_u32(&q, &buf[2u * k + 1u])) break;
        *ranges = buf;
        *current = cur;
        return k;
    }
    return 0u;
}

static const char *orbit_text_hint(void *user, uint32_t id) {
    const orbit_shell_t *shell = (const orbit_shell_t *)user;
    for (size_t i = 0u; shell && shell->ui.cmds && i < shell->ui.cmd_count; i++) {
        const orbit_ui_cmd_t *cmd = &shell->ui.cmds[i];
        if (cmd->type == ORBIT_UI_CMD_TEXT_HINT && cmd->value == id) return cmd->text;
    }
    return NULL;
}

static uint8_t orbit_text_secret(void *user, uint32_t id) {
    const orbit_shell_t *shell = (const orbit_shell_t *)user;
    for (size_t i = 0u; shell && shell->ui.cmds && i < shell->ui.cmd_count; i++) {
        const orbit_ui_cmd_t *cmd = &shell->ui.cmds[i];
        if (cmd->type == ORBIT_UI_CMD_TEXT_SECRET && cmd->value == id) return 1u;
    }
    return 0u;
}

static void orbit_send_ui_event_context_menu(orbit_shell_t *shell, uint32_t id, uint32_t value) {
    if (!shell || shell->child_stdin_fd < 0) return;
    char msg[64];
    size_t n = 0u;
    const char *prefix = "@SLUI EVENT CONTEXT_MENU ";
    while (prefix[n] && n + 1u < sizeof(msg)) msg[n] = prefix[n], n++;

    char a[16];
    size_t an = 0u;
    uint32_t va = id;
    if (va == 0u) a[an++] = '0';
    else {
        char rev[16]; size_t r = 0u;
        while (va > 0u && r < sizeof(rev)) { rev[r++] = (char)('0' + (va % 10u)); va /= 10u; }
        while (r > 0u && an < sizeof(a)) a[an++] = rev[--r];
    }
    for (size_t i = 0u; i < an && n + 1u < sizeof(msg); i++) msg[n++] = a[i];
    if (n + 1u < sizeof(msg)) msg[n++] = ' ';

    char b[16];
    size_t bn = 0u;
    uint32_t vb = value;
    if (vb == 0u) b[bn++] = '0';
    else {
        char rev[16]; size_t r = 0u;
        while (vb > 0u && r < sizeof(rev)) { rev[r++] = (char)('0' + (vb % 10u)); vb /= 10u; }
        while (r > 0u && bn < sizeof(b)) b[bn++] = rev[--r];
    }
    for (size_t i = 0u; i < bn && n + 1u < sizeof(msg); i++) msg[n++] = b[i];
    if (n + 1u < sizeof(msg)) msg[n++] = '\n';
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, n);
}

static void orbit_select_option_text(const char *options_pipe, uint32_t selected,
                                     char *out, size_t out_cap);

typedef struct {
    const orbit_ui_cmd_t *zone;
} orbit_context_label_source_t;

static void orbit_context_label_cb(uint32_t option_index, char *out, size_t out_cap, void *userdata) {
    const orbit_context_label_source_t *src = (const orbit_context_label_source_t *)userdata;
    if (!out || out_cap == 0u) return;
    out[0] = '\0';
    if (!src || !src->zone) return;
    orbit_select_option_text(src->zone->text, option_index, out, out_cap);
}

static void orbit_send_ui_event_scroll_v(orbit_shell_t *shell, uint32_t id, uint32_t value) {
    if (!shell || shell->child_stdin_fd < 0) return;
    char msg[64];
    size_t n = 0u;
    const char *prefix = "@SLUI EVENT SCROLL_V ";
    while (prefix[n] && n + 1u < sizeof(msg)) msg[n] = prefix[n], n++;

    char a[16];
    size_t an = 0u;
    uint32_t va = id;
    if (va == 0u) a[an++] = '0';
    else {
        char rev[16]; size_t r = 0u;
        while (va > 0u && r < sizeof(rev)) { rev[r++] = (char)('0' + (va % 10u)); va /= 10u; }
        while (r > 0u && an < sizeof(a)) a[an++] = rev[--r];
    }
    for (size_t i = 0u; i < an && n + 1u < sizeof(msg); i++) msg[n++] = a[i];
    if (n + 1u < sizeof(msg)) msg[n++] = ' ';

    char b[16];
    size_t bn = 0u;
    uint32_t vb = value;
    if (vb == 0u) b[bn++] = '0';
    else {
        char rev[16]; size_t r = 0u;
        while (vb > 0u && r < sizeof(rev)) { rev[r++] = (char)('0' + (vb % 10u)); vb /= 10u; }
        while (r > 0u && bn < sizeof(b)) b[bn++] = rev[--r];
    }
    for (size_t i = 0u; i < bn && n + 1u < sizeof(msg); i++) msg[n++] = b[i];
    if (n + 1u < sizeof(msg)) msg[n++] = '\n';
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, n);
}

static void orbit_send_ui_event_panel(orbit_shell_t *shell, uint32_t id, uint32_t vx, uint32_t vy) {
    if (!shell || shell->child_stdin_fd < 0) return;
    char msg[80];
    size_t n = 0u;
    const char *prefix = "@SLUI EVENT PANEL ";
    while (prefix[n] && n + 1u < sizeof(msg)) msg[n] = prefix[n], n++;

    uint32_t vals[3] = { id, vx, vy };
    for (uint32_t k = 0u; k < 3u; k++) {
        char b[16];
        size_t bn = 0u;
        uint32_t v = vals[k];
        if (v == 0u) b[bn++] = '0';
        else {
            char rev[16]; size_t r = 0u;
            while (v > 0u && r < sizeof(rev)) { rev[r++] = (char)('0' + (v % 10u)); v /= 10u; }
            while (r > 0u && bn < sizeof(b)) b[bn++] = rev[--r];
        }
        for (size_t i = 0u; i < bn && n + 1u < sizeof(msg); i++) msg[n++] = b[i];
        if (k != 2u && n + 1u < sizeof(msg)) msg[n++] = ' ';
    }
    if (n + 1u < sizeof(msg)) msg[n++] = '\n';
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, n);
}

static void orbit_write_fd_u32(int64_t fd, uint32_t v) {
    char num[16];
    size_t n = 0u;
    if (v == 0u) {
        num[n++] = '0';
    } else {
        char rev[16];
        size_t r = 0u;
        while (v > 0u && r < sizeof(rev)) {
            rev[r++] = (char)('0' + (v % 10u));
            v /= 10u;
        }
        while (r > 0u && n < sizeof(num)) num[n++] = rev[--r];
    }
    (void)peos_fwrite((uint64_t)fd, num, n);
}

static uint32_t orbit_text_hash(const char *text) {
    uint32_t h = 2166136261u;   // FNV-1a
    for (const unsigned char *p = (const unsigned char *)(text ? text : ""); *p; p++) h = (h ^ *p) * 16777619u;
    return h;
}

static void orbit_ui_note_sent_text(orbit_shell_t *shell, const char *text) {
    shell->ui.pending_text_hash = orbit_text_hash(text) | 1u;   // never 0
    shell->ui.pending_text_ns = peos_time_ns();
}

// The app's answer to an edit can take a while: an edit pending longer than
// this lets the app's text win again (an app may rewrite what was typed).
#define ORBIT_UI_ECHO_WAIT_NS 500000000ull

// The user types into a field of Starlight's, which sends each new text to
// the app; until the app's frames carry that text back, they still carry an
// older one. Committing it would step the field back under the caret (a
// letter typed then shows up further on, or not at all). So while an edit
// of the focused field is pending, the local text stays; once the app gives
// it back, or after ORBIT_UI_ECHO_WAIT_NS, the app's text is taken again.
static void orbit_ui_keep_local_text(orbit_shell_t *shell) {
    uint32_t id = shell->ui.ui.focused_id;
    if (!shell->ui.pending_text_hash) return;
    if (!id || !shell->ui.staged_cmds ||
        peos_time_ns() - shell->ui.pending_text_ns > ORBIT_UI_ECHO_WAIT_NS) {
        shell->ui.pending_text_hash = 0u;
        return;
    }
    for (size_t i = 0u; i < shell->ui.staged_count; i++) {
        orbit_ui_cmd_t *in = &shell->ui.staged_cmds[i];
        if (in->id != id || (in->type != ORBIT_UI_CMD_TEXT_INPUT && in->type != ORBIT_UI_CMD_TEXT_AREA)) continue;
        const char *incoming = in->text ? in->text : "";
        if ((orbit_text_hash(incoming) | 1u) == shell->ui.pending_text_hash) {
            shell->ui.pending_text_hash = 0u;   // caught up
            return;
        }
        for (size_t j = 0u; j < shell->ui.cmd_count; j++) {
            const orbit_ui_cmd_t *cur = &shell->ui.cmds[j];
            if (cur->id != id || cur->type != in->type || !cur->text) continue;
            size_t len = strlen(cur->text);
            if (orbit_cmd_text_reserve(in, len + 1u)) memcpy(in->text, cur->text, len + 1u);
            return;
        }
        return;
    }
}

static void orbit_send_ui_event_text_input(orbit_shell_t *shell, uint32_t id, const char *text) {
    if (!shell || shell->child_stdin_fd < 0) return;
    if (!text) text = "";
    orbit_ui_note_sent_text(shell, text);
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "@SLUI EVENT TEXT_INPUT ", peos_strlen("@SLUI EVENT TEXT_INPUT "));
    orbit_write_fd_u32(shell->child_stdin_fd, id);
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, " ", 1u);
    for (size_t i = 0u; text[i]; i++) {
        char c = text[i];
        if (c == '\n' || c == '\r') c = ' ';
        (void)peos_fwrite((uint64_t)shell->child_stdin_fd, &c, 1u);
    }
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "\n", 1u);
}

static void orbit_send_ui_event_text_area(orbit_shell_t *shell, uint32_t id, const char *text) {
    if (!shell || shell->child_stdin_fd < 0) return;
    if (!text) text = "";
    orbit_ui_note_sent_text(shell, text);
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "@SLUI EVENT TEXT_AREA ", peos_strlen("@SLUI EVENT TEXT_AREA "));
    orbit_write_fd_u32(shell->child_stdin_fd, id);
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, " ", 1u);
    // In pieces: a write per character made every key in a long text slow.
    char buf[512];
    size_t n = 0u;
    for (size_t i = 0u; text[i]; i++) {
        char c = text[i];
        if (n + 2u > sizeof(buf)) {
            (void)peos_fwrite((uint64_t)shell->child_stdin_fd, buf, n);
            n = 0u;
        }
        if (c == '\\') { buf[n++] = '\\'; buf[n++] = '\\'; }
        else if (c == '\n') { buf[n++] = '\\'; buf[n++] = 'n'; }
        else if (c == '\r') { buf[n++] = '\\'; buf[n++] = 'r'; }
        else if (c == '\t') { buf[n++] = '\\'; buf[n++] = 't'; }
        else buf[n++] = c;
    }
    if (n) (void)peos_fwrite((uint64_t)shell->child_stdin_fd, buf, n);
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "\n", 1u);
}

static uint32_t orbit_mod_mask(const orbit_shell_t *shell) {
    uint32_t mods = 0u;
    if (!shell) return 0u;
    if (shell->shift_down) mods |= 1u;       // SLUI_MOD_SHIFT
    if (shell->ctrl_down) mods |= (1u << 1); // SLUI_MOD_CTRL
    if (shell->alt_down) mods |= (1u << 2);  // SLUI_MOD_ALT
    if (shell->super_down) mods |= (1u << 3);// SLUI_MOD_SUPER
    return mods;
}

// POINTER kind x y buttons mods wheel: the mouse over the app's pixels.
static void orbit_send_ui_event_pointer(orbit_shell_t *shell, uint32_t kind, int32_t x, int32_t y,
                                        uint32_t buttons, uint32_t mods, int32_t wheel) {
    if (!shell || shell->child_stdin_fd < 0) return;
    char msg[96];
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    int n = snprintf(msg, sizeof(msg), "@SLUI EVENT POINTER %u %d %d %u %u %d\n",
                     (unsigned)kind, (int)x, (int)y, (unsigned)buttons, (unsigned)mods, (int)wheel);
    if (n > 0) (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, (size_t)n);
}

// How far the mouse went while the app holds the pointer: a POINTER line of
// kind 5, its two numbers signed in 32 bits (written as unsigned ones).
static void orbit_send_ui_event_motion(orbit_shell_t *shell, int32_t dx, int32_t dy, uint32_t buttons, uint32_t mods) {
    if (!shell || shell->child_stdin_fd < 0) return;
    char msg[96];
    int n = snprintf(msg, sizeof(msg), "@SLUI EVENT POINTER 5 %u %u %u %u 0\n", (unsigned)dx, (unsigned)dy,
                     (unsigned)buttons, (unsigned)mods);
    if (n > 0) (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, (size_t)n);
}

// CLIPCMD copy|paste: Caps+A or Caps+S while the pixels have the keyboard
// (SLUI SDK 1.0.10). What there is to copy, and where to paste, is the app's:
// it answers with HOST CLIPBOARD_COPY, or asks with HOST CLIPBOARD_GET.
static void orbit_send_ui_event_clipcmd(orbit_shell_t *shell, const char *what) {
    if (!shell || shell->child_stdin_fd < 0) return;
    char msg[48];
    int n = snprintf(msg, sizeof(msg), "@SLUI EVENT CLIPCMD %s\n", what);
    if (n > 0) (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, (size_t)n);
}

// CHAR cp: a character typed while the pixels have the keyboard.
static void orbit_send_ui_event_char(orbit_shell_t *shell, uint32_t cp) {
    if (!shell || shell->child_stdin_fd < 0 || cp == 0u) return;
    char msg[48];
    int n = snprintf(msg, sizeof(msg), "@SLUI EVENT CHAR %u\n", (unsigned)cp);
    if (n > 0) (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, (size_t)n);
}

// Enter or the space while the focus ring shows a control that presses
// (a button, a list's row, a swatch, a toggle, a select): the keyboard's
// navigation presses it (orbit_ui_apply_keyboard_navigation), the key is
// not the app's.
static void orbit_crash_reopen(orbit_shell_t *shell);

// A text field has the keyboard (clicked into), not the control the focus
// ring is on: Enter and the space are the field's, so the app's.
static int orbit_ui_field_has_keys(const orbit_shell_t *shell) {
    uint32_t id = shell->ui.ui.focused_id;
    if (!id || id == shell->ui.nav_focus_id || !shell->ui.cmds) return 0;
    for (size_t i = 0u; i < shell->ui.cmd_count; i++) {
        const orbit_ui_cmd_t *c = &shell->ui.cmds[i];
        if (c->id == id) return c->type == ORBIT_UI_CMD_TEXT_INPUT || c->type == ORBIT_UI_CMD_TEXT_AREA;
    }
    return 0;
}

static int orbit_ui_enter_presses_focus(const orbit_shell_t *shell, uint16_t code) {
    if (code != PEOS_KEY_ENTER && code != PEOS_KEY_SPACE) return 0;
    if (!shell->ui.keyboard_nav_active || !shell->ui.cmds) return 0;
    // 2026-11-19 (Curiosity): the ring on "..." and the path typed in its
    // field: Enter opened the menu, not the path.
    if (orbit_ui_field_has_keys(shell)) return 0;
    if (shell->pixels.focused && shell->ui.ui.focused_id == 0u) return 0;   // the pixels have the keyboard
    for (size_t i = 0u; i < shell->ui.cmd_count; i++) {
        const orbit_ui_cmd_t *c = &shell->ui.cmds[i];
        if (c->id != shell->ui.nav_focus_id || c->id == 0u) continue;
        return c->type == ORBIT_UI_CMD_BUTTON || c->type == ORBIT_UI_CMD_LIST_ITEM || c->type == ORBIT_UI_CMD_SWATCH ||
               c->type == ORBIT_UI_CMD_TAB ||
               c->type == ORBIT_UI_CMD_TOGGLE || c->type == ORBIT_UI_CMD_SELECT;
    }
    return 0;
}

static void orbit_send_ui_event_key(orbit_shell_t *shell, const char *kind, uint16_t code, uint32_t mods) {
    if (!shell || shell->child_stdin_fd < 0 || !kind || !kind[0]) return;
    char msg[96];
    size_t n = 0u;
    const char *prefix = "@SLUI EVENT ";
    while (prefix[n] && n + 1u < sizeof(msg)) msg[n] = prefix[n], n++;
    for (size_t i = 0u; kind[i] && n + 1u < sizeof(msg); i++) msg[n++] = kind[i];
    if (n + 1u < sizeof(msg)) msg[n++] = ' ';

    char num[16];
    size_t m = 0u;
    uint32_t v = (uint32_t)code;
    if (v == 0u) num[m++] = '0';
    else {
        char rev[16]; size_t r = 0u;
        while (v > 0u && r < sizeof(rev)) { rev[r++] = (char)('0' + (v % 10u)); v /= 10u; }
        while (r > 0u && m < sizeof(num)) num[m++] = rev[--r];
    }
    for (size_t i = 0u; i < m && n + 1u < sizeof(msg); i++) msg[n++] = num[i];
    if (n + 1u < sizeof(msg)) msg[n++] = ' ';

    m = 0u;
    v = mods;
    if (v == 0u) num[m++] = '0';
    else {
        char rev[16]; size_t r = 0u;
        while (v > 0u && r < sizeof(rev)) { rev[r++] = (char)('0' + (v % 10u)); v /= 10u; }
        while (r > 0u && m < sizeof(num)) num[m++] = rev[--r];
    }
    for (size_t i = 0u; i < m && n + 1u < sizeof(msg); i++) msg[n++] = num[i];
    if (n + 1u < sizeof(msg)) msg[n++] = '\n';
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, n);
}

static void orbit_copy_unescaped(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0u) return;
    if (!src) src = "";
    size_t di = 0u;
    size_t si = 0u;
    while (src[si] && di + 1u < cap) {
        char c = src[si++];
        if (c == '\\' && src[si]) {
            char n = src[si++];
            if (n == 'n') c = '\n';
            else if (n == 'r') c = '\r';
            else if (n == 't') c = '\t';
            else if (n == '\\') c = '\\';
            else c = n;
        }
        dst[di++] = c;
    }
    dst[di] = '\0';
}

// The folders an app's "Choose a file" used last (SLUI SDK 1.0.24,
// slui_recent_dir): /starlight/config/recent/<bundle name>.cfg, one a line,
// newest first, ORBIT_RECENT_MAX at most. Starlight writes it (not every app
// may write under /starlight); the picker of that app reads it.
#define ORBIT_RECENT_DIR "/starlight/config/recent"
#define ORBIT_RECENT_MAX 5u
static void orbit_recent_dir_add(const char *bundle_dir, const char *dir) {
    const char *name = strrchr(bundle_dir, '/');
    name = name ? name + 1 : bundle_dir;
    if (!name[0] || strchr(dir, '\n')) return;
    char path[160], old[ORBIT_RECENT_MAX * PEOS_PATH_MAX + 1u] = "", out[sizeof(old)];
    snprintf(path, sizeof(path), ORBIT_RECENT_DIR "/%s.cfg", name);
    size_t n = 0;
    if (peos_read_file(path, strlen(path), old, sizeof(old) - 1u, &n) >= 0) old[n] = '\0';
    else old[0] = '\0';
    size_t o = (size_t)snprintf(out, sizeof(out), "%s\n", dir);
    uint32_t kept = 1u;
    for (char *line = old; *line && kept < ORBIT_RECENT_MAX;) {
        char *end = strchr(line, '\n');
        if (end) *end = '\0';
        if (line[0] == '/' && strcmp(line, dir) != 0 && o + strlen(line) + 2u < sizeof(out)) {
            o += (size_t)snprintf(out + o, sizeof(out) - o, "%s\n", line);
            kept++;
        }
        if (!end) break;
        line = end + 1;
    }
    (void)peos_mkdir_p(ORBIT_RECENT_DIR, strlen(ORBIT_RECENT_DIR));
    (void)peos_write_file(path, strlen(path), out, o, PEOS_O_CREAT | PEOS_O_TRUNC | PEOS_O_WRITE);
}

static void orbit_damage_add(orbit_pixels_t *px, int64_t x0, int64_t y0, int64_t x1, int64_t y1) {
    if (x1 <= x0 || y1 <= y0) return;
    int64_t v[4] = { x0, y0, x1, y1 };
    int32_t c[4];
    for (int i = 0; i < 4; i++) c[i] = v[i] < INT32_MIN ? INT32_MIN : v[i] > INT32_MAX ? INT32_MAX : (int32_t)v[i];
    if (!px->damaged) {
        for (int i = 0; i < 4; i++) px->dmg[i] = c[i];
        px->damaged = 1u;
        return;
    }
    if (c[0] < px->dmg[0]) px->dmg[0] = c[0];
    if (c[1] < px->dmg[1]) px->dmg[1] = c[1];
    if (c[2] > px->dmg[2]) px->dmg[2] = c[2];
    if (c[3] > px->dmg[3]) px->dmg[3] = c[3];
}

// Two commands that draw the same.
static uint8_t orbit_ui_cmd_same(const orbit_ui_cmd_t *a, const orbit_ui_cmd_t *b) {
    if (a->type != b->type || a->id != b->id || a->x != b->x || a->y != b->y || a->w != b->w || a->h != b->h ||
        a->min_v != b->min_v || a->max_v != b->max_v || a->value != b->value ||
        a->r != b->r || a->g != b->g || a->b != b->b || a->a != b->a ||
        a->enabled != b->enabled || a->primary != b->primary || a->align != b->align ||
        memcmp(a->grad, b->grad, sizeof(a->grad)) != 0) {
        return 0u;
    }
    return strcmp(a->text ? a->text : "", b->text ? b->text : "") == 0;
}

// A label where it goes: its left edge (x is where the app aligned it, or a
// LABELW's box), and its text, cut with an ellipsis to the box's width.
static const char *orbit_label_place(sl_ui_ctx_t *ui, const orbit_ui_cmd_t *cmd, int64_t x, int64_t *left,
                                     char *buf, size_t cap) {
    const char *text = cmd->text ? cmd->text : "";
    uint32_t tw = sl_ui_label_width(ui, text);
    if (cmd->w) {   // a box: cut to it, then aligned in it
        if (tw > cmd->w) {
            static const char dots[] = "\xe2\x80\xa6";
            size_t n = strlen(text);
            if (n + sizeof(dots) > cap) n = cap - sizeof(dots);
            memcpy(buf, text, n);
            for (;;) {
                memcpy(buf + n, dots, sizeof(dots));
                tw = sl_ui_label_width(ui, buf);
                if (tw <= cmd->w || n == 0u) break;
                do { n--; } while (n > 0u && ((uint8_t)buf[n] & 0xC0u) == 0x80u);
            }
            text = buf;
        }
        uint32_t room = cmd->w > tw ? cmd->w - tw : 0u;
        *left = x + (cmd->align == 1u ? room / 2u : cmd->align == 2u ? room : 0u);
        return text;
    }
    if (cmd->align) {
        uint32_t half = cmd->align == 1u ? tw / 2u : tw;
        x = x > (int64_t)half ? x - half : 0;
    }
    *left = x;
    return text;
}

// Where a command draws, from the body's corner, its shadow included. 0 if
// that is not its own box: it changes how the ones after it draw (a clip, a
// font, the veil) or draws a popup.
static uint8_t orbit_ui_cmd_reach(sl_ui_ctx_t *ui, const orbit_ui_cmd_t *cmd, int64_t r[4]) {
    int64_t x = (int32_t)cmd->x, y = (int32_t)cmd->y;   // negative: half above or left of the body
    const int64_t m = SL_UI_SHADOW_REACH;
    switch (cmd->type) {
    case ORBIT_UI_CMD_LABEL:
    case ORBIT_UI_CMD_LABEL_THEME: {   // as drawn in sl_app_host_render
        uint32_t w = 0u, h = 0u;
        int32_t top = 0;
        char cut[256];
        int64_t lx = x;
        const char *t = orbit_label_place(ui, cmd, x, &lx, cut, sizeof(cut));
        sl_ui_label_box(ui, t, &w, &top, &h);
        x = lx;
        r[0] = x - 2, r[1] = y + top - 2, r[2] = x + w + 2, r[3] = y + top + h + 2;
        return 1u;
    }
    case ORBIT_UI_CMD_SEPARATOR:   // a line under y, w long
        r[0] = x - m, r[1] = y - m, r[2] = x + cmd->w + m, r[3] = y + 4 + m;
        return 1u;
    case ORBIT_UI_CMD_NONE:
    case ORBIT_UI_CMD_CLIP_PUSH:
    case ORBIT_UI_CMD_CLIP_POP:
    case ORBIT_UI_CMD_FONT_SIZE:
    case ORBIT_UI_CMD_FACE:
    case ORBIT_UI_CMD_VEIL:
    case ORBIT_UI_CMD_CONTEXT_MENU:
    case ORBIT_UI_CMD_TEXT_MENU:
    case ORBIT_UI_CMD_TEXT_HINT:
    case ORBIT_UI_CMD_TEXT_SECRET:
    case ORBIT_UI_CMD_TOOLTIP:
    case ORBIT_UI_CMD_TIP_ZONE:
    case ORBIT_UI_CMD_PRESS_ZONE:
    case ORBIT_UI_CMD_TEXT_OPTS:
    case ORBIT_UI_CMD_TEXT_MARKS:
        return 0u;
    default:
        if (cmd->w == 0u || cmd->h == 0u) return 0u;
        r[0] = x - m, r[1] = y - m, r[2] = x + cmd->w + m, r[3] = y + cmd->h + m;
        return 1u;
    }
}

// A new frame that changes only some commands, none of them one that changes
// how the others draw: the body is drawn again only around those, old and
// new, and the rest stays as the cache has it (in the damage, 1). 0: all of
// it. A typed letter changes the field and a count under it, not the window.
static uint8_t orbit_ui_frame_part(orbit_shell_t *shell) {
    orbit_ui_state_t *ui = &shell->ui;
    if (!ui->committed || !ui->enabled || !ui->staged_enabled || !ui->ui.ctx || shell->surface.active ||
        ui->cmd_limit_reached || ui->staged_count != ui->cmd_count ||
        ui->ui.select_open_id != 0u || ui->context_open_id != 0u || ui->ui.field_menu_id != 0u) {
        return 0u;
    }
    // Labels are measured in the font the commands before them chose.
    const slsk_font_t *face = ui->ui.label_face;
    uint32_t font_px = ui->ui.font_px;
    sl_ui_set_label_face(&ui->ui, NULL);
    sl_ui_set_font_px(&ui->ui, 0u);
    int64_t d[4] = { 0, 0, 0, 0 };
    uint8_t any = 0u, ok = 1u;
    for (size_t i = 0u; ok && i < ui->cmd_count; i++) {
        const orbit_ui_cmd_t *a = &ui->cmds[i], *b = &ui->staged_cmds[i];
        if (orbit_ui_cmd_same(a, b)) {
            if (b->type == ORBIT_UI_CMD_FONT_SIZE) sl_ui_set_font_px(&ui->ui, b->value);
            else if (b->type == ORBIT_UI_CMD_FACE) sl_ui_set_label_face(&ui->ui, b->text);
            continue;
        }
        int64_t r[2][4];
        if (!orbit_ui_cmd_reach(&ui->ui, a, r[0]) || !orbit_ui_cmd_reach(&ui->ui, b, r[1])) {
            ok = 0u;
            break;
        }
        for (int k = 0; k < 2; k++) {
            if (!any) {
                for (int j = 0; j < 4; j++) d[j] = r[k][j];
                any = 1u;
                continue;
            }
            if (r[k][0] < d[0]) d[0] = r[k][0];
            if (r[k][1] < d[1]) d[1] = r[k][1];
            if (r[k][2] > d[2]) d[2] = r[k][2];
            if (r[k][3] > d[3]) d[3] = r[k][3];
        }
    }
    ui->ui.label_face = face;
    ui->ui.font_px = font_px;
    if (!ok) return 0u;
    if (any) orbit_damage_add(&shell->pixels, d[0], d[1], d[2], d[3]);
    return 1u;
}

static int orbit_ui_handle_line(orbit_shell_t *shell, const char *line) {
    if (!shell || !line) return 0;
    const char *p = line;
    const char *token = "@SLUI";
    size_t pos = 0u;
    uint8_t found = 0u;
    while (p[pos]) {
        size_t i = 0u;
        while (token[i] && p[pos + i] == token[i]) i++;
        if (token[i] == '\0') {
            p = p + pos + i;
            found = 1u;
            break;
        }
        pos++;
    }
    if (!found) return 0;

    if (*p == ':') p++;
    p = orbit_skip_spaces(p);

    const char *cmd_tok = NULL;
    size_t cmd_len = 0u;
    if (!orbit_next_token(&p, &cmd_tok, &cmd_len)) {
        orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "empty_command");
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "HELLO")) {
        uint32_t version = 0u;
        if (!orbit_parse_u32(&p, &version)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_HELLO, "hello_missing_version");
            return 1;
        }
        shell->ui.hello_seen = 1u;
        shell->ui.client_proto_ver = (uint8_t)(version & 0xFFu);
        shell->ui.client_caps_mask = 0u;

        const char *next_tok = NULL;
        size_t next_len = 0u;
        if (orbit_next_token(&p, &next_tok, &next_len) && orbit_token_is(next_tok, next_len, "CAPS")) {
            const char *cap_tok = NULL;
            size_t cap_len = 0u;
            while (orbit_next_token(&p, &cap_tok, &cap_len)) {
                shell->ui.client_caps_mask |= orbit_parse_cap_token(cap_tok, cap_len);
            }
        }

        if (version > ORBIT_SLUI_PROTO_VERSION) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_HELLO, "unsupported_protocol_version");
        }
        orbit_send_host_lang(shell);
        orbit_send_host_hello(shell);
        int active = 0, minimized = 0;
        if (sl_windows_app_state(shell, &active, &minimized)) orbit_send_active(shell, active, minimized);
        // Started to open a file: it goes now, with the hello, so the app
        // reads it before its next frame; the frame already on its way
        // (drawn with the hello, without the file) is not shown.
        if (shell->slot_index < g_orbit_slot_count && g_orbit_cfg[shell->slot_index].open_pending) {
            g_orbit_cfg[shell->slot_index].open_pending = 0u;
            orbit_lend_real(shell, g_orbit_cfg[shell->slot_index].open_file, g_orbit_cfg[shell->slot_index].open_lend);
            orbit_send_ui_event_open_file(shell, g_orbit_cfg[shell->slot_index].open_file);
            shell->open_hold = 2u;
            shell->open_hold_until = peos_time_ns() + ORBIT_OPEN_HOLD_NS;
        }
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "CLEAR")) {
        orbit_ui_clear(shell);
        shell->pixels.quiet_line = 1u;   // staged: what changes is told at COMMIT
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "COMMIT")) {
        orbit_ui_keep_local_text(shell);
        uint8_t part = orbit_ui_frame_part(shell);
        orbit_ui_cmd_release_array(shell->ui.cmds, shell->ui.cmd_count);
        shell->ui.enabled = shell->ui.staged_enabled;
    if (!orbit_ui_cmd_reserve(&shell->ui.cmds, &shell->ui.cmd_cap, shell->ui.staged_count)) {
        orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "command_buffer_alloc_failed");
        orbit_ui_cmd_release_array(shell->ui.staged_cmds, shell->ui.staged_count);
        shell->ui.cmd_count = 0u;
        shell->ui.staged_count = 0u;
        shell->ui.cmd_limit_reached = 0u;
            shell->ui.committed = 1u;
            return 1;
        }
        shell->ui.cmd_count = shell->ui.staged_count;
        if (shell->ui.cmd_count > 0u && shell->ui.cmds && shell->ui.staged_cmds) {
            peos_memcpy(shell->ui.cmds, shell->ui.staged_cmds,
                        shell->ui.cmd_count * sizeof(shell->ui.cmds[0]));
        }
        orbit_ui_cmd_bound(shell->ui.cmds, shell->ui.cmd_count);
        orbit_ui_cmd_clips(shell->ui.cmds, shell->ui.cmd_count);
        {   // a dialog's veil came or went: the window knows before it is drawn
            uint8_t veil = 0u;
            for (size_t k = 0u; k < shell->ui.cmd_count; k++)
                if (shell->ui.cmds[k].type == ORBIT_UI_CMD_VEIL) veil = (uint8_t)shell->ui.cmds[k].value;
            if (veil != shell->ui.veil_drawn) {
                shell->veil_next = veil;
                shell->veil_set = 1u;
            }
        }
        shell->ui.staged_count = 0u;
        shell->ui.cmd_limit_reached = 0u;
        shell->ui.committed = 1u;
        shell->close_answered = 1u;   // alive: a close request is being answered
        if (shell->open_hold) {   // the frame with the file: all of the body, at once
            shell->open_hold--;
            if (!shell->open_hold) shell->body_changed = 1u;
        }
        if (part) shell->pixels.quiet_line = 1u;   // the window in part
        orbit_ui_warn_duplicate_ids(shell);
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "FOCUS")) {
        uint32_t id = 0u;
        if (!orbit_parse_u32(&p, &id)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "focus_missing_id");
            return 1;
        }
        shell->ui.nav_focus_id = id;
        shell->ui.ui.focused_id = id;
        shell->ui.keyboard_nav_active = 1u;
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "HOST")) {
        const char *host_tok = NULL;
        size_t host_len = 0u;
        if (!orbit_next_token(&p, &host_tok, &host_len)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "host_missing_command");
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "RELOAD_DISPLAY")) {
            g_reload_display_requested = 1u;
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "RELOAD_THEME")) {
            g_reload_theme_requested = 1u;
            return 1;
        }
        // The gestures (SLUI SDK 1.0.35, docs/gesture-plan.md phase 5): Settings
        // changed gestures.cfg; or its window takes the gestures drawn while
        // it is in front (GESTURE events) instead of their actions.
        if (orbit_token_is(host_tok, host_len, "RELOAD_GESTURES")) {
            sl_gesture_reload();
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "MANY_WINDOWS")) {   // "HOST MANY_WINDOWS 0|1" (SLUI SDK 1.0.49)
            uint32_t on = 0u;
            if (!orbit_parse_u32(&p, &on)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "many_windows_invalid_args");
                return 1;
            }
            shell->many_windows = on ? 1u : 0u;
            shell->pixels.quiet_line = 1u;
            return 1;
        }
        // "HOST NEW_WINDOW <word> <title>", "HOST CLOSE_WINDOW" (SLUI SDK 1.0.51)
        if (orbit_token_is(host_tok, host_len, "NEW_WINDOW")) {
            const char *wt = NULL;
            size_t wl = 0u;
            shell->pixels.quiet_line = 1u;
            int ok = orbit_next_token(&p, &wt, &wl) && wl && wl < sizeof(g_new_window_word);
            for (size_t i = 0u; ok && i < wl; i++) {
                char c = wt[i];
                ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("-_.:/", c) != NULL;
            }
            const char *no = !ok ? "it asked badly" : !orbit_in_front(shell) ? "not the window in front"
                             : g_new_window_by ? "another one is opening" : NULL;
            if (no) {
                printf("starlight: new window: \"%s\" asked: %s\n", shell->title, no);
                sl_app_host_tell_window(shell, shell->child_pid, 0);
                return 1;
            }
            memcpy(g_new_window_word, wt, wl);
            g_new_window_word[wl] = '\0';
            orbit_copy_unescaped(g_new_window_title, sizeof(g_new_window_title), orbit_skip_spaces(p));
            g_new_window_by = shell;
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "CLOSE_WINDOW")) {
            shell->pixels.quiet_line = 1u;
            shell->close_window_asked = 1u;
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "GESTURE_RECORD")) {
            uint32_t on = 0u;
            if (!orbit_parse_u32(&p, &on)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "gesture_record_invalid_args");
                return 1;
            }
            shell->gesture_record = on ? 1u : 0u;
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "SURFACE")) {
            uint32_t w = 0u, h = 0u;
            if (!orbit_parse_u32(&p, &w) || !orbit_parse_u32(&p, &h)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "surface_invalid_args");
                return 1;
            }
            orbit_pixels_request(shell, w, h);
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "PIXELS_DAMAGE")) {   // only there, if nothing else came
            uint32_t v[4];
            orbit_pixels_t *px = &shell->pixels;
            if (!orbit_parse_u32(&p, &v[0]) || !orbit_parse_u32(&p, &v[1]) || !orbit_parse_u32(&p, &v[2]) ||
                !orbit_parse_u32(&p, &v[3])) {
                return 1;   // where is not known: all of it (not quiet)
            }
            px->quiet_line = 1u;
            if (v[2] == 0u || v[3] == 0u) return 1;
            orbit_damage_add(px, (int64_t)v[0], (int64_t)v[1], (int64_t)v[0] + v[2], (int64_t)v[1] + v[3]);
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "FULLSCREEN")) {   // the window over all the screen (SLUI SDK 1.0.36)
            uint32_t on = 0u;
            if (!orbit_parse_u32(&p, &on)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "fullscreen_invalid_args");
                return 1;
            }
            sl_ctx_t *fctx = shell->ui.ui.ctx;
            app_instance_t *app = shell->slot_index < g_orbit_slot_count ? g_orbit_app[shell->slot_index] : NULL;
            int done = fctx && app && sl_windows_set_fullscreen(fctx, app, on ? 1 : 0);
            sl_app_host_send_fullscreen(shell, done && on ? 1 : 0);   // what it is now
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "CURSOR")) {   // the pointer over the app's pixels
            uint32_t kind = 0u;
            if (!orbit_parse_u32(&p, &kind)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "cursor_invalid_args");
                return 1;
            }
            uint8_t was = shell->pixels.cursor;
            shell->pixels.cursor = (uint8_t)(kind <= 4u ? kind : 0u);   // 3: none (SLUI SDK 1.0.15); 4: held (1.0.50)
            if (shell->pixels.cursor != was) {   // in the log: which pointer a game asks for, when
                static const char *const k_names[5] = { "arrow\n", "hand\n", "text\n", "none\n", "held\n" };
                peos_puts("starlight: an app's pointer over its pixels: ");
                peos_puts(k_names[shell->pixels.cursor]);
            }
            shell->pixels.quiet_line = 1u;   // the pointer, not the window
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "CLIPBOARD_PART") || orbit_token_is(host_tok, host_len, "CLIPBOARD_COPY")) {
            if (p && *p == ' ') p++;   // one space after the word; the text may begin with more
            shell->pixels.quiet_line = 1u;
            orbit_clip_append(shell, p);
            if (orbit_token_is(host_tok, host_len, "CLIPBOARD_COPY")) {
                (void)sl_clipboard_set_text(shell->clip ? shell->clip : "", shell->clip_len);
                sl_ctx_t *ctx = shell->ui.ui.ctx;
                if (ctx && shell->clip_len) {   // the copy's feedback, where the pointer is
                    sl_clipboard_notify_copy(ctx, shell->clip, shell->clip_len, (int32_t)ctx->cursor_x,
                                             (int32_t)ctx->cursor_y, (int32_t)ctx->cursor_x, (int32_t)ctx->cursor_y);
                }
                shell->clip_len = 0u;
            }
            return 1;
        }
        // A picture copied or pasted, what the clipboard holds (SLUI SDK
        // 1.0.45, clip_share.c).
        if (orbit_token_is(host_tok, host_len, "CLIPBOARD_IMAGE")) {
            uint32_t v[3];
            for (uint32_t i = 0u; i < 3u; i++) {
                if (!orbit_parse_u32(&p, &v[i])) {
                    orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "clipboard_image_invalid_args");
                    return 1;
                }
            }
            char name[SL_CLIPBOARD_NAME_MAX];
            shell->pixels.quiet_line = 1u;
            orbit_copy_unescaped(name, sizeof(name), p && *p == ' ' ? p + 1 : p);
            sl_clip_share_begin(shell, v[0], v[1], v[2], name);
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "CLIPBOARD_IMAGE_DONE")) {
            uint32_t token = 0u, ok = 0u;
            if (!orbit_parse_u32(&p, &token) || !orbit_parse_u32(&p, &ok)) return 1;
            sl_clip_share_done(g_host_ctx, shell, token, ok);
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "CLIPBOARD_PICTURE_DONE")) {
            uint32_t id = 0u;
            shell->pixels.quiet_line = 1u;
            if (orbit_parse_u32(&p, &id)) sl_clip_share_sent(shell, id);
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "CLIPBOARD_WATCH")) {
            uint32_t on = 0u;
            shell->pixels.quiet_line = 1u;
            if (orbit_parse_u32(&p, &on)) sl_clip_share_watch(shell, on ? 1 : 0);
            return 1;
        }
        // CLIPBOARD_MANAGER (SLUI SDK 1.0.14): the clipboard manager opens; the
        // item chosen comes back as Caps+S (a CLIPCMD paste, or a field's paste).
        if (orbit_token_is(host_tok, host_len, "CLIPBOARD_MANAGER")) {
            sl_clipboard_open_manager_then_paste();
            return 1;
        }
        // The game controllers (SLUI SDK 1.0.33, gamepad.c): "HOST GAMEPAD 0|1",
        // "HOST GAMEPAD_RUMBLE slot low high lt rt ms".
        if (orbit_token_is(host_tok, host_len, "GAMEPAD")) {
            uint32_t on = 0u;
            if (!orbit_parse_u32(&p, &on)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "gamepad_invalid_args");
                return 1;
            }
            shell->pixels.quiet_line = 1u;
            sl_gamepad_app_listen(shell, on ? 1 : 0);
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "GAMEPAD_RUMBLE")) {
            uint32_t v[6];
            for (uint32_t i = 0u; i < 6u; i++) {
                if (!orbit_parse_u32(&p, &v[i])) {
                    orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "gamepad_rumble_invalid_args");
                    return 1;
                }
            }
            shell->pixels.quiet_line = 1u;
            sl_gamepad_app_rumble(shell, v[0], v[1], v[2], v[3], v[4], v[5]);
            return 1;
        }
        // Screen capture (SLUI SDK 1.0.34, capture.c): "HOST CAPTURE_LIST tw th",
        // "HOST CAPTURE_START source fps max_w max_h", "HOST CAPTURE_STOP",
        // "HOST CAPTURE_ACK". Only for a process that holds "screen.capture"
        // (the first capability Starlight checks itself); else "@SLUI HOST
        // CAPTURE_DENIED <verb>".
        if (host_len > 8u && orbit_token_is(host_tok, 8u, "CAPTURE_")) {
            shell->pixels.quiet_line = 1u;
            const char *verb = host_tok + 8;
            size_t verb_len = host_len - 8u;
            peos_cap_mask_t held = 0u;
            if (shell->child_pid <= 0 || peos_cap_query((uint64_t)shell->child_pid, &held) != 0 ||
                !(held & PEOS_CAP_SCREEN_CAPTURE)) {
                char msg[64];
                int n = snprintf(msg, sizeof(msg), "@SLUI HOST CAPTURE_DENIED %.*s\n", (int)(verb_len < 16u ? verb_len : 16u),
                                 verb);
                printf("starlight: capture refused to \"%s\": no screen.capture\n", shell->title);
                if (n > 0 && (size_t)n < sizeof(msg)) sl_app_host_line(shell, msg, (size_t)n);
                return 1;
            }
            uint32_t v[4] = { 0u, 0u, 0u, 0u };
            if (orbit_token_is(verb, verb_len, "LIST")) {
                if (!orbit_parse_u32(&p, &v[0]) || !orbit_parse_u32(&p, &v[1])) {
                    orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "capture_list_invalid_args");
                    return 1;
                }
                sl_capture_list(g_host_ctx, shell, v[0], v[1]);
            } else if (orbit_token_is(verb, verb_len, "START")) {
                for (uint32_t i = 0u; i < 4u; i++) {
                    if (!orbit_parse_u32(&p, &v[i])) {
                        orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "capture_start_invalid_args");
                        return 1;
                    }
                }
                sl_capture_start(g_host_ctx, shell, v[0], v[1], v[2], v[3]);
            } else if (orbit_token_is(verb, verb_len, "STOP")) {
                sl_capture_stop(shell);
            } else if (orbit_token_is(verb, verb_len, "ACK")) {
                sl_capture_ack(shell);
            } else {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "capture_unknown_verb");
            }
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "CLIPBOARD_GET") || orbit_token_is(host_tok, host_len, "CLIPBOARD_GET_ANY")) {
            shell->pixels.quiet_line = 1u;
            int given = orbit_clipboard_allowed(shell);
            if (given && sl_clipboard_kind() == SL_CLIPBOARD_IMAGE) {
                if (orbit_token_is(host_tok, host_len, "CLIPBOARD_GET_ANY")) {
                    sl_clip_share_send(g_host_ctx, shell);
                    return 1;
                }
                sl_clipboard_notify_text_only(g_host_ctx);   // and an empty text
            }
            orbit_send_ui_event_clipboard(shell, given);
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "OPEN_APP")) {
            char tmp[sizeof(g_open_app_bundle_path)];
            p = orbit_skip_spaces(p);
            if (!p || p[0] == '\0') {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "open_app_missing_path");
                return 1;
            }
            orbit_copy_unescaped(tmp, sizeof(tmp), p);
            if (tmp[0] == '\0') {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "open_app_empty_path");
                return 1;
            }
            orbit_copy_str(g_open_app_bundle_path, sizeof(g_open_app_bundle_path), tmp);
            g_open_app_file[0] = '\0';
            g_open_app_by = shell;
            g_open_app_requested = 1u;
            return 1;
        }
        // OPEN_FILE <bundle> <file> (SLUI SDK 1.0.12): both escaped, the
        // bundle's spaces as "\\ ", so its first plain space parts them. The
        // app is opened, and told the file when ready.
        if (orbit_token_is(host_tok, host_len, "TEXT_SELECT")) {   // "HOST TEXT_SELECT id start end" (SLUI SDK 1.0.19)
            uint32_t id = 0u, a = 0u, b = 0u;
            if (!orbit_parse_u32(&p, &id) || !orbit_parse_u32(&p, &a) || !orbit_parse_u32(&p, &b)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "text_select_invalid_args");
                return 1;
            }
            shell->ui.ui.text_area_select_id = id;
            shell->ui.ui.text_area_select_start = a < b ? a : b;
            shell->ui.ui.text_area_select_end = a < b ? b : a;
            shell->body_changed = 1u;
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "CONTEXT_OPEN")) {   // "HOST CONTEXT_OPEN id x y" (SLUI SDK 1.0.44)
            uint32_t id = 0u, x = 0u, y = 0u;
            if (!orbit_parse_u32(&p, &id) || !orbit_parse_u32(&p, &x) || !orbit_parse_u32(&p, &y)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "context_open_invalid_args");
                return 1;
            }
            shell->ui.context_ask_id = id;
            shell->ui.context_ask_x = x;
            shell->ui.context_ask_y = y;
            shell->body_changed = 1u;
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "DRAG_FILE")) {   // "HOST DRAG_FILE <path>" (SLUI SDK 1.0.21)
            char path[PEOS_PATH_MAX];
            p = orbit_skip_spaces(p);
            orbit_copy_unescaped(path, sizeof(path), p ? p : "");
            shell->pixels.quiet_line = 1u;
            sl_file_drag_add(shell, path);
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "DRAG_ROWS")) {   // "HOST DRAG_ROWS first count" (1.0.22)
            uint32_t first = 0u, count = 0u;
            if (!orbit_parse_u32(&p, &first) || !orbit_parse_u32(&p, &count)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "drag_rows_invalid_args");
                return 1;
            }
            shell->drag_first = first;
            shell->drag_count = count;
            shell->pixels.quiet_line = 1u;
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "MINIMIZE")) {   // "HOST MINIMIZE" (SLUI SDK 1.0.23)
            shell->minimize_asked = 1u;
            shell->close_answered = 1u;   // an answer to a CLOSE_REQUEST too
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "WIDGET_OPENS")) {   // SLUI SDK 1.0.46
            p = orbit_skip_spaces(p);
            orbit_copy_unescaped(shell->widget_opens, sizeof(shell->widget_opens), p ? p : "");
            shell->pixels.quiet_line = 1u;
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "CLOSE_GUARD")) {   // "HOST CLOSE_GUARD 0|1"
            uint32_t on = 0u;
            if (!orbit_parse_u32(&p, &on)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "close_guard_invalid_args");
                return 1;
            }
            shell->close_guard = on ? 1u : 0u;
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "RECENT_DIR")) {   // "HOST RECENT_DIR <dir>" (SLUI SDK 1.0.24)
            char dir[PEOS_PATH_MAX];
            orbit_copy_unescaped(dir, sizeof(dir), orbit_skip_spaces(p));
            if (dir[0] == '/' && shell->bundle_dir[0]) orbit_recent_dir_add(shell->bundle_dir, dir);
            return 1;
        }
        // A folder (or a file) of the user's for the app (SLUI SDK 1.0.48,
        // pick.c): "PICK_FOLDER r|rw <start>", "PICK_FILE r|rw <exts> <start>".
        // Only from the window in front, just after the user acted there. The
        // answer always comes: EVENT GRANTED.
        if (orbit_token_is(host_tok, host_len, "PICK_FOLDER") || orbit_token_is(host_tok, host_len, "PICK_FILE")) {
            int files = orbit_token_is(host_tok, host_len, "PICK_FILE");
            const char *rt = NULL, *et = NULL;
            size_t rl = 0u, el = 0u;
            char exts[96] = "*", raw[96], start[PEOS_PATH_MAX];
            shell->pixels.quiet_line = 1u;
            int ok = orbit_next_token(&p, &rt, &rl) && (orbit_token_is(rt, rl, "r") || orbit_token_is(rt, rl, "rw"));
            if (ok && files) {
                et = orbit_skip_spaces(p);
                while (et && et[el] && et[el] != ' ') el += et[el] == '\\' && et[el + 1u] ? 2u : 1u;
                ok = el && el < sizeof(raw);
                if (ok) {
                    memcpy(raw, et, el);
                    raw[el] = '\0';
                    orbit_copy_unescaped(exts, sizeof(exts), raw);
                    p = et + el;
                }
            }
            if (ok) orbit_copy_unescaped(start, sizeof(start), orbit_skip_spaces(p));
            const char *no = !ok ? "it asked badly" : !orbit_in_front(shell) ? "not the window in front"
                             : !orbit_just_used(shell) ? "the user did nothing there" : sl_pick_busy() ? "one is open already" : NULL;
            if (no) {
                printf("starlight: pick: \"%s\" asked: %s\n", shell->title, no);
                sl_app_host_granted(shell, 0u, "");
                return 1;
            }
            sl_pick_ask(g_host_ctx, shell, files, orbit_token_is(rt, rl, "rw") ? PEOS_PATH_RIGHTS_ALL : PEOS_PATH_READ, exts, start);
            return 1;
        }
        // What is chosen in that window: only from the program Starlight hosts there.
        if (orbit_token_is(host_tok, host_len, "PICK_AT") && sl_pick_hosts(shell)) {
            char at[PEOS_PATH_MAX];
            shell->pixels.quiet_line = 1u;
            orbit_copy_unescaped(at, sizeof(at), p && *p == ' ' ? p + 1 : p ? p : "");
            sl_pick_at(g_host_ctx, at);
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "OPEN_FILE")) {
            p = orbit_skip_spaces(p);
            const char *sep = NULL;
            for (const char *q = p; q && *q; q++) {
                if (*q == '\\' && q[1]) {
                    q++;
                    continue;
                }
                if (*q == ' ') {
                    sep = q;
                    break;
                }
            }
            if (!sep || sep == p || sep[1] == '\0' || (size_t)(sep - p) >= sizeof(g_open_app_bundle_path)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "open_file_invalid_args");
                return 1;
            }
            char bundle[sizeof(g_open_app_bundle_path)];
            memcpy(bundle, p, (size_t)(sep - p));
            bundle[sep - p] = '\0';
            // Both whole before either is kept: a request already waiting
            // must not end up with this one's bundle and its own file.
            char path[sizeof(g_open_app_bundle_path)], file[sizeof(g_open_app_file)];
            orbit_copy_unescaped(path, sizeof(path), bundle);
            orbit_copy_unescaped(file, sizeof(file), sep + 1);
            if (path[0] == '\0' || file[0] == '\0') {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "open_file_empty");
                return 1;
            }
            orbit_copy_str(g_open_app_bundle_path, sizeof(g_open_app_bundle_path), path);
            orbit_copy_str(g_open_app_file, sizeof(g_open_app_file), file);
            printf("starlight: open %s with %s\n", g_open_app_file, g_open_app_bundle_path);
            g_open_app_by = shell;
            g_open_app_requested = 1u;
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "THEME_ACCENTA")) {
            uint32_t rv = 0u, gv = 0u, bv = 0u, av = 0u;
            if (!orbit_parse_u32(&p, &rv) || !orbit_parse_u32(&p, &gv) || !orbit_parse_u32(&p, &bv) || !orbit_parse_u32(&p, &av)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "theme_accenta_invalid_args");
                return 1;
            }
            orbit_theme_override_set_accent(shell, orbit_u8_clamp(rv), orbit_u8_clamp(gv), orbit_u8_clamp(bv), orbit_u8_clamp(av));
            return 1;
        }
        if (orbit_token_is(host_tok, host_len, "THEME_RESET")) {
            shell->ui.theme_override_enabled = 0u;
            shell->ui.ui.theme_initialized = 0u;
            return 1;
        }
        orbit_send_ui_error(shell, ORBIT_SLUI_ERR_UNKNOWN_CMD, "unknown_host_command");
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "LABEL")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_LABEL);
        if (!cmd) return 1;
        uint32_t rv = 0u, gv = 0u, bv = 0u;
        if (!orbit_parse_u32(&p, &cmd->x) || !orbit_parse_u32(&p, &cmd->y) ||
            !orbit_parse_u32(&p, &rv) || !orbit_parse_u32(&p, &gv) || !orbit_parse_u32(&p, &bv)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_LABEL, "label_invalid_args");
            return 1;
        }
        cmd->r = (uint8_t)(rv & 0xFFu);
        cmd->g = (uint8_t)(gv & 0xFFu);
        cmd->b = (uint8_t)(bv & 0xFFu);
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "label_text_alloc_failed");
            return 1;
        }
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "FONT_SIZE")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_FONT_SIZE);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->value)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_FONT, "font_size_invalid_args");
            return 1;
        }
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "LABELT")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_LABEL_THEME);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->x) || !orbit_parse_u32(&p, &cmd->y) ||
            !orbit_parse_u32(&p, &cmd->value)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_LABEL, "labelt_invalid_args");
            return 1;
        }
        if (cmd->value >= SL_UI_COLOR_COUNT) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_LABEL, "labelt_invalid_token");
            return 1;
        }
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "labelt_text_alloc_failed");
            return 1;
        }
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "BUTTON") || orbit_token_is(cmd_tok, cmd_len, "BUTTONX") ||
        orbit_token_is(cmd_tok, cmd_len, "BUTTONP")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_BUTTON);
        if (!cmd) return 1;
        cmd->primary = orbit_token_is(cmd_tok, cmd_len, "BUTTONP") ? 1u : 0u;
        uint8_t with_state = (orbit_token_is(cmd_tok, cmd_len, "BUTTONX") || cmd->primary) ? 1u : 0u;
        if (!orbit_parse_u32(&p, &cmd->id) || !orbit_parse_u32(&p, &cmd->x) ||
            !orbit_parse_u32(&p, &cmd->y) || !orbit_parse_u32(&p, &cmd->w) ||
            !orbit_parse_u32(&p, &cmd->h)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_BUTTON, "button_invalid_args");
            return 1;
        }
        if (with_state) {
            uint32_t enabled = 1u;
            if (!orbit_parse_u32(&p, &enabled)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_BUTTON, "button_invalid_enabled");
                return 1;
            }
            cmd->enabled = enabled ? 1u : 0u;
            // BUTTONP with 2 (SLUI SDK 1.0.23, slui_button_neon): the lit key, neon;
            // with 3 (SLUI SDK 1.0.38, slui_link): a link, accent text
            if (cmd->primary && (enabled == 2u || enabled == 3u)) cmd->primary = (uint8_t)enabled;
        }
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "button_text_alloc_failed");
            return 1;
        }
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "TAB")) {   // SLUI SDK 1.0.30: a tab (slui_tab)
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_TAB);
        if (!cmd) return 1;
        uint32_t current = 0u, enabled = 1u;
        if (!orbit_parse_u32(&p, &cmd->id) || !orbit_parse_u32(&p, &cmd->value) || !orbit_parse_u32(&p, &cmd->x) ||
            !orbit_parse_u32(&p, &cmd->y) || !orbit_parse_u32(&p, &cmd->w) || !orbit_parse_u32(&p, &cmd->h) ||
            !orbit_parse_u32(&p, &current) || !orbit_parse_u32(&p, &enabled)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_BUTTON, "tab_invalid_args");
            return 1;
        }
        cmd->primary = current ? 1u : 0u;
        cmd->enabled = enabled ? 1u : 0u;
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "tab_text_alloc_failed");
            return 1;
        }
        return 1;
    }

    // SLUI SDK 1.0.31: an item of a menu's panel (slui_menu_item): a row, a
    // tile, a round button, a danger row, a switch, the bar's open button.
    if (orbit_token_is(cmd_tok, cmd_len, "MENU_ITEM")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_MENU_ITEM);
        if (!cmd) return 1;
        uint32_t enabled = 1u;
        if (!orbit_parse_u32(&p, &cmd->id) || !orbit_parse_u32(&p, &cmd->min_v) || !orbit_parse_u32(&p, &cmd->x) ||
            !orbit_parse_u32(&p, &cmd->y) || !orbit_parse_u32(&p, &cmd->w) || !orbit_parse_u32(&p, &cmd->h) ||
            !orbit_parse_u32(&p, &cmd->max_v) || !orbit_parse_u32(&p, &enabled) || cmd->min_v > SL_UI_MENU_OPEN) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_BUTTON, "menu_item_invalid_args");
            cmd->type = ORBIT_UI_CMD_NONE;
            return 1;
        }
        cmd->enabled = enabled ? 1u : 0u;
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "menu_item_text_alloc_failed");
            return 1;
        }
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "SLIDER") || orbit_token_is(cmd_tok, cmd_len, "SLIDERX")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_SLIDER);
        if (!cmd) return 1;
        uint8_t with_state = orbit_token_is(cmd_tok, cmd_len, "SLIDERX") ? 1u : 0u;
        if (!orbit_parse_u32(&p, &cmd->id) || !orbit_parse_u32(&p, &cmd->x) ||
            !orbit_parse_u32(&p, &cmd->y) || !orbit_parse_u32(&p, &cmd->w) ||
            !orbit_parse_u32(&p, &cmd->min_v) || !orbit_parse_u32(&p, &cmd->max_v) ||
            !orbit_parse_u32(&p, &cmd->value)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_SLIDER, "slider_invalid_args");
            return 1;
        }
        if (with_state) {
            uint32_t enabled = 1u;
            if (!orbit_parse_u32(&p, &enabled)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_SLIDER, "slider_invalid_enabled");
                return 1;
            }
            cmd->enabled = enabled ? 1u : 0u;
        }
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "TOGGLE") || orbit_token_is(cmd_tok, cmd_len, "TOGGLEX")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_TOGGLE);
        if (!cmd) return 1;
        uint8_t with_state = orbit_token_is(cmd_tok, cmd_len, "TOGGLEX") ? 1u : 0u;
        if (!orbit_parse_u32(&p, &cmd->id) || !orbit_parse_u32(&p, &cmd->x) ||
            !orbit_parse_u32(&p, &cmd->y) || !orbit_parse_u32(&p, &cmd->w) ||
            !orbit_parse_u32(&p, &cmd->h) || !orbit_parse_u32(&p, &cmd->value)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_TOGGLE, "toggle_invalid_args");
            return 1;
        }
        cmd->value = cmd->value ? 1u : 0u;
        if (with_state) {
            uint32_t enabled = 1u;
            if (!orbit_parse_u32(&p, &enabled)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_TOGGLE, "toggle_invalid_enabled");
                return 1;
            }
            cmd->enabled = enabled ? 1u : 0u;
        }
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "toggle_text_alloc_failed");
            return 1;
        }
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "SELECT") || orbit_token_is(cmd_tok, cmd_len, "SELECTX")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_SELECT);
        if (!cmd) return 1;
        uint8_t with_state = orbit_token_is(cmd_tok, cmd_len, "SELECTX") ? 1u : 0u;
        if (!orbit_parse_u32(&p, &cmd->id) || !orbit_parse_u32(&p, &cmd->x) ||
            !orbit_parse_u32(&p, &cmd->y) || !orbit_parse_u32(&p, &cmd->w) ||
            !orbit_parse_u32(&p, &cmd->h) || !orbit_parse_u32(&p, &cmd->min_v) ||
            !orbit_parse_u32(&p, &cmd->value)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_SELECT, "select_invalid_args");
            return 1;
        }
        if (cmd->min_v == 0u) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_SELECT, "select_empty_options");
            return 1;
        }
        if (cmd->value >= cmd->min_v) cmd->value = 0u;
        if (with_state) {
            uint32_t enabled = 1u;
            if (!orbit_parse_u32(&p, &enabled)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_SELECT, "select_invalid_enabled");
                return 1;
            }
            cmd->enabled = enabled ? 1u : 0u;
        }
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "select_text_alloc_failed");
            return 1;
        }
        if (!cmd->text || cmd->text[0] == '\0') {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_SELECT, "select_missing_options");
        }
        return 1;
    }

    // LABELA x y align r g b text / LABELAT x y align token text: a label
    // aligned on x (0 left, 1 centre, 2 right). LABELW x y w align r g b text
    // / LABELWT x y w align token text (SLUI SDK 1.0.40, slui_label_in): in
    // the box x .. x + w, cut with "..." where it does not fit (the font is
    // Starlight's to measure, the app cannot: phase 17 of
    // docs/skin-colors-plan.md, a wider font of a theme).
    if (orbit_token_is(cmd_tok, cmd_len, "LABELA") || orbit_token_is(cmd_tok, cmd_len, "LABELAT") ||
        orbit_token_is(cmd_tok, cmd_len, "LABELW") || orbit_token_is(cmd_tok, cmd_len, "LABELWT")) {
        uint8_t themed = orbit_token_is(cmd_tok, cmd_len, "LABELAT") || orbit_token_is(cmd_tok, cmd_len, "LABELWT");
        uint8_t boxed = orbit_token_is(cmd_tok, cmd_len, "LABELW") || orbit_token_is(cmd_tok, cmd_len, "LABELWT");
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, themed ? ORBIT_UI_CMD_LABEL_THEME : ORBIT_UI_CMD_LABEL);
        if (!cmd) return 1;
        uint32_t align = 0u, rv = 0u, gv = 0u, bv = 0u;
        int ok = orbit_parse_u32(&p, &cmd->x) && orbit_parse_u32(&p, &cmd->y) &&
                 (!boxed || (orbit_parse_u32(&p, &cmd->w) && cmd->w > 0u)) && orbit_parse_u32(&p, &align);
        if (ok && themed) ok = orbit_parse_u32(&p, &cmd->value) && cmd->value < SL_UI_COLOR_COUNT;
        if (ok && !themed) ok = orbit_parse_u32(&p, &rv) && orbit_parse_u32(&p, &gv) && orbit_parse_u32(&p, &bv);
        if (!ok || align > 2u) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_LABEL, "labela_invalid_args");
            cmd->type = ORBIT_UI_CMD_NONE;
            return 1;
        }
        cmd->align = (uint8_t)align;
        cmd->r = (uint8_t)rv;
        cmd->g = (uint8_t)gv;
        cmd->b = (uint8_t)bv;
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "labela_text_alloc_failed");
            return 1;
        }
        return 1;
    }

    // SURF kind x y w h r: a soft surface (raised, raised lit, inset, flat,
    // night, night lit, neon, night flat).
    if (orbit_token_is(cmd_tok, cmd_len, "SURF")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_SURF);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->value) || !orbit_parse_u32(&p, &cmd->x) ||
            !orbit_parse_u32(&p, &cmd->y) || !orbit_parse_u32(&p, &cmd->w) ||
            !orbit_parse_u32(&p, &cmd->h) || !orbit_parse_u32(&p, &cmd->min_v) || cmd->value > SL_UI_SURF_DARK) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_LABEL, "surf_invalid_args");
            cmd->type = ORBIT_UI_CMD_NONE;
        }
        return 1;
    }

    // FACE name: labels after it in that font of the skin ("-" for the default).
    if (orbit_token_is(cmd_tok, cmd_len, "FACE")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_FACE);
        if (!cmd) return 1;
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, (p[0] == '-' && (p[1] == '\0' || p[1] == '\n')) ? "" : p)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "face_alloc_failed");
        }
        return 1;
    }

    // VEIL alpha: a modal dialog's veil, over the whole window (its title bar
    // too, which the app cannot draw on); what comes after it is on top.
    if (orbit_token_is(cmd_tok, cmd_len, "VEIL")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_VEIL);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->value) || cmd->value > 255u) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_LABEL, "veil_invalid_args");
            cmd->type = ORBIT_UI_CMD_NONE;
        }
        return 1;
    }

    // PIXELS x y w h sx sy: the app's surface (orbit_pixels_t)
    if (orbit_token_is(cmd_tok, cmd_len, "PIXELS")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_PIXELS);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->x) || !orbit_parse_u32(&p, &cmd->y) ||
            !orbit_parse_u32(&p, &cmd->w) || !orbit_parse_u32(&p, &cmd->h) ||
            !orbit_parse_u32(&p, &cmd->min_v) || !orbit_parse_u32(&p, &cmd->max_v)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "pixels_invalid_args");
            cmd->type = ORBIT_UI_CMD_NONE;
            return 1;
        }
        // a 7th word 1: the pixels have alpha, premultiplied (SLUI SDK 1.0.41)
        uint32_t alpha = 0u;
        cmd->align = (orbit_parse_u32(&p, &alpha) && alpha == 1u) ? 1u : 0u;
        return 1;
    }

    // RING x y size thick permille tr tg tb fr fg fb
    if (orbit_token_is(cmd_tok, cmd_len, "RING")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_RING);
        if (!cmd) return 1;
        uint32_t c[6] = { 0u };
        int ok = orbit_parse_u32(&p, &cmd->x) && orbit_parse_u32(&p, &cmd->y) &&
                 orbit_parse_u32(&p, &cmd->w) && orbit_parse_u32(&p, &cmd->min_v) &&
                 orbit_parse_u32(&p, &cmd->value);
        for (int i = 0; ok && i < 6; i++) ok = orbit_parse_u32(&p, &c[i]);
        if (!ok) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_LABEL, "ring_invalid_args");
            cmd->type = ORBIT_UI_CMD_NONE;
            return 1;
        }
        cmd->h = cmd->w;
        for (int i = 0; i < 3; i++) {
            cmd->grad[0][i] = (uint8_t)c[i];
            cmd->grad[1][i] = (uint8_t)c[3 + i];
        }
        return 1;
    }

    // GESTURE x y w h style r g b shape: a gesture's drawing (peos/gesture.h's text).
    if (orbit_token_is(cmd_tok, cmd_len, "GESTURE")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_GESTURE);
        if (!cmd) return 1;
        uint32_t c[3] = { 0u };
        int ok = orbit_parse_u32(&p, &cmd->x) && orbit_parse_u32(&p, &cmd->y) && orbit_parse_u32(&p, &cmd->w) &&
                 orbit_parse_u32(&p, &cmd->h) && orbit_parse_u32(&p, &cmd->value);
        for (int i = 0; ok && i < 3; i++) ok = orbit_parse_u32(&p, &c[i]);
        if (!ok) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_LABEL, "gesture_invalid_args");
            cmd->type = ORBIT_UI_CMD_NONE;
            return 1;
        }
        for (int i = 0; i < 3; i++) cmd->grad[0][i] = (uint8_t)c[i];
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "gesture_alloc_failed");
        }
        return 1;
    }

    // GRAPH x y w h lr lg lb fr fg fb fa v1 v2 ...: values 0..1000.
    if (orbit_token_is(cmd_tok, cmd_len, "GRAPH")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_GRAPH);
        if (!cmd) return 1;
        uint32_t c[7] = { 0u };
        int ok = orbit_parse_u32(&p, &cmd->x) && orbit_parse_u32(&p, &cmd->y) &&
                 orbit_parse_u32(&p, &cmd->w) && orbit_parse_u32(&p, &cmd->h);
        for (int i = 0; ok && i < 7; i++) ok = orbit_parse_u32(&p, &c[i]);
        if (!ok) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_LABEL, "graph_invalid_args");
            cmd->type = ORBIT_UI_CMD_NONE;
            return 1;
        }
        for (int i = 0; i < 3; i++) cmd->grad[0][i] = (uint8_t)c[i];
        for (int i = 0; i < 4; i++) cmd->grad[1][i] = (uint8_t)c[3 + i];
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "graph_alloc_failed");
        }
        return 1;
    }

    // SWATCH id x y size r g b chosen enabled: answered with BUTTON events.
    if (orbit_token_is(cmd_tok, cmd_len, "SWATCH")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_SWATCH);
        if (!cmd) return 1;
        uint32_t r = 0u, g = 0u, b = 0u, enabled = 1u;
        if (!orbit_parse_u32(&p, &cmd->id) || !orbit_parse_u32(&p, &cmd->x) ||
            !orbit_parse_u32(&p, &cmd->y) || !orbit_parse_u32(&p, &cmd->w) ||
            !orbit_parse_u32(&p, &r) || !orbit_parse_u32(&p, &g) || !orbit_parse_u32(&p, &b) ||
            !orbit_parse_u32(&p, &cmd->value) || !orbit_parse_u32(&p, &enabled)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_BUTTON, "swatch_invalid_args");
            cmd->type = ORBIT_UI_CMD_NONE;
            return 1;
        }
        cmd->h = cmd->w;
        cmd->r = (uint8_t)r;
        cmd->g = (uint8_t)g;
        cmd->b = (uint8_t)b;
        cmd->enabled = enabled ? 1u : 0u;
        return 1;
    }

    // SEGMENT id x y w h count selected enabled A|B|C: answered with SELECT events.
    if (orbit_token_is(cmd_tok, cmd_len, "SEGMENT")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_SEGMENT);
        if (!cmd) return 1;
        uint32_t enabled = 1u;
        if (!orbit_parse_u32(&p, &cmd->id) || !orbit_parse_u32(&p, &cmd->x) ||
            !orbit_parse_u32(&p, &cmd->y) || !orbit_parse_u32(&p, &cmd->w) ||
            !orbit_parse_u32(&p, &cmd->h) || !orbit_parse_u32(&p, &cmd->min_v) ||
            !orbit_parse_u32(&p, &cmd->value) || !orbit_parse_u32(&p, &enabled) || cmd->min_v == 0u) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_SELECT, "segment_invalid_args");
            cmd->type = ORBIT_UI_CMD_NONE;
            return 1;
        }
        if (cmd->value >= cmd->min_v) cmd->value = 0u;
        cmd->enabled = enabled ? 1u : 0u;
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "segment_text_alloc_failed");
            return 1;
        }
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "CONTEXT_MENU") || orbit_token_is(cmd_tok, cmd_len, "CONTEXT_MENUX")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_CONTEXT_MENU);
        if (!cmd) return 1;
        uint8_t with_state = orbit_token_is(cmd_tok, cmd_len, "CONTEXT_MENUX") ? 1u : 0u;
        if (!orbit_parse_u32(&p, &cmd->id) || !orbit_parse_u32(&p, &cmd->x) ||
            !orbit_parse_u32(&p, &cmd->y) || !orbit_parse_u32(&p, &cmd->w) ||
            !orbit_parse_u32(&p, &cmd->h) || !orbit_parse_u32(&p, &cmd->min_v)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CONTEXT, "context_menu_invalid_args");
            return 1;
        }
        if (cmd->min_v == 0u) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CONTEXT, "context_menu_empty_options");
            return 1;
        }
        if (with_state) {
            uint32_t enabled = 1u;
            if (!orbit_parse_u32(&p, &enabled)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CONTEXT, "context_menu_invalid_enabled");
                return 1;
            }
            cmd->enabled = enabled ? 1u : 0u;
        }
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "context_menu_text_alloc_failed");
            return 1;
        }
        if (!cmd->text || cmd->text[0] == '\0') {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CONTEXT, "context_menu_missing_options");
        }
        return 1;
    }

    // TEXT_MENU field options (SLUI SDK 1.0.14): the app's own options at the
    // end of a text field's menu, "a|b" ("~" first: off).
    if (orbit_token_is(cmd_tok, cmd_len, "TEXT_SECRET")) {   // SLUI SDK 1.0.16: a password field
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_TEXT_SECRET);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->value)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_TEXT_INPUT, "text_secret_invalid_args");
            return 1;
        }
        cmd->id = 0u;
        return 1;
    }
    // A text area's extras and marks (SLUI SDK 1.0.19, Voyager): said every
    // frame, after the area, as TEXT_HINT.
    if (orbit_token_is(cmd_tok, cmd_len, "TEXT_OPTS")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_TEXT_OPTS);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->value) || !orbit_parse_u32(&p, &cmd->x)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "text_opts_invalid_args");
            return 1;
        }
        cmd->id = 0u;
        return 1;
    }
    if (orbit_token_is(cmd_tok, cmd_len, "TEXT_MARKS")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_TEXT_MARKS);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->value)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "text_marks_invalid_args");
            return 1;
        }
        cmd->id = 0u;
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "text_marks_alloc_failed");
        return 1;
    }
    if (orbit_token_is(cmd_tok, cmd_len, "TOOLTIP")) {   // SLUI SDK 1.0.18
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_TOOLTIP);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->value)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "tooltip_invalid_args");
            return 1;
        }
        cmd->id = 0u;
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "tooltip_alloc_failed");
        return 1;
    }
    if (orbit_token_is(cmd_tok, cmd_len, "TIP_ZONE")) {   // "TIP_ZONE x y w h text" (SLUI SDK 1.0.25)
        // keyed by its place among the frame's zones: the same button the
        // same key from one frame to the next
        uint32_t n = 0u;
        for (size_t i = 0u; i < shell->ui.staged_count; i++)
            if (shell->ui.staged_cmds[i].type == ORBIT_UI_CMD_TIP_ZONE) n++;
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_TIP_ZONE);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->x) || !orbit_parse_u32(&p, &cmd->y) || !orbit_parse_u32(&p, &cmd->w) ||
            !orbit_parse_u32(&p, &cmd->h)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "tip_zone_invalid_args");
            return 1;
        }
        cmd->id = ORBIT_TIP_ZONE_KEY + n;
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "tip_zone_alloc_failed");
        return 1;
    }
    if (orbit_token_is(cmd_tok, cmd_len, "PRESS_ZONE")) {   // "PRESS_ZONE x y w h" (SLUI SDK 1.0.26)
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_PRESS_ZONE);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->x) || !orbit_parse_u32(&p, &cmd->y) || !orbit_parse_u32(&p, &cmd->w) ||
            !orbit_parse_u32(&p, &cmd->h)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_MALFORMED, "press_zone_invalid_args");
            return 1;
        }
        cmd->id = 0u;
        return 1;
    }
    if (orbit_token_is(cmd_tok, cmd_len, "TEXT_HINT")) {   // SLUI SDK 1.0.14
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_TEXT_HINT);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->value)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_TEXT_INPUT, "text_hint_invalid_args");
            return 1;
        }
        cmd->id = 0u;
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "text_hint_alloc_failed");
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "TEXT_MENU")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_TEXT_MENU);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->value)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CONTEXT, "text_menu_invalid_args");
            return 1;
        }
        cmd->id = 0u;   // not a control: the field's id stays the field's
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "text_menu_text_alloc_failed");
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "TEXT_INPUT") || orbit_token_is(cmd_tok, cmd_len, "TEXT_INPUTX")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_TEXT_INPUT);
        if (!cmd) return 1;
        uint8_t with_state = orbit_token_is(cmd_tok, cmd_len, "TEXT_INPUTX") ? 1u : 0u;
        if (!orbit_parse_u32(&p, &cmd->id) || !orbit_parse_u32(&p, &cmd->x) ||
            !orbit_parse_u32(&p, &cmd->y) || !orbit_parse_u32(&p, &cmd->w) ||
            !orbit_parse_u32(&p, &cmd->h) || !orbit_parse_u32(&p, &cmd->max_v)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_TEXT_INPUT, "text_input_invalid_args");
            return 1;
        }
        if (with_state) {
            uint32_t enabled = 1u;
            if (!orbit_parse_u32(&p, &enabled)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_TEXT_INPUT, "text_input_invalid_enabled");
                return 1;
            }
            cmd->enabled = enabled ? 1u : 0u;
        }
        if (cmd->max_v < 1u) cmd->max_v = 1u;
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "text_input_alloc_failed");
            return 1;
        }
        if (cmd->text && cmd->max_v < 0xFFFFFFFFu) {
            size_t max_idx = (size_t)cmd->max_v;
            if (max_idx + 1u < cmd->text_cap) {
                cmd->text[max_idx] = '\0';
            }
        }
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "TEXT_AREA") || orbit_token_is(cmd_tok, cmd_len, "TEXT_AREAX")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_TEXT_AREA);
        if (!cmd) return 1;
        uint8_t with_state = orbit_token_is(cmd_tok, cmd_len, "TEXT_AREAX") ? 1u : 0u;
        if (!orbit_parse_u32(&p, &cmd->id) || !orbit_parse_u32(&p, &cmd->x) ||
            !orbit_parse_u32(&p, &cmd->y) || !orbit_parse_u32(&p, &cmd->w) ||
            !orbit_parse_u32(&p, &cmd->h) || !orbit_parse_u32(&p, &cmd->max_v)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_TEXT_AREA, "text_area_invalid_args");
            return 1;
        }
        if (with_state) {
            uint32_t enabled = 1u;
            if (!orbit_parse_u32(&p, &enabled)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_TEXT_AREA, "text_area_invalid_enabled");
                return 1;
            }
            cmd->enabled = enabled ? 1u : 0u;
        }
        if (cmd->max_v < 1u) cmd->max_v = 1u;
        p = orbit_skip_spaces(p);
        if (p[0] == '\\' && p[1] == 'K' && p[2] == '\0') {
            // "\K": the same text as the last frame's field with this id (a
            // long text is not sent again at every frame).
            const char *prev = NULL;
            for (size_t k = 0u; k < shell->ui.cmd_count; k++) {
                const orbit_ui_cmd_t *o = &shell->ui.cmds[k];
                if (o->type == ORBIT_UI_CMD_TEXT_AREA && o->id == cmd->id && o->text) { prev = o->text; break; }
            }
            if (prev) {
                if (!orbit_cmd_set_text_raw(cmd, prev)) {
                    orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "text_area_alloc_failed");
                    return 1;
                }
            } else {   // nothing to keep (the frame before is gone): the app sends the text whole
                (void)orbit_cmd_set_text_raw(cmd, "");
                if (shell->child_stdin_fd >= 0) {
                    static const char resync[] = "@SLUI HOST TEXT_RESYNC\n";
                    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, resync, sizeof(resync) - 1u);
                }
            }
        } else if (!orbit_cmd_set_text_unescaped(cmd, p)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "text_area_alloc_failed");
            return 1;
        }
        if (cmd->text && cmd->max_v < 0xFFFFFFFFu) {
            size_t max_idx = (size_t)cmd->max_v;
            if (max_idx + 1u < cmd->text_cap) {
                cmd->text[max_idx] = '\0';
            }
        }
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "SCROLL_V") || orbit_token_is(cmd_tok, cmd_len, "SCROLL_VX")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_SCROLL_V);
        if (!cmd) return 1;
        uint8_t with_state = orbit_token_is(cmd_tok, cmd_len, "SCROLL_VX") ? 1u : 0u;
        if (!orbit_parse_u32(&p, &cmd->id) || !orbit_parse_u32(&p, &cmd->x) ||
            !orbit_parse_u32(&p, &cmd->y) || !orbit_parse_u32(&p, &cmd->w) ||
            !orbit_parse_u32(&p, &cmd->h) || !orbit_parse_u32(&p, &cmd->max_v) ||
            !orbit_parse_u32(&p, &cmd->value)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_SCROLL_V, "scroll_v_invalid_args");
            return 1;
        }
        if (with_state) {
            uint32_t enabled = 1u;
            if (!orbit_parse_u32(&p, &enabled)) {
                orbit_send_ui_error(shell, ORBIT_SLUI_ERR_SCROLL_V, "scroll_v_invalid_enabled");
                return 1;
            }
            cmd->enabled = enabled ? 1u : 0u;
        }
        if (cmd->max_v < cmd->h) cmd->value = 0u;
        else if (cmd->value > (cmd->max_v - cmd->h)) cmd->value = cmd->max_v - cmd->h;
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "PANELX")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_PANEL);
        if (!cmd) return 1;
        uint32_t enabled = 1u;
        if (!orbit_parse_u32(&p, &cmd->id) || !orbit_parse_u32(&p, &cmd->x) ||
            !orbit_parse_u32(&p, &cmd->y) || !orbit_parse_u32(&p, &cmd->w) ||
            !orbit_parse_u32(&p, &cmd->h) || !orbit_parse_u32(&p, &enabled)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_PANEL, "panel_invalid_args");
            return 1;
        }
        cmd->enabled = enabled ? 1u : 0u;
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "SEPARATOR")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_SEPARATOR);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->x) || !orbit_parse_u32(&p, &cmd->y) ||
            !orbit_parse_u32(&p, &cmd->w)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_SEPARATOR, "separator_invalid_args");
            return 1;
        }
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "LIST_ITEM")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_LIST_ITEM);
        if (!cmd) return 1;
        uint32_t enabled = 1u;
        if (!orbit_parse_u32(&p, &cmd->id) || !orbit_parse_u32(&p, &cmd->x) ||
            !orbit_parse_u32(&p, &cmd->y) || !orbit_parse_u32(&p, &cmd->w) ||
            !orbit_parse_u32(&p, &cmd->h) || !orbit_parse_u32(&p, &enabled)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_LIST_ITEM, "list_item_invalid_args");
            return 1;
        }
        cmd->enabled = enabled ? 1u : 0u;
        p = orbit_skip_spaces(p);
        if (!orbit_cmd_set_text_raw(cmd, p)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "list_item_text_alloc_failed");
            return 1;
        }
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "RECT")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_RECT);
        if (!cmd) return 1;
        uint32_t rv = 0u, gv = 0u, bv = 0u;
        if (!orbit_parse_u32(&p, &cmd->x) || !orbit_parse_u32(&p, &cmd->y) ||
            !orbit_parse_u32(&p, &cmd->w) || !orbit_parse_u32(&p, &cmd->h) ||
            !orbit_parse_u32(&p, &rv) || !orbit_parse_u32(&p, &gv) || !orbit_parse_u32(&p, &bv)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_RECT, "rect_invalid_args");
            return 1;
        }
        cmd->r = (uint8_t)(rv & 0xFFu);
        cmd->g = (uint8_t)(gv & 0xFFu);
        cmd->b = (uint8_t)(bv & 0xFFu);
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "RECTT")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_RECT_THEME);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->x) || !orbit_parse_u32(&p, &cmd->y) ||
            !orbit_parse_u32(&p, &cmd->w) || !orbit_parse_u32(&p, &cmd->h) ||
            !orbit_parse_u32(&p, &cmd->value)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_RECT, "rectt_invalid_args");
            return 1;
        }
        if (cmd->value >= SL_UI_COLOR_COUNT) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_RECT, "rectt_invalid_token");
            return 1;
        }
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "RECTA")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_RECTA);
        if (!cmd) return 1;
        uint32_t rv = 0u, gv = 0u, bv = 0u, av = 0u;
        if (!orbit_parse_u32(&p, &cmd->x) || !orbit_parse_u32(&p, &cmd->y) ||
            !orbit_parse_u32(&p, &cmd->w) || !orbit_parse_u32(&p, &cmd->h) ||
            !orbit_parse_u32(&p, &rv) || !orbit_parse_u32(&p, &gv) ||
            !orbit_parse_u32(&p, &bv) || !orbit_parse_u32(&p, &av)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_RECTA, "recta_invalid_args");
            return 1;
        }
        cmd->r = (uint8_t)(rv & 0xFFu);
        cmd->g = (uint8_t)(gv & 0xFFu);
        cmd->b = (uint8_t)(bv & 0xFFu);
        cmd->a = (uint8_t)(av & 0xFFu);
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "RECTAT")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_RECTA_THEME);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->x) || !orbit_parse_u32(&p, &cmd->y) ||
            !orbit_parse_u32(&p, &cmd->w) || !orbit_parse_u32(&p, &cmd->h) ||
            !orbit_parse_u32(&p, &cmd->value) || !orbit_parse_u32(&p, &cmd->min_v)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_RECTA, "rectat_invalid_args");
            return 1;
        }
        if (cmd->value >= SL_UI_COLOR_COUNT) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_RECTA, "rectat_invalid_token");
            return 1;
        }
        cmd->a = (uint8_t)(cmd->min_v & 0xFFu);
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "GRAD2D")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_GRAD2D);
        if (!cmd) return 1;
        uint32_t c[16];
        if (!orbit_parse_u32(&p, &cmd->x) || !orbit_parse_u32(&p, &cmd->y) ||
            !orbit_parse_u32(&p, &cmd->w) || !orbit_parse_u32(&p, &cmd->h) ||
            !orbit_parse_u32(&p, &c[0]) || !orbit_parse_u32(&p, &c[1]) ||
            !orbit_parse_u32(&p, &c[2]) || !orbit_parse_u32(&p, &c[3]) ||
            !orbit_parse_u32(&p, &c[4]) || !orbit_parse_u32(&p, &c[5]) ||
            !orbit_parse_u32(&p, &c[6]) || !orbit_parse_u32(&p, &c[7]) ||
            !orbit_parse_u32(&p, &c[8]) || !orbit_parse_u32(&p, &c[9]) ||
            !orbit_parse_u32(&p, &c[10]) || !orbit_parse_u32(&p, &c[11]) ||
            !orbit_parse_u32(&p, &c[12]) || !orbit_parse_u32(&p, &c[13]) ||
            !orbit_parse_u32(&p, &c[14]) || !orbit_parse_u32(&p, &c[15])) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_GRAD2D, "grad2d_invalid_args");
            return 1;
        }
        for (uint32_t i = 0u; i < 4u; i++) {
            cmd->grad[i][0] = (uint8_t)(c[i * 4u + 0u] & 0xFFu);
            cmd->grad[i][1] = (uint8_t)(c[i * 4u + 1u] & 0xFFu);
            cmd->grad[i][2] = (uint8_t)(c[i * 4u + 2u] & 0xFFu);
            cmd->grad[i][3] = (uint8_t)(c[i * 4u + 3u] & 0xFFu);
        }
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "CLIP_PUSH")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_CLIP_PUSH);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->x) || !orbit_parse_u32(&p, &cmd->y) ||
            !orbit_parse_u32(&p, &cmd->w) || !orbit_parse_u32(&p, &cmd->h)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CLIP, "clip_push_invalid_args");
            return 1;
        }
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "CLIP_POP")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_CLIP_POP);
        if (!cmd) return 1;
        return 1;
    }

    if (orbit_token_is(cmd_tok, cmd_len, "IMAGE_FILE")) {
        orbit_ui_cmd_t *cmd = orbit_ui_next_cmd(shell, ORBIT_UI_CMD_IMAGE_FILE);
        if (!cmd) return 1;
        if (!orbit_parse_u32(&p, &cmd->x) || !orbit_parse_u32(&p, &cmd->y) ||
            !orbit_parse_u32(&p, &cmd->w) || !orbit_parse_u32(&p, &cmd->h)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_IMAGE_FILE, "image_file_invalid_args");
            return 1;
        }
        p = orbit_skip_spaces(p);
        if (!p || p[0] == '\0') {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_IMAGE_FILE, "image_file_missing_path");
            return 1;
        }
        if (!orbit_cmd_set_text_raw(cmd, p)) {
            orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "image_file_path_alloc_failed");
            return 1;
        }
        return 1;
    }

    orbit_send_ui_error(shell, ORBIT_SLUI_ERR_UNKNOWN_CMD, "unknown_command");
    return 1;
}

static size_t orbit_line_rows(uint32_t len, uint32_t cols) {
    return orbit_text_row_count(len, cols, 0u);
}

static void orbit_push_line_n(orbit_shell_t *shell, const char *line, size_t len) {
    if (!shell || !line) return;
    if (!shell->lines) {
        shell->lines = (orbit_line_t *)calloc(ORBIT_MAX_LINES, sizeof(orbit_line_t));
        if (!shell->lines) return;
    }
    while (len > 0u && line[len - 1u] == ' ') len--;   // the cursor moved past the text
    if (len > ORBIT_LINE_MAX_CHARS) len = ORBIT_LINE_MAX_CHARS;
    char *text = (char *)malloc(len + 1u);
    if (!text) return;
    peos_memcpy(text, line, len);
    text[len] = '\0';

    size_t slot = (shell->line_head + shell->line_count) % ORBIT_MAX_LINES;
    if (shell->line_count < ORBIT_MAX_LINES) {
        shell->line_count++;
    } else {   // the oldest line goes
        orbit_line_t *old = &shell->lines[shell->line_head];
        if (shell->rows_cols) {
            size_t gone = orbit_line_rows(old->len, shell->rows_cols), cells = gone * shell->rows_cols;
            shell->rows_total -= gone;
            if (shell->sel_from < cells || shell->sel_to < cells) shell->sel_on = shell->sel_held = 0u;
            else shell->sel_from -= cells, shell->sel_to -= cells;   // the chosen text moved up with the rest
        }
        free(old->text);
        old->text = NULL;
        shell->line_head = (shell->line_head + 1u) % ORBIT_MAX_LINES;
    }
    shell->lines[slot].text = text;
    shell->lines[slot].len = (uint32_t)len;
    if (shell->rows_cols) {
        size_t rows = orbit_line_rows((uint32_t)len, shell->rows_cols);
        shell->rows_total += rows;
        // Scrolled up, the view stays where it is.
        if (shell->scroll_back) {
            shell->scroll_back += rows;
            shell->new_output = 1u;
        }
    }
}

static void orbit_push_line(orbit_shell_t *shell, const char *line) {
    if (!line) return;
    orbit_push_line_n(shell, line, peos_strlen(line));
}

static void orbit_clear_text_buffer(orbit_shell_t *shell) {
    if (!shell) return;
    if (shell->lines) {
        for (size_t i = 0u; i < shell->line_count; i++) {
            orbit_line_t *l = &shell->lines[(shell->line_head + i) % ORBIT_MAX_LINES];
            free(l->text);
            l->text = NULL;
            l->len = 0u;
        }
    }
    shell->line_head = 0u;
    shell->line_count = 0u;
    shell->rows_total = 0u;
    shell->scroll_back = 0u;
    shell->new_output = 0u;
    shell->sel_on = shell->sel_held = 0u;
    orbit_pending_line_reset(shell);
}

static void orbit_lines_free(orbit_shell_t *shell) {
    if (!shell) return;
    orbit_clear_text_buffer(shell);
    free(shell->lines);
    shell->lines = NULL;
}

static uint32_t orbit_parse_csi_first_param(const char *buf, size_t len) {
    if (!buf || len == 0u) return 0u;
    uint32_t v = 0u;
    size_t i = 0u;
    uint8_t seen_digit = 0u;
    while (i < len && buf[i] != ';') {
        char c = buf[i++];
        if (c < '0' || c > '9') return 0u;
        seen_digit = 1u;
        v = (v * 10u) + (uint32_t)(c - '0');
        if (v > 999u) break;
    }
    return seen_digit ? v : 0u;
}

static void orbit_ansi_finish(orbit_shell_t *shell, char final) {
    if (!shell) return;
    uint32_t n = orbit_parse_csi_first_param(shell->csi_buf, shell->csi_len);
    switch (final) {
    case 'J':
        if (n == 0u || n == 2u || n == 3u) {
            orbit_clear_text_buffer(shell);
        }
        break;
    case 'C':   // the cursor forward n, in the line being written
        shell->pending_cursor += n ? n : 1u;
        if (shell->pending_cursor >= ORBIT_LINE_MAX_CHARS) shell->pending_cursor = ORBIT_LINE_MAX_CHARS - 1u;
        break;
    case 'D':   // back n
        if (n == 0u) n = 1u;
        shell->pending_cursor = (shell->pending_cursor > n) ? shell->pending_cursor - n : 0u;
        break;
    case 'G':   // to column n (from 1)
        shell->pending_cursor = n ? n - 1u : 0u;
        break;
    case 'K':   // erase in the line: 0 to its end, 2 all of it
        if (n == 0u && shell->pending_cursor < shell->pending_len) {
            shell->pending_len = shell->pending_cursor;
        } else if (n == 2u) {
            shell->pending_len = 0u;
        }
        if (shell->pending_line) shell->pending_line[shell->pending_len] = '\0';
        break;
    default:
        break;
    }
}

static int orbit_feed_ansi(orbit_shell_t *shell, char c) {
    if (!shell) return 0;

    if (!shell->esc_active) {
        if ((uint8_t)c == 0x1Bu) {
            shell->esc_active = 1u;
            shell->csi_active = 0u;
            shell->csi_len = 0u;
            return 1;
        }
        return 0;
    }

    if (!shell->csi_active) {
        if (c == '[') {
            shell->csi_active = 1u;
            shell->csi_len = 0u;
            return 1;
        }
        if (c == 'c') {
            orbit_clear_text_buffer(shell);
            shell->esc_active = 0u;
            return 1;
        }
        shell->esc_active = 0u;
        return 1;
    }

    if ((c >= '0' && c <= '9') || c == ';' || c == '?') {
        if (shell->csi_len + 1u < sizeof(shell->csi_buf)) {
            shell->csi_buf[shell->csi_len++] = c;
            shell->csi_buf[shell->csi_len] = '\0';
        }
        return 1;
    }

    if ((uint8_t)c >= 0x40u && (uint8_t)c <= 0x7Eu) {
        orbit_ansi_finish(shell, c);
        shell->esc_active = 0u;
        shell->csi_active = 0u;
        shell->csi_len = 0u;
        return 1;
    }

    shell->esc_active = 0u;
    shell->csi_active = 0u;
    shell->csi_len = 0u;
    return 1;
}

static void orbit_reset_buffer(orbit_shell_t *shell) {
    if (!shell) return;
    orbit_ui_storage_free(&shell->ui);
    orbit_surface_reset(shell);
    (void)orbit_pending_line_reserve(shell, ORBIT_PENDING_LINE_INITIAL_CHARS);
    orbit_clear_text_buffer(shell);
    shell->esc_active = 0u;
    shell->csi_active = 0u;
    shell->csi_len = 0u;
    shell->csi_buf[0] = '\0';
    peos_memset(shell->ui.key_down, 0, sizeof(shell->ui.key_down));
    shell->ui.staged_enabled = 1u;
    shell->ui.active_panel_id = 0u;
    shell->ui.nav_focus_id = 0u;
    shell->ui.context_open_id = 0u;
    shell->ui.context_ask_id = 0u;
    shell->ui.context_popup_w = 0u;
    shell->ui.context_popup_h = 0u;
    shell->ui.mouse_r_down = 0u;
    shell->ui.mouse_r_pressed = 0u;
    shell->ui.mouse_r_released = 0u;
    shell->ui.double_click_ms = g_orbit_double_click_ms;
    shell->ui.last_click_id = 0u;
    shell->ui.last_click_ns = 0ull;
    shell->ui.theme_override_enabled = 0u;
    shell->ui.ui.theme_initialized = 0u;
}

// Orbit's terminal (exec /bin/orbit): a console, whose lines are the user's
// commands' output, not an app's log.
static int orbit_is_terminal(const orbit_shell_t *shell) {
    size_t n = strlen(shell->exec_path);
    return n >= 6u && strcmp(shell->exec_path + n - 6u, "/orbit") == 0;
}

static void orbit_feed_char(orbit_shell_t *shell, char c) {
    if (!shell) return;
    if (orbit_feed_ansi(shell, c)) return;
    if (c == '\r') {
        shell->pending_cursor = 0u;
        return;
    }

    if (c == '\f') {
        orbit_clear_text_buffer(shell);
        return;
    }

    if (c == '\n') {
        const char *line = (shell->pending_line) ? shell->pending_line : "";
        if (shell->pending_line) shell->pending_line[shell->pending_len] = '\0';
        shell->pixels.quiet_line = 0u;
        if (!orbit_fb_handle_line(shell, line)) {
            shell->surface.active = 0u;
            if (!orbit_ui_handle_line(shell, line)) {
                // An app's own output (not the protocol) is hidden behind its
                // controls: the system log has it, for whoever debugs it, from
                // its first line (2026-11-17: a game's errors before its
                // window opened were lost). Orbit's terminal is the exception:
                // what its commands print is shown in it, not logged.
                if (line[0] && (shell->ui.enabled || !orbit_is_terminal(shell)))
                    sl_app_log(shell->title, line, strlen(line));
                orbit_push_line_n(shell, line, shell->pending_len);
            }
        }
        if (!shell->pixels.quiet_line) shell->pixels.other_line = 1u;
        orbit_pending_line_reset(shell);
        return;
    }

    if (c == '\b') {   // the cursor back one: "\b \b" erases
        if (shell->pending_cursor > 0u) shell->pending_cursor--;
        return;
    }

    // Control characters are dropped, but a tab inside a protocol line is
    // data: "label\tkey" in a menu (without it the menu was measured and
    // drawn with the key on the label: release 0.18.0 plan, point 1).
    uint8_t proto = shell->pending_line && shell->pending_len >= 6u && shell->pending_line[0] == '@' &&
                    shell->pending_line[1] == 'S' && shell->pending_line[2] == 'L' && shell->pending_line[3] == 'U' &&
                    shell->pending_line[4] == 'I' && shell->pending_line[5] == ' ';
    // (a menu's options have a tab before a key and SLUI_MENU_GROUP before a group)
    if ((uint8_t)c < 32u && !((c == '\t' || c == SL_CONTEXT_MENU_GROUP) && proto)) return;
    if (shell->surface.active && shell->pending_len == 0u && c != '@') {
        shell->surface.active = 0u;
    }
    size_t line_limit = ORBIT_LINE_MAX_CHARS;
    if (proto) {
        line_limit = ORBIT_PROTO_LINE_MAX_CHARS;   // cut in two, a text area would lose its tail and vanish
    }
    if (shell->pending_cursor >= line_limit) {   // too long: it goes on in a new line
        orbit_push_line_n(shell, shell->pending_line ? shell->pending_line : "", shell->pending_len);
        orbit_pending_line_reset(shell);
    }
    size_t end = (shell->pending_cursor > shell->pending_len) ? shell->pending_cursor : shell->pending_len;
    if (!orbit_pending_line_reserve(shell, end + 2u)) {
        if (shell->pending_line && shell->pending_len > 0u) {
            orbit_push_line_n(shell, shell->pending_line, shell->pending_len);
        }
        orbit_pending_line_reset(shell);
        return;
    }
    (void)orbit_text_put(shell->pending_line, shell->pending_cap, &shell->pending_len,
                         &shell->pending_cursor, c);
}

static void orbit_feed_text(orbit_shell_t *shell, const char *text, size_t len) {
    if (!shell || !text || len == 0u) return;
    size_t i = 0u;
    while (i < len) {
        if (shell->surface.receiving || shell->surface.discard) {
            size_t remaining = shell->surface.pending_len - shell->surface.pending_off;
            size_t avail = len - i;
            size_t take = (avail < remaining) ? avail : remaining;

            if (take > 0u && shell->surface.receiving && shell->surface.pixels) {
                peos_memcpy(shell->surface.pixels + shell->surface.pending_off, text + i, take);
            }
            shell->surface.pending_off += take;
            i += take;

            if (shell->surface.pending_off >= shell->surface.pending_len) {
                if (shell->surface.receiving) {
                    shell->surface.width = shell->surface.pending_width;
                    shell->surface.height = shell->surface.pending_height;
                    shell->surface.pitch = shell->surface.pending_pitch;
                    shell->surface.format = shell->surface.pending_format;
                    shell->surface.pixels_len = shell->surface.pending_len;
                    shell->surface.active = 1u;
                }
                shell->surface.receiving = 0u;
                shell->surface.discard = 0u;
                shell->surface.pending_len = 0u;
                shell->surface.pending_off = 0u;
            }
            continue;
        }
        orbit_feed_char(shell, text[i]);
        i++;
    }
}

static void orbit_close_fds(orbit_shell_t *shell) {
    if (!shell) return;
    if (shell->child_stdin_fd >= 0) {
        (void)peos_fclose((uint64_t)shell->child_stdin_fd);
        shell->child_stdin_fd = -1;
    }
    if (shell->child_stdout_fd >= 0) {
        (void)peos_fclose((uint64_t)shell->child_stdout_fd);
        shell->child_stdout_fd = -1;
    }
}

static void orbit_request_child_exit(orbit_shell_t *shell) {
    static const char quit_line[] = "@SLUI HOST QUIT\n";
    if (!shell || shell->child_stdin_fd < 0) return;
    // Legacy text apps may handle this.
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, "exit\n", 5u);
    // SLUI apps handle this explicit host shutdown message.
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, quit_line, sizeof(quit_line) - 1u);
}

static void orbit_cfg_apply_to_shell(size_t index);

// Called just before an app's process starts (sl_app_host_set_prespawn).
static int (*g_orbit_prespawn)(size_t index) = NULL;

void sl_app_host_set_prespawn(int (*fn)(size_t index)) {
    g_orbit_prespawn = fn;
}

// Why the last start was held back (the hook says it: an app for a newer
// PeOS), shown in the window instead of "Cannot start the app.".
static char g_start_why[160];

void sl_app_host_set_start_why(const char *why) {
    size_t n = 0u;
    if (why) {
        for (; why[n] && n + 1u < sizeof(g_start_why); n++) g_start_why[n] = why[n];
    }
    g_start_why[n] = '\0';
}

static void orbit_push_start_failed(orbit_shell_t *shell) {
    orbit_push_line(shell, g_start_why[0] ? g_start_why : sl_tr("host.start_failed"));
}

static int orbit_spawn_process(orbit_shell_t *shell) {
    if (!shell) return 0;
    shell->close_guard = 0u;   // a new run starts with nothing to save
    shell->close_req_ns = 0u;
    // Its manifest read again (an app.ini edited since the catalog scan),
    // then the slot's settings into the shell
    g_start_why[0] = '\0';
    if (g_orbit_prespawn && shell->slot_index < g_orbit_slot_count) {
        if (!g_orbit_prespawn(shell->slot_index)) return 0;
        orbit_cfg_apply_to_shell(shell->slot_index);
    }
    if (!shell->enabled || shell->exec_path[0] == '\0') return 0;

    uint64_t stdin_pipe[2] = {0, 0};
    uint64_t stdout_pipe[2] = {0, 0};
    if (peos_pipe(stdin_pipe) != 0) return 0;
    if (peos_pipe(stdout_pipe) != 0) {
        (void)peos_fclose(stdin_pipe[0]);
        (void)peos_fclose(stdin_pipe[1]);
        return 0;
    }

    int64_t child_stdin_rd = (int64_t)stdin_pipe[0];
    int64_t parent_stdin_wr = (int64_t)stdin_pipe[1];
    int64_t parent_stdout_rd = (int64_t)stdout_pipe[0];
    int64_t child_stdout_wr = (int64_t)stdout_pipe[1];

    const char *path = shell->exec_path;
    const char *arg = (shell->exec_args[0] != '\0') ? shell->exec_args : NULL;
    // Least privilege: the app only gets the rights its manifest declares.
    if (shell->slot_index < g_orbit_slot_count && g_orbit_cfg[shell->slot_index].caps_restrict) {
        if (peos_cap_set_spawn_mask((peos_cap_mask_t)g_orbit_cfg[shell->slot_index].caps_mask) != 0) {
            // Never fall back to inheriting every right when restriction fails.
            (void)peos_fclose((uint64_t)child_stdin_rd);
            (void)peos_fclose((uint64_t)child_stdout_wr);
            (void)peos_fclose((uint64_t)parent_stdin_wr);
            (void)peos_fclose((uint64_t)parent_stdout_rd);
            return 0;
        }
    }
    shell->scoped = 0u;
    shell->scope_n = 0u;
    if (shell->slot_index < g_orbit_slot_count && g_orbit_cfg[shell->slot_index].paths_restrict) {
        const orbit_slot_cfg_t *cfg = &g_orbit_cfg[shell->slot_index];
        // An app always reads its own bundle: its resources and its languages
        // (resources/<language>/), whatever else its manifest grants.
        peos_path_grant_t grants[PEOS_PATH_MAX_GRANTS];
        size_t count = cfg->path_count;
        for (size_t i = 0u; i < count; i++) grants[i] = cfg->paths[i];
        size_t blen = peos_strlen(shell->bundle_dir);
        if (blen > 0u && blen < PEOS_PATH_MAX_PREFIX && count < PEOS_PATH_MAX_GRANTS) {
            memset(&grants[count], 0, sizeof(grants[count]));
            memcpy(grants[count].prefix, shell->bundle_dir, blen + 1u);
            grants[count].rights = PEOS_PATH_READ;
            count++;
        }
        // Then the folders the user gave it, in its window (not a widget's).
        if (!cfg->widget) {
            static peos_path_grant_t given[SL_GIVEN_MAX];
            uint32_t have = sl_given_for(shell->bundle_dir, given, SL_GIVEN_MAX), left = 0u;
            for (uint32_t i = 0u; i < have; i++) {
                if (count < PEOS_PATH_MAX_GRANTS) grants[count++] = given[i];
                else left++;
            }
            if (have) printf("starlight: given: \"%s\" has %u of the user's folders%s\n", shell->title, (unsigned)(have - left),
                             left ? ", no room for the others" : "");
        }
        if (peos_path_set_spawn_scope(grants, count) != 0) {
            // Never fall back to the full filesystem when the scope cannot be applied.
            (void)peos_fclose((uint64_t)child_stdin_rd);
            (void)peos_fclose((uint64_t)child_stdout_wr);
            (void)peos_fclose((uint64_t)parent_stdin_wr);
            (void)peos_fclose((uint64_t)parent_stdout_rd);
            return 0;
        }
        shell->scoped = 1u;
        shell->scope_n = (uint32_t)count;
        memcpy(shell->scope, grants, count * sizeof(grants[0]));
    }
    // The folders of its own its manifest names are there when it starts: it
    // may not make the ones above them (/games, /starlight/config/private).
    for (uint32_t i = 0u; shell->scoped && i < shell->scope_n; i++) {
        const char *dir = shell->scope[i].prefix;
        if ((shell->scope[i].rights & PEOS_PATH_WRITE) &&
            (!strncmp(dir, "/games/", 7u) || !strncmp(dir, "/starlight/config/private/", 26u)))
            (void)peos_mkdir_p(dir, peos_strlen(dir));
    }
    int64_t pid = peos_spawnv(path, peos_strlen(path), arg,
                              child_stdin_rd, child_stdout_wr, child_stdout_wr);

    (void)peos_fclose((uint64_t)child_stdin_rd);
    (void)peos_fclose((uint64_t)child_stdout_wr);

    if (pid <= 0) {
        (void)peos_fclose((uint64_t)parent_stdin_wr);
        (void)peos_fclose((uint64_t)parent_stdout_rd);
        return 0;
    }

    shell->child_pid = pid;
    shell->child_stdin_fd = parent_stdin_wr;
    shell->child_stdout_fd = parent_stdout_rd;
    shell->out_ended_ns = 0u;
    shell->ui.host_hello_sent = 0u;
    shell->ui.hello_seen = 0u;
    shell->ui.client_proto_ver = 0u;
    shell->ui.client_caps_mask = 0u;
    shell->ui.double_click_ms = g_orbit_double_click_ms;
    return 1;
}

// Apps that had not exited yet when they were stopped: reaped later
// (sl_app_host_tick), or they would stay behind as zombies.
#define ORBIT_REAP_MAX 32u
static int64_t g_orbit_reap[ORBIT_REAP_MAX];
static uint32_t g_orbit_reap_count = 0u;

static void orbit_reap_pending(void) {
    for (uint32_t i = 0u; i < g_orbit_reap_count;) {
        int status = 0;
        uint64_t w = peos_waitpid_flags((uint64_t)g_orbit_reap[i], &status, PEOS_WAIT_NOHANG);
        if (w == (uint64_t)g_orbit_reap[i] || w == (uint64_t)-1) {
            g_orbit_reap[i] = g_orbit_reap[--g_orbit_reap_count];
            continue;
        }
        i++;
    }
}

static void orbit_stop_process(orbit_shell_t *shell) {
    if (!shell) return;
    int64_t pid = shell->child_pid;
    uint8_t exited = 0u;
    sl_gamepad_app_gone(shell);   // its vibrations stopped
    sl_capture_app_gone(shell);   // its capture and list freed
    sl_clip_share_app_gone(shell);
    orbit_request_child_exit(shell);
    orbit_close_fds(shell);
    if (pid > 0) {
        int status = 0;
        for (uint32_t i = 0u; i < 20u; i++) {
            uint64_t w = peos_waitpid_flags((uint64_t)pid, &status, PEOS_WAIT_NOHANG);
            if (w == (uint64_t)pid) {
                exited = 1u;
                break;
            }
            peos_sleep(1u);
        }
        if (!exited && g_orbit_reap_count < ORBIT_REAP_MAX) g_orbit_reap[g_orbit_reap_count++] = pid;
    }
    shell->child_pid = -1;
    if (exited) orbit_surface_destroy_shared_object(shell);
    else orbit_surface_free(shell);
    orbit_pixels_free(shell);
    // The next app in this slot starts clean: its command buffers freed (they
    // were kept, one set per window ever closed) and told its size again (a
    // reopened app got no RESIZE: the same size as the last one sent).
    orbit_ui_storage_free(&shell->ui);
    peos_memset(&shell->ui, 0, sizeof(shell->ui));
}

#define ORBIT_TIP_DELAY_NS 600000000ull

static const char *orbit_tooltip_text(const orbit_shell_t *shell, uint32_t id) {
    if (!id || !shell->ui.cmds) return NULL;
    for (size_t i = 0u; i < shell->ui.cmd_count; i++) {
        const orbit_ui_cmd_t *c = &shell->ui.cmds[i];
        if (c->type == ORBIT_UI_CMD_TOOLTIP && c->value == id && c->text && c->text[0]) return c->text;
        if (c->type == ORBIT_UI_CMD_TIP_ZONE && c->id == id && c->text && c->text[0]) return c->text;
    }
    return NULL;
}

static void orbit_tip_hide(sl_ctx_t *ctx, orbit_shell_t *shell) {
    if (!shell->tip_shown) return;
    shell->tip_shown = 0u;
    orbit_damage_add(&shell->pixels, shell->tip[0], shell->tip[1], shell->tip[2], shell->tip[3]);
    sl_windows_mark_app_pixels(ctx, shell);
}

// Every Starlight frame (sl_app_host_tick): the tip appears after a moment on
// a control that has one, and goes when the mouse leaves it or presses.
static void orbit_tip_tick(sl_ctx_t *ctx, orbit_shell_t *shell, uint64_t now) {
    // a zone of the app's pixels (TIP_ZONE) first: under it the control is the pixels
    uint32_t id = (shell->ui.enabled && shell->ui.committed) ? (shell->tip_zone ? shell->tip_zone : shell->ui.hover_cmd_id) : 0u;
    if (id != shell->tip_hover) {
        orbit_tip_hide(ctx, shell);
        shell->tip_hover = id;
        shell->tip_since_ns = now;
        shell->tip_off = 0u;
    }
    if (shell->ui.mouse_down || shell->ui.mouse_r_down) {   // a click: no tip until the mouse leaves
        orbit_tip_hide(ctx, shell);
        shell->tip_off = 1u;
    }
    if (shell->tip_shown || shell->tip_off || !id || now - shell->tip_since_ns < ORBIT_TIP_DELAY_NS) return;
    const char *text = orbit_tooltip_text(shell, id);
    if (!text) return;
    const slsk_entry_t *e = sl_skin_find(&ctx->skin, "ui-13");
    if (!e) return;
    const slsk_font_t *f = sl_skin_font(&ctx->skin, e);
    const orbit_ui_cmd_t *c = NULL;
    for (size_t i = 0u; i < shell->ui.cmd_count; i++)
        if (shell->ui.cmds[i].id == id && shell->ui.cmds[i].w && shell->ui.cmds[i].h) c = &shell->ui.cmds[i];
    if (!c) return;
    int32_t bw = (int32_t)shell->ui.sent_body_w, bh = (int32_t)shell->ui.sent_body_h;
    int32_t w = (int32_t)sl_text_width(f, text) + 24, h = 28;
    if (bw > 8 && w > bw - 8) w = bw - 8;
    int32_t x = (int32_t)c->x + (int32_t)c->w / 2 - w / 2, y = (int32_t)(c->y + c->h) + 6;
    if (y + h > bh - 2) y = (int32_t)c->y - 6 - h;   // no room under it: above
    if (x + w > bw - 4) x = bw - 4 - w;
    if (x < 4) x = 4;
    if (y < 2) y = 2;
    shell->tip[0] = x, shell->tip[1] = y, shell->tip[2] = x + w, shell->tip[3] = y + h;
    shell->tip_shown = 1u;
    orbit_damage_add(&shell->pixels, shell->tip[0], shell->tip[1], shell->tip[2], shell->tip[3]);
    sl_windows_mark_app_pixels(ctx, shell);
}

static void orbit_tip_draw(sl_ctx_t *ctx, const orbit_shell_t *shell, uint32_t body_x, uint32_t body_y) {
    if (!shell->tip_shown) return;
    const char *text = orbit_tooltip_text(shell, shell->tip_hover);
    const slsk_entry_t *e = sl_skin_find(&ctx->skin, "ui-13");
    if (!text || !e) return;
    const slsk_font_t *f = sl_skin_font(&ctx->skin, e);
    uint32_t x = body_x + (uint32_t)shell->tip[0], y = body_y + (uint32_t)shell->tip[1];
    uint32_t w = (uint32_t)(shell->tip[2] - shell->tip[0]), h = (uint32_t)(shell->tip[3] - shell->tip[1]);
    sl_ui_ctx_surface(ctx, SL_UI_SURF_NIGHT, x, y, w, h, h / 2u);
    sl_target_t t = sl_target_from_ctx(ctx);
    int32_t tw = (int32_t)sl_text_width(f, text);
    sl_text_draw(&t, f, (int32_t)(x + w / 2u) - tw / 2, (int32_t)y + (int32_t)h / 2 + (f->px * 36 + 50) / 100, text, 0xE8, 0xF4,
                 0xFF);
}

#define ORBIT_CLOSE_FORCE_NS 3000000000ull

static int orbit_on_close_request(void *userdata) {
    orbit_shell_t *shell = (orbit_shell_t *)userdata;
    if (!shell || !shell->close_guard || shell->child_pid <= 0 || shell->child_stdin_fd < 0) return 0;
    uint64_t now = peos_time_ns();
    // asked before and no frame since, for a while: the app does not answer
    if (shell->close_req_ns && !shell->close_answered && now - shell->close_req_ns > ORBIT_CLOSE_FORCE_NS) return 0;
    static const char line[] = "@SLUI EVENT CLOSE_REQUEST\n";
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, line, sizeof(line) - 1u);
    shell->close_req_ns = now;
    shell->close_answered = 0u;
    return 1;
}

static void orbit_on_close(void *userdata) {
    orbit_stop_process((orbit_shell_t *)userdata);
    orbit_lines_free((orbit_shell_t *)userdata);   // the scrollback goes with the window
}

static void orbit_mark_child_exited(orbit_shell_t *shell) {
    if (!shell) return;
    sl_gamepad_app_gone(shell);   // its vibrations stopped
    sl_capture_app_gone(shell);   // its capture and list freed
    sl_clip_share_app_gone(shell);
    orbit_close_fds(shell);
    shell->child_pid = -1;
    orbit_ui_storage_free(&shell->ui);
    orbit_surface_destroy_shared_object(shell);
    peos_memset(&shell->ui, 0, sizeof(shell->ui));
    orbit_push_line(shell, sl_tr("host.app_exited"));
}

static uint8_t orbit_poll_output(orbit_shell_t *shell) {
    if (!shell || shell->child_stdout_fd < 0) return 0u;

    uint8_t changed = 0u;
    shell->pixels.other_line = 0u;

    char buf[4096];
    for (uint32_t i = 0u; i < ORBIT_MAX_POLL_READS; i++) {
        uint64_t n = peos_fread_nb((uint64_t)shell->child_stdout_fd, buf, sizeof(buf));
        if ((int64_t)n < 0) {
            break;
        }
        if (n == 0u) {
            // Nothing, though it woke the desktop: closed, and readable for
            // ever from now on (sl_app_host_wake looks for the end instead).
            if (i == 0u && !shell->out_ended_ns && sl_wake_fd_ready(shell->child_stdout_fd)) shell->out_ended_ns = peos_time_ns();
            break;
        }
        changed = 1u;
        orbit_feed_text(shell, buf, (size_t)n);
        if (n < sizeof(buf)) {
            break;
        }
    }

    if (shell->child_pid > 0) {
        int status = 0;
        uint64_t w = peos_waitpid_flags((uint64_t)shell->child_pid, &status, PEOS_WAIT_NOHANG);
        if (w == (uint64_t)shell->child_pid) {
            uint8_t app = shell->ui.enabled;   // an app with its own window, not the terminal
            uint64_t late = shell->out_ended_ns ? peos_time_ns() - shell->out_ended_ns : 0u;
            if (late > 200000000ull) printf("starlight: %s took %u ms to end\n", shell->title, (unsigned)(late / 1000000u));
            orbit_mark_child_exited(shell);
            shell->pixels.other_line = 1u;   // drawn whole: it is gone
            // Its window goes too when it ended well (0: the app quit, as from
            // its own menu) or from outside (SYS_PROC_KILL: 137); after an
            // error it stays, with what the app wrote and Enter to restart.
            // One the app opened itself goes however it ended: the app tells.
            if (shell->slot_index < g_orbit_slot_count && g_orbit_cfg[shell->slot_index].own) shell->ended = 1u;
            else if (app && (status == 0 || status == 137)) shell->ended = 1u;
            else if (app) {
                shell->crashed = 1u;
                printf("[STARLIGHT] %s ended with an error (status %d): its lines above\n", shell->title, status);
            }
            changed = 1u;
        }
    }

    return changed;
}

static uint64_t orbit_poll_interval_ns(const orbit_shell_t *shell, uint8_t changed) {
    if (!shell) return ORBIT_POLL_INTERVAL_IDLE_NS;
    if (changed) return ORBIT_POLL_INTERVAL_ACTIVE_NS;
    if (shell->child_pid > 0) return ORBIT_POLL_INTERVAL_BUSY_NS;
    return ORBIT_POLL_INTERVAL_IDLE_NS;
}

static void orbit_send_input(orbit_shell_t *shell, const char *buf, size_t len) {
    if (!shell || !buf || len == 0u) return;
    if (shell->child_pid <= 0) {
        if (!orbit_spawn_process(shell)) {
            orbit_push_start_failed(shell);
            return;
        }
    }
    if (shell->child_stdin_fd >= 0) {
        (void)peos_fwrite((uint64_t)shell->child_stdin_fd, buf, len);
    }
}

// The plain terminal: not a SLUI app, not a surface of pixels.
static uint8_t orbit_is_text_terminal(const orbit_shell_t *shell) {
    return (!(shell->ui.enabled && shell->ui.committed) &&
            !shell->surface.active && !shell->surface.receiving) ? 1u : 0u;
}

static size_t orbit_scroll_max(const orbit_shell_t *shell) {
    size_t total = shell->rows_total;
    if (shell->rows_cols && (shell->pending_len || shell->pending_cursor)) {
        total += orbit_text_rows_at(shell->pending_len, shell->rows_cols, shell->pending_cursor);
    }
    return (total > shell->view_rows) ? total - shell->view_rows : 0u;
}

// dir 1 up, -1 down; pages: half a view each, else three rows.
static void orbit_scroll_by(orbit_shell_t *shell, int32_t steps, uint8_t pages) {
    if (!shell || steps == 0) return;
    size_t unit = pages ? ((shell->view_rows > 2u) ? shell->view_rows / 2u : 1u) : 3u;
    size_t max = orbit_scroll_max(shell);
    if (steps > 0) {
        size_t add = unit * (size_t)steps;
        shell->scroll_back = (shell->scroll_back + add > max) ? max : shell->scroll_back + add;
    } else {
        size_t sub = unit * (size_t)(-steps);
        shell->scroll_back = (shell->scroll_back > sub) ? shell->scroll_back - sub : 0u;
    }
    if (shell->scroll_back == 0u) shell->new_output = 0u;
}

static void orbit_scroll_to_thumb(orbit_shell_t *shell, uint32_t mouse_y) {
    size_t max = orbit_scroll_max(shell);
    if (max == 0u || shell->bar_h <= shell->thumb_h) return;
    uint32_t span = shell->bar_h - shell->thumb_h;
    int64_t top = (int64_t)mouse_y - (int64_t)shell->drag_grab_y - (int64_t)shell->bar_y;
    if (top < 0) top = 0;
    if (top > (int64_t)span) top = span;
    // The top of the thumb is the first row shown: span is the oldest.
    size_t first = (size_t)(((uint64_t)top * max + span / 2u) / span);
    shell->scroll_back = max - first;
    if (shell->scroll_back == 0u) shell->new_output = 0u;
}

static const char *orbit_get_line(const orbit_shell_t *shell, size_t logical_index);
static uint32_t orbit_get_line_len(const orbit_shell_t *shell, size_t logical_index);

// Where the mouse is in the terminal's text (the nearest place), as sel_from.
static size_t orbit_terminal_place(const orbit_shell_t *shell, uint32_t mx, uint32_t my) {
    size_t row = my > shell->text_y ? (my - shell->text_y) / shell->cell_h : 0u;
    // half a cell on: past its middle the place is after the character
    size_t col = mx + shell->cell_w / 2u > shell->text_x ? (mx + shell->cell_w / 2u - shell->text_x) / shell->cell_w : 0u;
    if (shell->view_rows && row >= shell->view_rows) row = shell->view_rows - 1u;
    if (col > shell->rows_cols) col = shell->rows_cols;
    return (shell->view_start + row) * shell->rows_cols + col;
}

static uint8_t orbit_terminal_chosen(const orbit_shell_t *shell, size_t *from, size_t *to) {
    if (shell->sel_on != 2u || shell->sel_from == shell->sel_to || !shell->rows_cols) return 0u;
    *from = shell->sel_from < shell->sel_to ? shell->sel_from : shell->sel_to;
    *to = shell->sel_from < shell->sel_to ? shell->sel_to : shell->sel_from;
    return 1u;
}

// The chosen text to the clipboard: a line that goes on more rows is one line.
static void orbit_terminal_copy(sl_ctx_t *ctx, orbit_shell_t *shell) {
    size_t from, to, cap = 0u, n = 0u, cols = shell->rows_cols, row = 0u;
    if (!ctx || !orbit_terminal_chosen(shell, &from, &to)) return;
    char *out = NULL;
    for (size_t i = 0u; i <= shell->line_count; i++) {
        const char *line = i < shell->line_count ? orbit_get_line(shell, i) : shell->pending_line;
        size_t len = i < shell->line_count ? orbit_get_line_len(shell, i) : shell->pending_len;
        size_t rows = orbit_line_rows((uint32_t)len, (uint32_t)cols), at = row * cols, end = (row + rows) * cols;
        row += rows;
        if (end <= from) continue;
        if (at >= to) break;
        size_t a = from > at ? from - at : 0u, b = to - at < len ? to - at : len;
        while (line && a > 0u && a < len && ((uint8_t)line[a] & 0xC0u) == 0x80u) a--;   // whole characters
        while (line && b < len && ((uint8_t)line[b] & 0xC0u) == 0x80u) b++;
        size_t take = line && b > a ? b - a : 0u;
        if (n + take + 2u > cap) {
            size_t want = (n + take + 2u) * 2u;
            char *g = want <= ORBIT_TERMINAL_COPY_MAX ? (char *)realloc(out, want) : NULL;
            if (!g) break;
            out = g;
            cap = want;
        }
        if (take) peos_memcpy(out + n, line + a, take);
        n += take;
        if (to > end || (to > at + len && i < shell->line_count)) out[n++] = '\n';
    }
    while (n && out[n - 1u] == '\n') n--;   // a copy pasted at the prompt does not start by itself
    if (n) {
        out[n] = '\0';
        (void)sl_clipboard_set_text(out, (uint32_t)n);
        sl_clipboard_notify_copy(ctx, out, (uint32_t)n, (int32_t)ctx->cursor_x, (int32_t)ctx->cursor_y,
                                 (int32_t)ctx->cursor_x, (int32_t)ctx->cursor_y);
        printf("starlight: terminal: %u bytes copied\n", (unsigned)n);
    }
    free(out);
}

// The clipboard's text to the program, as if typed (what does not fit in its
// pipe is dropped: Starlight does not wait for a program that does not read).
static void orbit_terminal_paste(orbit_shell_t *shell) {
    uint32_t len = 0u;
    const char *text = sl_clipboard_current_text(&len);
    if (!text || !len || shell->child_pid <= 0 || shell->child_stdin_fd < 0) return;
    char buf[512];
    uint32_t sent = 0u, n = 0u;
    for (uint32_t i = 0u; i < len; i++) {
        char c = text[i];
        if (c == '\r') {
            if (i + 1u < len && text[i + 1u] == '\n') continue;
            c = '\n';
        }
        if (((uint8_t)c >= 0x20u && c != 0x7F) || c == '\n' || c == '\t') buf[n++] = c;   // no control character
        if (n < sizeof(buf) && i + 1u < len) continue;
        if (n && (int64_t)peos_fwrite_nb((uint64_t)shell->child_stdin_fd, buf, n) != (int64_t)n) break;
        sent += n;
        n = 0u;
    }
    shell->scroll_back = 0u;
    shell->new_output = 0u;
    printf("starlight: terminal: %u bytes pasted\n", (unsigned)sent);
}

// The wheel, the scrollbar, the "new output" pill, the text chosen.
static void orbit_terminal_mouse(sl_ctx_t *ctx, orbit_shell_t *shell, const sl_input_frame_t *frame) {
    if (!ctx || !shell || !frame) return;
    if (frame->mouse_wheel_y != 0) orbit_scroll_by(shell, frame->mouse_wheel_y, 0u);
    uint32_t mx = ctx->cursor_x, my = ctx->cursor_y;
    if (frame->mouse_left_pressed) {
        if (shell->pill_w && mx >= shell->pill_x && mx < shell->pill_x + shell->pill_w &&
            my >= shell->pill_y && my < shell->pill_y + shell->pill_h) {
            shell->scroll_back = 0u;
            shell->new_output = 0u;
        } else if (shell->bar_w && mx + 6u >= shell->bar_x && mx < shell->bar_x + shell->bar_w + 6u &&
                   my >= shell->bar_y && my < shell->bar_y + shell->bar_h) {
            shell->scroll_drag = 1u;
            uint8_t on_thumb = (my >= shell->thumb_y && my < shell->thumb_y + shell->thumb_h) ? 1u : 0u;
            shell->drag_grab_y = on_thumb ? my - shell->thumb_y : shell->thumb_h / 2u;
            orbit_scroll_to_thumb(shell, my);
        } else if (shell->rows_cols && shell->cell_w && shell->cell_h && mx + shell->cell_w >= shell->text_x &&
                   my + shell->cell_h >= shell->text_y) {   // the text: what is chosen starts here
            shell->sel_from = shell->sel_to = orbit_terminal_place(shell, mx, my);
            shell->sel_on = shell->sel_held = 1u;
            shell->body_changed = 1u;
        }
    } else if (shell->sel_held && (frame->mouse_buttons & 0x01u)) {
        size_t to = orbit_terminal_place(shell, mx, my);
        if (to != shell->sel_to) {
            shell->sel_to = to;
            shell->sel_on = 2u;
            shell->body_changed = 1u;
        }
    } else if (shell->scroll_drag && (frame->mouse_buttons & 0x01u)) {
        orbit_scroll_to_thumb(shell, my);
    }
    if (!(frame->mouse_buttons & 0x01u)) shell->scroll_drag = shell->sel_held = 0u;
    if (frame->clipboard_cmds & SL_CLIP_CMD_COPY) orbit_terminal_copy(ctx, shell);
    if (frame->clipboard_cmds & SL_CLIP_CMD_PASTE) orbit_terminal_paste(shell);
}

// The mouse over an SLUI app's pixels (the browser's page): where it is, in
// the pixels' own coordinates, presses and releases (a press inside is
// followed until it is let go) and the wheel.
static uint8_t orbit_ui_context_popup_rect(const orbit_shell_t *shell,
                                           uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);
static uint8_t orbit_ui_dropdown_popup_rect(const orbit_shell_t *shell,
                                            uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);

// A drag from the app's rows (drag_first): the press is remembered; past 6
// px with the left button held on one of those rows, the app is told once
// and the row's own click is cancelled (let go, it is not a click).
static void orbit_drag_rows_mouse(sl_ctx_t *ctx, orbit_shell_t *shell, const sl_input_frame_t *frame) {
    if (!ctx || shell->drag_count == 0u) return;
    if (frame->mouse_left_pressed) {
        shell->drag_armed = 1u;
        shell->drag_sent = 0u;
        shell->drag_px = ctx->cursor_x;
        shell->drag_py = ctx->cursor_y;
    }
    if (!(frame->mouse_buttons & 0x01u)) {
        shell->drag_armed = 0u;
        return;
    }
    if (!shell->drag_armed || shell->drag_sent) return;
    uint32_t dx = ctx->cursor_x > shell->drag_px ? ctx->cursor_x - shell->drag_px : shell->drag_px - ctx->cursor_x;
    uint32_t dy = ctx->cursor_y > shell->drag_py ? ctx->cursor_y - shell->drag_py : shell->drag_py - ctx->cursor_y;
    if (dx + dy < 6u) return;
    uint32_t id = shell->ui.ui.active_id;
    shell->drag_armed = 0u;
    if (id < shell->drag_first || id - shell->drag_first >= shell->drag_count) return;
    shell->drag_sent = 1u;
    shell->ui.ui.active_id = 0u;   // let go, the row is not clicked
    printf("starlight: drag begins on row %u\n", (unsigned)id);
    orbit_send_ui_event_drag_begin(shell, id);
}

// A press with the left button on no control inside a PRESS_ZONE (SLUI SDK
// 1.0.26): the app follows the mouse (POINTER down, moves, up, from the
// body's top left; out of the body too, as negative or larger numbers
// clamped at 0) until the button is let go. Nothing is sent otherwise.
static int orbit_ui_cmd_find_hovered(const sl_window_t *win, const orbit_shell_t *shell, uint32_t modal_select_id,
                                     uint32_t cursor_x, uint32_t cursor_y, uint32_t *out_id, uint32_t *out_x,
                                     uint32_t *out_y, uint32_t *out_w, uint32_t *out_h, size_t *out_idx);
static uint8_t orbit_ui_body_rect(const sl_window_t *win, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);
static uint8_t orbit_ui_cmd_rect(const sl_window_t *win, const orbit_ui_cmd_t *cmd,
                                 uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h);

// Under the mouse at the press, looked at now: the hover of the last move
// can be older (a move and a press in one frame, a slow VM).
static uint8_t orbit_press_zone_hit(orbit_shell_t *shell, uint32_t cx, uint32_t cy) {
    const sl_window_t *win = sl_window_get_focused();
    if (!win || !win->task || win->task->userdata != shell || !shell->ui.committed || !shell->ui.cmds) return 0u;
    uint32_t bx = 0u, by = 0u, bw = 0u, bh = 0u;
    if (!orbit_ui_body_rect(win, &bx, &by, &bw, &bh)) return 0u;
    uint8_t in = 0u;
    for (size_t i = 0u; i < shell->ui.cmd_count && !in; i++) {
        const orbit_ui_cmd_t *z = &shell->ui.cmds[i];
        uint32_t zx = 0u, zy = 0u, zw = 0u, zh = 0u;
        if (z->type != ORBIT_UI_CMD_PRESS_ZONE || !orbit_ui_cmd_rect(win, z, &zx, &zy, &zw, &zh)) continue;
        in = cx >= zx && cy >= zy && cx < zx + zw && cy < zy + zh;
    }
    if (!in) return 0u;
    uint32_t id = 0u, hx = 0u, hy = 0u, hw = 0u, hh = 0u;
    size_t idx = 0u;
    if (orbit_ui_cmd_find_hovered(win, shell, shell->ui.ui.select_open_id, cx, cy, &id, &hx, &hy, &hw, &hh, &idx))
        return 0u;   // a control: the press is its own
    shell->press_body_x = bx;
    shell->press_body_y = by;
    return 1u;
}

static void orbit_press_zone_mouse(sl_ctx_t *ctx, orbit_shell_t *shell, const sl_input_frame_t *frame) {
    if (!ctx) return;
    uint32_t buttons = frame->mouse_buttons & 0x07u, mods = orbit_mod_mask(shell);
    if (!shell->press_captured) {
        if (!frame->mouse_left_pressed) return;
        uint32_t ox = 0u, oy = 0u, ow = 0u, oh = 0u;
        if (orbit_ui_context_popup_rect(shell, &ox, &oy, &ow, &oh) || orbit_ui_dropdown_popup_rect(shell, &ox, &oy, &ow, &oh))
            return;   // a menu open: the press closes it
        if (!orbit_press_zone_hit(shell, ctx->cursor_x, ctx->cursor_y)) return;
        shell->press_captured = 1u;
        int32_t mx = (int32_t)ctx->cursor_x - (int32_t)shell->press_body_x;
        int32_t my = (int32_t)ctx->cursor_y - (int32_t)shell->press_body_y;
        shell->press_last_x = mx;
        shell->press_last_y = my;
        orbit_send_ui_event_pointer(shell, 2u, mx, my, buttons | 1u, mods, 0);   // SLUI_POINTER_DOWN
        if (!frame->mouse_left_released) return;   // a quick click in a slow VM: down and up in one frame
    }
    int32_t mx = (int32_t)ctx->cursor_x - (int32_t)shell->press_body_x;
    int32_t my = (int32_t)ctx->cursor_y - (int32_t)shell->press_body_y;
    if (frame->mouse_left_released || !(buttons & 1u)) {
        shell->press_captured = 0u;
        orbit_send_ui_event_pointer(shell, 3u, mx, my, buttons, mods, 0);   // SLUI_POINTER_UP
    } else if (mx != shell->press_last_x || my != shell->press_last_y) {
        orbit_send_ui_event_pointer(shell, 1u, mx, my, buttons, mods, 0);   // SLUI_POINTER_MOVE
        shell->press_last_x = mx;
        shell->press_last_y = my;
    }
}

static void orbit_pixels_mouse(sl_ctx_t *ctx, orbit_shell_t *shell, const sl_input_frame_t *frame) {
    orbit_pixels_t *px = &shell->pixels;
    if (!ctx || !px->base || !px->shown || px->view_w == 0u || px->view_h == 0u) return;
    // A menu or a list open over the pixels takes the mouse on it: a choice
    // there is not a click on the app's own surface too (0.14.0).
    uint32_t ox = 0u, oy = 0u, ow = 0u, oh = 0u;
    if ((orbit_ui_context_popup_rect(shell, &ox, &oy, &ow, &oh) || orbit_ui_dropdown_popup_rect(shell, &ox, &oy, &ow, &oh)) &&
        ctx->cursor_x >= ox && ctx->cursor_y >= oy && ctx->cursor_x < ox + ow && ctx->cursor_y < oy + oh) {
        return;
    }
    int32_t mx = (int32_t)ctx->cursor_x - px->view_x, my = (int32_t)ctx->cursor_y - px->view_y;
    uint8_t inside = (mx >= 0 && my >= 0 && (uint32_t)mx < px->view_w && (uint32_t)my < px->view_h) ? 1u : 0u;
    uint32_t buttons = frame->mouse_buttons & 0x07u;
    uint32_t mods = orbit_mod_mask(shell);
    if (ctx->pointer_locked && px->cursor == 4u && (frame->mouse_dx || frame->mouse_dy))
        orbit_send_ui_event_motion(shell, frame->mouse_dx, frame->mouse_dy, buttons, mods);
    uint8_t pressed = (frame->mouse_left_pressed || frame->mouse_right_pressed) ? 1u : 0u;
    uint8_t released = (frame->mouse_left_released || frame->mouse_right_released) ? 1u : 0u;
    if (pressed) {
        if (inside && !px->captured) {
            px->captured = 1u;
            px->focused = 1u;
        } else if (!inside) {
            px->focused = 0u;   // a press elsewhere takes the keyboard away
        }
    }
    if (!inside && !px->captured) return;
    if (pressed && px->captured) {
        orbit_send_ui_event_pointer(shell, 2u, mx, my, buttons | (frame->mouse_left_pressed ? 1u : 2u), mods, 0);   // SLUI_POINTER_DOWN
        if (released) {   // both in one frame (a quick click in a slow VM)
            orbit_send_ui_event_pointer(shell, 3u, mx, my, buttons, mods, 0);
            if (!buttons) px->captured = 0u;
        }
    } else if (released && px->captured) {
        orbit_send_ui_event_pointer(shell, 3u, mx, my, buttons, mods, 0);   // SLUI_POINTER_UP
        if (!buttons) px->captured = 0u;
    } else if (mx != px->last_x || my != px->last_y || buttons != px->last_buttons) {
        orbit_send_ui_event_pointer(shell, 1u, mx, my, buttons, mods, 0);   // SLUI_POINTER_MOVE
    }
    if (frame->mouse_wheel_y != 0 && inside) {
        orbit_send_ui_event_pointer(shell, 4u, mx, my, buttons, mods, frame->mouse_wheel_y);
    }
    px->last_x = mx;
    px->last_y = my;
    px->last_buttons = buttons;
}

static uint16_t orbit_norm_keycode(uint16_t code) {
    if ((code & 0xFF00u) == 0xE000u) {
        return (uint16_t)(code & 0x00FFu);
    }
    return code;
}

static uint8_t orbit_clip_intersect(uint32_t ax, uint32_t ay, uint32_t aw, uint32_t ah,
                                    uint32_t bx, uint32_t by, uint32_t bw, uint32_t bh,
                                    uint32_t *ox, uint32_t *oy, uint32_t *ow, uint32_t *oh);

static void orbit_on_input(sl_ctx_t *ctx, const sl_input_frame_t *frame,
                           const peos_input_event_t *event, void *userdata) {

    orbit_shell_t *shell = (orbit_shell_t *)userdata;
    if (!shell) return;

    // The user acts on this app: a key, a button pressed or let go on what it
    // draws, a paste (orbit_clipboard_allowed).
    if (event) {
        if (event->pressed) sl_app_host_gesture(shell);
    } else if (frame) {
        if (frame->mouse_left_pressed || frame->mouse_left_released || frame->mouse_right_pressed || frame->mouse_right_released) {
            const sl_window_t *front = sl_window_get_focused();
            uint32_t bx, by, bw, bh;
            if (front && front->task && front->task->userdata == shell) {
                sl_window_body_rect(front, &bx, &by, &bw, &bh);
                if (ctx->cursor_x >= bx && ctx->cursor_y >= by && ctx->cursor_x < bx + bw && ctx->cursor_y < by + bh)
                    sl_app_host_gesture(shell);
            }
        }
        if (frame->clipboard_cmds & SL_CLIP_CMD_PASTE) shell->paste_ns = peos_time_ns();
    }

    if (frame) {
        shell->ui.mouse_down = (frame->mouse_buttons & 0x01u) ? 1u : 0u;
        shell->ui.mouse_pressed = frame->mouse_left_pressed;
        shell->ui.mouse_released = frame->mouse_left_released;
        shell->ui.mouse_r_down = (frame->mouse_buttons & 0x02u) ? 1u : 0u;
        // The right click, for the menus (a zone's, a field's): when the
        // button is let go, as on Windows (docs/gesture-plan.md, phase 1);
        // an app that holds the pointer (a game) still gets the press.
        shell->ui.mouse_r_pressed = frame->mouse_right_released;
        shell->ui.mouse_r_released = frame->mouse_right_released;
        shell->ui.mouse_wheel_x = frame->mouse_wheel_x;
        shell->ui.mouse_wheel_y = frame->mouse_wheel_y;
        shell->ui.clipboard_cmds = frame->clipboard_cmds;
        // Caps+A and Caps+S while no field has the keyboard: the app's
        // (SLUI SDK 1.0.13: Curiosity pastes a file). With pixels too, clicked
        // or not (2026-12-22: Caps+A on a picture Orion had just opened did
        // nothing).
        if (shell->ui.enabled && shell->ui.ui.focused_id == 0u) {
            if (shell->ui.clipboard_cmds & SL_CLIP_CMD_COPY) orbit_send_ui_event_clipcmd(shell, "copy");
            if (shell->ui.clipboard_cmds & SL_CLIP_CMD_PASTE) orbit_send_ui_event_clipcmd(shell, "paste");
            if (shell->ui.clipboard_cmds & SL_CLIP_CMD_UNDO) orbit_send_ui_event_clipcmd(shell, "undo");
            if (shell->ui.clipboard_cmds & SL_CLIP_CMD_REDO) orbit_send_ui_event_clipcmd(shell, "redo");
            if (shell->ui.clipboard_cmds & SL_CLIP_CMD_CUT) orbit_send_ui_event_clipcmd(shell, "cut");
            shell->ui.clipboard_cmds &= ~(uint32_t)(SL_CLIP_CMD_COPY | SL_CLIP_CMD_PASTE | SL_CLIP_CMD_UNDO |
                                                    SL_CLIP_CMD_REDO | SL_CLIP_CMD_CUT);
        }
        shell->caps_lock_on = frame->caps_lock_on;
        if (!event && shell->crashed && shell->child_pid <= 0 && frame->mouse_left_pressed && shell->crash_btn_w) {
            uint32_t mx = ctx->cursor_x, my = ctx->cursor_y;
            if (my >= shell->crash_btn_y && my < shell->crash_btn_y + 44u) {
                if (mx >= shell->crash_reopen_x && mx < shell->crash_reopen_x + shell->crash_btn_w) orbit_crash_reopen(shell);
                else if (mx >= shell->crash_close_x && mx < shell->crash_close_x + shell->crash_btn_w) shell->ended = 1u;
            }
        } else if (!event && orbit_is_text_terminal(shell)) orbit_terminal_mouse(ctx, shell, frame);
        if (!event && shell->ui.enabled && shell->ui.committed) orbit_pixels_mouse(ctx, shell, frame);
        if (!event && shell->ui.enabled && shell->ui.committed) orbit_drag_rows_mouse(ctx, shell, frame);
        if (!event && shell->ui.enabled && shell->ui.committed) orbit_press_zone_mouse(ctx, shell, frame);
    }

    if (!event) return;

    uint16_t code = orbit_norm_keycode(event->code);
    uint8_t key_ix = (uint8_t)(code & 0xFFu);

    if (sl_keyboard_event_is_altgr(event)) {
        shell->altgr_down = event->pressed ? 1u : 0u;
    } else if (code == PEOS_KEY_LSHIFT || code == PEOS_KEY_RSHIFT) {
        shell->shift_down = event->pressed ? 1u : 0u;
    } else if (code == PEOS_KEY_LCTRL || code == PEOS_KEY_RCTRL_NORM) {
        shell->ctrl_down = event->pressed ? 1u : 0u;
    } else if (code == PEOS_KEY_LALT) {
        shell->alt_down = event->pressed ? 1u : 0u;
    } else if (code == PEOS_KEY_LSUPER_NORM || code == PEOS_KEY_RSUPER_NORM) {
        shell->super_down = event->pressed ? 1u : 0u;
    }

    if (shell->ui.enabled && shell->ui.committed) {
        uint8_t was_down = shell->ui.key_down[key_ix];
        uint32_t mods = orbit_mod_mask(shell);
        // The keycode is the same for the keypad's 8 and the arrow up (0x48):
        // SLUI_MOD_KEYPAD tells them apart (SLUI SDK 1.0.21).
        if (sl_keyboard_code_is_keypad(event->code)) mods |= (1u << 4);   // SLUI_MOD_KEYPAD
        if (event->pressed && orbit_ui_enter_presses_focus(shell, code)) {
            // Enter or the space on the control the focus ring shows: that
            // control is pressed (keyboard navigation, below), and the app
            // does not also get the key (2026-11-18: in a confirmation,
            // Enter on "Cancel" also ran the dialog's Enter = OK)
            shell->ui.key_down[key_ix] = 1u;   // its repeats are repeats (they press nothing)
        } else if (event->pressed) {
            if (was_down) orbit_send_ui_event_key(shell, "KEY_REPEAT", code, mods);
            else orbit_send_ui_event_key(shell, "KEY_DOWN", code, mods);
            shell->ui.key_down[key_ix] = 1u;
        } else {
            orbit_send_ui_event_key(shell, "KEY_UP", code, mods);
            shell->ui.key_down[key_ix] = 0u;
        }
        if (shell->ui.key_event_count < 16u) {
            peos_input_event_t *kept = &shell->ui.key_events[shell->ui.key_event_count++];
            *kept = *event;
            // a key held down: the navigation does not press again on it
            // (2026-11-19: Enter held a moment in a slow QEMU created a folder,
            // then pressed the focused "back" twice)
            kept->reserved = (event->pressed && was_down) ? 1u : 0u;
        }
        // Typing on the pixels, or in an app without pixels, while no control
        // has the keyboard: the characters (SLUI SDK 1.0.11).
        if (event->pressed && (shell->pixels.base ? shell->pixels.focused : 1u) &&
            shell->ui.ui.focused_id == 0u && !shell->ctrl_down && !shell->alt_down) {
            char text[8];
            size_t n = sl_keyboard_translate_event(event, shell->shift_down, shell->caps_lock_on,
                                                   shell->altgr_down, text, sizeof(text));
            for (size_t i = 0u; i < n;) {
                uint8_t c = (uint8_t)text[i];
                uint32_t cp = c, len = 1u;
                if (c >= 0xF0u && i + 3u < n) { cp = c & 0x07u; len = 4u; }
                else if (c >= 0xE0u && i + 2u < n) { cp = c & 0x0Fu; len = 3u; }
                else if (c >= 0xC0u && i + 1u < n) { cp = c & 0x1Fu; len = 2u; }
                for (uint32_t k = 1u; k < len; k++) cp = (cp << 6) | ((uint8_t)text[i + k] & 0x3Fu);
                if (cp >= 0x20u && cp != 0x7Fu) orbit_send_ui_event_char(shell, cp);
                i += len;
            }
        }
        return;
    }

    if (code == PEOS_KEY_LSHIFT || code == PEOS_KEY_RSHIFT ||
        code == PEOS_KEY_LCTRL || code == PEOS_KEY_RCTRL_NORM ||
        code == PEOS_KEY_LALT || sl_keyboard_event_is_altgr(event) ||
        code == PEOS_KEY_LSUPER_NORM || code == PEOS_KEY_RSUPER_NORM) {
        if (shell->surface.active || shell->surface.receiving) {
            orbit_send_fb_key(shell, code, event->pressed ? 1u : 0u);
        }
        return;
    }

    if (shell->surface.active || shell->surface.receiving) {
        orbit_send_fb_key(shell, code, event->pressed ? 1u : 0u);
        return;
    }

    if (!event->pressed) return;

    // Ctrl+Shift+C and Ctrl+Shift+V with the regular shortcuts: copied and
    // pasted (orbit_terminal_mouse), not typed.
    if (sl_input_classic() && shell->ctrl_down && shell->shift_down && (code == PEOS_KEY_C || code == PEOS_KEY_V)) return;
    if (shell->sel_on) {   // typing: nothing chosen any more
        shell->sel_on = shell->sel_held = 0u;
        shell->body_changed = 1u;
    }

    // Shift+PgUp/PgDn scroll the output; any other key brings it back down.
    uint16_t raw = event->code;
    if (shell->shift_down && (raw == 0xE049u || raw == 0xE051u)) {
        orbit_scroll_by(shell, raw == 0xE049u ? 1 : -1, 1u);
        return;
    }
    shell->scroll_back = 0u;
    shell->new_output = 0u;

    // The navigation keys reach the program as the usual ANSI sequences.
    const char *seq = NULL;
    switch (raw) {
    case PEOS_KEY_UP:    seq = "\x1b[A"; break;
    case PEOS_KEY_DOWN:  seq = "\x1b[B"; break;
    case PEOS_KEY_RIGHT: seq = shell->ctrl_down ? "\x1b[1;5C" : "\x1b[C"; break;
    case PEOS_KEY_LEFT:  seq = shell->ctrl_down ? "\x1b[1;5D" : "\x1b[D"; break;
    case PEOS_KEY_HOME:  seq = "\x1b[H"; break;
    case PEOS_KEY_END:   seq = "\x1b[F"; break;
    case 0xE053u:        seq = "\x1b[3~"; break;   // Delete
    case 0xE049u:        seq = "\x1b[5~"; break;   // PgUp
    case 0xE051u:        seq = "\x1b[6~"; break;   // PgDn
    default: break;
    }
    if (seq) {
        if (shell->child_pid > 0) orbit_send_input(shell, seq, peos_strlen(seq));
        return;
    }

    // The card of an app ended with an error: Enter reopens it, Esc closes
    // the window, other keys do nothing.
    if (shell->crashed && shell->child_pid <= 0) {
        if (code == PEOS_KEY_ENTER) orbit_crash_reopen(shell);
        else if (code == PEOS_KEY_ESC) shell->ended = 1u;
        return;
    }
    // Tab: Orbit completes the name (the keymaps have no text for it).
    if (code == PEOS_KEY_TAB) {
        if (shell->child_pid > 0) orbit_send_input(shell, "\t", 1u);
        return;
    }
    if (code == PEOS_KEY_ENTER) {
        if (shell->child_pid <= 0) {
            if (!orbit_spawn_process(shell)) {
                orbit_push_start_failed(shell);
            }
        } else {
            orbit_send_input(shell, "\n", 1u);
        }
        return;
    }

    if (code == ORBIT_KEY_BACKSPACE) {
        orbit_send_input(shell, "\b", 1u);
        return;
    }

    char input[8];
    size_t input_len = sl_keyboard_translate_event(event, shell->shift_down,
                                                   shell->caps_lock_on,
                                                   shell->altgr_down,
                                                   input, sizeof(input));
    if (input_len == 0u) return;
    // Ctrl+letter is the control character, as on any terminal (Ctrl+R
    // searches Orbit's history, Ctrl+C drops the line).
    if (shell->ctrl_down && input_len == 1u) {
        char c = input[0];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c >= 'a' && c <= 'z') input[0] = (char)(c - 'a' + 1);
    }

    orbit_send_input(shell, input, input_len);
}

static void orbit_select_option_text(const char *options_pipe, uint32_t selected,
                                     char *out, size_t out_cap) {
    if (!out || out_cap == 0u) return;
    out[0] = '\0';
    if (!options_pipe || options_pipe[0] == '\0') return;

    uint32_t idx = 0u;
    const char *start = options_pipe;
    const char *p = options_pipe;
    while (1) {
        if (*p == '|' || *p == '\0') {
            if (idx == selected) {
                size_t n = 0u;
                while (start[n] && start + n < p && n + 1u < out_cap) {
                    out[n] = start[n];
                    n++;
                }
                out[n] = '\0';
                return;
            }
            if (*p == '\0') break;
            idx++;
            start = p + 1;
        }
        if (*p == '\0') break;
        p++;
    }

    orbit_copy_str(out, out_cap, options_pipe);
}

static int orbit_context_find_zone_hovered(const orbit_shell_t *shell,
                                           uint32_t cursor_x, uint32_t cursor_y,
                                           uint32_t body_x, uint32_t body_y,
                                           uint32_t body_w, uint32_t body_h,
                                           size_t *out_idx) {
    if (!shell || !shell->ui.cmds || !out_idx) return 0;
    for (size_t i = shell->ui.cmd_count; i > 0u; i--) {
        size_t idx = i - 1u;
        const orbit_ui_cmd_t *cmd = &shell->ui.cmds[idx];
        if (cmd->type != ORBIT_UI_CMD_CONTEXT_MENU || !cmd->enabled || cmd->id == 0u) continue;
        uint32_t x = body_x + cmd->x;
        uint32_t y = body_y + cmd->y;
        uint32_t w = cmd->w;
        uint32_t h = cmd->h;
        if (w == 0u || h == 0u) continue;
        if (!orbit_clip_intersect(body_x, body_y, body_w, body_h, x, y, w, h, &x, &y, &w, &h)) continue;
        if (cursor_x >= x && cursor_y >= y && cursor_x < (x + w) && cursor_y < (y + h)) {
            *out_idx = idx;
            return 1;
        }
    }
    return 0;
}

static int orbit_context_find_zone_by_id(const orbit_shell_t *shell, uint32_t id, size_t *out_idx) {
    if (!shell || !shell->ui.cmds || !out_idx || id == 0u) return 0;
    for (size_t i = 0u; i < shell->ui.cmd_count; i++) {
        const orbit_ui_cmd_t *cmd = &shell->ui.cmds[i];
        if (cmd->type != ORBIT_UI_CMD_CONTEXT_MENU) continue;
        if (cmd->id != id) continue;
        if (!cmd->enabled || cmd->min_v == 0u || !cmd->text || cmd->text[0] == '\0') return 0;
        *out_idx = i;
        return 1;
    }
    return 0;
}

static void orbit_context_compute_popup(sl_ctx_t *ctx, const orbit_shell_t *shell, const orbit_ui_cmd_t *zone,
                                        uint32_t body_x, uint32_t body_y, uint32_t body_w, uint32_t body_h,
                                        uint32_t anchor_x, uint32_t anchor_y,
                                        uint32_t *out_x, uint32_t *out_y, uint32_t *out_w, uint32_t *out_h,
                                        uint32_t *out_row_h, uint32_t *out_visible, uint32_t *out_max_start) {
    if (!zone || !out_x || !out_y || !out_w || !out_h || !out_row_h || !out_visible || !out_max_start) return;
    uint32_t option_count = zone->min_v;
    uint32_t row_h = sl_context_menu_row_h(ctx);
    uint32_t desired_items = (option_count < 10u) ? option_count : 10u;
    if (desired_items == 0u) desired_items = 1u;

    // Each option "label\tkey" measured as the menu draws it (the key at the
    // right: context_menu_renderer.c, the release 0.18.0 plan, point 1).
    orbit_context_label_source_t src = { zone };
    uint32_t popup_w = sl_context_menu_width(ctx, orbit_context_label_cb, &src, option_count);
    if (option_count > desired_items) popup_w += 8u; // room for scrollbar when needed
    if (popup_w < 180u) popup_w = 180u;
    if (popup_w > 420u) popup_w = 420u;
    if (popup_w > body_w) popup_w = body_w;

    // The rows that fit under and over the pointer, with their groups' lines.
    uint32_t room_below = (body_y + body_h > anchor_y) ? (body_y + body_h - anchor_y) : 0u;
    uint32_t room_above = (anchor_y > body_y) ? (anchor_y - body_y) : 0u;
    uint32_t pads = 2u * sl_context_menu_pad(ctx), fit_below = 0u, fit_above = 0u;
    for (uint32_t n = 1u; n <= desired_items; n++) {
        uint32_t need = sl_context_menu_height(ctx, orbit_context_label_cb, &src, option_count, n) - pads;
        if (need <= room_below) fit_below = n;
        if (need <= room_above) fit_above = n;
    }
    uint8_t open_above = 0u;
    uint32_t fit_items = fit_below;
    if (fit_items == 0u && fit_above > 0u) {
        fit_items = fit_above;
        open_above = 1u;
    } else if (fit_below < desired_items && fit_above > fit_below) {
        fit_items = fit_above;
        open_above = 1u;
    }
    if (fit_items == 0u) fit_items = 1u;

    uint32_t visible_items = desired_items;
    if (visible_items > fit_items) visible_items = fit_items;
    if (visible_items == 0u) visible_items = 1u;

    uint32_t popup_h = sl_context_menu_height(ctx, orbit_context_label_cb, &src, option_count, visible_items);
    uint32_t px = anchor_x;
    uint32_t py = open_above ? ((anchor_y >= popup_h) ? (anchor_y - popup_h) : body_y) : anchor_y;
    if (px + popup_w > body_x + body_w) px = body_x + body_w - popup_w;
    if (px < body_x) px = body_x;
    if (py + popup_h > body_y + body_h) py = (anchor_y >= popup_h) ? (anchor_y - popup_h) : body_y;
    if (py < body_y) py = body_y;
    if (py + popup_h > body_y + body_h && body_h >= popup_h) py = body_y + body_h - popup_h;

    uint32_t max_start = (option_count > visible_items) ? (option_count - visible_items) : 0u;
    (void)shell;
    *out_x = px;
    *out_y = py;
    *out_w = popup_w;
    *out_h = popup_h;
    *out_row_h = row_h;
    *out_visible = visible_items;
    *out_max_start = max_start;
}

static uint8_t orbit_clip_intersect(uint32_t ax, uint32_t ay, uint32_t aw, uint32_t ah,
                                    uint32_t bx, uint32_t by, uint32_t bw, uint32_t bh,
                                    uint32_t *ox, uint32_t *oy, uint32_t *ow, uint32_t *oh) {
    if (!ox || !oy || !ow || !oh || aw == 0u || ah == 0u || bw == 0u || bh == 0u) return 0u;
    // a corner may be negative (an app's row half above its window)
    int64_t x0 = (int32_t)ax > (int32_t)bx ? (int32_t)ax : (int32_t)bx;
    int64_t y0 = (int32_t)ay > (int32_t)by ? (int32_t)ay : (int32_t)by;
    int64_t ax1 = (int64_t)(int32_t)ax + aw, bx1 = (int64_t)(int32_t)bx + bw;
    int64_t ay1 = (int64_t)(int32_t)ay + ah, by1 = (int64_t)(int32_t)by + bh;
    int64_t x1 = ax1 < bx1 ? ax1 : bx1, y1 = ay1 < by1 ? ay1 : by1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 <= x0 || y1 <= y0) return 0u;

    *ox = (uint32_t)x0;
    *oy = (uint32_t)y0;
    *ow = (uint32_t)(x1 - x0);
    *oh = (uint32_t)(y1 - y0);
    return 1u;
}

static uint8_t orbit_ui_body_rect(const sl_window_t *win,
                                  uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h) {
    if (!win || !x || !y || !w || !h) return 0u;
    uint32_t bx, by, bw, bh;
    sl_window_body_rect(win, &bx, &by, &bw, &bh);
    if (bw == 0u || bh == 0u) return 0u;
    *x = bx; *y = by; *w = bw; *h = bh;
    return 1u;
}

static int orbit_ui_cmd_is_interactive(const orbit_ui_cmd_t *cmd) {
    if (!cmd || !cmd->enabled) return 0;
    switch (cmd->type) {
        case ORBIT_UI_CMD_BUTTON:
        case ORBIT_UI_CMD_TAB:
        case ORBIT_UI_CMD_MENU_ITEM:   // not focusable: the app moves through its panel with the arrows
        case ORBIT_UI_CMD_SLIDER:
        case ORBIT_UI_CMD_TOGGLE:
        case ORBIT_UI_CMD_SELECT:
        case ORBIT_UI_CMD_SEGMENT:
        case ORBIT_UI_CMD_SWATCH:
        case ORBIT_UI_CMD_TEXT_INPUT:
        case ORBIT_UI_CMD_TEXT_AREA:
        case ORBIT_UI_CMD_SCROLL_V:
        case ORBIT_UI_CMD_LIST_ITEM:
        case ORBIT_UI_CMD_PANEL:
            return 1;
        default:
            return 0;
    }
}

static int orbit_ui_cmd_is_focusable(const orbit_ui_cmd_t *cmd) {
    if (!cmd || !cmd->enabled) return 0;
    switch (cmd->type) {
        case ORBIT_UI_CMD_BUTTON:
        case ORBIT_UI_CMD_TAB:
        case ORBIT_UI_CMD_SLIDER:
        case ORBIT_UI_CMD_TOGGLE:
        case ORBIT_UI_CMD_SELECT:
        case ORBIT_UI_CMD_SEGMENT:
        case ORBIT_UI_CMD_SWATCH:
        case ORBIT_UI_CMD_TEXT_INPUT:
        case ORBIT_UI_CMD_TEXT_AREA:
        case ORBIT_UI_CMD_SCROLL_V:
        case ORBIT_UI_CMD_LIST_ITEM:
            return 1;
        default:
            return 0;
    }
}

static uint8_t orbit_ui_cmd_enabled_for_modal(const orbit_ui_cmd_t *cmd, uint32_t modal_select_id) {
    if (!cmd || !cmd->enabled) return 0u;
    if (modal_select_id != 0u && cmd->id != modal_select_id) return 0u;
    return 1u;
}

static int orbit_ui_find_focusable_index(const orbit_shell_t *shell, uint32_t modal_select_id,
                                         uint32_t id, size_t *out_idx) {
    if (!shell || !shell->ui.cmds || shell->ui.cmd_count == 0u || !out_idx || id == 0u) return 0;
    for (size_t i = 0u; i < shell->ui.cmd_count; i++) {
        const orbit_ui_cmd_t *cmd = &shell->ui.cmds[i];
        if (cmd->id != id) continue;
        if (!orbit_ui_cmd_is_focusable(cmd)) return 0;
        if (!orbit_ui_cmd_enabled_for_modal(cmd, modal_select_id)) return 0;
        *out_idx = i;
        return 1;
    }
    return 0;
}

static int orbit_ui_find_next_focusable(const orbit_shell_t *shell, uint32_t modal_select_id,
                                        uint32_t current_id, int dir, uint32_t *out_id) {
    if (!shell || !shell->ui.cmds || shell->ui.cmd_count == 0u || !out_id) return 0;
    size_t start = 0u;
    int has_current = orbit_ui_find_focusable_index(shell, modal_select_id, current_id, &start);
    size_t count = shell->ui.cmd_count;
    if (count == 0u) return 0;
    if (dir >= 0) {
        size_t i = has_current ? ((start + 1u) % count) : 0u;
        for (size_t step = 0u; step < count; step++) {
            const orbit_ui_cmd_t *cmd = &shell->ui.cmds[i];
            if (orbit_ui_cmd_is_focusable(cmd) && orbit_ui_cmd_enabled_for_modal(cmd, modal_select_id)) {
                *out_id = cmd->id;
                return 1;
            }
            i = (i + 1u) % count;
        }
    } else {
        size_t i = has_current ? ((start + count - 1u) % count) : (count - 1u);
        for (size_t step = 0u; step < count; step++) {
            const orbit_ui_cmd_t *cmd = &shell->ui.cmds[i];
            if (orbit_ui_cmd_is_focusable(cmd) && orbit_ui_cmd_enabled_for_modal(cmd, modal_select_id)) {
                *out_id = cmd->id;
                return 1;
            }
            i = (i + count - 1u) % count;
        }
    }
    return 0;
}

static void orbit_ui_draw_nav_focus_ring(sl_ui_ctx_t *ui, const orbit_ui_cmd_t *cmd,
                                         uint32_t x, uint32_t y) {
    if (!ui || !cmd || cmd->w < 2u || cmd->h < 2u) return;
    sl_ui_rect(ui, x, y, cmd->w, 1u, SL_UI_COLOR_BORDER_FOCUS);
    sl_ui_rect(ui, x, y + cmd->h - 1u, cmd->w, 1u, SL_UI_COLOR_BORDER_FOCUS);
    sl_ui_rect(ui, x, y, 1u, cmd->h, SL_UI_COLOR_BORDER_FOCUS);
    sl_ui_rect(ui, x + cmd->w - 1u, y, 1u, cmd->h, SL_UI_COLOR_BORDER_FOCUS);
}

static size_t orbit_ui_find_enclosing_scroll_index(const orbit_shell_t *shell, size_t cmd_idx) {
    if (!shell || !shell->ui.cmds || cmd_idx >= shell->ui.cmd_count) return (size_t)-1;
    uint32_t depth = 0u;
    for (size_t i = cmd_idx; i > 0u; i--) {
        const orbit_ui_cmd_t *c = &shell->ui.cmds[i - 1u];
        if (c->type == ORBIT_UI_CMD_CLIP_POP) {
            depth++;
            continue;
        }
        if (c->type == ORBIT_UI_CMD_CLIP_PUSH) {
            if (depth == 0u) {
                if ((i - 1u) > 0u) {
                    size_t prev = i - 2u;
                    if (shell->ui.cmds[prev].type == ORBIT_UI_CMD_SCROLL_V) return prev;
                }
                return (size_t)-1;
            }
            depth--;
        }
    }
    return (size_t)-1;
}

static uint8_t orbit_ui_scroll_step(orbit_shell_t *shell, size_t scroll_idx, int dir, uint32_t preferred_step) {
    if (!shell || !shell->ui.cmds || scroll_idx >= shell->ui.cmd_count) return 0u;
    orbit_ui_cmd_t *scroll = &shell->ui.cmds[scroll_idx];
    if (scroll->type != ORBIT_UI_CMD_SCROLL_V) return 0u;
    if (scroll->h == 0u) return 0u;

    uint32_t max_off = (scroll->max_v > scroll->h) ? (scroll->max_v - scroll->h) : 0u;
    if (scroll->value > max_off) scroll->value = max_off;

    uint32_t step = preferred_step;
    if (step < 8u) step = 8u;
    if (step > scroll->h) step = scroll->h;
    if (step == 0u) step = 8u;

    uint32_t prev = scroll->value;
    if (dir < 0) {
        scroll->value = (scroll->value > step) ? (scroll->value - step) : 0u;
    } else {
        uint64_t nv = (uint64_t)scroll->value + (uint64_t)step;
        scroll->value = (nv < (uint64_t)max_off) ? (uint32_t)nv : max_off;
    }

    if (scroll->value != prev) {
        orbit_send_ui_event_scroll_v(shell, scroll->id, scroll->value);
        return 1u;
    }
    return 0u;
}

static void orbit_ui_scroll_focus_into_view(orbit_shell_t *shell, size_t focus_idx) {
    if (!shell || !shell->ui.cmds || focus_idx >= shell->ui.cmd_count) return;
    orbit_ui_cmd_t *focused = &shell->ui.cmds[focus_idx];

    /* Find the nearest enclosing CLIP_PUSH for this control. */
    size_t clip_idx = shell->ui.cmd_count;
    uint32_t depth = 0u;
    for (size_t i = focus_idx; i > 0u; i--) {
        const orbit_ui_cmd_t *c = &shell->ui.cmds[i - 1u];
        if (c->type == ORBIT_UI_CMD_CLIP_POP) {
            depth++;
            continue;
        }
        if (c->type == ORBIT_UI_CMD_CLIP_PUSH) {
            if (depth == 0u) {
                clip_idx = i - 1u;
                break;
            }
            depth--;
        }
    }
    if (clip_idx >= shell->ui.cmd_count) return;
    if (clip_idx == 0u) return;

    orbit_ui_cmd_t *clip = &shell->ui.cmds[clip_idx];
    orbit_ui_cmd_t *scroll = &shell->ui.cmds[clip_idx - 1u];
    if (scroll->type != ORBIT_UI_CMD_SCROLL_V) return;
    if (scroll->h == 0u) return;

    uint32_t max_off = (scroll->max_v > scroll->h) ? (scroll->max_v - scroll->h) : 0u;
    if (scroll->value > max_off) scroll->value = max_off;

    uint32_t clip_top = clip->y;
    uint32_t clip_bottom = clip->y + clip->h;
    uint32_t focus_top = focused->y;
    uint32_t focus_bottom = focused->y + focused->h;

    uint32_t new_off = scroll->value;
    if (focus_top < clip_top) {
        uint32_t delta = clip_top - focus_top;
        new_off = (new_off > delta) ? (new_off - delta) : 0u;
    } else if (focus_bottom > clip_bottom) {
        uint32_t delta = focus_bottom - clip_bottom;
        uint64_t nv = (uint64_t)new_off + (uint64_t)delta;
        new_off = (nv < (uint64_t)max_off) ? (uint32_t)nv : max_off;
    }

    if (new_off != scroll->value) {
        scroll->value = new_off;
        orbit_send_ui_event_scroll_v(shell, scroll->id, scroll->value);
    }
}

static void orbit_ui_apply_keyboard_navigation(orbit_shell_t *shell) {
    if (!shell || !shell->ui.enabled || !shell->ui.committed || !shell->ui.cmds || shell->ui.cmd_count == 0u) return;
    // The app's pixels have the keyboard (a page: Tab, Enter and the space
    // are its own): no moving between the controls until one is clicked.
    if (shell->pixels.focused && shell->ui.ui.focused_id == 0u) return;
    uint32_t modal_select_id = shell->ui.ui.select_open_id;

    size_t focus_idx = 0u;
    if (!orbit_ui_find_focusable_index(shell, modal_select_id, shell->ui.nav_focus_id, &focus_idx)) {
        uint32_t first_id = 0u;
        if (orbit_ui_find_next_focusable(shell, modal_select_id, 0u, +1, &first_id)) {
            shell->ui.nav_focus_id = first_id;
            (void)orbit_ui_find_focusable_index(shell, modal_select_id, shell->ui.nav_focus_id, &focus_idx);
        } else {
            shell->ui.nav_focus_id = 0u;
            shell->ui.ui.focused_id = 0u;
            return;
        }
    }

    for (uint8_t i = 0u; i < shell->ui.key_event_count; i++) {
        peos_input_event_t *ev = &shell->ui.key_events[i];
        uint16_t code = orbit_norm_keycode(ev->code);
        if (code == PEOS_KEY_LSHIFT || code == PEOS_KEY_RSHIFT) continue;
        // The keypad's digits move no focus (its 8 is not the arrow up); its Enter presses.
        if (code != PEOS_KEY_ENTER && sl_keyboard_code_is_keypad(ev->code)) continue;
        if (!ev->pressed) continue;

        if (code == PEOS_KEY_TAB) {
            if (!shell->shift_down) {
                size_t cur_idx = 0u;
                if (orbit_ui_find_focusable_index(shell, modal_select_id, shell->ui.nav_focus_id, &cur_idx)) {
                    orbit_ui_cmd_t *cur = &shell->ui.cmds[cur_idx];
                    if (cur->type == ORBIT_UI_CMD_TEXT_INPUT || cur->type == ORBIT_UI_CMD_TEXT_AREA) {
                        /* Keep Tab inside text controls; only Shift+Tab leaves field focus. */
                        continue;
                    }
                }
            }
            uint32_t next_id = 0u;
            int dir = shell->shift_down ? -1 : +1;
            size_t current_scroll = orbit_ui_find_enclosing_scroll_index(shell, focus_idx);
            if (orbit_ui_find_next_focusable(shell, modal_select_id, shell->ui.nav_focus_id, dir, &next_id)) {
                size_t next_idx = 0u;
                size_t next_scroll = (size_t)-1;
                if (orbit_ui_find_focusable_index(shell, modal_select_id, next_id, &next_idx)) {
                    next_scroll = orbit_ui_find_enclosing_scroll_index(shell, next_idx);
                }
                if (current_scroll != (size_t)-1 && next_scroll != current_scroll) {
                    uint32_t step = shell->ui.cmds[focus_idx].h + 6u;
                    if (orbit_ui_scroll_step(shell, current_scroll, dir, step)) {
                        shell->ui.keyboard_nav_active = 1u;
                        continue;
                    }
                }
                shell->ui.keyboard_nav_active = 1u;
                shell->ui.nav_focus_id = next_id;
                (void)orbit_ui_find_focusable_index(shell, modal_select_id, shell->ui.nav_focus_id, &focus_idx);
                const orbit_ui_cmd_t *f = &shell->ui.cmds[focus_idx];
                if (f->type == ORBIT_UI_CMD_TEXT_INPUT || f->type == ORBIT_UI_CMD_TEXT_AREA) {
                    shell->ui.ui.focused_id = f->id;
                } else {
                    shell->ui.ui.focused_id = 0u;
                }
                orbit_ui_scroll_focus_into_view(shell, focus_idx);
            } else if (current_scroll != (size_t)-1) {
                uint32_t step = shell->ui.cmds[focus_idx].h + 6u;
                if (orbit_ui_scroll_step(shell, current_scroll, dir, step)) {
                    shell->ui.keyboard_nav_active = 1u;
                    continue;
                }
            }
            continue;
        }

        if (!orbit_ui_find_focusable_index(shell, modal_select_id, shell->ui.nav_focus_id, &focus_idx)) continue;
        orbit_ui_cmd_t *cmd = &shell->ui.cmds[focus_idx];

        if (code == PEOS_KEY_LEFT_NORM || code == PEOS_KEY_UP_NORM ||
            code == PEOS_KEY_RIGHT_NORM || code == PEOS_KEY_DOWN_NORM) {
            // In "Choose a folder" the arrows are the rows' (pick.c), and so
            // is Enter after them: the ring Tab left on a control goes.
            if (sl_pick_hosts(shell)) {
                shell->ui.keyboard_nav_active = 0u;
                continue;
            }
            // An app with pixels of its own (Orion's picture, Pegasus's page)
            // has the arrows: between its buttons the focus moves with Tab
            // (docs/system-apps-ux-plan.md, phase 5).
            if (shell->pixels.base && shell->pixels.shown &&
                cmd->type != ORBIT_UI_CMD_SLIDER && cmd->type != ORBIT_UI_CMD_SCROLL_V &&
                cmd->type != ORBIT_UI_CMD_SELECT && cmd->type != ORBIT_UI_CMD_SEGMENT &&
                cmd->type != ORBIT_UI_CMD_TEXT_INPUT && cmd->type != ORBIT_UI_CMD_TEXT_AREA) {
                continue;
            }
            if (cmd->type != ORBIT_UI_CMD_SLIDER &&
                cmd->type != ORBIT_UI_CMD_SCROLL_V &&
                cmd->type != ORBIT_UI_CMD_SELECT &&
                cmd->type != ORBIT_UI_CMD_SEGMENT &&
                cmd->type != ORBIT_UI_CMD_TEXT_INPUT &&
                cmd->type != ORBIT_UI_CMD_TEXT_AREA) {
                uint32_t next_id = 0u;
                int dir = (code == PEOS_KEY_LEFT_NORM || code == PEOS_KEY_UP_NORM) ? -1 : +1;
                if (orbit_ui_find_next_focusable(shell, modal_select_id, shell->ui.nav_focus_id, dir, &next_id)) {
                    size_t current_scroll = orbit_ui_find_enclosing_scroll_index(shell, focus_idx);
                    size_t next_idx = 0u;
                    size_t next_scroll = (size_t)-1;
                    if (orbit_ui_find_focusable_index(shell, modal_select_id, next_id, &next_idx)) {
                        next_scroll = orbit_ui_find_enclosing_scroll_index(shell, next_idx);
                    }
                    if (current_scroll != (size_t)-1 && next_scroll != current_scroll) {
                        uint32_t step = cmd->h + 6u;
                        if (orbit_ui_scroll_step(shell, current_scroll, dir, step)) {
                            shell->ui.keyboard_nav_active = 1u;
                            continue;
                        }
                    }
                    shell->ui.keyboard_nav_active = 1u;
                    shell->ui.nav_focus_id = next_id;
                    (void)orbit_ui_find_focusable_index(shell, modal_select_id, shell->ui.nav_focus_id, &focus_idx);
                    const orbit_ui_cmd_t *f = &shell->ui.cmds[focus_idx];
                    if (f->type == ORBIT_UI_CMD_TEXT_INPUT || f->type == ORBIT_UI_CMD_TEXT_AREA) {
                        shell->ui.ui.focused_id = f->id;
                    } else {
                        shell->ui.ui.focused_id = 0u;
                    }
                    orbit_ui_scroll_focus_into_view(shell, focus_idx);
                } else {
                    size_t current_scroll = orbit_ui_find_enclosing_scroll_index(shell, focus_idx);
                    if (current_scroll != (size_t)-1) {
                        uint32_t step = cmd->h + 6u;
                        if (orbit_ui_scroll_step(shell, current_scroll, dir, step)) {
                            shell->ui.keyboard_nav_active = 1u;
                            continue;
                        }
                    }
                }
                continue;
            }
        }

        if (code == PEOS_KEY_ESC) {
            if (cmd->type == ORBIT_UI_CMD_SELECT && shell->ui.ui.select_open_id == cmd->id) {
                shell->ui.ui.select_open_id = 0u;
            }
            continue;
        }

        if (cmd->type == ORBIT_UI_CMD_TEXT_INPUT || cmd->type == ORBIT_UI_CMD_TEXT_AREA) {
            continue;
        }

        if (code == PEOS_KEY_ENTER || code == PEOS_KEY_SPACE) {
            // Only a control the ring shows: before Tab or the arrows the
            // focus is not seen, and Enter is the app's (= in Calculator).
            if (!shell->ui.keyboard_nav_active) continue;
            if (orbit_ui_field_has_keys(shell)) continue;   // a field typed in: the key is the app's
            if (ev->reserved) continue;   // held down: pressed once, not at every repeat
            if (cmd->type == ORBIT_UI_CMD_BUTTON || cmd->type == ORBIT_UI_CMD_LIST_ITEM ||
                cmd->type == ORBIT_UI_CMD_SWATCH || cmd->type == ORBIT_UI_CMD_TAB) {
                orbit_send_ui_event_button(shell, cmd->id);
            } else if (cmd->type == ORBIT_UI_CMD_TOGGLE) {
                cmd->value = cmd->value ? 0u : 1u;
                orbit_send_ui_event_toggle(shell, cmd->id, cmd->value);
            } else if (cmd->type == ORBIT_UI_CMD_SELECT) {
                if (shell->ui.ui.select_open_id == cmd->id) shell->ui.ui.select_open_id = 0u;
                else shell->ui.ui.select_open_id = cmd->id;
            }
            continue;
        }

        // Only the arrows move a value from here on: another key (Esc, Alt of
        // Alt+Tab) lit the ring on a scroll bar (2026-12-28)
        if (code != PEOS_KEY_LEFT_NORM && code != PEOS_KEY_UP_NORM && code != PEOS_KEY_RIGHT_NORM &&
            code != PEOS_KEY_DOWN_NORM) continue;

        if (cmd->type == ORBIT_UI_CMD_SLIDER) {
            shell->ui.keyboard_nav_active = 1u;
            uint32_t prev = cmd->value;
            uint32_t range = (cmd->max_v > cmd->min_v) ? (cmd->max_v - cmd->min_v) : 0u;
            uint32_t step = (range >= 100u) ? (range / 100u) : 1u;
            if (step == 0u) step = 1u;
            if (code == PEOS_KEY_LEFT_NORM || code == PEOS_KEY_DOWN_NORM) {
                if (cmd->value > cmd->min_v) {
                    cmd->value = (cmd->value > cmd->min_v + step) ? (cmd->value - step) : cmd->min_v;
                }
            } else if (code == PEOS_KEY_RIGHT_NORM || code == PEOS_KEY_UP_NORM) {
                if (cmd->value < cmd->max_v) {
                    uint64_t nv = (uint64_t)cmd->value + (uint64_t)step;
                    cmd->value = (nv < cmd->max_v) ? (uint32_t)nv : cmd->max_v;
                }
            }
            if (cmd->value != prev) orbit_send_ui_event_slider(shell, cmd->id, cmd->value);
            continue;
        }

        if (cmd->type == ORBIT_UI_CMD_SCROLL_V) {
            shell->ui.keyboard_nav_active = 1u;
            uint32_t prev = cmd->value;
            uint32_t max_off = (cmd->max_v > cmd->h) ? (cmd->max_v - cmd->h) : 0u;
            uint32_t step = (cmd->h / 8u);
            if (step < 8u) step = 8u;
            if (code == PEOS_KEY_UP_NORM || code == PEOS_KEY_LEFT_NORM) {
                cmd->value = (cmd->value > step) ? (cmd->value - step) : 0u;
            } else if (code == PEOS_KEY_DOWN_NORM || code == PEOS_KEY_RIGHT_NORM) {
                uint64_t nv = (uint64_t)cmd->value + (uint64_t)step;
                cmd->value = (nv < max_off) ? (uint32_t)nv : max_off;
            }
            if (cmd->value != prev) orbit_send_ui_event_scroll_v(shell, cmd->id, cmd->value);
            continue;
        }

        if (cmd->type == ORBIT_UI_CMD_SELECT) {
            shell->ui.keyboard_nav_active = 1u;
            uint32_t prev = cmd->value;
            if (code == PEOS_KEY_UP_NORM || code == PEOS_KEY_LEFT_NORM) {
                if (cmd->value > 0u) cmd->value--;
            } else if (code == PEOS_KEY_DOWN_NORM || code == PEOS_KEY_RIGHT_NORM) {
                if (cmd->value + 1u < cmd->min_v) cmd->value++;
            }
            if (cmd->value != prev) orbit_send_ui_event_select(shell, cmd->id, cmd->value);
            continue;
        }

        if (cmd->type == ORBIT_UI_CMD_SEGMENT) {   // left and right move the choice
            shell->ui.keyboard_nav_active = 1u;
            uint32_t prev = cmd->value;
            if (code == PEOS_KEY_LEFT_NORM && cmd->value > 0u) cmd->value--;
            else if (code == PEOS_KEY_RIGHT_NORM && cmd->value + 1u < cmd->min_v) cmd->value++;
            if (cmd->value != prev) orbit_send_ui_event_select(shell, cmd->id, cmd->value);
            continue;
        }
    }
}

static uint8_t orbit_ui_dropdown_popup_rect(const orbit_shell_t *shell,
                                            uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h) {
    if (!shell || !x || !y || !w || !h) return 0u;
    if (!shell->ui.ui.select_open_id) return 0u;
    if (shell->ui.ui.select_overlay_visible_items == 0u ||
        shell->ui.ui.select_overlay_row_h == 0u ||
        shell->ui.ui.select_overlay_w == 0u) return 0u;
    *x = shell->ui.ui.select_overlay_x;
    *y = shell->ui.ui.select_overlay_y;
    *w = shell->ui.ui.select_overlay_w;
    *h = shell->ui.ui.select_overlay_visible_items * shell->ui.ui.select_overlay_row_h + 2u;
    return (*w > 0u && *h > 0u) ? 1u : 0u;
}

static uint8_t orbit_ui_context_popup_rect(const orbit_shell_t *shell,
                                           uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h) {
    if (!shell || !x || !y || !w || !h) return 0u;
    if (!shell->ui.context_open_id) return sl_ui_field_menu_rect(&shell->ui.ui, x, y, w, h);   // a field's menu
    if (shell->ui.context_popup_w == 0u || shell->ui.context_popup_h == 0u) return 0u;
    *x = shell->ui.context_popup_x;
    *y = shell->ui.context_popup_y;
    *w = shell->ui.context_popup_w;
    *h = shell->ui.context_popup_h;
    return 1u;
}

static uint8_t orbit_ui_cmd_rect(const sl_window_t *win, const orbit_ui_cmd_t *cmd,
                                 uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h) {
    if (!win || !cmd || !x || !y || !w || !h) return 0u;
    uint32_t body_x = 0u, body_y = 0u, body_w = 0u, body_h = 0u;
    if (!orbit_ui_body_rect(win, &body_x, &body_y, &body_w, &body_h)) return 0u;

    uint32_t rx = body_x + cmd->x;
    uint32_t ry = body_y + cmd->y;
    uint32_t rw = cmd->w;
    uint32_t rh = cmd->h;
    if (!orbit_clip_intersect(body_x, body_y, body_w, body_h, rx, ry, rw, rh, &rx, &ry, &rw, &rh)) return 0u;
    if (cmd->has_clip &&   // only what shows of it (a list's row half out of its column)
        !orbit_clip_intersect(body_x + cmd->clip_x, body_y + cmd->clip_y, cmd->clip_w, cmd->clip_h, rx, ry, rw, rh, &rx, &ry,
                              &rw, &rh))
        return 0u;
    *x = rx; *y = ry; *w = rw; *h = rh;
    return 1u;
}

static void orbit_rect_union_accum(uint8_t *has_rect,
                                   uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h,
                                   uint32_t rx, uint32_t ry, uint32_t rw, uint32_t rh) {
    if (!has_rect || !x || !y || !w || !h || rw == 0u || rh == 0u) return;
    if (!*has_rect) {
        *x = rx; *y = ry; *w = rw; *h = rh;
        *has_rect = 1u;
        return;
    }
    uint32_t x0 = (*x < rx) ? *x : rx;
    uint32_t y0 = (*y < ry) ? *y : ry;
    uint64_t x1a = (uint64_t)(*x) + (uint64_t)(*w);
    uint64_t y1a = (uint64_t)(*y) + (uint64_t)(*h);
    uint64_t x1b = (uint64_t)rx + (uint64_t)rw;
    uint64_t y1b = (uint64_t)ry + (uint64_t)rh;
    uint64_t x1 = (x1a > x1b) ? x1a : x1b;
    uint64_t y1 = (y1a > y1b) ? y1a : y1b;
    *x = x0;
    *y = y0;
    *w = (uint32_t)(x1 - x0);
    *h = (uint32_t)(y1 - y0);
}

static int orbit_ui_cmd_find_hovered(const sl_window_t *win, const orbit_shell_t *shell,
                                     uint32_t modal_select_id,
                                     uint32_t cursor_x, uint32_t cursor_y,
                                     uint32_t *out_id, uint32_t *out_x, uint32_t *out_y,
                                     uint32_t *out_w, uint32_t *out_h, size_t *out_idx) {
    if (!win || !shell || !out_id || !out_x || !out_y || !out_w || !out_h) return 0;
    if (!shell->ui.enabled || !shell->ui.committed || !shell->ui.cmds || shell->ui.cmd_count == 0u) return 0;

    for (size_t i = shell->ui.cmd_count; i > 0u; i--) {
        size_t idx = i - 1u;
        const orbit_ui_cmd_t *cmd = &shell->ui.cmds[idx];
        if (!orbit_ui_cmd_is_interactive(cmd)) continue;
        if (!orbit_ui_cmd_enabled_for_modal(cmd, modal_select_id)) continue;
        uint32_t x = 0u, y = 0u, w = 0u, h = 0u;
        if (!orbit_ui_cmd_rect(win, cmd, &x, &y, &w, &h)) continue;
        if (cursor_x >= x && cursor_y >= y && cursor_x < (x + w) && cursor_y < (y + h)) {
            *out_id = cmd->id;
            *out_x = x;
            *out_y = y;
            *out_w = w;
            *out_h = h;
            if (out_idx) *out_idx = idx;
            return 1;
        }
    }
    return 0;
}

static int orbit_ui_cmd_find_by_id(const sl_window_t *win, const orbit_shell_t *shell, uint32_t id,
                                   uint32_t *out_x, uint32_t *out_y,
                                   uint32_t *out_w, uint32_t *out_h, size_t *out_idx) {
    if (!win || !shell || !out_x || !out_y || !out_w || !out_h || id == 0u) return 0;
    if (!shell->ui.cmds || shell->ui.cmd_count == 0u) return 0;
    for (size_t i = 0u; i < shell->ui.cmd_count; i++) {
        const orbit_ui_cmd_t *cmd = &shell->ui.cmds[i];
        if (cmd->id != id) continue;
        if (!orbit_ui_cmd_rect(win, cmd, out_x, out_y, out_w, out_h)) return 0;
        if (out_idx) *out_idx = i;
        return 1;
    }
    return 0;
}

int sl_app_host_ready(const void *userdata) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    if (!shell) return 1;
    if (shell->open_hold && peos_time_ns() < shell->open_hold_until) return 0;   // the file not read yet
    return shell->ui.committed || shell->surface.active || shell->line_count > 0u || shell->pending_len > 0u;
}

int sl_app_host_cursor(const sl_window_t *win, const void *userdata, uint32_t x, uint32_t y) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    if (!win || !shell) return SL_CUR_ARROW;
    uint32_t bx, by, bw, bh;
    sl_window_body_rect(win, &bx, &by, &bw, &bh);
    if (x < bx || y < by || x >= bx + bw || y >= by + bh) return SL_CUR_ARROW;
    if (shell->surface.active) return SL_CUR_ARROW;
    if (!shell->ui.enabled || !shell->ui.committed) return SL_CUR_TEXT;   // the terminal
    // The topmost command under the mouse (the last one drawn there).
    for (size_t i = shell->ui.cmd_count; i > 0u; i--) {
        const orbit_ui_cmd_t *cmd = &shell->ui.cmds[i - 1u];
        // A dialog's veil: what was drawn before it is under it, out of reach
        // (its controls off: their "not allowed" would show over the dialog)
        if (cmd->type == ORBIT_UI_CMD_VEIL) return SL_CUR_ARROW;
        uint32_t cx = bx + cmd->x, cy = by + cmd->y;
        uint32_t ch = cmd->type == ORBIT_UI_CMD_SLIDER ? 16u : cmd->h;   // a slider has no height of its own
        if (!orbit_point_in(x, y, cx, cy, cmd->w, ch)) continue;
        if (cmd->has_clip && (x < bx + cmd->clip_x || y < by + cmd->clip_y || x >= bx + cmd->clip_x + cmd->clip_w ||
                              y >= by + cmd->clip_y + cmd->clip_h))
            continue;   // the part of it its clip hides
        switch (cmd->type) {
        case ORBIT_UI_CMD_TEXT_INPUT:
        case ORBIT_UI_CMD_TEXT_AREA:
            return cmd->enabled ? SL_CUR_TEXT : SL_CUR_NO;
        case ORBIT_UI_CMD_BUTTON:
        case ORBIT_UI_CMD_TAB:
        case ORBIT_UI_CMD_MENU_ITEM:
        case ORBIT_UI_CMD_TOGGLE:
        case ORBIT_UI_CMD_SELECT:
        case ORBIT_UI_CMD_SEGMENT:
        case ORBIT_UI_CMD_SWATCH:
        case ORBIT_UI_CMD_LIST_ITEM:
        case ORBIT_UI_CMD_SLIDER:
            return cmd->enabled ? SL_CUR_HAND : SL_CUR_NO;
        case ORBIT_UI_CMD_LABEL:
        case ORBIT_UI_CMD_LABEL_THEME:
        case ORBIT_UI_CMD_SEPARATOR:
        case ORBIT_UI_CMD_CLIP_PUSH:
        case ORBIT_UI_CMD_CLIP_POP:
        case ORBIT_UI_CMD_FONT_SIZE:
        case ORBIT_UI_CMD_CONTEXT_MENU:
        case ORBIT_UI_CMD_TEXT_MENU:
        case ORBIT_UI_CMD_TEXT_HINT:
        case ORBIT_UI_CMD_TEXT_SECRET:
        case ORBIT_UI_CMD_TOOLTIP:
        case ORBIT_UI_CMD_TIP_ZONE:
        case ORBIT_UI_CMD_PRESS_ZONE:
        case ORBIT_UI_CMD_TEXT_OPTS:
        case ORBIT_UI_CMD_TEXT_MARKS:
        case ORBIT_UI_CMD_SCROLL_V:
        case ORBIT_UI_CMD_PIXELS: {   // the app's own pixels: the pointer it asked for
            static const int k_kinds[4] = { SL_CUR_ARROW, SL_CUR_HAND, SL_CUR_TEXT, SL_CUR_NONE };
            if (shell->pixels.cursor == 4u)   // asked for, and held only in front (sl_pointer_lock_update)
                return shell->ui.ui.ctx && shell->ui.ui.ctx->pointer_locked ? SL_CUR_NONE : SL_CUR_ARROW;
            return k_kinds[shell->pixels.cursor <= 3u ? shell->pixels.cursor : 0u];
        }
        case ORBIT_UI_CMD_SURF:
            if (cmd->value >= SL_UI_SURF_PANEL) return SL_CUR_ARROW;   // a menu's panel: over the page's pixels
            continue;
        case ORBIT_UI_CMD_FACE:
        case ORBIT_UI_CMD_RING:
        case ORBIT_UI_CMD_GRAPH:
        case ORBIT_UI_CMD_GESTURE:
        case ORBIT_UI_CMD_VEIL:
        case ORBIT_UI_CMD_RECT:
        case ORBIT_UI_CMD_RECTA:
        case ORBIT_UI_CMD_RECT_THEME:
        case ORBIT_UI_CMD_RECTA_THEME:
            continue;   // see through to what is under them
        case ORBIT_UI_CMD_PANEL:
            return cmd->enabled ? SL_CUR_HAND : SL_CUR_ARROW;
        default:
            return SL_CUR_ARROW;
        }
    }
    return SL_CUR_ARROW;
}

int sl_app_host_input_dirty_rect(const sl_window_t *win, const sl_input_frame_t *frame,
                                 const void *userdata,
                                 uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h) {
    if (!win || !frame || !userdata || !x || !y || !w || !h) return 0;

    orbit_shell_t *shell = (orbit_shell_t *)userdata;
    if (!shell->initialized) return 0;
    if (!shell->ui.enabled || !shell->ui.committed || shell->ui.cmd_count == 0u) return 0;

    uint8_t has_rect = 0u;
    uint32_t rx = 0u, ry = 0u, rw = 0u, rh = 0u;
    uint32_t modal_select_id = shell->ui.ui.select_open_id;
    uint32_t dd_x = 0u, dd_y = 0u, dd_w = 0u, dd_h = 0u;
    uint32_t cm_x = 0u, cm_y = 0u, cm_w = 0u, cm_h = 0u;
    uint8_t dropdown_open = orbit_ui_dropdown_popup_rect(shell, &dd_x, &dd_y, &dd_w, &dd_h);
    uint8_t context_open = orbit_ui_context_popup_rect(shell, &cm_x, &cm_y, &cm_w, &cm_h);

    uint32_t cursor_x = win->ctx ? win->ctx->cursor_x : 0u;
    uint32_t cursor_y = win->ctx ? win->ctx->cursor_y : 0u;
    // the tip zone under the mouse (TIP_ZONE: the app's pixel buttons)
    shell->tip_zone = 0u;
    for (size_t i = shell->ui.cmd_count; shell->ui.committed && shell->ui.cmds && i > 0u; i--) {
        const orbit_ui_cmd_t *z = &shell->ui.cmds[i - 1u];
        uint32_t zx = 0u, zy = 0u, zw = 0u, zh = 0u;
        if (z->type != ORBIT_UI_CMD_TIP_ZONE || !orbit_ui_cmd_rect(win, z, &zx, &zy, &zw, &zh)) continue;
        if (cursor_x >= zx && cursor_y >= zy && cursor_x < zx + zw && cursor_y < zy + zh) {
            shell->tip_zone = z->id;
            break;
        }
    }

    uint32_t hover_id = 0u, hover_x = 0u, hover_y = 0u, hover_w = 0u, hover_h = 0u;
    size_t hover_idx = 0u;
    uint8_t hover_now = orbit_ui_cmd_find_hovered(win, shell, modal_select_id,
                                                  cursor_x, cursor_y,
                                                  &hover_id, &hover_x, &hover_y, &hover_w, &hover_h, &hover_idx) ? 1u : 0u;
    if (dropdown_open &&
        cursor_x >= dd_x && cursor_y >= dd_y &&
        cursor_x < (dd_x + dd_w) && cursor_y < (dd_y + dd_h)) {
        hover_now = 1u;
        hover_id = modal_select_id;
        hover_x = dd_x;
        hover_y = dd_y;
        hover_w = dd_w;
        hover_h = dd_h;
    }
    if (context_open &&
        cursor_x >= cm_x && cursor_y >= cm_y &&
        cursor_x < (cm_x + cm_w) && cursor_y < (cm_y + cm_h)) {
        hover_now = 1u;
        hover_id = shell->ui.context_open_id;
        hover_x = cm_x;
        hover_y = cm_y;
        hover_w = cm_w;
        hover_h = cm_h;
    }
    uint8_t hover_prev = (shell->ui.hover_cmd_id != 0u) ? 1u : 0u;
    uint8_t hover_changed = 0u;
    if (hover_now != hover_prev) {
        hover_changed = 1u;
    } else if (hover_now) {
        if (shell->ui.hover_cmd_id != hover_id ||
            shell->ui.hover_cmd_x != hover_x || shell->ui.hover_cmd_y != hover_y ||
            shell->ui.hover_cmd_w != hover_w || shell->ui.hover_cmd_h != hover_h) {
            hover_changed = 1u;
        }
    }

    uint8_t has_direct_interaction =
        (frame->mouse_left_pressed || frame->mouse_left_released ||
         frame->mouse_right_pressed || frame->mouse_right_released ||
         frame->mouse_wheel_x != 0 || frame->mouse_wheel_y != 0 ||
         ((frame->mouse_buttons & 0x01u) && frame->mouse_moved)) ? 1u : 0u;

    // Only the hover moved, in an app's SLUI frame: the window is drawn again
    // in part, around the control it left and the one it is on, with their
    // shadows (as a key in a field, sl_app_host_mark_field).
    if (hover_changed && !has_direct_interaction && !dropdown_open && !context_open &&
        frame->mouse_wheel_x == 0 && frame->mouse_wheel_y == 0 && !shell->surface.active) {
        uint8_t app = 0u;
        for (size_t i = 0u; i < g_orbit_slot_count; i++) app |= g_orbit[i] == shell;
        int64_t was[4], now[4];
        uint32_t ox, oy, ow, oh;
        size_t old_idx = 0u;
        uint8_t old_ok = shell->ui.hover_cmd_id == 0u ||
                         (orbit_ui_cmd_find_by_id(win, shell, shell->ui.hover_cmd_id, &ox, &oy, &ow, &oh, &old_idx) &&
                          orbit_ui_cmd_reach(&shell->ui.ui, &shell->ui.cmds[old_idx], was));
        uint8_t new_ok = !hover_now || orbit_ui_cmd_reach(&shell->ui.ui, &shell->ui.cmds[hover_idx], now);
        if (app && old_ok && new_ok) {
            if (shell->ui.hover_cmd_id != 0u) orbit_damage_add(&shell->pixels, was[0], was[1], was[2], was[3]);
            if (hover_now) orbit_damage_add(&shell->pixels, now[0], now[1], now[2], now[3]);
            shell->ui.hover_cmd_id = hover_now ? hover_id : 0u;
            shell->ui.hover_cmd_x = hover_now ? hover_x : 0u;
            shell->ui.hover_cmd_y = hover_now ? hover_y : 0u;
            shell->ui.hover_cmd_w = hover_now ? hover_w : 0u;
            shell->ui.hover_cmd_h = hover_now ? hover_h : 0u;
            return 2;
        }
    }

    if (hover_changed && shell->ui.hover_cmd_id != 0u) {
        orbit_rect_union_accum(&has_rect, &rx, &ry, &rw, &rh,
                               shell->ui.hover_cmd_x, shell->ui.hover_cmd_y,
                               shell->ui.hover_cmd_w, shell->ui.hover_cmd_h);
    }
    if (hover_changed && hover_now) {
        orbit_rect_union_accum(&has_rect, &rx, &ry, &rw, &rh, hover_x, hover_y, hover_w, hover_h);
    }

    if (has_direct_interaction && (frame->mouse_buttons & 0x01u) && shell->ui.ui.active_id != 0u) {
        uint32_t ax = 0u, ay = 0u, aw = 0u, ah = 0u;
        size_t active_idx = 0u;
        if (orbit_ui_cmd_find_by_id(win, shell, shell->ui.ui.active_id, &ax, &ay, &aw, &ah, &active_idx)) {
            orbit_rect_union_accum(&has_rect, &rx, &ry, &rw, &rh, ax, ay, aw, ah);

            const orbit_ui_cmd_t *acmd = &shell->ui.cmds[active_idx];
            if (acmd->type == ORBIT_UI_CMD_SCROLL_V && (active_idx + 1u) < shell->ui.cmd_count) {
                const orbit_ui_cmd_t *next = &shell->ui.cmds[active_idx + 1u];
                if (next->type == ORBIT_UI_CMD_CLIP_PUSH && next->y == acmd->y && next->h == acmd->h) {
                    uint32_t cx = 0u, cy = 0u, cw = 0u, ch = 0u;
                    if (orbit_ui_cmd_rect(win, next, &cx, &cy, &cw, &ch)) {
                        orbit_rect_union_accum(&has_rect, &rx, &ry, &rw, &rh, cx, cy, cw, ch);
                    }
                }
            }
        }
    }

    if ((frame->mouse_wheel_x != 0 || frame->mouse_wheel_y != 0) && hover_now) {
        const orbit_ui_cmd_t *hcmd = &shell->ui.cmds[hover_idx];
        if (hcmd->type == ORBIT_UI_CMD_SCROLL_V && (hover_idx + 1u) < shell->ui.cmd_count) {
            const orbit_ui_cmd_t *next = &shell->ui.cmds[hover_idx + 1u];
            if (next->type == ORBIT_UI_CMD_CLIP_PUSH && next->y == hcmd->y && next->h == hcmd->h) {
                uint32_t cx = 0u, cy = 0u, cw = 0u, ch = 0u;
                if (orbit_ui_cmd_rect(win, next, &cx, &cy, &cw, &ch)) {
                    orbit_rect_union_accum(&has_rect, &rx, &ry, &rw, &rh, cx, cy, cw, ch);
                }
            }
        }
    }

    if (dropdown_open &&
        (frame->mouse_moved || frame->mouse_left_pressed || frame->mouse_left_released ||
         frame->mouse_wheel_x != 0 || frame->mouse_wheel_y != 0)) {
        orbit_rect_union_accum(&has_rect, &rx, &ry, &rw, &rh, dd_x, dd_y, dd_w, dd_h);
    }
    if (context_open &&
        (frame->mouse_moved ||
         frame->mouse_left_pressed || frame->mouse_left_released ||
         frame->mouse_right_pressed || frame->mouse_right_released ||
         frame->mouse_wheel_x != 0 || frame->mouse_wheel_y != 0)) {
        orbit_rect_union_accum(&has_rect, &rx, &ry, &rw, &rh, cm_x, cm_y, cm_w, cm_h);
    }

    shell->ui.hover_cmd_id = hover_now ? hover_id : 0u;
    shell->ui.hover_cmd_x = hover_now ? hover_x : 0u;
    shell->ui.hover_cmd_y = hover_now ? hover_y : 0u;
    shell->ui.hover_cmd_w = hover_now ? hover_w : 0u;
    shell->ui.hover_cmd_h = hover_now ? hover_h : 0u;

    if (!has_rect) return 0;
    *x = rx; *y = ry; *w = rw; *h = rh;
    return 1;
}

int sl_app_host_cache_update_rect(const sl_window_t *win, const void *userdata,
                                  uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h) {
    if (!win || !userdata || !x || !y || !w || !h) return 0;

    orbit_shell_t *shell = (orbit_shell_t *)userdata;
    if (!shell->initialized) return 0;
    if (!shell->surface.active) return 0;
    return orbit_ui_body_rect(win, x, y, w, h) ? 1 : 0;
}

uint32_t sl_app_host_text_focus(const void *userdata) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    if (!shell || !shell->initialized || !shell->ui.enabled) return 0u;
    return shell->ui.ui.focused_id;   // only the text fields and areas take it
}

int sl_app_host_text_rect(const sl_window_t *win, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h) {
    if (!win || !win->task || !win->task->userdata) return 0;
    const orbit_shell_t *shell = (const orbit_shell_t *)win->task->userdata;
    if (!shell->initialized || !shell->ui.enabled || !shell->ui.ui.focused_id) return 0;
    for (size_t i = 0u; i < shell->ui.cmd_count; i++) {
        const orbit_ui_cmd_t *c = &shell->ui.cmds[i];
        if (c->id == shell->ui.ui.focused_id && (c->type == ORBIT_UI_CMD_TEXT_INPUT || c->type == ORBIT_UI_CMD_TEXT_AREA))
            return orbit_ui_cmd_rect(win, c, x, y, w, h) ? 1 : 0;
    }
    return 0;
}

int sl_app_host_text_line(const void *userdata, char *out, uint32_t cap, uint32_t *caret, char *label,
                          uint32_t label_cap) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    if (!shell || !shell->initialized || !shell->ui.enabled || !out || cap == 0u) return 0;
    const sl_ui_ctx_t *ui = &shell->ui.ui;
    if (!ui->focused_id || ui->field_line_id != ui->focused_id) return 0;
    snprintf(out, cap, "%s", ui->field_line);
    *caret = ui->field_line_caret < cap ? ui->field_line_caret : cap - 1u;
    if (label && label_cap) {
        // Its label as one reads it: the text the app draws just above the
        // field, starting where the field starts (a caps line over it).
        label[0] = '\0';
        const orbit_ui_cmd_t *field = NULL;
        for (size_t i = 0u; i < shell->ui.cmd_count && !field; i++) {
            const orbit_ui_cmd_t *c = &shell->ui.cmds[i];
            if (c->id == ui->focused_id && (c->type == ORBIT_UI_CMD_TEXT_INPUT || c->type == ORBIT_UI_CMD_TEXT_AREA))
                field = c;
        }
        uint32_t best = 0xFFFFFFFFu;
        for (size_t i = 0u; field && i < shell->ui.cmd_count; i++) {
            const orbit_ui_cmd_t *c = &shell->ui.cmds[i];
            if ((c->type != ORBIT_UI_CMD_LABEL && c->type != ORBIT_UI_CMD_LABEL_THEME) || !c->text || !c->text[0] ||
                c->align != 0u || c->y >= field->y || field->y - c->y > 48u)
                continue;
            uint32_t dx = c->x > field->x ? c->x - field->x : field->x - c->x;
            if (dx > 8u) continue;
            uint32_t d = field->y - c->y;
            if (d < best) {
                best = d;
                snprintf(label, label_cap, "%s", c->text);
            }
        }
    }
    return 1;
}

int sl_app_host_insert_text(sl_window_t *win, const char *text) {
    orbit_shell_t *shell = win && win->task ? (orbit_shell_t *)win->task->userdata : NULL;
    if (!shell || !shell->initialized || !shell->ui.enabled || !shell->ui.ui.focused_id || !text) return 0;
    size_t n = strlen(text);
    if (n >= sizeof(shell->ui.ui.insert_text)) n = sizeof(shell->ui.ui.insert_text) - 1u;
    while (n && ((unsigned char)text[n] & 0xC0u) == 0x80u) n--;   // a whole character last
    memcpy(shell->ui.ui.insert_text, text, n);
    shell->ui.ui.insert_text[n] = '\0';
    shell->ui.ui.insert_len = (uint32_t)n;
    win->force_redraw = 1u;   // the next pass of its controls takes it
    win->next_render_ns = 0ull;
    return n > 0u;
}

int sl_app_host_has_caret(const void *userdata) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    if (!shell || !shell->initialized) return 0;
    return !shell->ui.enabled || shell->ui.ui.focused_id != 0u;
}

// The app holds the pointer: its pixels hid it (a game, "HOST CURSOR" 3) or
// a press on them is followed until let go. The mouse gestures do not
// start then (gesture.c).
int sl_app_host_gesture_record(const void *userdata) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    return shell && shell->initialized && shell->gesture_record;
}

void sl_app_host_send_fullscreen(void *userdata, int on) {
    orbit_shell_t *shell = (orbit_shell_t *)userdata;
    if (!shell || !shell->initialized || shell->child_stdin_fd < 0) return;
    const char *msg = on ? "@SLUI EVENT FULLSCREEN 1\n" : "@SLUI EVENT FULLSCREEN 0\n";
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, strlen(msg));
}

void sl_app_host_send_gesture(void *userdata, const char *shape) {
    orbit_shell_t *shell = (orbit_shell_t *)userdata;
    if (!shell || !shell->initialized || shell->child_stdin_fd < 0 || !shape) return;
    char msg[32 + PEOS_GESTURE_TEXT_MAX];
    int n = snprintf(msg, sizeof(msg), "@SLUI EVENT GESTURE %s\n", shape);
    if (n > 0 && (size_t)n < sizeof(msg)) (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, (size_t)n);
}

int sl_app_host_holds_pointer(const void *userdata) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    if (!shell || !shell->initialized) return 0;
    return (shell->pixels.shown && shell->pixels.cursor >= 3u) || shell->press_captured || shell->pixels.captured;
}

int sl_app_host_locks_pointer(const void *userdata) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    return shell && shell->initialized && shell->child_pid > 0 && shell->pixels.base && shell->pixels.shown && shell->pixels.cursor == 4u;
}

int sl_app_host_mark_field(void *userdata, const sl_input_frame_t *frame) {
    orbit_shell_t *shell = NULL;
    for (size_t i = 0u; userdata && i < g_orbit_slot_count; i++) {   // an app's, not the SDK demo's
        if (g_orbit[i] == userdata) shell = g_orbit[i];
    }
    if (!shell || !shell->initialized || !shell->ui.enabled || !shell->ui.committed || shell->surface.active) return 0;
    uint32_t id = shell->ui.ui.focused_id;
    if (id == 0u || shell->ui.nav_focus_id != id ||
        shell->ui.ui.select_open_id != 0u || shell->ui.context_open_id != 0u || shell->ui.ui.field_menu_id != 0u) {
        return 0;
    }
    // Keys that move the focus away (Shift+Tab) or let the field go (Esc)
    // change more than the field. Letters typed and erased, and nothing
    // else, may change only the caret's row of a text area.
    uint32_t typed = 0u, erased = 0u;
    uint8_t letters = 1u;
    for (uint8_t i = 0u; frame && i < frame->key_event_count; i++) {
        const peos_input_event_t *ev = &frame->key_events[i];
        uint16_t code = orbit_norm_keycode(ev->code);
        if (ev->pressed && (code == PEOS_KEY_TAB || code == PEOS_KEY_ESC)) return 0;
        if (!ev->pressed || code == PEOS_KEY_LSHIFT || code == PEOS_KEY_RSHIFT || sl_keyboard_event_is_altgr(ev)) {
            continue;
        }
        char text[8];
        if (code == PEOS_KEY_BACKSPACE) erased++;
        else if (code != PEOS_KEY_ENTER && !shell->ctrl_down && !shell->alt_down && !shell->super_down &&
                 sl_keyboard_translate_event(ev, shell->shift_down, shell->caps_lock_on, shell->altgr_down,
                                             text, sizeof(text)) > 0u && (uint8_t)text[0] >= 0x20u) typed++;
        else letters = 0u;
    }
    for (size_t i = 0u; i < shell->ui.cmd_count; i++) {
        const orbit_ui_cmd_t *cmd = &shell->ui.cmds[i];
        if (cmd->id != id) continue;
        if (cmd->type != ORBIT_UI_CMD_TEXT_INPUT && cmd->type != ORBIT_UI_CMD_TEXT_AREA) return 0;
        uint32_t ry = 0u, rh = 0u;
        if (cmd->type == ORBIT_UI_CMD_TEXT_AREA && letters &&
            sl_ui_text_area_caret_row(&shell->ui.ui, id, cmd->x, cmd->y, cmd->w, cmd->h,
                                      cmd->text ? cmd->text : "", typed, erased, &ry, &rh)) {
            // The row across the field, inside its inset edge.
            orbit_damage_add(&shell->pixels, (int64_t)cmd->x + 3, (int64_t)ry - 1,
                             (int64_t)cmd->x + cmd->w - 3, (int64_t)ry + rh + 1);
            return 1;
        }
        int64_t r[4];
        if (!orbit_ui_cmd_reach(&shell->ui.ui, cmd, r)) return 0;
        orbit_damage_add(&shell->pixels, r[0], r[1], r[2], r[3]);
        return 1;
    }
    return 0;
}

int sl_app_host_pixels_view(const void *userdata, int32_t *x, int32_t *y, uint32_t *w, uint32_t *h) {
    const orbit_shell_t *shell = NULL;
    for (size_t i = 0u; userdata && i < g_orbit_slot_count; i++) {
        if (g_orbit[i] == userdata) shell = g_orbit[i];
    }
    if (!shell || !shell->initialized || !shell->pixels.base || !shell->pixels.shown) return 0;
    *x = shell->pixels.view_x;
    *y = shell->pixels.view_y;
    *w = shell->pixels.view_w;
    *h = shell->pixels.view_h;
    return 1;
}

int sl_app_host_pixels_have_pointer(const sl_ctx_t *ctx, const void *userdata) {
    if (!ctx || !userdata) return 0;
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    const orbit_pixels_t *px = &shell->pixels;
    if (!shell->initialized || !px->base || !px->shown) return 0;
    if (px->captured) return 1;
    int64_t mx = (int64_t)ctx->cursor_x - px->view_x, my = (int64_t)ctx->cursor_y - px->view_y;
    return mx >= 0 && my >= 0 && mx < (int64_t)px->view_w && my < (int64_t)px->view_h;
}

int sl_app_host_pixels_rect(const sl_window_t *win, const void *userdata,
                            uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h) {
    if (!win || !userdata || !x || !y || !w || !h) return 0;
    orbit_shell_t *shell = (orbit_shell_t *)userdata;
    orbit_pixels_t *px = &shell->pixels;
    if (!px->damaged) return 0;
    px->damaged = 0u;
    uint32_t bx, by, bw, bh;
    if (!shell->initialized || !orbit_ui_body_rect(win, &bx, &by, &bw, &bh)) return 0;
    // Where the app may draw: the body and its shadows' margin (the clip of
    // sl_app_host_render).
    uint32_t qx, qy, qw, qh;
    sl_window_paint_rect(win, &qx, &qy, &qw, &qh);
    int64_t x0 = (int64_t)bx + px->dmg[0], y0 = (int64_t)by + px->dmg[1];
    int64_t x1 = (int64_t)bx + px->dmg[2], y1 = (int64_t)by + px->dmg[3];
    if (x0 < qx) x0 = qx;
    if (y0 < qy) y0 = qy;
    if (x1 > (int64_t)qx + qw) x1 = (int64_t)qx + qw;
    if (y1 > (int64_t)qy + qh) y1 = (int64_t)qy + qh;
    if (x1 <= x0 || y1 <= y0) return 0;
    *x = (uint32_t)x0;
    *y = (uint32_t)y0;
    *w = (uint32_t)(x1 - x0);
    *h = (uint32_t)(y1 - y0);
    return 1;
}

static const char *orbit_get_line(const orbit_shell_t *shell, size_t logical_index) {
    if (!shell || !shell->lines || logical_index >= shell->line_count) return "";
    const char *t = shell->lines[(shell->line_head + logical_index) % ORBIT_MAX_LINES].text;
    return t ? t : "";
}

static uint32_t orbit_get_line_len(const orbit_shell_t *shell, size_t logical_index) {
    if (!shell || !shell->lines || logical_index >= shell->line_count) return 0u;
    return shell->lines[(shell->line_head + logical_index) % ORBIT_MAX_LINES].len;
}

static inline uint8_t orbit_lerp_u8(uint8_t a, uint8_t b, uint32_t t255) {
    uint32_t av = (uint32_t)a;
    uint32_t bv = (uint32_t)b;
    return (uint8_t)((av * (255u - t255) + bv * t255 + 127u) / 255u);
}

static inline uint8_t orbit_bilerp_u8(uint8_t c00, uint8_t c10, uint8_t c01, uint8_t c11,
                                      uint32_t tx255, uint32_t ty255) {
    uint8_t top = orbit_lerp_u8(c00, c10, tx255);
    uint8_t bot = orbit_lerp_u8(c01, c11, tx255);
    return orbit_lerp_u8(top, bot, ty255);
}

static void orbit_draw_grad2d(sl_ui_ctx_t *ui, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                              const uint8_t grad[4][4]) {
    if (!ui || !ui->ctx || !grad || w == 0u || h == 0u) return;
    sl_ctx_t *ctx = ui->ctx;
    // only what is on the screen
    int64_t left = (int32_t)x, top = (int32_t)y;
    uint32_t x0 = left < 0 ? (uint32_t)-left : 0u, y0 = top < 0 ? (uint32_t)-top : 0u, w0 = w, h0 = h;
    if (left + w > ctx->fb.width) w0 = left < ctx->fb.width ? (uint32_t)(ctx->fb.width - left) : 0u;
    if (top + h > ctx->fb.height) h0 = top < ctx->fb.height ? (uint32_t)(ctx->fb.height - top) : 0u;
    for (uint32_t yy = y0; yy < h0; yy++) {
        uint32_t ty = (h > 1u) ? ((yy * 255u) / (h - 1u)) : 0u;
        for (uint32_t xx = x0; xx < w0; xx++) {
            uint32_t tx = (w > 1u) ? ((xx * 255u) / (w - 1u)) : 0u;
            uint8_t r = orbit_bilerp_u8(grad[0][0], grad[1][0], grad[2][0], grad[3][0], tx, ty);
            uint8_t g = orbit_bilerp_u8(grad[0][1], grad[1][1], grad[2][1], grad[3][1], tx, ty);
            uint8_t b = orbit_bilerp_u8(grad[0][2], grad[1][2], grad[2][2], grad[3][2], tx, ty);
            uint8_t a = orbit_bilerp_u8(grad[0][3], grad[1][3], grad[2][3], grad[3][3], tx, ty);
            if (a == 255u) sl_put_pixel(ctx, x + xx, y + yy, r, g, b);
            else sl_fill_rect_a(ctx, x + xx, y + yy, 1u, 1u, r, g, b, a);
        }
    }
}

static uint32_t orbit_read_xrgb8888(const uint8_t *p) {
    if (!p) return 0u;
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint32_t orbit_read_rgb565(const uint8_t *p) {
    if (!p) return 0u;
    uint32_t v = (uint32_t)p[0] | ((uint32_t)p[1] << 8);
    uint32_t r = (v >> 11) & 0x1Fu;
    uint32_t g = (v >> 5) & 0x3Fu;
    uint32_t b = v & 0x1Fu;
    r = (r << 3) | (r >> 2);
    g = (g << 2) | (g >> 4);
    b = (b << 3) | (b >> 2);
    return (r << 16) | (g << 8) | b;
}

static void orbit_rgb565_lut_init(void) {
    if (g_orbit_rgb565_lut_ready) return;
    for (uint32_t v = 0u; v <= 0xFFFFu; v++) {
        uint32_t r = (v >> 11) & 0x1Fu;
        uint32_t g = (v >> 5) & 0x3Fu;
        uint32_t b = v & 0x1Fu;
        r = (r << 3) | (r >> 2);
        g = (g << 2) | (g >> 4);
        b = (b << 3) | (b >> 2);
        g_orbit_rgb565_lut[v] = 0xFF000000u | (r << 16) | (g << 8) | b;
    }
    g_orbit_rgb565_lut_ready = 1u;
}

static int orbit_xmap_ensure(uint32_t width) {
    if (width == 0u) return 0;
    if (g_orbit_xmap && g_orbit_xmap_cap >= (size_t)width) return 1;
    uint32_t *map = (uint32_t *)realloc(g_orbit_xmap, (size_t)width * sizeof(uint32_t));
    if (!map) return 0;
    g_orbit_xmap = map;
    g_orbit_xmap_cap = (size_t)width;
    return 1;
}

static uint32_t orbit_surface_read_rgb(const orbit_surface_t *surface, const uint8_t *src_row, uint32_t sx) {
    if (!surface || !src_row) return 0u;
    if (surface->format == ORBIT_FB_FORMAT_RGB565) {
        return orbit_read_rgb565(src_row + (size_t)sx * 2u);
    }
    return orbit_read_xrgb8888(src_row + (size_t)sx * 4u);
}

static void orbit_draw_surface(sl_ctx_t *ctx, const orbit_shell_t *shell,
                               uint32_t body_x, uint32_t body_y,
                               uint32_t body_w, uint32_t body_h) {
    if (!ctx || !shell || !shell->surface.active || !shell->surface.pixels) return;
    uint32_t src_bytespp = (shell->surface.format == ORBIT_FB_FORMAT_RGB565) ? 2u : 4u;
    if (shell->surface.format != ORBIT_FB_FORMAT_XRGB8888 &&
        shell->surface.format != ORBIT_FB_FORMAT_RGB565) {
        return;
    }
    if (shell->surface.width == 0u || shell->surface.height == 0u ||
        shell->surface.pitch < shell->surface.width * src_bytespp ||
        shell->surface.pixels_len < (size_t)shell->surface.pitch * (size_t)shell->surface.height) {
        return;
    }
    if (body_w == 0u || body_h == 0u) return;

    uint32_t dst_w = body_w;
    uint32_t dst_h = (uint32_t)(((uint64_t)dst_w * (uint64_t)shell->surface.height) /
                                (uint64_t)shell->surface.width);
    if (dst_h == 0u) dst_h = 1u;
    if (dst_h > body_h) {
        dst_h = body_h;
        dst_w = (uint32_t)(((uint64_t)dst_h * (uint64_t)shell->surface.width) /
                           (uint64_t)shell->surface.height);
        if (dst_w == 0u) dst_w = 1u;
    }

    uint32_t dst_x = body_x + ((body_w > dst_w) ? ((body_w - dst_w) / 2u) : 0u);
    uint32_t dst_y = body_y + ((body_h > dst_h) ? ((body_h - dst_h) / 2u) : 0u);

    if (!ctx->frame || (ctx->bytespp != 3u && ctx->bytespp != 4u)) return;

    uint32_t draw_x0 = dst_x;
    uint32_t draw_y0 = dst_y;
    uint32_t draw_x1 = dst_x + dst_w;
    uint32_t draw_y1 = dst_y + dst_h;
    uint32_t body_x1 = body_x + body_w;
    uint32_t body_y1 = body_y + body_h;
    if (draw_x0 < body_x) draw_x0 = body_x;
    if (draw_y0 < body_y) draw_y0 = body_y;
    if (draw_x1 > body_x1) draw_x1 = body_x1;
    if (draw_y1 > body_y1) draw_y1 = body_y1;
    if (draw_x1 > ctx->fb.width) draw_x1 = ctx->fb.width;
    if (draw_y1 > ctx->fb.height) draw_y1 = ctx->fb.height;
    if (draw_x1 <= draw_x0 || draw_y1 <= draw_y0) return;

    {
        uint32_t draw_w = draw_x1 - draw_x0;
        uint32_t draw_h = draw_y1 - draw_y0;
        uint32_t src_x0 = draw_x0 - dst_x;
        uint32_t src_y0 = draw_y0 - dst_y;

        if (draw_w > 0u && draw_h > 0u &&
            dst_w == shell->surface.width &&
            dst_h == shell->surface.height &&
            ctx->bytespp == 4u &&
            shell->surface.format == ORBIT_FB_FORMAT_XRGB8888) {
            for (uint32_t row = 0u; row < draw_h; row++) {
                const uint8_t *src = shell->surface.pixels +
                                     ((size_t)(src_y0 + row) * (size_t)shell->surface.pitch) +
                                     ((size_t)src_x0 * 4u);
                uint8_t *dst = ctx->frame +
                               ((size_t)(draw_y0 + row) * ctx->row_stride) +
                               ((size_t)draw_x0 * 4u);
                peos_memcpy(dst, src, (size_t)draw_w * 4u);
            }
            return;
        }

        if (ctx->bytespp == 4u && shell->surface.format == ORBIT_FB_FORMAT_RGB565) {
            orbit_rgb565_lut_init();
            if (!orbit_xmap_ensure(draw_w)) return;

            uint32_t x_step = (uint32_t)(((uint64_t)shell->surface.width << 16) / (uint64_t)dst_w);
            uint32_t y_step = (uint32_t)(((uint64_t)shell->surface.height << 16) / (uint64_t)dst_h);
            if (x_step == 0u) x_step = 1u;
            if (y_step == 0u) y_step = 1u;

            uint32_t x_fp = src_x0 * x_step;
            for (uint32_t i = 0u; i < draw_w; i++) {
                uint32_t sx = x_fp >> 16;
                if (sx >= shell->surface.width) sx = shell->surface.width - 1u;
                g_orbit_xmap[i] = sx;
                x_fp += x_step;
            }

            uint32_t y_fp = src_y0 * y_step;
            for (uint32_t y = 0u; y < draw_h; y++) {
                uint32_t sy = y_fp >> 16;
                if (sy >= shell->surface.height) sy = shell->surface.height - 1u;
                const uint16_t *src16 = (const uint16_t *)(const void *)
                    (shell->surface.pixels + (size_t)sy * (size_t)shell->surface.pitch);
                uint32_t *dst32 = (uint32_t *)(void *)
                    (ctx->frame + ((size_t)(draw_y0 + y) * ctx->row_stride) +
                     ((size_t)draw_x0 * 4u));
                for (uint32_t x = 0u; x < draw_w; x++) {
                    dst32[x] = g_orbit_rgb565_lut[src16[g_orbit_xmap[x]]];
                }
                y_fp += y_step;
            }
            return;
        }
    }

    uint32_t x_step = (uint32_t)(((uint64_t)shell->surface.width << 16) / (uint64_t)dst_w);
    uint32_t y_step = (uint32_t)(((uint64_t)shell->surface.height << 16) / (uint64_t)dst_h);
    if (x_step == 0u) x_step = 1u;
    if (y_step == 0u) y_step = 1u;

    uint32_t y_fp = (draw_y0 - dst_y) * y_step;
    for (uint32_t y = draw_y0; y < draw_y1; y++) {
        uint32_t sy = y_fp >> 16;
        if (sy >= shell->surface.height) sy = shell->surface.height - 1u;
        const uint8_t *src_row = shell->surface.pixels + (size_t)sy * (size_t)shell->surface.pitch;
        uint8_t *dst_row = ctx->frame + (size_t)y * ctx->row_stride +
                           (size_t)draw_x0 * (size_t)ctx->bytespp;
        uint32_t x_fp = (draw_x0 - dst_x) * x_step;

        if (ctx->bytespp == 4u) {
            uint32_t *dst32 = (uint32_t *)(void *)dst_row;
            for (uint32_t x = draw_x0; x < draw_x1; x++) {
                uint32_t sx = x_fp >> 16;
                if (sx >= shell->surface.width) sx = shell->surface.width - 1u;
                uint32_t px = orbit_surface_read_rgb(&shell->surface, src_row, sx);
                dst32[x - draw_x0] = 0xFF000000u | (px & 0x00FFFFFFu);
                x_fp += x_step;
            }
        } else {
            uint8_t *dst = dst_row;
            for (uint32_t x = draw_x0; x < draw_x1; x++) {
                uint32_t sx = x_fp >> 16;
                if (sx >= shell->surface.width) sx = shell->surface.width - 1u;
                uint32_t px = orbit_surface_read_rgb(&shell->surface, src_row, sx);
                dst[0] = (uint8_t)(px & 0xFFu);
                dst[1] = (uint8_t)((px >> 8) & 0xFFu);
                dst[2] = (uint8_t)((px >> 16) & 0xFFu);
                dst += 3u;
                x_fp += x_step;
            }
        }
        y_fp += y_step;
    }
}

// The card of an app that ended with an error: the title, what to do, two
// buttons (Reopen, the main one, and Close). Drawn on the window's night.
static void orbit_crash_text(const sl_target_t *t, const slsk_font_t *f, int32_t x, int32_t y, const char *s,
                             sl_ui_color_token_t tok) {
    const sl_ui_color_t *c = sl_ui_runtime_color(tok);
    sl_text_draw(t, f, x, y + (f->px * 72 + 50) / 100, s, c->r, c->g, c->b);
}

static void orbit_draw_crash_card(sl_ctx_t *ctx, orbit_shell_t *shell, uint32_t bx, uint32_t by, uint32_t bw,
                                  uint32_t bh) {
    const slsk_entry_t *et = sl_skin_find(&ctx->skin, "ui-22-mid"), *eb = sl_skin_find(&ctx->skin, "ui-15");
    if (!et || !eb) return;
    const slsk_font_t *ft = sl_skin_font(&ctx->skin, et), *fb = sl_skin_font(&ctx->skin, eb);
    sl_target_t t = sl_target_from_ctx(ctx);
    char title[160];
    snprintf(title, sizeof(title), sl_tr("host.crashed_title"), shell->title);
    const char *msg = sl_tr("host.crashed_msg");
    uint32_t w = bw > 520u ? 460u : (bw > 60u ? bw - 40u : bw), h = 200u;
    if (h > bh) h = bh;
    uint32_t x = bx + (bw - w) / 2u, y = by + (bh > h ? (bh - h) / 2u : 0u);
    sl_ui_ctx_surface(ctx, SL_UI_SURF_RAISED, x, y, w, h, 28u);
    orbit_crash_text(&t, ft, (int32_t)x + 28, (int32_t)y + 26, title, SL_UI_COLOR_TEXT_PRIMARY);
    orbit_crash_text(&t, fb, (int32_t)x + 28, (int32_t)y + 72, msg, SL_UI_COLOR_TEXT_SECONDARY);
    uint32_t btn_w = 132u, gap = 12u;
    if (2u * btn_w + gap + 56u > w) btn_w = (w - 56u - gap) / 2u;
    shell->crash_btn_w = btn_w;
    shell->crash_btn_y = y + h - 28u - 44u;
    shell->crash_reopen_x = x + w - 28u - btn_w;
    shell->crash_close_x = shell->crash_reopen_x - gap - btn_w;
    const char *close = sl_tr("host.crashed_close"), *reopen = sl_tr("host.crashed_reopen");
    sl_ui_ctx_surface(ctx, SL_UI_SURF_RAISED_HI, shell->crash_close_x, shell->crash_btn_y, btn_w, 44u, 22u);
    orbit_crash_text(&t, fb, (int32_t)(shell->crash_close_x + btn_w / 2u) - (int32_t)sl_text_width(fb, close) / 2,
                     (int32_t)shell->crash_btn_y + 14, close, SL_UI_COLOR_TEXT_PRIMARY);
    sl_ui_ctx_surface(ctx, SL_UI_SURF_NIGHT, shell->crash_reopen_x, shell->crash_btn_y, btn_w, 44u, 22u);
    orbit_crash_text(&t, fb, (int32_t)(shell->crash_reopen_x + btn_w / 2u) - (int32_t)sl_text_width(fb, reopen) / 2,
                     (int32_t)shell->crash_btn_y + 14, reopen, SL_UI_COLOR_NEON);
}

// Reopen: the app again, in the same window; Close: the window goes.
static void orbit_crash_reopen(orbit_shell_t *shell) {
    shell->crashed = 0u;
    orbit_lines_free(shell);   // a clean start: what it wrote is in the log
    if (!orbit_spawn_process(shell)) {
        orbit_push_start_failed(shell);
    }
    shell->pixels.other_line = 1u;
}

static void orbit_on_render(sl_ctx_t *ctx, const sl_window_t *win, void *userdata) {
    orbit_shell_t *shell = (orbit_shell_t *)userdata;
    if (!ctx || !win || !shell) return;

    uint32_t body_x, body_y, body_w, body_h;
    sl_window_body_rect(win, &body_x, &body_y, &body_w, &body_h);
    if (body_w == 0u || body_h == 0u) return;
    // Where the app may paint: the opaque window under the title bar, so the
    // shadow of a control near the edge of the body is drawn whole.
    uint32_t paint_x, paint_y, paint_w, paint_h;
    sl_window_paint_rect(win, &paint_x, &paint_y, &paint_w, &paint_h);

    // The title is the window frame's: the app draws its body only. The
    // terminal is always night (Soft UI plan, phase 7); SLUI apps paint
    // all of their body themselves, so nothing is drawn under them (it was
    // a whole night surface blended at every redraw).
    uint8_t own_body = (!shell->surface.active && shell->ui.enabled && shell->ui.committed) ? 1u : 0u;
    if (!own_body && win->veil_alpha) {   // the app went with its dialog open
        ((sl_window_t *)win)->veil_alpha = 0u;
        shell->veil_changed = 1u;
    }
    if (!own_body) {
        uint32_t cw = 0u, ch = 0u;
        if (sl_ui_ctx_mono_cell(ctx, &cw, &ch)) {
            const sl_ui_color_t *ground = sl_ui_runtime_color(SL_UI_COLOR_BG_CANVAS);
            sl_fill_rect(ctx, body_x, body_y, body_w, body_h, ground->r, ground->g, ground->b);
            sl_ui_ctx_surface(ctx, SL_UI_SURF_NIGHT, body_x, body_y, body_w, body_h, 18u);
        } else {
            sl_fill_rect(ctx, body_x, body_y, body_w, body_h, 12u, 12u, 12u);
        }
    }

    if (shell->surface.active) {
        orbit_draw_surface(ctx, shell, body_x, body_y, body_w, body_h);
        return;
    }
    if (shell->crashed && shell->child_pid <= 0) {
        orbit_draw_crash_card(ctx, shell, body_x, body_y, body_w, body_h);
        return;
    }

    // A SLUI app learns its body's size, and again whenever it changes
    // (maximized, restored): it lays its controls out for it.
    // While the window is being resized it changes at every frame: the app
    // is told at most every SL_RESIZE_EVENT_NS (it lays out and redraws all
    // of its body each time), and the last size always (sl_app_host_tick).
    // The screen's size, when it is new to the app (its first frame, a new
    // mode or interface scale): before the body's, which it does not change.
    if (shell->ui.enabled && (shell->ui.sent_screen_w != ctx->fb.width || shell->ui.sent_screen_h != ctx->fb.height)) {
        shell->ui.sent_screen_w = ctx->fb.width;
        shell->ui.sent_screen_h = ctx->fb.height;
        orbit_send_ui_event_screen(shell, ctx->fb.width, ctx->fb.height);
    }
    if (shell->ui.enabled && (shell->ui.sent_body_w != body_w || shell->ui.sent_body_h != body_h)) {
        uint64_t now = peos_time_ns();
        if (now - shell->ui.resize_sent_ns >= SL_RESIZE_EVENT_NS) {
            shell->ui.sent_body_w = body_w;
            shell->ui.sent_body_h = body_h;
            shell->ui.resize_sent_ns = now;
            shell->ui.resize_pending = 0u;
            orbit_send_ui_event_resize(shell, body_w, body_h);
        } else {
            shell->ui.pending_body_w = body_w;
            shell->ui.pending_body_h = body_h;
            shell->ui.resize_pending = 1u;
        }
    }

    if (shell->open_hold && peos_time_ns() < shell->open_hold_until) {
        // Started with a file, not read yet: the window's ground, not the
        // app's empty window ("Open a picture") for a moment.
        const sl_ui_color_t *ground = sl_ui_runtime_color(SL_UI_COLOR_BG_CANVAS);
        sl_fill_rect(ctx, paint_x, paint_y, paint_w, paint_h, ground->r, ground->g, ground->b);
        return;
    }

    if (shell->ui.enabled && shell->ui.committed) {
        uint8_t veil_now = 0u;
        uint32_t select_open_before = shell->ui.ui.select_open_id;
        uint32_t context_open_before = shell->ui.context_open_id;
        uint32_t field_menu_before = shell->ui.ui.field_menu_id;
        sl_ui_begin(&shell->ui.ui, ctx, win,
                    ctx->cursor_x, ctx->cursor_y,
                    shell->ui.mouse_down, shell->ui.mouse_pressed, shell->ui.mouse_released,
                    shell->ui.mouse_wheel_x, shell->ui.mouse_wheel_y,
                    shell->ui.clipboard_cmds, shell->caps_lock_on);
        // A text field's menu (0.14.0, phase 3): the right button, and the app's options.
        shell->ui.ui.mouse_r_pressed = shell->ui.mouse_r_pressed;
        shell->ui.ui.field_menu_app = orbit_text_menu_options;
        shell->ui.ui.field_menu_app_user = shell;
        shell->ui.ui.field_hint = orbit_text_hint;
        shell->ui.ui.field_secret = orbit_text_secret;
        shell->ui.ui.text_area_flags = orbit_text_area_flags;
        shell->ui.ui.double_click_ms = shell->ui.double_click_ms;
        shell->ui.ui.text_area_marks = orbit_text_area_marks;
        if (shell->ui.mouse_pressed) shell->ui.keyboard_nav_active = 0u;
        sl_ui_set_font_px(&shell->ui.ui, 0u);
        if (shell->ui.theme_override_enabled) {
            sl_ui_theme_apply(&shell->ui.ui, &shell->ui.theme_override);
        }
        orbit_ui_apply_keyboard_navigation(shell);

        if (shell->ui.context_open_id != 0u) {
            size_t open_idx = 0u;
            if (!orbit_context_find_zone_by_id(shell, shell->ui.context_open_id, &open_idx)) {
                shell->ui.context_open_id = 0u;
                shell->ui.context_popup_w = 0u;
                shell->ui.context_popup_h = 0u;
            }
        }

        uint8_t r_on_field = 0u;   // the right button on a text field: its own menu, not a zone's
        if (shell->ui.mouse_r_pressed) {
            uint32_t hid = 0u, hx = 0u, hy = 0u, hw = 0u, hh = 0u;
            size_t hidx = 0u;
            if (orbit_ui_cmd_find_hovered(win, shell, shell->ui.ui.select_open_id, shell->ui.ui.cursor_x,
                                          shell->ui.ui.cursor_y, &hid, &hx, &hy, &hw, &hh, &hidx) &&
                (shell->ui.cmds[hidx].type == ORBIT_UI_CMD_TEXT_INPUT ||
                 shell->ui.cmds[hidx].type == ORBIT_UI_CMD_TEXT_AREA)) {
                r_on_field = 1u;
            }
        }
        if (shell->ui.mouse_r_pressed && r_on_field) {
            shell->ui.context_open_id = 0u;
            shell->ui.context_popup_w = 0u;
            shell->ui.context_popup_h = 0u;
        } else if (shell->ui.mouse_r_pressed) {
            size_t zone_idx = 0u;
            if (orbit_context_find_zone_hovered(shell,
                                                shell->ui.ui.cursor_x, shell->ui.ui.cursor_y,
                                                body_x, body_y, body_w, body_h,
                                                &zone_idx)) {
                orbit_ui_cmd_t *zone = &shell->ui.cmds[zone_idx];
                shell->ui.context_open_id = zone->id;
                shell->ui.context_open_anchor_x = shell->ui.ui.cursor_x;
                shell->ui.context_open_anchor_y = shell->ui.ui.cursor_y;
                shell->ui.context_scroll_idx = 0u;
                shell->ui.ui.select_open_id = 0u;
            } else {
                shell->ui.context_open_id = 0u;
                shell->ui.context_popup_w = 0u;
                shell->ui.context_popup_h = 0u;
            }
        }

        if (shell->ui.context_ask_id != 0u) {   // the app opens one (HOST CONTEXT_OPEN), once its options are here
            size_t ask_idx = 0u;
            if (shell->ui.mouse_pressed) {
                shell->ui.context_ask_id = 0u;   // the person went on: too late for it
            } else if (shell->ui.mouse_r_pressed) {
                shell->body_changed = 1u;   // this pass closed the menus: it opens in the next
            } else if (orbit_context_find_zone_by_id(shell, shell->ui.context_ask_id, &ask_idx)) {
                shell->ui.context_open_id = shell->ui.context_ask_id;
                shell->ui.context_open_anchor_x = body_x + (shell->ui.context_ask_x < body_w ? shell->ui.context_ask_x : body_w);
                shell->ui.context_open_anchor_y = body_y + (shell->ui.context_ask_y < body_h ? shell->ui.context_ask_y : body_h);
                shell->ui.context_scroll_idx = 0u;
                shell->ui.ui.select_open_id = 0u;
                shell->ui.context_ask_id = 0u;
            }
        }

        if (shell->ui.context_open_id != 0u) {
            size_t zone_idx = 0u;
            if (orbit_context_find_zone_by_id(shell, shell->ui.context_open_id, &zone_idx)) {
                orbit_ui_cmd_t *zone = &shell->ui.cmds[zone_idx];
                uint32_t max_start = 0u;
                uint32_t visible_items = 0u;
                orbit_context_compute_popup(ctx, shell, zone,
                                            body_x, body_y, body_w, body_h,
                                            shell->ui.context_open_anchor_x,
                                            shell->ui.context_open_anchor_y,
                                            &shell->ui.context_popup_x,
                                            &shell->ui.context_popup_y,
                                            &shell->ui.context_popup_w,
                                            &shell->ui.context_popup_h,
                                            &shell->ui.context_popup_row_h,
                                            &visible_items,
                                            &max_start);
                shell->ui.context_popup_visible = visible_items;
                if (shell->ui.context_scroll_idx > max_start) shell->ui.context_scroll_idx = max_start;

                uint8_t popup_hovered = 0u;
                uint32_t px = shell->ui.context_popup_x;
                uint32_t py = shell->ui.context_popup_y;
                uint32_t pw = shell->ui.context_popup_w;
                uint32_t ph = shell->ui.context_popup_h;
                if (pw > 0u && ph > 0u) {
                    uint32_t cx = shell->ui.ui.cursor_x;
                    uint32_t cy = shell->ui.ui.cursor_y;
                    popup_hovered = (cx >= px && cy >= py && cx < (px + pw) && cy < (py + ph)) ? 1u : 0u;
                }

                if (popup_hovered && !shell->ui.ui.wheel_consumed && max_start > 0u) {
                    int32_t wheel = (shell->ui.ui.wheel_y != 0) ? shell->ui.ui.wheel_y : shell->ui.ui.wheel_x;
                    if (wheel != 0) {
                        int64_t nv = (int64_t)shell->ui.context_scroll_idx - (int64_t)wheel;
                        if (nv < 0) nv = 0;
                        if (nv > (int64_t)max_start) nv = (int64_t)max_start;
                        shell->ui.context_scroll_idx = (uint32_t)nv;
                        shell->ui.ui.wheel_consumed = 1u;
                    }
                }

                for (uint8_t k = 0u; k < shell->ui.key_event_count; k++) {
                    peos_input_event_t *ev = &shell->ui.key_events[k];
                    if (!ev->pressed) continue;
                    if (orbit_norm_keycode(ev->code) == PEOS_KEY_ESC) {
                        shell->ui.context_open_id = 0u;
                        shell->ui.context_popup_w = 0u;
                        shell->ui.context_popup_h = 0u;
                        break;
                    }
                }

                if (shell->ui.context_open_id != 0u && shell->ui.mouse_pressed) {
                    uint32_t cx = shell->ui.ui.cursor_x;
                    uint32_t cy = shell->ui.ui.cursor_y;
                    uint8_t inside = (cx >= px && cy >= py && cx < (px + pw) && cy < (py + ph)) ? 1u : 0u;
                    if (!inside) {
                        shell->ui.context_open_id = 0u;
                        shell->ui.context_popup_w = 0u;
                        shell->ui.context_popup_h = 0u;
                    }
                }
                if (shell->ui.context_open_id != 0u && shell->ui.mouse_released) {
                    uint32_t cx = shell->ui.ui.cursor_x;
                    uint32_t cy = shell->ui.ui.cursor_y;
                    uint8_t has_scrollbar = (zone->min_v > visible_items && shell->ui.context_popup_w > 20u) ? 1u : 0u;
                    uint32_t scrollbar_w = has_scrollbar ? 8u : 0u;
                    uint32_t list_w = (shell->ui.context_popup_w > scrollbar_w) ? (shell->ui.context_popup_w - scrollbar_w) : shell->ui.context_popup_w;
                    orbit_context_label_source_t label_src = { zone };
                    int32_t at = sl_context_menu_row_at(ctx, orbit_context_label_cb, &label_src, px, py, list_w,
                                                        shell->ui.context_popup_h, shell->ui.context_scroll_idx,
                                                        visible_items, cx, cy);
                    if (at < 0 && cx >= px && cy >= py && cx < px + pw && cy < py + ph)
                        goto context_stays;   // a line between two groups, the margin: nothing to choose
                    if (at >= 0) {
                        uint32_t item = (uint32_t)at;
                        uint32_t picked = shell->ui.context_scroll_idx + item;
                        if (item < visible_items && picked < zone->min_v) {
                            char opt[128];
                            orbit_select_option_text(zone->text, picked, opt, sizeof(opt));
                            uint8_t off = 0u;
                            (void)sl_context_menu_text(opt, &off);
                            if (off) goto context_stays;   // there, but not now: nothing happens
                            orbit_send_ui_event_context_menu(shell, zone->id, picked);
                        }
                    }
                    shell->ui.context_open_id = 0u;
                    shell->ui.context_popup_w = 0u;
                    shell->ui.context_popup_h = 0u;
                }
            context_stays:;
            }
        }
        sl_ui_field_menu_input(&shell->ui.ui, shell->ui.key_events, shell->ui.key_event_count);

        {
            const sl_ui_color_t *canvas = sl_ui_theme_color(&shell->ui.ui, SL_UI_COLOR_BG_CANVAS);
            if (canvas && canvas->a < 255u && !win->widget) {
                sl_fill_rect_a(ctx, body_x, body_y, body_w, body_h,
                               canvas->r, canvas->g, canvas->b, canvas->a);
            } else if (canvas && !win->widget) {   // a widget's ground is its card
                sl_fill_rect(ctx, body_x, body_y, body_w, body_h,
                             canvas->r, canvas->g, canvas->b);
            }
        }

        uint32_t clip_x[8];
        uint32_t clip_y[8];
        uint32_t clip_w[8];
        uint32_t clip_h[8];
        uint8_t clip_depth = 0u;
        sl_clip_set(ctx, paint_x, paint_y, paint_w, paint_h);

        uint32_t modal_select_id = shell->ui.ui.select_open_id;
        uint8_t context_modal_open = (shell->ui.context_open_id != 0u) ? 1u : 0u;
        shell->pixels.shown = 0u;
        // where the first PIXELS took its pixels from: later ones of the same
        // buffer, the same origin (pieces of it over the app's own surfaces,
        // phase 17 of docs/skin-colors-plan.md), keep the first's place for
        // the mouse; another origin takes it, as before
        int64_t px_org_x = 0, px_org_y = 0;
        uint8_t px_seen = 0u;
        const uint32_t mouse_x = shell->ui.ui.cursor_x, mouse_y = shell->ui.ui.cursor_y;
        // A drag or a menu goes on outside the clip of its control.
        const uint8_t mouse_free = (shell->ui.mouse_pressed || (!shell->ui.mouse_down && !shell->ui.mouse_released)) &&
                                   shell->ui.ui.select_open_id == 0u;
        for (size_t i = 0u; i < shell->ui.cmd_count; i++) {
            orbit_ui_cmd_t *cmd = &shell->ui.cmds[i];
            uint32_t x = body_x + cmd->x;
            uint32_t y = body_y + cmd->y;
            // The part its clip hides does not see the mouse (a row half out of
            // its column took the clicks of what is above or under the column).
            uint8_t hidden = mouse_free && cmd->has_clip &&
                             !orbit_point_in(mouse_x, mouse_y, body_x + cmd->clip_x, body_y + cmd->clip_y, cmd->clip_w,
                                             cmd->clip_h);
            shell->ui.ui.cursor_x = hidden ? 0x7FFFFFFFu : mouse_x;
            shell->ui.ui.cursor_y = hidden ? 0x7FFFFFFFu : mouse_y;
            uint8_t cmd_enabled = orbit_ui_cmd_enabled_for_modal(cmd, modal_select_id);
            if (context_modal_open) cmd_enabled = 0u;
            uint8_t draw_nav_focus = (shell->ui.nav_focus_id != 0u &&
                                      shell->ui.keyboard_nav_active &&
                                      cmd->id == shell->ui.nav_focus_id &&
                                      orbit_ui_cmd_is_focusable(cmd) &&
                                      cmd_enabled) ? 1u : 0u;
            if (cmd_enabled && orbit_ui_cmd_is_focusable(cmd) && shell->ui.mouse_pressed) {
                uint32_t cx = shell->ui.ui.cursor_x;
                uint32_t cy = shell->ui.ui.cursor_y;
                if (orbit_point_in(cx, cy, x, y, cmd->w, cmd->h)) {
                    shell->ui.nav_focus_id = cmd->id;
                    if (cmd->type == ORBIT_UI_CMD_TEXT_INPUT || cmd->type == ORBIT_UI_CMD_TEXT_AREA) {
                        shell->ui.ui.focused_id = cmd->id;
                    } else {
                        shell->ui.ui.focused_id = 0u;
                    }
                }
            }
            if (cmd->type == ORBIT_UI_CMD_CLIP_PUSH) {
                if (clip_depth < 8u) {
                    uint32_t nx = x, ny = y, nw = cmd->w, nh = cmd->h;
                    uint32_t bx = paint_x, by = paint_y, bw = paint_w, bh = paint_h;
                    if (clip_depth > 0u) {
                        bx = clip_x[clip_depth - 1u];
                        by = clip_y[clip_depth - 1u];
                        bw = clip_w[clip_depth - 1u];
                        bh = clip_h[clip_depth - 1u];
                    }
                    if (!orbit_clip_intersect(bx, by, bw, bh, nx, ny, nw, nh, &nx, &ny, &nw, &nh)) {
                        nw = 0u;
                        nh = 0u;
                    }
                    clip_x[clip_depth] = nx;
                    clip_y[clip_depth] = ny;
                    clip_w[clip_depth] = nw;
                    clip_h[clip_depth] = nh;
                    clip_depth++;
                    sl_clip_set(ctx, nx, ny, nw, nh);
                }
                continue;
            } else if (cmd->type == ORBIT_UI_CMD_CLIP_POP) {
                if (clip_depth > 0u) clip_depth--;
                if (clip_depth > 0u) {
                    sl_clip_set(ctx, clip_x[clip_depth - 1u], clip_y[clip_depth - 1u],
                                clip_w[clip_depth - 1u], clip_h[clip_depth - 1u]);
                } else {
                    sl_clip_set(ctx, paint_x, paint_y, paint_w, paint_h);
                }
                continue;
            } else if (cmd->type == ORBIT_UI_CMD_FONT_SIZE) {
                sl_ui_set_font_px(&shell->ui.ui, cmd->value);
            } else if (cmd->type == ORBIT_UI_CMD_LABEL || cmd->type == ORBIT_UI_CMD_LABEL_THEME) {
                char cut[256];
                int64_t left = x;
                const char *t = orbit_label_place(&shell->ui.ui, cmd, x, &left, cut, sizeof(cut));
                uint32_t lx = left > 0 ? (uint32_t)left : 0u;
                if (cmd->type == ORBIT_UI_CMD_LABEL) sl_ui_label_rgb(&shell->ui.ui, lx, y, t, cmd->r, cmd->g, cmd->b);
                else sl_ui_label(&shell->ui.ui, lx, y, t, (sl_ui_color_token_t)cmd->value);
            } else if (cmd->type == ORBIT_UI_CMD_PIXELS) {
                orbit_pixels_t *px = &shell->pixels;
                uint32_t sx = cmd->min_v, sy = cmd->max_v;
                int64_t ox = (int64_t)x - sx, oy = (int64_t)y - sy;
                if (!px_seen || ox != px_org_x || oy != px_org_y) {
                    px->view_x = (int32_t)x;
                    px->view_y = (int32_t)y;
                    px->view_w = cmd->w;
                    px->view_h = cmd->h;
                    px_org_x = ox;
                    px_org_y = oy;
                    px_seen = 1u;
                }
                px->shown = 1u;
                if (px->base && sx < px->w && sy < px->h) {
                    uint32_t pw = cmd->w < px->w - sx ? cmd->w : px->w - sx;
                    uint32_t ph = cmd->h < px->h - sy ? cmd->h : px->h - sy;
                    const uint8_t *src = px->base + (size_t)sy * px->pitch + (size_t)sx * 4u;
                    if (cmd->align) sl_blit_argb(ctx, x, y, src, pw, ph, px->pitch);
                    else sl_blit_xrgb(ctx, x, y, src, pw, ph, px->pitch);
                }
            } else if (cmd->type == ORBIT_UI_CMD_VEIL) {
                // Here only over the cached inside; the frame around it is
                // veiled by the window when it is repainted (veil_alpha).
                veil_now = (uint8_t)cmd->value;
                sl_win_rect_t in = { (int32_t)(win->x + SL_WIN_OPAQUE_INSET), (int32_t)(win->y + SL_WIN_OPAQUE_INSET),
                                     win->width - 2u * SL_WIN_OPAQUE_INSET, win->height - 2u * SL_WIN_OPAQUE_INSET };
                sl_clip_set(ctx, (uint32_t)in.x, (uint32_t)in.y, in.w, in.h);
                sl_window_draw_veil(ctx, win, veil_now);
                if (clip_depth > 0u) {
                    sl_clip_set(ctx, clip_x[clip_depth - 1u], clip_y[clip_depth - 1u],
                                clip_w[clip_depth - 1u], clip_h[clip_depth - 1u]);
                } else {
                    sl_clip_set(ctx, paint_x, paint_y, paint_w, paint_h);
                }
            } else if (cmd->type == ORBIT_UI_CMD_SURF) {
                sl_ui_soft_surface(&shell->ui.ui, cmd->value, x, y, cmd->w, cmd->h, cmd->min_v);
            } else if (cmd->type == ORBIT_UI_CMD_FACE) {
                sl_ui_set_label_face(&shell->ui.ui, cmd->text);
            } else if (cmd->type == ORBIT_UI_CMD_RING) {
                sl_ui_ring(&shell->ui.ui, x, y, cmd->w, cmd->min_v, cmd->value, cmd->grad[0], cmd->grad[1]);
            } else if (cmd->type == ORBIT_UI_CMD_GESTURE) {
                sl_gesture_draw_shape(ctx, (int32_t)x, (int32_t)y, cmd->w, cmd->h, cmd->value, cmd->grad[0],
                                      cmd->text ? cmd->text : "");
            } else if (cmd->type == ORBIT_UI_CMD_GRAPH) {
                uint16_t vals[256];
                uint32_t n = 0u;
                const char *q = cmd->text ? cmd->text : "";
                uint32_t v = 0u;
                while (n < 256u && orbit_parse_u32(&q, &v)) vals[n++] = (uint16_t)(v > 1000u ? 1000u : v);
                sl_ui_graph(&shell->ui.ui, x, y, cmd->w, cmd->h, vals, n, cmd->grad[0], cmd->grad[1]);
            } else if (cmd->type == ORBIT_UI_CMD_BUTTON) {
                uint8_t en = cmd_enabled;
                uint8_t clicked = cmd->primary == 3u
                    ? sl_ui_link_state(&shell->ui.ui, cmd->id, x, y, cmd->w, cmd->h, cmd->text, en)
                    : cmd->primary == 2u
                    ? sl_ui_button_neon_state(&shell->ui.ui, cmd->id, x, y, cmd->w, cmd->h, cmd->text, en)
                    : cmd->primary
                    ? sl_ui_button_primary_state(&shell->ui.ui, cmd->id, x, y, cmd->w, cmd->h, cmd->text, en)
                    : sl_ui_button_state(&shell->ui.ui, cmd->id, x, y, cmd->w, cmd->h, cmd->text, en);
                if (clicked) orbit_emit_click_events(shell, cmd->id, 1u);
            } else if (cmd->type == ORBIT_UI_CMD_TAB) {
                uint8_t hit = sl_ui_tab_state(&shell->ui.ui, cmd->id, x, y, cmd->w, cmd->h, cmd->text ? cmd->text : "",
                                              cmd->primary, cmd_enabled);
                if (hit == 1u) orbit_emit_click_events(shell, cmd->id, 1u);
                else if (hit == 2u && cmd->value) orbit_emit_click_events(shell, cmd->value, 1u);
            } else if (cmd->type == ORBIT_UI_CMD_MENU_ITEM) {
                char text[160];   // "text|hint"
                const char *t = cmd->text ? cmd->text : "", *bar = strchr(t, '|');
                size_t n = bar ? (size_t)(bar - t) : strlen(t);
                if (n >= sizeof(text)) n = sizeof(text) - 1u;
                memcpy(text, t, n);
                text[n] = '\0';
                if (sl_ui_menu_item_state(&shell->ui.ui, cmd->id, cmd->min_v, x, y, cmd->w, cmd->h, text,
                                          bar ? bar + 1 : "", cmd->max_v, cmd_enabled)) {
                    orbit_emit_click_events(shell, cmd->id, 1u);
                }
            } else if (cmd->type == ORBIT_UI_CMD_SWATCH) {
                if (sl_ui_swatch_state(&shell->ui.ui, cmd->id, x, y, cmd->w, cmd->r, cmd->g, cmd->b,
                                       cmd->value ? 1u : 0u, cmd_enabled)) {
                    orbit_emit_click_events(shell, cmd->id, 1u);
                }
            } else if (cmd->type == ORBIT_UI_CMD_SEGMENT) {
                if (sl_ui_segment_state(&shell->ui.ui, cmd->id, x, y, cmd->w, cmd->h, cmd->min_v, &cmd->value,
                                        cmd->text ? cmd->text : "", cmd_enabled)) {
                    orbit_send_ui_event_select(shell, cmd->id, cmd->value);
                }
            } else if (cmd->type == ORBIT_UI_CMD_SLIDER) {
                uint32_t prev = cmd->value;
                uint8_t en = cmd_enabled;
                if (sl_ui_slider_u32_state(&shell->ui.ui, cmd->id, x, y, cmd->w,
                                           cmd->min_v, cmd->max_v, &cmd->value, en)) {
                    if (cmd->value != prev) {
                        orbit_send_ui_event_slider(shell, cmd->id, cmd->value);
                    }
                }
            } else if (cmd->type == ORBIT_UI_CMD_TOGGLE) {
                uint8_t v = cmd->value ? 1u : 0u;
                uint8_t en = cmd_enabled;
                if (sl_ui_toggle_state(&shell->ui.ui, cmd->id, x, y, cmd->w, cmd->h, &v, cmd->text, en)) {
                    cmd->value = v;
                    orbit_send_ui_event_toggle(shell, cmd->id, cmd->value);
                } else {
                    cmd->value = v;
                }
            } else if (cmd->type == ORBIT_UI_CMD_SELECT) {
                char current[256];
                orbit_select_option_text(cmd->text ? cmd->text : "", cmd->value, current, sizeof(current));
                uint8_t en = cmd_enabled;
                if (sl_ui_select_cycle_state_ex(&shell->ui.ui, cmd->id, x, y, cmd->w, cmd->h,
                                                cmd->min_v, &cmd->value, current, cmd->text ? cmd->text : "",
                                                shell->ui.key_events, shell->ui.key_event_count, en)) {
                    orbit_send_ui_event_select(shell, cmd->id, cmd->value);
                }
            } else if (cmd->type == ORBIT_UI_CMD_TEXT_INPUT) {
                uint32_t max_chars = cmd->max_v;
                if (max_chars < 1u) max_chars = 1u;
                if (!orbit_cmd_text_reserve(cmd, 2u)) {
                    orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "text_input_alloc_failed");
                    continue;
                }
                if ((size_t)max_chars + 1u > cmd->text_cap) {
                    (void)orbit_cmd_text_reserve(cmd, (size_t)max_chars + 1u);
                }
                if (!cmd->text) continue;
                size_t cap_sz = cmd->text_cap;
                size_t max_cap = (size_t)max_chars + 1u;
                if (cap_sz > max_cap) cap_sz = max_cap;
                if (cap_sz < 2u) cap_sz = 2u;
                if (cap_sz > UINT32_MAX) cap_sz = UINT32_MAX;
                cmd->text[cap_sz - 1u] = '\0';
                uint8_t en = cmd_enabled;
                if (sl_ui_text_input_state(&shell->ui.ui, cmd->id, x, y, cmd->w, cmd->h,
                                           cmd->text, (uint32_t)cap_sz,
                                           shell->ui.key_events, shell->ui.key_event_count,
                                           en)) {
                    orbit_send_ui_event_text_input(shell, cmd->id, cmd->text);
                }
            } else if (cmd->type == ORBIT_UI_CMD_TEXT_AREA) {
                uint32_t max_chars = cmd->max_v;
                if (max_chars < 1u) max_chars = 1u;
                if (!orbit_cmd_text_reserve(cmd, 2u)) {
                    orbit_send_ui_error(shell, ORBIT_SLUI_ERR_CMD_LIMIT, "text_area_alloc_failed");
                    continue;
                }
                if ((size_t)max_chars + 1u > cmd->text_cap) {
                    (void)orbit_cmd_text_reserve(cmd, (size_t)max_chars + 1u);
                }
                if (!cmd->text) continue;
                size_t cap_sz = cmd->text_cap;
                size_t max_cap = (size_t)max_chars + 1u;
                if (cap_sz > max_cap) cap_sz = max_cap;
                if (cap_sz < 2u) cap_sz = 2u;
                if (cap_sz > UINT32_MAX) cap_sz = UINT32_MAX;
                cmd->text[cap_sz - 1u] = '\0';
                uint8_t en = cmd_enabled;
                if (sl_ui_text_area_state(&shell->ui.ui, cmd->id, x, y, cmd->w, cmd->h,
                                          cmd->text, (uint32_t)cap_sz,
                                          shell->ui.key_events, shell->ui.key_event_count,
                                          en)) {
                    orbit_send_ui_event_text_area(shell, cmd->id, cmd->text);
                }
                if ((orbit_text_area_flags(shell, cmd->id) & SL_UI_TA_CARET_EVENTS) &&
                    shell->ui.ui.text_caret_id == cmd->id) {   // where the caret is, when it moved
                    uint32_t pos = shell->ui.ui.text_caret_pos;
                    uint32_t anchor = shell->ui.ui.text_select_id == cmd->id ? shell->ui.ui.text_select_anchor_pos : pos;
                    if (pos != shell->caret_sent_pos || anchor != shell->caret_sent_anchor ||
                        cmd->id != shell->caret_sent_id) {
                        shell->caret_sent_pos = pos;
                        shell->caret_sent_anchor = anchor;
                        shell->caret_sent_id = cmd->id;
                        char msg[80];
                        int n = snprintf(msg, sizeof(msg), "@SLUI EVENT TEXT_CARET %u %u %u\n", (unsigned)cmd->id,
                                         (unsigned)pos, (unsigned)anchor);
                        if (n > 0 && shell->child_stdin_fd >= 0) (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, (size_t)n);
                    }
                }
            } else if (cmd->type == ORBIT_UI_CMD_SCROLL_V) {
                uint32_t prev = cmd->value;
                uint8_t en = cmd_enabled;
                uint32_t hit_x = x;
                uint32_t hit_y = y;
                uint32_t hit_w = cmd->w;
                uint32_t hit_h = cmd->h;

                // If SCROLL_V is followed by CLIP_PUSH generated by slui_scroll_view_begin,
                // use the content clip as wheel hit area (drag stays on scrollbar only).
                if ((i + 1u) < shell->ui.cmd_count) {
                    orbit_ui_cmd_t *next = &shell->ui.cmds[i + 1u];
                    if (next->type == ORBIT_UI_CMD_CLIP_PUSH &&
                        next->y == cmd->y &&
                        next->h == cmd->h) {
                        uint32_t cx = body_x + next->x;
                        uint32_t cy = body_y + next->y;
                        uint32_t cw = next->w;
                        uint32_t ch = next->h;
                        if (cw > 0u && ch > 0u) {
                            hit_x = cx;
                            hit_y = cy;
                            hit_w = cw;
                            hit_h = ch;
                        }
                    }
                }

                if (sl_ui_scroll_v_state(&shell->ui.ui, cmd->id, x, y, cmd->w, cmd->h, cmd->max_v, &cmd->value,
                                         hit_x, hit_y, hit_w, hit_h, en)) {
                    if (cmd->value != prev) {
                        orbit_send_ui_event_scroll_v(shell, cmd->id, cmd->value);
                    }
                }
            } else if (cmd->type == ORBIT_UI_CMD_PANEL) {
                uint8_t en = cmd_enabled;
                if (en && cmd->w > 0u && cmd->h > 0u) {
                    uint8_t hovered = 0u;
                    uint32_t cx = shell->ui.ui.cursor_x;
                    uint32_t cy = shell->ui.ui.cursor_y;
                    if (orbit_point_in(cx, cy, x, y, cmd->w, cmd->h)) hovered = 1u;

                    if (hovered && shell->ui.mouse_pressed) {
                        shell->ui.active_panel_id = cmd->id;
                    }
                    if (shell->ui.mouse_released && shell->ui.active_panel_id == cmd->id) {
                        shell->ui.active_panel_id = 0u;
                    }

                    if (shell->ui.mouse_down && shell->ui.active_panel_id == cmd->id) {
                        uint32_t px = cx;
                        uint32_t py = cy;
                        if (px < x) px = x;
                        if (py < y) py = y;
                        if (px >= x + cmd->w) px = x + cmd->w - 1u;
                        if (py >= y + cmd->h) py = y + cmd->h - 1u;
                        uint32_t relx = px - x;
                        uint32_t rely = py - y;
                        uint32_t vx = (cmd->w > 1u) ? ((relx * 255u) / (cmd->w - 1u)) : 0u;
                        uint32_t vy = (cmd->h > 1u) ? ((rely * 255u) / (cmd->h - 1u)) : 0u;
                        if (shell->ui.mouse_pressed || vx != cmd->min_v || vy != cmd->max_v) {
                            cmd->min_v = vx;
                            cmd->max_v = vy;
                            orbit_send_ui_event_panel(shell, cmd->id, vx, vy);
                        }
                    }
                }
            } else if (cmd->type == ORBIT_UI_CMD_SEPARATOR) {
                sl_ui_separator(&shell->ui.ui, x, y, cmd->w);
            } else if (cmd->type == ORBIT_UI_CMD_LIST_ITEM) {
                const char *src = cmd->text ? cmd->text : "";
                const char *sep = src;
                char *title = NULL;
                char *subtitle = NULL;
                while (*sep && *sep != '|') sep++;
                {
                    size_t title_len = (size_t)(sep - src);
                    title = (char *)malloc(title_len + 1u);
                    if (title) {
                        if (title_len > 0u) peos_memcpy(title, src, title_len);
                        title[title_len] = '\0';
                    }
                    if (*sep == '|') {
                        size_t subtitle_len = peos_strlen(sep + 1u);
                        subtitle = (char *)malloc(subtitle_len + 1u);
                        if (subtitle) {
                            if (subtitle_len > 0u) peos_memcpy(subtitle, sep + 1u, subtitle_len);
                            subtitle[subtitle_len] = '\0';
                        }
                    }
                }
                uint8_t en = cmd_enabled;
                if (sl_ui_list_item(&shell->ui.ui, cmd->id, x, y, cmd->w, cmd->h,
                                    title ? title : "", subtitle ? subtitle : "", en)) {
                    orbit_emit_click_events(shell, cmd->id, 1u);
                }
                if (title) free(title);
                if (subtitle) free(subtitle);
            } else if (cmd->type == ORBIT_UI_CMD_RECT) {
                sl_ui_rect_rgb(&shell->ui.ui, x, y, cmd->w, cmd->h, cmd->r, cmd->g, cmd->b);
            } else if (cmd->type == ORBIT_UI_CMD_RECTA) {
                sl_ui_rect_a_rgb(&shell->ui.ui, x, y, cmd->w, cmd->h, cmd->r, cmd->g, cmd->b, cmd->a);
            } else if (cmd->type == ORBIT_UI_CMD_RECT_THEME) {
                sl_ui_rect(&shell->ui.ui, x, y, cmd->w, cmd->h, (sl_ui_color_token_t)cmd->value);
            } else if (cmd->type == ORBIT_UI_CMD_RECTA_THEME) {
                sl_ui_rect_a(&shell->ui.ui, x, y, cmd->w, cmd->h, (sl_ui_color_token_t)cmd->value, cmd->a);
            } else if (cmd->type == ORBIT_UI_CMD_GRAD2D) {
                orbit_draw_grad2d(&shell->ui.ui, x, y, cmd->w, cmd->h, cmd->grad);
            } else if (cmd->type == ORBIT_UI_CMD_CONTEXT_MENU || cmd->type == ORBIT_UI_CMD_TEXT_MENU ||
                       cmd->type == ORBIT_UI_CMD_TEXT_HINT || cmd->type == ORBIT_UI_CMD_TEXT_SECRET ||
                       cmd->type == ORBIT_UI_CMD_TOOLTIP || cmd->type == ORBIT_UI_CMD_TIP_ZONE ||
                       cmd->type == ORBIT_UI_CMD_PRESS_ZONE ||
                       cmd->type == ORBIT_UI_CMD_TEXT_OPTS ||
                       cmd->type == ORBIT_UI_CMD_TEXT_MARKS) {
                // Registration-only control: rendered by host overlay on right click.
            } else if (cmd->type == ORBIT_UI_CMD_IMAGE_FILE) {
                int failed_now = 0;
                const sl_image_t *img = orbit_img_get(cmd->text, cmd->w, cmd->h, &failed_now);
                if (failed_now) orbit_send_ui_error(shell, ORBIT_SLUI_ERR_IMAGE_FILE, "image_file_decode_failed");
                if (img && img->data) sl_ui_image(&shell->ui.ui, x, y, cmd->w, cmd->h, img);
            }

            if (draw_nav_focus &&
                cmd->type != ORBIT_UI_CMD_TEXT_INPUT &&
                cmd->type != ORBIT_UI_CMD_TEXT_AREA) {
                orbit_ui_draw_nav_focus_ring(&shell->ui.ui, cmd, x, y);
            }
        }

        shell->ui.ui.cursor_x = mouse_x;
        shell->ui.ui.cursor_y = mouse_y;
        sl_clip_set(ctx, paint_x, paint_y, paint_w, paint_h);
        sl_ui_draw_overlays(&shell->ui.ui);
        if (shell->ui.ui.field_menu_app_pick) {   // one of the app's options in a field's menu
            orbit_send_ui_event_text_menu(shell, shell->ui.ui.field_menu_app_id, shell->ui.ui.field_menu_app_pick - 1u);
            shell->ui.ui.field_menu_app_pick = 0u;
        }
        if (shell->ui.context_open_id != 0u && shell->ui.context_popup_w > 0u && shell->ui.context_popup_h > 0u) {
            size_t zone_idx = 0u;
            if (orbit_context_find_zone_by_id(shell, shell->ui.context_open_id, &zone_idx)) {
                const orbit_ui_cmd_t *zone = &shell->ui.cmds[zone_idx];
                uint32_t px = shell->ui.context_popup_x;
                uint32_t py = shell->ui.context_popup_y;
                uint32_t pw = shell->ui.context_popup_w;
                uint32_t ph = shell->ui.context_popup_h;
                uint32_t row_h = shell->ui.context_popup_row_h;
                uint32_t visible_items = shell->ui.context_popup_visible;
                uint32_t option_count = zone->min_v;
                if (visible_items == 0u) visible_items = 1u;
                if (visible_items > option_count) visible_items = option_count;

                uint8_t has_scrollbar = (option_count > visible_items && pw > 20u) ? 1u : 0u;
                uint32_t scrollbar_w = has_scrollbar ? 8u : 0u;
                uint32_t list_w = (pw > scrollbar_w) ? (pw - scrollbar_w) : pw;
                uint32_t max_start = (option_count > visible_items) ? (option_count - visible_items) : 0u;
                uint32_t start_idx = shell->ui.context_scroll_idx;
                if (start_idx > max_start) start_idx = max_start;
                orbit_context_label_source_t label_src = { zone };
                int32_t hover_row = sl_context_menu_row_at(ctx, orbit_context_label_cb, &label_src, px, py, list_w, ph,
                                                           start_idx, visible_items, shell->ui.ui.cursor_x,
                                                           shell->ui.ui.cursor_y);
                sl_context_menu_draw(ctx,
                                     px, py, pw, ph,
                                     row_h,
                                     option_count,
                                     start_idx,
                                     visible_items,
                                     hover_row,
                                     has_scrollbar,
                                     orbit_context_label_cb,
                                     &label_src);
            }
        }
        orbit_tip_draw(ctx, shell, body_x, body_y);   // over the controls, as a menu
        sl_clip_clear(ctx);

        // A veil covers the title bar and frame too: when it comes or goes,
        // all of the window is repainted, not just the body.
        if (veil_now != shell->ui.veil_drawn) {
            shell->ui.veil_drawn = veil_now;
            ((sl_window_t *)win)->veil_alpha = veil_now;
            shell->veil_changed = 1u;
        }
        if (select_open_before != shell->ui.ui.select_open_id ||
            context_open_before != shell->ui.context_open_id ||
            field_menu_before != shell->ui.ui.field_menu_id) {
            // All controls show their state again (next tick: no damage while composing).
            shell->body_changed = 1u;
        }

        if (!shell->ui.mouse_down) shell->ui.active_panel_id = 0u;
        shell->ui.mouse_pressed = 0u;
        shell->ui.mouse_released = 0u;
        shell->ui.mouse_r_pressed = 0u;
        shell->ui.mouse_r_released = 0u;
        shell->ui.mouse_wheel_x = 0;
        shell->ui.mouse_wheel_y = 0;
        shell->ui.clipboard_cmds = 0u;
        shell->ui.key_event_count = 0u;
        return;
    }

    shell->ui.clipboard_cmds = 0u;
    shell->ui.key_event_count = 0u;

    uint32_t cell_w = sl_text_cell_w();
    uint32_t cell_h = sl_text_cell_h();
    uint8_t mono = (uint8_t)sl_ui_ctx_mono_cell(ctx, &cell_w, &cell_h);
    uint32_t pad = mono ? 16u : 4u;   // inside the rounded night card
    uint32_t text_x = body_x + pad;
    uint32_t text_y = body_y + (mono ? 12u : 4u);
    uint32_t text_w = (body_w > 2u * pad) ? (body_w - 2u * pad) : 0u;
    uint32_t text_h = (body_h > 2u * pad) ? (body_h - 2u * pad) : 0u;
    if (cell_w == 0u) cell_w = 8u;
    if (cell_h == 0u) cell_h = 8u;
    if (text_w < cell_w || text_h < cell_h) return;

    uint32_t cols = text_w / cell_w;
    uint32_t rows = text_h / cell_h;
    if (cols < 8u || rows < 1u) return;

    uint32_t history_rows = rows;
    if (cols >= ORBIT_DRAW_ROW_CHARS) cols = ORBIT_DRAW_ROW_CHARS - 1u;

    // The rows of the stored lines at this width: counted again only when
    // the width changes, then kept as lines come and go.
    if (shell->rows_cols != cols) {
        shell->rows_cols = cols;
        shell->sel_on = shell->sel_held = 0u;   // the rows are other ones
        shell->rows_total = 0u;
        for (size_t i = 0u; i < shell->line_count; i++) {
            shell->rows_total += orbit_line_rows(orbit_get_line_len(shell, i), cols);
        }
    }
    shell->view_rows = history_rows;
    uint8_t has_pending = (shell->pending_len > 0u || shell->pending_cursor > 0u) ? 1u : 0u;
    size_t pending_rows = has_pending ? orbit_text_rows_at(shell->pending_len, cols, shell->pending_cursor) : 0u;
    size_t virtual_total = shell->rows_total + pending_rows;
    size_t max_back = (virtual_total > history_rows) ? virtual_total - history_rows : 0u;
    if (shell->scroll_back > max_back) shell->scroll_back = max_back;
    if (shell->scroll_back == 0u) shell->new_output = 0u;
    size_t start = max_back - shell->scroll_back;   // the first row shown
    shell->text_x = text_x; shell->text_y = text_y; shell->cell_w = cell_w; shell->cell_h = cell_h;
    shell->view_start = start;
    size_t sel_a = 0u, sel_b = 0u;
    uint8_t chosen = orbit_terminal_chosen(shell, &sel_a, &sel_b);

    // The line holding row `start`, found from the end: only what is shown
    // (and what is scrolled past) is walked.
    size_t logical_total = shell->line_count + (has_pending ? 1u : 0u);
    size_t first = 0u, first_row = 0u;
    {
        size_t acc = virtual_total;
        for (size_t i = logical_total; i > 0u; i--) {
            uint8_t pending = (has_pending && i - 1u == shell->line_count) ? 1u : 0u;
            acc -= pending ? pending_rows : orbit_line_rows(orbit_get_line_len(shell, i - 1u), cols);
            if (acc <= start) {
                first = i - 1u;
                first_row = acc;
                break;
            }
        }
    }

    size_t virtual_row = first_row;
    uint32_t draw_row = 0u;
    uint64_t blink = (sl_frame_time_ns() / 500000000ull) & 1ull;
    const sl_ui_color_t *neon = sl_ui_runtime_color(SL_UI_COLOR_NEON);

    for (size_t i = first; i < logical_total && draw_row < history_rows; i++) {
        uint8_t pending = (i == shell->line_count) ? 1u : 0u;
        const char *line = pending
                               ? (shell->pending_line ? shell->pending_line : "")
                               : orbit_get_line(shell, i);
        size_t line_len = pending ? shell->pending_len : orbit_get_line_len(shell, i);
        size_t line_rows = pending ? pending_rows : orbit_line_rows((uint32_t)line_len, cols);
        size_t cursor_row = pending ? (shell->pending_cursor / cols) : SIZE_MAX;

        for (size_t segment = 0u; segment < line_rows; segment++, virtual_row++) {
            if (virtual_row < start) continue;
            char row_buf[ORBIT_DRAW_ROW_CHARS];
            (void)orbit_text_copy_row(line, line_len, cols, segment, 0u, row_buf, sizeof(row_buf));
            uint32_t ry = text_y + (draw_row * cell_h);
            size_t ra = virtual_row * cols, rb = ra + cols;
            if (chosen && ra < sel_b && rb > sel_a) {   // the text chosen, its light under it
                uint32_t c0 = (uint32_t)(sel_a > ra ? sel_a - ra : 0u), c1 = (uint32_t)(sel_b < rb ? sel_b - ra : cols);
                sl_fill_rect_a(ctx, text_x + c0 * cell_w, ry, (c1 - c0) * cell_w, cell_h, neon->r, neon->g, neon->b, 72u);
            }
            if (mono) {
                // Night terminal: pale blue text, the prompt in the accent.
                size_t plen = (segment == 0u && strncmp(row_buf, "orbit>", 6) == 0) ? 6u : 0u;
                if (plen) {
                    char head[8];
                    memcpy(head, row_buf, plen);
                    head[plen] = '\0';
                    sl_ui_ctx_mono_text(ctx, text_x, ry, head, neon->r, neon->g, neon->b);
                }
                sl_ui_ctx_mono_text(ctx, text_x + (uint32_t)plen * cell_w, ry, row_buf + plen, 0xC9u, 0xE8u, 0xFFu);
            } else {
                sl_draw_text(ctx, text_x, ry, row_buf, 200u, 230u, 200u);
            }
            if (pending && segment == cursor_row && win->focused && blink) {   // a bar where the cursor is
                uint32_t cx = text_x + (uint32_t)(shell->pending_cursor % cols) * cell_w;
                if (mono) sl_fill_rect(ctx, cx, ry + 1u, 2u, cell_h - 2u, neon->r, neon->g, neon->b);
                else sl_fill_rect(ctx, cx, ry + cell_h - 2u, cell_w, 2u, 200u, 230u, 200u);
            }
            draw_row++;
            if (draw_row >= history_rows) break;
        }
    }

    // A thin bar at the right edge when there is more than the view.
    shell->bar_w = 0u;
    shell->pill_w = 0u;
    if (max_back > 0u) {
        uint32_t bw = 4u;
        uint32_t bx = body_x + body_w - (mono ? 7u : 3u) - bw;
        uint32_t by = text_y;
        uint32_t bh = history_rows * cell_h;
        uint64_t th64 = ((uint64_t)bh * history_rows) / virtual_total;
        uint32_t th = (th64 < 24u) ? 24u : (uint32_t)th64;
        if (th > bh) th = bh;
        uint32_t ty = by + (uint32_t)(((uint64_t)(bh - th) * start) / max_back);
        sl_fill_rect_a(ctx, bx, by, bw, bh, 0xC9u, 0xE8u, 0xFFu, 28u);
        sl_fill_rect_a(ctx, bx, ty, bw, th, neon->r, neon->g, neon->b, (uint8_t)(shell->scroll_drag ? 255u : 190u));
        shell->bar_x = bx; shell->bar_y = by; shell->bar_w = bw; shell->bar_h = bh;
        shell->thumb_y = ty; shell->thumb_h = th;
    }
    // Scrolled up while output came: a pill takes back to the bottom.
    if (shell->scroll_back > 0u && shell->new_output) {
        const char *label = sl_tr("orbit.new_output");
        uint32_t lw = (uint32_t)peos_strlen(label) * cell_w;
        uint32_t pw = lw + 2u * cell_w, ph = cell_h + 10u;
        if (pw < body_w && ph < body_h) {
            uint32_t px = body_x + (body_w - pw) / 2u;
            uint32_t py = body_y + body_h - ph - (mono ? 14u : 4u);
            if (mono) {
                sl_ui_ctx_surface(ctx, SL_UI_SURF_NEON_DOT, px, py, pw, ph, ph / 2u);
                sl_ui_ctx_mono_text(ctx, px + cell_w, py + 5u, label, 0x0Bu, 0x10u, 0x20u);
            } else {
                sl_fill_rect(ctx, px, py, pw, ph, 200u, 230u, 200u);
                sl_draw_text(ctx, px + cell_w, py + 5u, label, 12u, 12u, 12u);
            }
            shell->pill_x = px; shell->pill_y = py; shell->pill_w = pw; shell->pill_h = ph;
        }
    }

    if (shell->child_pid <= 0 && shell->pending_len == 0u) {
        const char *hint = "[Enter] start app";
        size_t n = peos_strlen(hint);
        if (n > cols) {
            hint += (n - cols);
        }
        if (mono) sl_ui_ctx_mono_text(ctx, text_x, text_y + ((history_rows - 1u) * cell_h), hint, 0x9Fu, 0xB4u, 0xD8u);
        else sl_draw_text(ctx, text_x, text_y + ((history_rows - 1u) * cell_h), hint, 170u, 170u, 170u);
    } else {
        size_t idx = shell->slot_index;
        if (idx < g_orbit_slot_count && g_orbit_app[idx]) {
            g_orbit_app[idx]->pid = (uint32_t)((shell->child_pid > 0) ? shell->child_pid : 0u);
        }
    }
}

void sl_app_host_wake(void) {
    uint64_t now = sl_frame_time_ns();
    if (g_orbit_reap_count) sl_wake_at(now + 100000000ull);   // reaped again in a while
    // Asked by a line read this frame: done at the next one.
    if (g_reload_display_requested || g_reload_theme_requested || g_open_app_requested || g_new_window_by) sl_wake_at(now + 1000000ull);
    for (size_t i = 0u; i < g_orbit_slot_count; i++) {
        const orbit_shell_t *shell = g_orbit[i];
        if (!shell || !shell->initialized) continue;
        if (shell->child_pid > 0 && shell->out_ended_ns) sl_wake_at(now + 20000000ull);   // ended soon
        else if (shell->child_pid > 0 && shell->child_stdout_fd >= 0) sl_wake_fd(shell->child_stdout_fd);
        if (shell->body_changed || shell->veil_changed || shell->ended ||
            (g_orbit_cfg[i].open_pending && shell->ui.enabled)) sl_wake_at(now + 1000000ull);
        if (shell->tip_hover && !shell->tip_shown && !shell->tip_off) sl_wake_at(shell->tip_since_ns + ORBIT_TIP_DELAY_NS);
        if (shell->ui.resize_pending) sl_wake_at(shell->ui.resize_sent_ns + SL_RESIZE_EVENT_NS);
        if (shell->open_hold) sl_wake_at(shell->open_hold_until);   // the body, if the file's frame never comes
    }
}

int sl_app_host_fullscreen(const void *userdata) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    return (shell && shell->initialized && shell->child_pid > 0 && shell->surface.active) ? 1 : 0;
}

int sl_app_host_is_terminal(const void *userdata) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    return (shell && shell->initialized && orbit_is_text_terminal(shell)) ? 1 : 0;
}

int sl_app_host_blinks(const void *userdata) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    if (!shell || !shell->initialized) return 0;
    if (!shell->ui.enabled) return 1;   // the terminal's prompt
    uint32_t id = shell->ui.ui.focused_id;
    for (size_t i = 0u; id && i < shell->ui.cmd_count; i++) {
        const orbit_ui_cmd_t *cmd = &shell->ui.cmds[i];
        if (cmd->id == id) return cmd->type == ORBIT_UI_CMD_TEXT_INPUT || cmd->type == ORBIT_UI_CMD_TEXT_AREA;
    }
    return 0;
}

void sl_app_host_tick(sl_ctx_t *ctx) {
    if (!ctx) return;
    g_host_ctx = ctx;
    if (g_orbit_reap_count) orbit_reap_pending();
    g_orbit_double_click_ms = orbit_double_click_ms_clamp(ctx->double_click_ms);
    if (g_reload_display_requested) {
        g_reload_display_requested = 0u;
        sl_reload_display(ctx);
    }
    if (g_reload_theme_requested) {
        g_reload_theme_requested = 0u;
        sl_reload_theme(ctx);
        // the running SLUI apps read the theme again (SLUI SDK 1.0.37): what
        // they colour by themselves (slui_theme_query) was the old one
        static const char theme_msg[] = "@SLUI HOST THEME\n";
        for (size_t i = 0u; i < g_orbit_slot_count; i++) {
            orbit_shell_t *shell = g_orbit[i];
            if (shell && shell->initialized && shell->child_pid > 0 && shell->ui.host_hello_sent &&
                shell->child_stdin_fd >= 0)
                (void)peos_fwrite((uint64_t)shell->child_stdin_fd, theme_msg, sizeof(theme_msg) - 1u);
        }
    }
    if (g_open_app_requested) {
        g_open_app_requested = 0u;
        // An app outside the catalog does not open here: the user is asked,
        // with a copy of what was asked now (starlight_windows.c).
        (void)sl_windows_open_bundle(ctx, g_open_app_bundle_path, g_open_app_file, g_open_app_by);
        g_open_app_file[0] = '\0';
        g_open_app_by = NULL;
    }
    if (g_new_window_by) {
        orbit_shell_t *by = (orbit_shell_t *)g_new_window_by;
        g_new_window_by = NULL;
        if (by->child_pid > 0 && !sl_windows_open_own(ctx, by, by->child_pid, g_new_window_word, g_new_window_title))
            sl_app_host_tell_window(by, by->child_pid, 0);
    }
    uint64_t now = peos_time_ns();
    for (size_t i = 0u; i < g_orbit_slot_count; i++) {
        orbit_shell_t *shell = g_orbit[i];
        if (!shell) continue;
        if (!shell->initialized) continue;
        if (shell->close_window_asked) {
            shell->close_window_asked = 0u;
            sl_windows_close_own(ctx, shell, shell->child_pid);
        }
        shell->ui.double_click_ms = g_orbit_double_click_ms;
        if (shell->body_changed) {
            shell->body_changed = 0u;
            sl_windows_mark_app_dirty(ctx, shell);
        }
        if (shell->minimize_asked) {
            shell->minimize_asked = 0u;
            (void)sl_windows_minimize_app(ctx, shell);
        }
        if (shell->open_hold && now >= shell->open_hold_until) {   // the file's frame never came: what there is
            shell->open_hold = 0u;
            shell->body_changed = 1u;
        }
        if (g_orbit_cfg[i].open_pending && shell->ui.enabled) {   // a file to open, now it listens
            g_orbit_cfg[i].open_pending = 0u;
            orbit_lend_real(shell, g_orbit_cfg[i].open_file, g_orbit_cfg[i].open_lend);
            orbit_send_ui_event_open_file(shell, g_orbit_cfg[i].open_file);
        }
        orbit_tip_tick(ctx, shell, now);
        // Read at most every few ms, but at once when its output woke the desktop.
        if (shell->next_poll_ns > now && !sl_wake_fd_ready(shell->child_stdout_fd)) continue;
        uint8_t changed = orbit_poll_output(shell);
        shell->next_poll_ns = now + orbit_poll_interval_ns(shell, changed);

        if (changed && !shell->pixels.other_line && shell->ui.enabled) {   // only quiet lines
            if (shell->pixels.damaged) sl_windows_mark_app_pixels(ctx, shell);   // the window in part
        } else if (changed) {
            shell->pixels.damaged = 0u;   // drawn whole
            sl_windows_mark_app_dirty(ctx, shell);
        }
        if (shell->veil_set) {   // its veil from this frame on: the title bar and frame drawn with the body
            shell->veil_set = 0u;
            shell->ui.veil_drawn = shell->veil_next;
            sl_windows_set_app_veil(shell, shell->veil_next);
            shell->veil_changed = 1u;
        }
        if (shell->veil_changed) {   // the title bar and the frame changed too, not just the body
            shell->veil_changed = 0u;
            sl_windows_mark_app_dirty_all(ctx, shell);
        }
        if (shell->ended) {
            shell->ended = 0u;
            sl_windows_close_task(ctx, g_orbit_app[i]);
        }

        g_orbit_app[i]->pid = (uint32_t)((shell->child_pid > 0) ? shell->child_pid : 0u);
    }
    for (size_t i = 0u; i < g_orbit_slot_count; i++) {   // the last size of a resize
        orbit_shell_t *shell = g_orbit[i];
        if (!shell || !shell->initialized || !shell->ui.resize_pending) continue;
        if (now - shell->ui.resize_sent_ns < SL_RESIZE_EVENT_NS) continue;
        shell->ui.resize_pending = 0u;
        if (shell->ui.pending_body_w == shell->ui.sent_body_w && shell->ui.pending_body_h == shell->ui.sent_body_h) continue;
        shell->ui.sent_body_w = shell->ui.pending_body_w;
        shell->ui.sent_body_h = shell->ui.pending_body_h;
        shell->ui.resize_sent_ns = now;
        orbit_send_ui_event_resize(shell, shell->ui.sent_body_w, shell->ui.sent_body_h);
    }
}

static int orbit_slots_reserve(size_t needed) {
    if (needed <= g_orbit_slot_cap) return 1;
    size_t new_cap = g_orbit_slot_cap ? g_orbit_slot_cap : ORBIT_APP_INITIAL_CAP;
    while (new_cap < needed) {
        if (new_cap > SIZE_MAX / 2u) return 0;
        new_cap *= 2u;
    }

    orbit_shell_t **new_shells = (orbit_shell_t **)calloc(new_cap, sizeof(*new_shells));
    app_instance_t **new_apps = (app_instance_t **)calloc(new_cap, sizeof(*new_apps));
    orbit_slot_cfg_t *new_cfg = (orbit_slot_cfg_t *)calloc(new_cap, sizeof(*new_cfg));
    if (!new_shells || !new_apps || !new_cfg) {
        free(new_shells);
        free(new_apps);
        free(new_cfg);
        return 0;
    }
    for (size_t i = 0u; i < g_orbit_slot_count; i++) {
        new_shells[i] = g_orbit[i];
        new_apps[i] = g_orbit_app[i];
        new_cfg[i] = g_orbit_cfg[i];
    }
    free(g_orbit);
    free(g_orbit_app);
    free(g_orbit_cfg);
    g_orbit = new_shells;
    g_orbit_app = new_apps;
    g_orbit_cfg = new_cfg;
    g_orbit_slot_cap = new_cap;
    return 1;
}

static int orbit_slots_ensure(size_t needed) {
    if (!orbit_slots_reserve(needed)) return 0;
    while (g_orbit_slot_count < needed) {
        size_t index = g_orbit_slot_count;
        orbit_shell_t *shell = (orbit_shell_t *)calloc(1u, sizeof(*shell));
        app_instance_t *app = (app_instance_t *)calloc(1u, sizeof(*app));
        if (!shell || !app) {
            free(shell);
            free(app);
            return 0;
        }
        shell->slot_index = index;
        shell->child_pid = -1;
        shell->child_stdin_fd = -1;
        shell->child_stdout_fd = -1;
        app->on_input = orbit_on_input;
        app->on_render = orbit_on_render;
        app->on_close = orbit_on_close;
        app->on_close_request = orbit_on_close_request;
        app->on_active = orbit_on_active;
        app->userdata = shell;
        g_orbit[index] = shell;
        g_orbit_app[index] = app;
        g_orbit_slot_count++;
    }
    return 1;
}

static void orbit_cfg_apply_to_shell(size_t index) {
    if (index >= g_orbit_slot_count || !g_orbit[index]) return;
    orbit_shell_t *shell = g_orbit[index];
    shell->enabled = g_orbit_cfg[index].enabled;
    orbit_copy_str(shell->title, sizeof(shell->title), g_orbit_cfg[index].title);
    orbit_copy_str(shell->exec_path, sizeof(shell->exec_path), g_orbit_cfg[index].exec_path);
    orbit_copy_str(shell->exec_args, sizeof(shell->exec_args), g_orbit_cfg[index].exec_args);
    orbit_copy_str(shell->bundle_dir, sizeof(shell->bundle_dir), g_orbit_cfg[index].bundle_dir);
}

void sl_app_host_slots_clear(void) {
    for (size_t i = 0u; i < g_orbit_slot_count; i++) {
        g_orbit_cfg[i].enabled = 0u;
        g_orbit_cfg[i].title[0] = '\0';
        g_orbit_cfg[i].exec_path[0] = '\0';
        g_orbit_cfg[i].exec_args[0] = '\0';
        g_orbit_cfg[i].bundle_dir[0] = '\0';
        g_orbit_cfg[i].caps_restrict = 0u;
        g_orbit_cfg[i].caps_mask = 0u;
        g_orbit_cfg[i].paths_restrict = 0u;
        g_orbit_cfg[i].path_count = 0u;
    }
    g_orbit_cfg_init = 1u;
}

int sl_app_host_slot_configure(size_t index, const char *title, const char *exec_path, const char *exec_args) {
    if (!exec_path || exec_path[0] == '\0' || index == SIZE_MAX) return 0;
    if (!orbit_slots_ensure(index + 1u)) return 0;
    if (!g_orbit_cfg_init) sl_app_host_slots_clear();

    g_orbit_cfg[index].enabled = 1u;
    orbit_copy_str(g_orbit_cfg[index].title, sizeof(g_orbit_cfg[index].title), title ? title : "App");
    orbit_copy_str(g_orbit_cfg[index].exec_path, sizeof(g_orbit_cfg[index].exec_path), exec_path);
    orbit_copy_str(g_orbit_cfg[index].exec_args, sizeof(g_orbit_cfg[index].exec_args), exec_args ? exec_args : "");
    g_orbit_cfg[index].bundle_dir[0] = '\0';
    g_orbit_cfg[index].caps_restrict = 0u;
    g_orbit_cfg[index].caps_mask = 0u;
    g_orbit_cfg[index].paths_restrict = 0u;
    g_orbit_cfg[index].path_count = 0u;
    g_orbit_cfg[index].widget = 0u;
    g_orbit_cfg[index].copy = 0u;
    if (g_orbit[index] && !g_orbit[index]->initialized) {
        orbit_cfg_apply_to_shell(index);
    }
    return 1;
}

int sl_app_host_slot_restrict_paths(size_t index, const peos_path_grant_t *grants, size_t count) {
    if (index >= g_orbit_slot_count || !g_orbit_cfg_init) return 0;
    if (count > PEOS_PATH_MAX_GRANTS || (count != 0u && !grants)) return 0;
    for (size_t i = 0; i < count; i++) g_orbit_cfg[index].paths[i] = grants[i];
    g_orbit_cfg[index].path_count = (uint32_t)count;
    g_orbit_cfg[index].paths_restrict = 1u;
    return 1;
}

int sl_app_host_slot_set_bundle(size_t index, const char *bundle_dir) {
    if (index >= g_orbit_slot_count || !g_orbit_cfg_init) return 0;
    orbit_copy_str(g_orbit_cfg[index].bundle_dir, sizeof(g_orbit_cfg[index].bundle_dir), bundle_dir ? bundle_dir : "");
    if (g_orbit[index] && !g_orbit[index]->initialized) {
        orbit_cfg_apply_to_shell(index);
    }
    return 1;
}

int sl_app_host_takes_files(const void *userdata) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    return (shell && shell->ui.enabled && shell->child_pid > 0 && shell->child_stdin_fd >= 0) ? 1 : 0;
}

int sl_app_host_takes_own_drops(const void *userdata) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    return (sl_app_host_takes_files(shell) && shell->drag_count) ? 1 : 0;
}

void sl_app_host_drop_file(void *userdata, uint32_t i, uint32_t n, uint32_t x, uint32_t y, const char *path,
                           const void *source) {
    orbit_shell_t *shell = (orbit_shell_t *)userdata;
    if (!sl_app_host_takes_files(shell)) return;
    sl_app_host_lend(shell, path, source);
    orbit_send_ui_event_drop_file(shell, i, n, x, y, path);
}

// Files dragged over the app's window (SLUI SDK 1.0.23): in, and where, from
// the body's top left; in = 0 once when they leave. Only to the apps with
// rows to drag (they know where a file would land).
void sl_app_host_drag_over(void *userdata, int in, uint32_t x, uint32_t y) {
    orbit_shell_t *shell = (orbit_shell_t *)userdata;
    if (!sl_app_host_takes_own_drops(shell)) return;
    char line[64];
    int n = snprintf(line, sizeof(line), "@SLUI EVENT DRAG_OVER %u %u %u\n", in ? 1u : 0u, (unsigned)x, (unsigned)y);
    if (n > 0) (void)peos_fwrite((uint64_t)shell->child_stdin_fd, line, (size_t)n);
}

void sl_app_host_open_with(const char *bundle_path, const char *file) {
    sl_app_host_open_for(bundle_path, file, NULL);
}

void sl_app_host_open_for(const char *bundle_path, const char *file, void *by) {
    if (!bundle_path || !bundle_path[0] || !file || !file[0]) return;
    orbit_copy_str(g_open_app_bundle_path, sizeof(g_open_app_bundle_path), bundle_path);
    orbit_copy_str(g_open_app_file, sizeof(g_open_app_file), file);
    g_open_app_by = by;
    g_open_app_requested = 1u;
}

size_t sl_app_host_slot_of_bundle(const char *bundle_path) {
    for (size_t i = 0u; bundle_path && bundle_path[0] && i < g_orbit_slot_count; i++) {
        if (g_orbit_cfg[i].enabled && !g_orbit_cfg[i].widget && !g_orbit_cfg[i].copy && strcmp(g_orbit_cfg[i].bundle_dir, bundle_path) == 0)
            return i;
    }
    return SIZE_MAX;
}

// The file as the kernel sees it, when it can be lent for by: a plain file,
// that by may read ("" and 0: no). A link lends where it leads.
static int orbit_lendable(const char *file, const void *by, char *real, size_t cap) {
    peos_stat_t st;
    char whole[PEOS_PATH_MAX];
    real[0] = '\0';
    if (file[0] != '/' || !peos_real_path(file, whole, sizeof(whole)) || strlen(whole) >= cap) return 0;
    memset(&st, 0, sizeof(st));
    if (peos_stat_ex(whole, strlen(whole), &st, PEOS_STAT_NOFOLLOW) < 0 || st.kind != PEOS_STAT_FILE) return 0;
    if (by && !sl_app_host_allows(by, whole, PEOS_PATH_READ)) {
        printf("starlight: lend: %s: not lent, \"%s\" cannot read it itself\n", whole, sl_app_host_title(by));
        return 0;
    }
    memcpy(real, whole, strlen(whole) + 1u);
    return 1;
}

static void orbit_lend_real(orbit_shell_t *shell, const char *file, const char *real) {
    peos_path_grant_t g;
    if (!real[0] || (sl_app_host_allows(shell, real, PEOS_PATH_READ) && sl_app_host_allows(shell, file, PEOS_PATH_READ))) return;
    // Under the name it was given too, when that goes through a link: a link
    // opens nothing by itself, the kernel wants the place it leads to as well.
    const char *name[2] = { real, strcmp(file, real) != 0 && peos_path_normal(file) ? file : NULL };
    for (int i = 0; i < 2; i++) {
        if (!name[i] || strlen(name[i]) >= sizeof(g.prefix)) continue;
        memset(&g, 0, sizeof(g));
        g.rights = PEOS_PATH_READ;
        memcpy(g.prefix, name[i], strlen(name[i]) + 1u);
        int r = sl_app_host_grant(shell, &g);
        if (r != 2) printf("starlight: lend: %s to \"%s\"%s\n", name[i], shell->title, r ? "" : ": the kernel said no");
    }
}

void sl_app_host_lend(void *userdata, const char *file, const void *by) {
    orbit_shell_t *shell = (orbit_shell_t *)userdata;
    char real[PEOS_PATH_MAX_PREFIX];
    if (shell && file && orbit_lendable(file, by, real, sizeof(real))) orbit_lend_real(shell, file, real);
}

int sl_app_host_allows(const void *userdata, const char *path, uint32_t right) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    if (!shell || shell->slot_index >= g_orbit_slot_count || !path) return 0;
    const orbit_slot_cfg_t *cfg = &g_orbit_cfg[shell->slot_index];
    uint64_t cap = right == PEOS_PATH_WRITE ? PEOS_CAP_FS_WRITE : PEOS_CAP_FS_READ;
    if (cfg->caps_restrict && !(cfg->caps_mask & cap)) return 0;
    return !shell->scoped || peos_path_covered(shell->scope, shell->scope_n, path, right);
}

int sl_app_host_room(const void *userdata) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    return shell && (!shell->scoped || shell->scope_n < PEOS_PATH_MAX_GRANTS);
}

int sl_app_host_grant(void *userdata, const peos_path_grant_t *g) {
    orbit_shell_t *shell = (orbit_shell_t *)userdata;
    if (!shell || shell->child_pid <= 0 || !g) return 0;
    if (!shell->scoped || (peos_path_covered(shell->scope, shell->scope_n, g->prefix, PEOS_PATH_READ) &&
                           (!(g->rights & PEOS_PATH_WRITE) || peos_path_covered(shell->scope, shell->scope_n, g->prefix, PEOS_PATH_WRITE))))
        return 2;
    if (shell->scope_n >= PEOS_PATH_MAX_GRANTS || peos_path_scope_add((uint64_t)shell->child_pid, g) != 0) return 0;
    shell->scope[shell->scope_n++] = *g;
    return 1;
}

void sl_app_host_granted(void *userdata, uint32_t rights, const char *path) {
    orbit_shell_t *shell = (orbit_shell_t *)userdata;
    if (!shell || shell->child_stdin_fd < 0) return;
    char head[32];
    int n = snprintf(head, sizeof(head), "@SLUI EVENT GRANTED %u ", (unsigned)rights);
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, head, (size_t)n);
    orbit_send_escaped_line(shell, path);
}

const char *sl_app_host_bundle(const void *userdata) {
    return userdata ? ((const orbit_shell_t *)userdata)->bundle_dir : "";
}

const char *sl_app_host_title(const void *userdata) {
    return userdata ? ((const orbit_shell_t *)userdata)->title : "";
}

int sl_app_host_listens(const void *userdata) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    return shell && shell->initialized && shell->child_pid > 0 && shell->ui.host_hello_sent;   // (no frame of its own yet)
}

void sl_app_host_send_open(void *userdata, const char *text) {
    orbit_send_ui_event_open_file((orbit_shell_t *)userdata, text);
}

void sl_app_host_focus_items(const sl_window_t *win, const void *userdata, sl_focus_list_t *l) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    if (!shell || !shell->ui.committed || !shell->ui.cmds) return;
    for (size_t i = 0u; i < shell->ui.cmd_count; i++) {
        const orbit_ui_cmd_t *cmd = &shell->ui.cmds[i];
        uint32_t x = 0u, y = 0u, w = 0u, h = 0u;
        if (!orbit_ui_cmd_is_interactive(cmd) || cmd->type == ORBIT_UI_CMD_SCROLL_V || !orbit_ui_cmd_rect(win, cmd, &x, &y, &w, &h))
            continue;
        sl_focus_add(l, (int32_t)x, (int32_t)y, w, h, h < 28u ? h / 2u : 14u, 2u, SL_FOCUS_ID(SL_FOCUS_SRC_WIN, 0x8000u + (uint32_t)i));
    }
}

void sl_app_host_give_file(const char *bundle_path, const char *file, const void *by) {
    size_t i = sl_app_host_slot_of_bundle(bundle_path);
    if (i == SIZE_MAX || !file || !file[0]) return;
    orbit_copy_str(g_orbit_cfg[i].open_file, sizeof(g_orbit_cfg[i].open_file), file);
    // Whether it can be lent is about who asks now; it is lent when it listens.
    (void)orbit_lendable(file, by, g_orbit_cfg[i].open_lend, sizeof(g_orbit_cfg[i].open_lend));
    g_orbit_cfg[i].open_pending = 1u;
}

void sl_app_host_gesture(void *userdata) {
    orbit_shell_t *shell = (orbit_shell_t *)userdata;
    if (shell) shell->gesture_ns = peos_time_ns();
}

void sl_app_host_open_refused(void *userdata) {
    orbit_shell_t *shell = (orbit_shell_t *)userdata;
    if (shell) shell->open_refused_ns = peos_time_ns();
}

int sl_app_host_may_ask(const void *userdata) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    return !shell || !shell->open_refused_ns || shell->gesture_ns > shell->open_refused_ns;
}

void sl_app_host_set_language(const char *code, uint8_t classic) {
    classic = classic ? 1u : 0u;
    if (!peos_lang_code_valid(code) || (strcmp(code, g_orbit_lang) == 0 && classic == g_orbit_classic)) return;
    g_orbit_classic = classic;
    orbit_copy_str(g_orbit_lang, sizeof(g_orbit_lang), code);
    // the running SLUI apps (those that said hello) redraw in it
    for (size_t i = 0u; i < g_orbit_slot_count; i++) {
        orbit_shell_t *shell = g_orbit[i];
        if (shell && shell->initialized && shell->child_pid > 0 && shell->ui.host_hello_sent) {
            orbit_send_host_lang(shell);
        }
    }
}

int sl_app_host_slot_restrict_caps(size_t index, uint64_t caps_mask) {
    if (index >= g_orbit_slot_count || !g_orbit_cfg_init) return 0;
    g_orbit_cfg[index].caps_restrict = 1u;
    g_orbit_cfg[index].caps_mask = caps_mask;
    return 1;
}

// ------------------------------------------------- widgets (widgets.c)

void sl_app_host_slot_set_widget(size_t index) {
    if (index < g_orbit_slot_count) g_orbit_cfg[index].widget = 1u;
}

void sl_app_host_slot_stop(size_t index) {
    if (index >= g_orbit_slot_count || !g_orbit[index]) return;
    if (g_orbit[index]->initialized) orbit_on_close(g_orbit[index]);
    g_orbit[index]->initialized = 0u;   // the next one in this slot starts clean
    g_orbit_cfg[index].enabled = 0u;
    g_orbit_cfg[index].widget = 0u;
    g_orbit_cfg[index].copy = 0u;
    g_orbit_cfg[index].open_pending = 0u;
    g_orbit_cfg[index].bundle_dir[0] = '\0';
}

int sl_app_host_widget_state(const void *userdata) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    if (!shell || !shell->initialized || shell->child_pid <= 0) return SL_HOST_WIDGET_GONE;
    return shell->ui.enabled && shell->ui.committed ? SL_HOST_WIDGET_SHOWN : SL_HOST_WIDGET_STARTING;
}

void sl_app_host_widget_hidden(void *userdata, int hidden) {
    orbit_shell_t *shell = (orbit_shell_t *)userdata;
    if (shell && shell->child_pid > 0 && shell->ui.enabled) orbit_send_active(shell, 0, hidden);
}

const char *sl_app_host_widget_opens(const void *userdata) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    return shell ? shell->widget_opens : "";
}

int sl_app_host_widget_menu(const void *userdata, uint32_t *id, char *out, size_t cap) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    if (!shell || !shell->ui.committed || cap == 0u) return 0;
    for (size_t i = 0u; i < shell->ui.cmd_count; i++) {
        const orbit_ui_cmd_t *cmd = &shell->ui.cmds[i];
        if (cmd->type != ORBIT_UI_CMD_CONTEXT_MENU || !cmd->enabled || cmd->id == 0u || !cmd->text) continue;
        *id = cmd->id;
        orbit_copy_str(out, cap, cmd->text);
        return out[0] != '\0';
    }
    return 0;
}

void sl_app_host_widget_menu_pick(void *userdata, uint32_t id, uint32_t option) {
    orbit_shell_t *shell = (orbit_shell_t *)userdata;
    if (shell && shell->child_pid > 0) orbit_send_ui_event_context_menu(shell, id, option);
}

// ------------------------------------- another window of the same app

int sl_app_host_slot_copy(size_t index, size_t from) {
    if (index == from || from >= g_orbit_slot_count || !g_orbit_cfg[from].enabled) return 0;
    if (!orbit_slots_ensure(index + 1u)) return 0;
    g_orbit_cfg[index] = g_orbit_cfg[from];   // the same program, rights and folders
    g_orbit_cfg[index].widget = 0u;
    g_orbit_cfg[index].copy = 1u;
    g_orbit_cfg[index].own = 0u;
    g_orbit_cfg[index].open_pending = 0u;
    g_orbit_cfg[index].open_file[0] = '\0';
    g_orbit_cfg[index].open_lend[0] = '\0';
    if (g_orbit[index] && !g_orbit[index]->initialized) orbit_cfg_apply_to_shell(index);
    return 1;
}

int sl_app_host_slot_add_arg(size_t index, const char *word) {
    if (index >= g_orbit_slot_count || !word || !word[0]) return 0;
    char *args = g_orbit_cfg[index].exec_args;
    size_t n = peos_strlen(args), k = peos_strlen(word);
    if (n + k + 2u > sizeof(g_orbit_cfg[index].exec_args)) return 0;
    if (n) args[n++] = ' ';
    memcpy(args + n, word, k + 1u);
    g_orbit_cfg[index].own = 1u;
    if (g_orbit[index] && !g_orbit[index]->initialized) orbit_cfg_apply_to_shell(index);
    return 1;
}

void sl_app_host_tell_window(void *opener, int64_t opener_pid, int open) {
    orbit_shell_t *shell = (orbit_shell_t *)opener;
    if (!shell || shell->child_pid <= 0 || shell->child_pid != opener_pid || shell->child_stdin_fd < 0 || !shell->ui.host_hello_sent) return;
    const char *msg = open ? "@SLUI EVENT WINDOW 1\n" : "@SLUI EVENT WINDOW 0\n";
    (void)peos_fwrite((uint64_t)shell->child_stdin_fd, msg, peos_strlen(msg));
}

void sl_app_host_slot_set_main(size_t index) {
    if (index < g_orbit_slot_count) g_orbit_cfg[index].copy = 0u;
}

int sl_app_host_many_windows(const void *userdata) {
    const orbit_shell_t *shell = (const orbit_shell_t *)userdata;
    if (!shell || !shell->initialized || shell->child_pid <= 0) return 0;
    if (shell->many_windows) return 1;
    // A program in Starlight's own terminal (Orbit) draws nothing by itself
    // and has no way to say it: once it has written something.
    return !shell->ui.host_hello_sent && orbit_is_text_terminal(shell) && (shell->rows_total || shell->pending_len);
}

size_t sl_app_host_next_slot_index(void) {
    return g_orbit_slot_count;
}

void sl_app_host_slots_use_default(void) {
    sl_app_host_slots_clear();
    (void)sl_app_host_slot_configure(0u, "Orbit", "/bin/orbit", NULL);
}

size_t sl_app_host_slot_count_enabled(void) {
    if (!g_orbit_cfg_init) sl_app_host_slots_use_default();
    size_t count = 0u;
    for (size_t i = 0u; i < g_orbit_slot_count; i++) {
        if (g_orbit_cfg[i].enabled) count++;
    }
    return count;
}

void sl_app_host_reset(void) {
    if (!g_orbit_cfg_init) {
        sl_app_host_slots_use_default();
    }
    for (size_t i = 0u; i < g_orbit_slot_count; i++) {
        orbit_shell_t *shell = g_orbit[i];
        if (!shell) continue;
        orbit_stop_process(shell);
        orbit_ui_storage_free(&shell->ui);
        orbit_lines_free(shell);
        orbit_pending_line_free(shell);
        orbit_surface_free(shell);
        peos_memset(shell, 0, sizeof(*shell));
        shell->slot_index = i;
        orbit_cfg_apply_to_shell(i);
        shell->child_pid = -1;
        shell->child_stdin_fd = -1;
        shell->child_stdout_fd = -1;
        orbit_reset_buffer(shell);
        g_orbit_app[i]->pid = 0u;
        g_orbit_app[i]->userdata = shell;
    }
}

app_instance_t *sl_app_host_instance(void) {
    return sl_app_host_instance_at(0u);
}

app_instance_t *sl_app_host_instance_peek_at(size_t index) {
    if (!g_orbit_cfg_init) sl_app_host_slots_use_default();
    if (index >= g_orbit_slot_count || !g_orbit_cfg[index].enabled) return NULL;
    return g_orbit_app[index];
}

app_instance_t *sl_app_host_instance_at(size_t index) {
    if (!g_orbit_cfg_init) sl_app_host_slots_use_default();
    if (index >= g_orbit_slot_count) return NULL;
    if (!g_orbit_cfg[index].enabled) return NULL;
    orbit_shell_t *shell = g_orbit[index];
    app_instance_t *app = g_orbit_app[index];
    if (!shell || !app) return NULL;
    if (!shell->initialized) {
        orbit_ui_storage_free(&shell->ui);
        orbit_lines_free(shell);
        orbit_pending_line_free(shell);
        orbit_surface_free(shell);
        peos_memset(shell, 0, sizeof(*shell));
        shell->slot_index = index;
        orbit_cfg_apply_to_shell(index);
        shell->child_pid = -1;
        shell->child_stdin_fd = -1;
        shell->child_stdout_fd = -1;
        orbit_reset_buffer(shell);

        if (!orbit_spawn_process(shell)) {
            orbit_push_start_failed(shell);
        }

        app->pid = (uint32_t)((shell->child_pid > 0) ? shell->child_pid : 0u);
        shell->initialized = 1u;
    } else {
        if (shell->enabled && shell->child_pid <= 0) {
            orbit_cfg_apply_to_shell(index);
            if (!orbit_spawn_process(shell)) {
                orbit_push_start_failed(shell);
            }
        }
        app->pid = (uint32_t)((shell->child_pid > 0) ? shell->child_pid : 0u);
    }
    return app;
}
