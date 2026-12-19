#include "ui_hmi.h"

#include <math.h>
#include <stdio.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_psram.h"
#include "waterfall.h"

static const char *TAG = "ui_hmi";

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* =========================================================================
 * Radio State Model (IC-7300 local demo / synced later by bridge 0x01 JSON)
 * ========================================================================= */
typedef struct {
    const char *label;
    int64_t default_hz;
    const char *range_mhz; /* IARU Region 1 amateur band limits */
} band_def_t;

static const band_def_t s_bands[] = {
    {"160m", 1840000,  "1.810 - 2.000 MHz"},
    {"80m",  3573000,  "3.500 - 3.800 MHz"},
    {"40m",  7074000,  "7.000 - 7.200 MHz"},
    {"30m",  10136000, "10.100 - 10.150 MHz"},
    {"20m",  14074000, "14.000 - 14.350 MHz"},
    {"17m",  18100000, "18.068 - 18.168 MHz"},
    {"15m",  21074000, "21.000 - 21.450 MHz"},
    {"12m",  24915000, "24.890 - 24.990 MHz"},
    {"10m",  28074000, "28.000 - 29.700 MHz"},
    {"6m",   50313000, "50.000 - 52.000 MHz"},
};
#define NUM_BANDS ((int)(sizeof(s_bands) / sizeof(s_bands[0])))

static const char *s_modes[] = {"LSB", "USB", "CW", "AM", "FM", "RTTY", "DATA"};
#define NUM_MODES ((int)(sizeof(s_modes) / sizeof(s_modes[0])))

static const int32_t s_steps_hz[] = {10, 100, 1000, 10000};
static const char *s_step_labels[] = {"10 Hz", "100 Hz", "1 kHz", "10 kHz"};
#define NUM_STEPS ((int)(sizeof(s_steps_hz) / sizeof(s_steps_hz[0])))

static const char *s_level_names[] = {"AF", "RF", "SQL", "PWR"};
#define NUM_LEVELS 4

static ui_page_t s_active_page = UI_PAGE_VFO;
static int64_t s_vfo_hz = 14074000;
static int s_band_idx = 4; /* 20m */
static int s_mode_idx = 1; /* USB */
static int s_step_idx = 2; /* 1 kHz */
static int s_active_level = 0; /* AF */
static int s_level_vals[NUM_LEVELS] = {45, 85, 20, 50};
static bool s_ptt = false;
static uint32_t s_wf_frame = 0;
static const int32_t s_span_khz = 100;

/* =========================================================================
 * LVGL Widget Handles
 * ========================================================================= */
static lv_obj_t *s_bezel_arc = NULL;
static lv_obj_t *s_page_dots[UI_PAGE_COUNT];
static lv_obj_t *s_pages[UI_PAGE_COUNT];

/* Page 0: VFO & Scope */
static lv_obj_t *s_smeter_arc = NULL;
static lv_obj_t *s_smeter_lbl = NULL;
static lv_obj_t *s_vfo_lbl = NULL;
static lv_obj_t *s_mode_pill_lbl = NULL;
static lv_obj_t *s_step_pill_lbl = NULL;
static lv_obj_t *s_tx_badge = NULL;
static lv_obj_t *s_wf_obj = NULL;

/* Page 1: Levels */
static lv_obj_t *s_lvl_arc = NULL;
static lv_obj_t *s_lvl_name_lbl = NULL;
static lv_obj_t *s_lvl_val_lbl = NULL;
static lv_obj_t *s_lvl_btns[NUM_LEVELS];

/* Page 2: Band */
static lv_obj_t *s_band_btns[NUM_BANDS];
static lv_obj_t *s_band_center_lbl = NULL;
static lv_obj_t *s_band_range_lbl = NULL;

/* Page 3: Mode & Step */
static lv_obj_t *s_mode_btns[NUM_MODES];
static lv_obj_t *s_step_btns[NUM_STEPS];

/* Page 4: Link / Status */
static lv_obj_t *s_link_diag_lbl = NULL;

static void format_freq_mhz(int64_t hz, char *buf, size_t len)
{
    int64_t mhz = hz / 1000000;
    int64_t khz = (hz % 1000000) / 1000;
    int64_t rem = hz % 1000;
    snprintf(buf, len, "%lld.%03lld.%03lld", (long long)mhz, (long long)khz, (long long)rem);
}

