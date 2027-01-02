#pragma once

#include "peos/peos.h"
#include "resources.h"
#include "render/image_decode.h"
#include "render/skin.h"
#include "render/upscale.h"

// The pointer states Settings lets the user give a picture of their own
// (phase 19, step 7), in the order of sl_pointer_states: the skin's cursor
// names.
#define SL_POINTER_STATES 8u
extern const char *const sl_pointer_states[SL_POINTER_STATES];

typedef struct {
    peos_fb_info_t fb;
    uint8_t *frame;
    uint8_t *fb_front;
    size_t row_stride;
    size_t fb_front_stride;
    size_t frame_bytes;
    size_t fb_front_bytes;
    size_t map_bytes;
    uint8_t bytespp;
    uint8_t fb_direct;
    uint8_t hw_cursor;
    uint8_t cursor_saved_valid;
    uint8_t clip_enabled;
    uint8_t hub_at_start;       // settings.cfg hub_at_start=1: Artemis once Starlight is up
    uint8_t cursor_hidden;    // the controller's cross in use: no pointer (gamepad.h)
    uint8_t pointer_locked;   // held by the app in front (SLUI_CURSOR_LOCKED): only its motion goes on
    uint8_t pad_log_pos;      // the controller's stick just stopped: its position to the log
    uint8_t pad_dirs[16];     // the cross's presses for the ring this frame (focus.h)
    uint8_t pad_ndirs;
    int input_raw;
    int64_t input_fd;      // input endpoint (wait-able), -1 = legacy input_poll/input_mouse
    uint32_t cursor_x;
    uint32_t cursor_y;
    uint32_t cursor_saved_x;
    uint32_t cursor_saved_y;
    uint32_t cursor_saved_w;
    uint32_t cursor_saved_h;
    uint32_t hw_cursor_scale_pct;
    uint32_t clip_x;
    uint32_t clip_y;
    uint32_t clip_w;
    uint32_t clip_h;
    uint8_t clip_limit;       // sl_clip_limit: clips stay inside limit_*
    uint32_t limit_x, limit_y, limit_w, limit_h;
    // Settings' cursors (cursors= in settings.cfg, phase 13): "" the skin's,
    // "peos" PeOS's own, else an installed theme's set (Settings keeps its
    // copy in /starlight/config/cursors).
    char cursor_set[64];
    char background_path[160];
    // Settings' Font (font= in settings.cfg, phase 12): a font file of PeOS's
    // ("Inter.ttf", in /starlight/fonts or the skin's) for every ui face;
    // empty: the skin's own.
    char ui_face[64];
    // Over the theme (Settings' Theme tab, docs/skin-colors-plan.md phase 19
    // step 7), each empty for the theme's own: the titles', the clock's and
    // the monospace's font (a file as ui_face); a pointer of the user's for
    // each of sl_pointer_states ("FILE SIZE HX HY", the file in
    // /starlight/config/pointers, the hot spot in its own units); the window
    // bar's layout= (render/win_bar.h).
    char face_titles[64], face_clock[64], face_mono[64];
    char pointer[SL_POINTER_STATES][96];
    char bar_layout[64];
    char keyboard_layout_path[160];
    uint32_t display_width;
    uint32_t display_height;
    // The interface scale (ui_scale= in settings.cfg, 100..300): fb.width
    // and fb.height are then the logical frame, the screen is phys_*.
    uint32_t ui_scale_pct;
    uint32_t ui_scale_active;  // the scale the frame is made for
    uint8_t upscaled;          // the frame is smaller than the screen and enlarged onto it
    uint32_t ui_scale_asked;   // the ui_scale it was made from (active may be less)
    uint32_t phys_width, phys_height;
    sl_upscale_t upscale;
    uint8_t *phys_frame;       // without fbmap: the enlarged frame handed to fbpresent
    size_t phys_frame_bytes, phys_map_bytes;
    uint8_t animations_enabled;
    uint32_t animation_speed_pct;
    uint32_t double_click_ms;
    uint32_t keyboard_repeat_delay_ms;
    uint32_t keyboard_repeat_rate_hz;
    uint32_t clipboard_manager_hold_ms;
    uint8_t shortcuts_classic;      // settings.cfg shortcuts=classic: Ctrl+C, Alt+Tab, Super (keys_classic.h)
    uint8_t clipboard_feedback_audio_enabled;
    uint8_t start_sound;            // settings.cfg start_sound: start.wav when the desktop shows
    uint8_t start_animation;        // settings.cfg start_animation: the sun rising at the start (intro.c)
    uint8_t clipboard_feedback_visual_enabled;
    uint8_t graphics_perf_enabled;
    uint8_t check_damage;          // --check-damage: each frame checked against one composed whole
    uint16_t timezone;             // timezone=: an index in peos_tz_list (peos/tz.h)
    // Energia (energy.c): the screen dark after these minutes without input
    // (0 never), on the battery and on the charger; the light lower on the
    // battery; the low battery said.
    uint32_t screen_off_battery_min, screen_off_ac_min;
    uint8_t battery_dim, battery_warn;
    char language[16];             // language= ("en", "it"): /system/lang/<language>/

    // Background
    sl_image_t bg_image;
    uint8_t bg_loaded;
    // The background already scaled to the screen, in the frame's format:
    // restoring it under a dirty rect is a row copy.
    uint8_t *bg_frame;
    size_t bg_frame_stride;
    // The desktop layer (desktop.c): bg_frame with the bar and the widgets,
    // same stride. The background is restored from it when it exists.
    uint8_t *desk_frame;

    // Baked sprites and font atlases (tools/slskin), read in place.
    sl_skin_t skin;
    uint8_t skin_loaded;

    // FPS Counter
    uint64_t fps_last_ns;
    uint32_t fps_frames;
    uint32_t fps_value;
    // show_performance=1: the performance card (fps, work per frame) at the
    // bottom right; the work is measured from the frame's start to present.
    uint8_t show_perf;
    uint8_t perf_shown;          // drawn last frame: its place to repaint when it goes
    uint64_t perf_work_ns, perf_work_max_ns;
    uint32_t perf_work_avg_us, perf_work_peak_us;
} sl_ctx_t;