/* Bezel dial visual state (thick dark-blue ring + rotating cyan tick spokes) */
#define MAX_BEZEL_TICKS 48
static const int s_step_tick_counts[NUM_STEPS] = {48, 36, 24, 12}; /* 10Hz..10kHz */
static lv_obj_t *s_tick_lines[MAX_BEZEL_TICKS];
static lv_point_precise_t s_tick_pts[MAX_BEZEL_TICKS][2];
static float s_bezel_angle_deg = 0.0f;

static void refresh_bezel_ticks(void)
{
    bool show = (!s_ptt && s_active_page == UI_PAGE_VFO);
    int count = s_step_tick_counts[s_step_idx];
    if (count > MAX_BEZEL_TICKS) count = MAX_BEZEL_TICKS;

    /* Outer bezel arc is 476 px wide (r_outer=238), arc width 18 px -> r_mid=229 */
    const float cx = 240.0f;
    const float cy = 240.0f;
    const float r_outer = 236.0f;
    const float r_inner_minor = 223.0f;
    const float r_inner_major = 219.0f;

    for (int i = 0; i < MAX_BEZEL_TICKS; i++) {
        if (!s_tick_lines[i]) continue;
        if (!show || i >= count) {
            lv_obj_add_flag(s_tick_lines[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        float deg = s_bezel_angle_deg + ((float)i * 360.0f / (float)count);
        float rad = deg * (float)M_PI / 180.0f;
        float ca = cosf(rad);
        float sa = sinf(rad);
        bool major = ((i % 4) == 0);
        float ri = major ? r_inner_major : r_inner_minor;

        s_tick_pts[i][0].x = cx + ri * ca;
        s_tick_pts[i][0].y = cy + ri * sa;
        s_tick_pts[i][1].x = cx + r_outer * ca;
        s_tick_pts[i][1].y = cy + r_outer * sa;

        lv_line_set_points(s_tick_lines[i], s_tick_pts[i], 2);
        lv_obj_set_style_line_width(s_tick_lines[i], major ? 3 : 2, 0);
        lv_obj_set_style_line_color(s_tick_lines[i],
                                    major ? lv_color_hex(0x7DD3FC) : lv_color_hex(0x0EA5E9), 0);
        lv_obj_remove_flag(s_tick_lines[i], LV_OBJ_FLAG_HIDDEN);
    }
}

static void refresh_bezel_visual(void)
{
    if (!s_bezel_arc) return;

    if (s_ptt) {
        /* Solid glowing red ring when ON AIR (PTT Hold) */
        lv_obj_set_style_arc_width(s_bezel_arc, (s_active_page == UI_PAGE_VFO) ? 18 : 10, LV_PART_MAIN);
        lv_obj_set_style_arc_width(s_bezel_arc, (s_active_page == UI_PAGE_VFO) ? 18 : 10, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(s_bezel_arc, lv_color_hex(0x450A0A), LV_PART_MAIN);
        lv_obj_set_style_arc_color(s_bezel_arc, lv_color_hex(0xEF4444), LV_PART_INDICATOR);
        lv_arc_set_angles(s_bezel_arc, 0, 360);
    } else if (s_active_page == UI_PAGE_VFO) {
        /* Solid thick dark-blue bezel ring; rotating cyan spokes overlay it */
        lv_obj_set_style_arc_width(s_bezel_arc, 18, LV_PART_MAIN);
        lv_obj_set_style_arc_width(s_bezel_arc, 18, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(s_bezel_arc, lv_color_hex(0x0C4A6E), LV_PART_MAIN);
        lv_obj_set_style_arc_color(s_bezel_arc, lv_color_hex(0x0C4A6E), LV_PART_INDICATOR);
        lv_arc_set_angles(s_bezel_arc, 0, 360);
    } else {
        /* Subtle 10 px ring on secondary menu screens */
        lv_obj_set_style_arc_width(s_bezel_arc, 10, LV_PART_MAIN);
        lv_obj_set_style_arc_width(s_bezel_arc, 10, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(s_bezel_arc, lv_color_hex(0x1E293B), LV_PART_MAIN);
        lv_obj_set_style_arc_color(s_bezel_arc, lv_color_hex(0x0EA5E9), LV_PART_INDICATOR);
        lv_arc_set_angles(s_bezel_arc, 0, 360);
    }
    refresh_bezel_ticks();
}

static void refresh_page_visibility(void)
{
    for (int i = 0; i < UI_PAGE_COUNT; i++) {
        if (!s_pages[i]) continue;
        if (i == (int)s_active_page) {
            lv_obj_remove_flag(s_pages[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_pages[i], LV_OBJ_FLAG_HIDDEN);
        }
        if (s_page_dots[i]) {
            lv_obj_set_style_bg_color(s_page_dots[i],
                                      (i == (int)s_active_page)
                                          ? lv_color_hex(0x38BDF8)
                                          : lv_color_hex(0x334155),
                                      0);
            lv_obj_set_size(s_page_dots[i],
                            (i == (int)s_active_page) ? 16 : 7, 7);
        }
    }
    refresh_bezel_visual();
}

static void format_freq_highlighted(int64_t hz, int step_idx, char *buf, size_t len)
{
    int64_t mhz = hz / 1000000;
    int64_t khz = (hz % 1000000) / 1000;
    int64_t rem = hz % 1000;
    int k0 = (int)(khz / 100);
    int k1 = (int)((khz / 10) % 10);
    int k2 = (int)(khz % 10);
    int h0 = (int)(rem / 100);
    int h1 = (int)((rem / 10) % 10);
    int h2 = (int)(rem % 10);

    switch (step_idx) {
    case 0: /* 10 Hz */
        snprintf(buf, len, "%lld.%d%d%d.%d#f59e0b %d#%d",
                 (long long)mhz, k0, k1, k2, h0, h1, h2);
        break;
    case 1: /* 100 Hz */
        snprintf(buf, len, "%lld.%d%d%d.#f59e0b %d#%d%d",
                 (long long)mhz, k0, k1, k2, h0, h1, h2);
        break;
    case 2: /* 1 kHz */
        snprintf(buf, len, "%lld.%d%d#f59e0b %d#.%d%d%d",
                 (long long)mhz, k0, k1, k2, h0, h1, h2);
        break;
    case 3: /* 10 kHz */
        snprintf(buf, len, "%lld.%d#f59e0b %d#%d.%d%d%d",
                 (long long)mhz, k0, k1, k2, h0, h1, h2);
        break;
    default:
        format_freq_mhz(hz, buf, len);
        break;
    }
}

static void refresh_vfo_widgets(void)
{
    char fbuf[48];
    format_freq_highlighted(s_vfo_hz, s_step_idx, fbuf, sizeof(fbuf));
    if (s_vfo_lbl) lv_label_set_text(s_vfo_lbl, fbuf);
    if (s_mode_pill_lbl) lv_label_set_text(s_mode_pill_lbl, s_modes[s_mode_idx]);
    if (s_step_pill_lbl) lv_label_set_text(s_step_pill_lbl, s_step_labels[s_step_idx]);
}

static void refresh_level_widgets(void)
{
    int val = s_level_vals[s_active_level];
    if (s_lvl_arc) lv_arc_set_value(s_lvl_arc, val);
    if (s_lvl_name_lbl) lv_label_set_text(s_lvl_name_lbl, s_level_names[s_active_level]);
    if (s_lvl_val_lbl) lv_label_set_text_fmt(s_lvl_val_lbl, "%d%%", val);
    for (int i = 0; i < NUM_LEVELS; i++) {
        if (!s_lvl_btns[i]) continue;
        bool sel = (i == s_active_level);
        lv_obj_set_style_bg_color(s_lvl_btns[i],
                                  sel ? lv_color_hex(0x0EA5E9) : lv_color_hex(0x1E293B), 0);
        lv_obj_set_style_border_color(s_lvl_btns[i],
                                      sel ? lv_color_hex(0x7DD3FC) : lv_color_hex(0x334155), 0);
    }
}

static void refresh_band_widgets(void)
{
    if (s_band_center_lbl) {
        lv_label_set_text(s_band_center_lbl, s_bands[s_band_idx].label);
    }
    if (s_band_range_lbl) {
        lv_label_set_text(s_band_range_lbl, s_bands[s_band_idx].range_mhz);
    }
    for (int i = 0; i < NUM_BANDS; i++) {
        if (!s_band_btns[i]) continue;
        bool sel = (i == s_band_idx);
        lv_obj_set_style_bg_color(s_band_btns[i],
                                  sel ? lv_color_hex(0x0EA5E9) : lv_color_hex(0x1E293B), 0);
        lv_obj_set_style_border_color(s_band_btns[i],
                                      sel ? lv_color_hex(0x7DD3FC) : lv_color_hex(0x334155), 0);
    }
}

static void refresh_mode_step_widgets(void)
{
    for (int i = 0; i < NUM_MODES; i++) {
        if (!s_mode_btns[i]) continue;
        bool sel = (i == s_mode_idx);
        lv_obj_set_style_bg_color(s_mode_btns[i],
                                  sel ? lv_color_hex(0x0EA5E9) : lv_color_hex(0x1E293B), 0);
    }
    for (int i = 0; i < NUM_STEPS; i++) {
        if (!s_step_btns[i]) continue;
        bool sel = (i == s_step_idx);
        lv_obj_set_style_bg_color(s_step_btns[i],
                                  sel ? lv_color_hex(0xF59E0B) : lv_color_hex(0x1E293B), 0);
    }
}

/* =========================================================================
 * Event Callbacks
 * ========================================================================= */
static void step_pill_cb(lv_event_t *e)
{
    (void)e;
    s_step_idx = (s_step_idx + 1) % NUM_STEPS;
    refresh_vfo_widgets();
    refresh_mode_step_widgets();
    refresh_bezel_ticks();
}

static void mode_pill_cb(lv_event_t *e)
{
    (void)e;
    s_mode_idx = (s_mode_idx + 1) % NUM_MODES;
    refresh_vfo_widgets();
    refresh_mode_step_widgets();
}

static void wf_tap_cb(lv_event_t *e)
{
    lv_indev_t *indev = lv_indev_active();
    if (!indev || !s_wf_obj) return;
    lv_point_t pt;
    lv_indev_get_point(indev, &pt);
    lv_area_t area;
    lv_obj_get_coords(s_wf_obj, &area);
    float norm = ((float)(pt.x - area.x1) / (float)WF_WIDTH) - 0.5f;
    int32_t delta_hz = (int32_t)(norm * (float)(s_span_khz * 1000));
    int32_t step = s_steps_hz[s_step_idx];
    int64_t next = s_vfo_hz + delta_hz;
    next = ((next + step / 2) / step) * step;
    if (next < 30000) next = 30000;
    if (next > 74800000) next = 74800000;
    s_vfo_hz = next;
    s_bezel_angle_deg = fmodf(s_bezel_angle_deg + (delta_hz >= 0 ? 8.0f : -8.0f) + 360.0f, 360.0f);
    refresh_bezel_ticks();
    refresh_vfo_widgets();
    (void)e;
}

static void lvl_arc_cb(lv_event_t *e)
{
    lv_obj_t *arc = lv_event_get_target(e);
    s_level_vals[s_active_level] = lv_arc_get_value(arc);
    refresh_level_widgets();
}

static void lvl_btn_cb(lv_event_t *e)
{
    s_active_level = (int)(intptr_t)lv_event_get_user_data(e);
    refresh_level_widgets();
}

static void band_btn_cb(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx >= 0 && idx < NUM_BANDS) {
        s_band_idx = idx;
        s_vfo_hz = s_bands[idx].default_hz;
        refresh_band_widgets();
        refresh_vfo_widgets();
    }
}

static void mode_btn_cb(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx >= 0 && idx < NUM_MODES) {
        s_mode_idx = idx;
        refresh_mode_step_widgets();
        refresh_vfo_widgets();
    }
}

static void step_btn_cb(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx >= 0 && idx < NUM_STEPS) {
        s_step_idx = idx;
        refresh_mode_step_widgets();
        refresh_vfo_widgets();
        refresh_bezel_ticks();
    }
}

/* =========================================================================
 * Page Builders
 * ========================================================================= */
static lv_obj_t *make_page(lv_obj_t *parent)
{
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_set_size(p, 420, 420);
    lv_obj_center(p);
    lv_obj_set_style_bg_opa(p, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(p, 0, 0);
    lv_obj_set_style_pad_all(p, 0, 0);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    return p;
}

static void build_page_vfo(lv_obj_t *parent)
{
    lv_obj_t *p = make_page(parent);
    s_pages[UI_PAGE_VFO] = p;

    /* Top S-Meter / TX Power arc */
    s_smeter_arc = lv_arc_create(p);
    lv_obj_set_size(s_smeter_arc, 368, 368);
    lv_obj_center(s_smeter_arc);
    lv_arc_set_bg_angles(s_smeter_arc, 215, 325);
    lv_arc_set_angles(s_smeter_arc, 215, 325);
    lv_arc_set_range(s_smeter_arc, 0, 100);
    lv_arc_set_value(s_smeter_arc, 48);
    lv_obj_remove_flag(s_smeter_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_style(s_smeter_arc, NULL, LV_PART_KNOB);
    lv_obj_set_style_arc_width(s_smeter_arc, 8, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_smeter_arc, 8, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_smeter_arc, lv_color_hex(0x1E293B), LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_smeter_arc, lv_color_hex(0x22C55E), LV_PART_INDICATOR);

    s_smeter_lbl = lv_label_create(p);
    lv_label_set_text(s_smeter_lbl, "S9");
    lv_obj_set_style_text_font(s_smeter_lbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(s_smeter_lbl, lv_color_hex(0x4ADE80), 0);
    lv_obj_align(s_smeter_lbl, LV_ALIGN_CENTER, 0, -148);

    s_tx_badge = lv_label_create(p);
    lv_label_set_text(s_tx_badge, "RX");
    lv_obj_set_style_text_font(s_tx_badge, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_tx_badge, lv_color_hex(0x38BDF8), 0);
    lv_obj_align(s_tx_badge, LV_ALIGN_CENTER, 0, -124);

    /* Large VFO Readout (inline recolor highlights active tuning step digit) */
    s_vfo_lbl = lv_label_create(p);
    lv_label_set_recolor(s_vfo_lbl, true);
    lv_obj_set_style_text_font(s_vfo_lbl, &lv_font_montserrat_36, 0);
    lv_obj_set_style_text_color(s_vfo_lbl, lv_color_hex(0xF8FAFC), 0);
    lv_obj_align(s_vfo_lbl, LV_ALIGN_CENTER, 0, -86);

    /* Compact Mode + Step pills */
    lv_obj_t *mode_btn = lv_button_create(p);
    lv_obj_set_size(mode_btn, 86, 28);
    lv_obj_align(mode_btn, LV_ALIGN_CENTER, -52, -42);
    lv_obj_set_style_radius(mode_btn, 14, 0);
    lv_obj_set_style_bg_color(mode_btn, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_border_width(mode_btn, 1, 0);
    lv_obj_set_style_border_color(mode_btn, lv_color_hex(0x0EA5E9), 0);
    lv_obj_add_event_cb(mode_btn, mode_pill_cb, LV_EVENT_CLICKED, NULL);
    s_mode_pill_lbl = lv_label_create(mode_btn);
    lv_obj_set_style_text_font(s_mode_pill_lbl, &lv_font_montserrat_14, 0);
    lv_obj_center(s_mode_pill_lbl);

    lv_obj_t *step_btn = lv_button_create(p);
    lv_obj_set_size(step_btn, 86, 28);
    lv_obj_align(step_btn, LV_ALIGN_CENTER, 52, -42);
    lv_obj_set_style_radius(step_btn, 14, 0);
    lv_obj_set_style_bg_color(step_btn, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_border_width(step_btn, 1, 0);
    lv_obj_set_style_border_color(step_btn, lv_color_hex(0xF59E0B), 0);
    lv_obj_add_event_cb(step_btn, step_pill_cb, LV_EVENT_CLICKED, NULL);
    s_step_pill_lbl = lv_label_create(step_btn);
    lv_obj_set_style_text_font(s_step_pill_lbl, &lv_font_montserrat_14, 0);
    lv_obj_center(s_step_pill_lbl);

    /* Central PSRAM Spectrum + Waterfall Canvas (288x130) */
    s_wf_obj = waterfall_create(p);
    if (s_wf_obj) {
        lv_obj_align(s_wf_obj, LV_ALIGN_CENTER, 0, 50);
        lv_obj_add_flag(s_wf_obj, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(s_wf_obj, wf_tap_cb, LV_EVENT_CLICKED, NULL);
    }

    refresh_vfo_widgets();
}

static void build_page_levels(lv_obj_t *parent)
{
    lv_obj_t *p = make_page(parent);
    s_pages[UI_PAGE_LEVELS] = p;

    lv_obj_t *title = lv_label_create(p);
    lv_label_set_text(title, "LEVELS");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0x94A3B8), 0);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -142);

    s_lvl_arc = lv_arc_create(p);
    lv_obj_set_size(s_lvl_arc, 260, 260);
    lv_obj_center(s_lvl_arc);
    lv_arc_set_rotation(s_lvl_arc, 135);
    lv_arc_set_bg_angles(s_lvl_arc, 0, 270);
    lv_arc_set_range(s_lvl_arc, 0, 100);
    lv_obj_set_style_arc_width(s_lvl_arc, 14, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_lvl_arc, 14, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_lvl_arc, lv_color_hex(0x1E293B), LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_lvl_arc, lv_color_hex(0x38BDF8), LV_PART_INDICATOR);
    lv_obj_add_event_cb(s_lvl_arc, lvl_arc_cb, LV_EVENT_VALUE_CHANGED, NULL);

    s_lvl_name_lbl = lv_label_create(p);
    lv_obj_set_style_text_font(s_lvl_name_lbl, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(s_lvl_name_lbl, lv_color_hex(0x38BDF8), 0);
    lv_obj_align(s_lvl_name_lbl, LV_ALIGN_CENTER, 0, -24);

    s_lvl_val_lbl = lv_label_create(p);
    lv_obj_set_style_text_font(s_lvl_val_lbl, &lv_font_montserrat_36, 0);
    lv_obj_set_style_text_color(s_lvl_val_lbl, lv_color_hex(0xF8FAFC), 0);
    lv_obj_align(s_lvl_val_lbl, LV_ALIGN_CENTER, 0, 18);

    /* Selector pills row */
    for (int i = 0; i < NUM_LEVELS; i++) {
        lv_obj_t *b = lv_button_create(p);
        lv_obj_set_size(b, 64, 34);
        lv_obj_align(b, LV_ALIGN_CENTER, (i - 1) * 72 - 36, 128);
        lv_obj_set_style_radius(b, 17, 0);
        lv_obj_set_style_border_width(b, 1, 0);
        lv_obj_add_event_cb(b, lvl_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, s_level_names[i]);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
        lv_obj_center(l);
        s_lvl_btns[i] = b;
    }

    refresh_level_widgets();
}

static void build_page_band(lv_obj_t *parent)
{
    lv_obj_t *p = make_page(parent);
    s_pages[UI_PAGE_BAND] = p;

    lv_obj_t *title = lv_label_create(p);
    lv_label_set_text(title, "BAND");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0x94A3B8), 0);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -40);

    s_band_center_lbl = lv_label_create(p);
    lv_obj_set_style_text_font(s_band_center_lbl, &lv_font_montserrat_36, 0);
    lv_obj_set_style_text_color(s_band_center_lbl, lv_color_hex(0xF8FAFC), 0);
    lv_obj_align(s_band_center_lbl, LV_ALIGN_CENTER, 0, -2);

    s_band_range_lbl = lv_label_create(p);
    lv_obj_set_style_text_font(s_band_range_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_band_range_lbl, lv_color_hex(0x38BDF8), 0);
    lv_obj_set_style_text_align(s_band_range_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_band_range_lbl, LV_ALIGN_CENTER, 0, 34);

    const float r = 128.0f;
    for (int i = 0; i < NUM_BANDS; i++) {
        float ang = (-90.0f + (float)i * (360.0f / (float)NUM_BANDS)) * (float)M_PI / 180.0f;
        int32_t ox = (int32_t)(r * cosf(ang));
        int32_t oy = (int32_t)(r * sinf(ang));

        lv_obj_t *b = lv_button_create(p);
        lv_obj_set_size(b, 62, 34);
        lv_obj_align(b, LV_ALIGN_CENTER, ox, oy);
        lv_obj_set_style_radius(b, 17, 0);
        lv_obj_set_style_border_width(b, 1, 0);
        lv_obj_add_event_cb(b, band_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, s_bands[i].label);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
        lv_obj_center(l);
        s_band_btns[i] = b;
    }

    refresh_band_widgets();
}

static void build_page_mode_step(lv_obj_t *parent)
{
    lv_obj_t *p = make_page(parent);
    s_pages[UI_PAGE_MODE_STEP] = p;

    lv_obj_t *title_m = lv_label_create(p);
    lv_label_set_text(title_m, "MODE");
    lv_obj_set_style_text_font(title_m, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(title_m, lv_color_hex(0x94A3B8), 0);
    lv_obj_align(title_m, LV_ALIGN_CENTER, 0, -118);

    for (int i = 0; i < NUM_MODES; i++) {
        int row = i / 4;
        int col = i % 4;
        int row_count = (row == 0) ? 4 : (NUM_MODES - 4);
        int32_t ox = (col * 72) - ((row_count - 1) * 36);
        int32_t oy = -76 + row * 46;

        lv_obj_t *b = lv_button_create(p);
        lv_obj_set_size(b, 64, 36);
        lv_obj_align(b, LV_ALIGN_CENTER, ox, oy);
        lv_obj_set_style_radius(b, 12, 0);
        lv_obj_add_event_cb(b, mode_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, s_modes[i]);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
        lv_obj_center(l);
        s_mode_btns[i] = b;
    }

    lv_obj_t *title_s = lv_label_create(p);
    lv_label_set_text(title_s, "TUNING STEP");
    lv_obj_set_style_text_font(title_s, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(title_s, lv_color_hex(0x94A3B8), 0);
    lv_obj_align(title_s, LV_ALIGN_CENTER, 0, 32);

    for (int i = 0; i < NUM_STEPS; i++) {
        int row = i / 2;
        int col = i % 2;
        int32_t ox = (col == 0) ? -58 : 58;
        int32_t oy = 74 + row * 46;

        lv_obj_t *b = lv_button_create(p);
        lv_obj_set_size(b, 102, 36);
        lv_obj_align(b, LV_ALIGN_CENTER, ox, oy);
        lv_obj_set_style_radius(b, 18, 0);
        lv_obj_add_event_cb(b, step_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, s_step_labels[i]);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
        lv_obj_center(l);
        s_step_btns[i] = b;
    }

    refresh_mode_step_widgets();
}

static void build_page_link(lv_obj_t *parent)
{
    lv_obj_t *p = make_page(parent);
    s_pages[UI_PAGE_LINK] = p;

    lv_obj_t *title = lv_label_create(p);
    lv_label_set_text(title, "LINK & DIAGNOSTICS");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0x38BDF8), 0);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -96);

    s_link_diag_lbl = lv_label_create(p);
    lv_obj_set_style_text_font(s_link_diag_lbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(s_link_diag_lbl, lv_color_hex(0xE2E8F0), 0);
    lv_obj_set_style_text_align(s_link_diag_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(s_link_diag_lbl, "Initializing...");
    lv_obj_align(s_link_diag_lbl, LV_ALIGN_CENTER, 0, 10);
}

/* =========================================================================
 * Public API
 * ========================================================================= */
void ui_hmi_init(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0B0F19), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    /* Outer bezel status ring (ON AIR red on PTT Hold, cyan on RX) */
    s_bezel_arc = lv_arc_create(scr);
    lv_obj_set_size(s_bezel_arc, 476, 476);
    lv_obj_center(s_bezel_arc);
    lv_arc_set_bg_angles(s_bezel_arc, 0, 360);
    lv_arc_set_angles(s_bezel_arc, 0, 360);
    lv_arc_set_value(s_bezel_arc, 100);
    lv_obj_remove_flag(s_bezel_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_style(s_bezel_arc, NULL, LV_PART_KNOB);
    lv_obj_set_style_arc_width(s_bezel_arc, 10, LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(s_bezel_arc, 10, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_bezel_arc, lv_color_hex(0x0EA5E9), LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_bezel_arc, lv_color_hex(0x1E293B), LV_PART_MAIN);

    /* Create pool of radial cyan tick lines overlaid on the dark-blue VFO bezel */
    for (int i = 0; i < MAX_BEZEL_TICKS; i++) {
        lv_obj_t *ln = lv_line_create(scr);
        lv_obj_set_style_line_rounded(ln, true, 0);
        lv_obj_remove_flag(ln, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(ln, LV_OBJ_FLAG_HIDDEN);
        s_tick_lines[i] = ln;
    }

    /* Build all 5 screens */
    build_page_vfo(scr);
    build_page_levels(scr);
    build_page_band(scr);
    build_page_mode_step(scr);
    build_page_link(scr);

    /* Bottom 5-dot page indicator */
    for (int i = 0; i < UI_PAGE_COUNT; i++) {
        lv_obj_t *dot = lv_obj_create(scr);
        lv_obj_set_size(dot, 7, 7);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(dot, 0, 0);
        lv_obj_set_style_pad_all(dot, 0, 0);
        lv_obj_remove_flag(dot, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_align(dot, LV_ALIGN_CENTER, (i - 2) * 20, 198);
        s_page_dots[i] = dot;
    }

    refresh_page_visibility();
    ESP_LOGI(TAG, "5-screen circular HMI initialized");
}

void ui_hmi_ring_step(int32_t delta)
{
    if (delta == 0) return;
    int next = ((int)s_active_page + (int)delta) % (int)UI_PAGE_COUNT;
    if (next < 0) next += (int)UI_PAGE_COUNT;
    s_active_page = (ui_page_t)next;
    refresh_page_visibility();
    ESP_LOGI(TAG, "Ring switched menu -> page %d", (int)s_active_page);
}

void ui_hmi_encoder_step(int32_t delta)
{
    if (delta == 0) return;

    switch (s_active_page) {
    case UI_PAGE_VFO:
        s_vfo_hz += (int64_t)delta * s_steps_hz[s_step_idx];
        if (s_vfo_hz < 30000) s_vfo_hz = 30000;
        if (s_vfo_hz > 74800000) s_vfo_hz = 74800000;
        s_bezel_angle_deg = fmodf(s_bezel_angle_deg + (float)delta * 8.0f + 360.0f, 360.0f);
        refresh_bezel_ticks();
        refresh_vfo_widgets();
        break;

    case UI_PAGE_LEVELS: {
        int v = s_level_vals[s_active_level] + (int)(delta * 2);
        if (v < 0) v = 0;
        if (v > 100) v = 100;
        s_level_vals[s_active_level] = v;
        refresh_level_widgets();
        break;
    }

    case UI_PAGE_BAND: {
        int b = (s_band_idx + (int)delta) % NUM_BANDS;
        if (b < 0) b += NUM_BANDS;
        s_band_idx = b;
        s_vfo_hz = s_bands[b].default_hz;
        refresh_band_widgets();
        refresh_vfo_widgets();
        break;
    }

    case UI_PAGE_MODE_STEP: {
        int m = (s_mode_idx + (int)delta) % NUM_MODES;
        if (m < 0) m += NUM_MODES;
        s_mode_idx = m;
        refresh_mode_step_widgets();
        refresh_vfo_widgets();
        break;
    }

    case UI_PAGE_LINK:
    default:
        break;
    }
}

void ui_hmi_set_ptt(bool active)
{
    s_ptt = active;
    refresh_bezel_visual();
    if (s_tx_badge) {
        lv_label_set_text(s_tx_badge, active ? "ON AIR" : "RX");
        lv_obj_set_style_text_color(s_tx_badge,
                                    active ? lv_color_hex(0xEF4444) : lv_color_hex(0x38BDF8),
                                    0);
    }
    if (s_smeter_arc && s_smeter_lbl) {
        if (active) {
            lv_obj_set_style_arc_color(s_smeter_arc, lv_color_hex(0xEF4444), LV_PART_INDICATOR);
            lv_arc_set_value(s_smeter_arc, s_level_vals[3]); /* PWR % */
            lv_label_set_text_fmt(s_smeter_lbl, "PWR %dW", s_level_vals[3]);
            lv_obj_set_style_text_color(s_smeter_lbl, lv_color_hex(0xF87171), 0);
        } else {
            lv_obj_set_style_arc_color(s_smeter_arc, lv_color_hex(0x22C55E), LV_PART_INDICATOR);
            lv_label_set_text(s_smeter_lbl, "S9");
            lv_obj_set_style_text_color(s_smeter_lbl, lv_color_hex(0x4ADE80), 0);
        }
    }
}

void ui_hmi_tick(uint32_t tick_idx,
                 int32_t pcnt_total,
                 int32_t ring_total,
                 const touch_diag_t *diag)
{
    /* Update waterfall at ~15 FPS (every 4th 15ms tick -> 60ms) when VFO page is visible */
    if (s_active_page == UI_PAGE_VFO && (tick_idx % 4) == 0) {
        waterfall_push_demo_line(s_wf_frame++, s_vfo_hz);
        if (!s_ptt && s_smeter_arc) {
            int sm = 42 + (int)(12.0f * sinf((float)s_wf_frame * 0.12f));
            lv_arc_set_value(s_smeter_arc, sm);
        }
    }

    /* Update Link/Diagnostics screen when visible */
    if (s_active_page == UI_PAGE_LINK && (tick_idx % 10) == 0 && s_link_diag_lbl) {
        size_t free_psram_kb = heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024U;
        lv_label_set_text_fmt(s_link_diag_lbl,
                              "Bridge: DEMO (USB COM3)\n"
                              "Wi-Fi Fallback: READY\n\n"
                              "PSRAM free: %u KB\n"
                              "PCNT total: %ld\n"
                              "Ring moves: %ld\n"
                              "PTT Hold: %s\n"
                              "Touch: %s (%ld,%ld) r=%ld",
                              (unsigned)free_psram_kb,
                              (long)pcnt_total,
                              (long)ring_total,
                              s_ptt ? "TX" : "RX",
                              (diag && diag->pressed) ? (diag->in_ring ? "RING" : "TAP") : "IDLE",
                              (long)(diag ? diag->last_x : 0),
                              (long)(diag ? diag->last_y : 0),
                              (long)(diag ? diag->last_r : 0));
    }
}
