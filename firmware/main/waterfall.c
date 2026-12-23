#include "waterfall.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "waterfall";

static lv_obj_t *s_canvas = NULL;
static uint16_t *s_buf = NULL;
static uint16_t s_lut[256];
static bool s_lut_ready = false;

static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((r & 0xF8U) << 8) | ((g & 0xFCU) << 3) | (b >> 3));
}

/*
 * Build a wfview-inspired 256-entry RGB565 waterfall color LUT:
 * deep navy -> blue -> cyan -> yellow -> orange -> red/white
 */
static void build_lut(void)
{
    if (s_lut_ready) {
        return;
    }
    for (int i = 0; i < 256; i++) {
        uint8_t r = 0, g = 0, b = 0;
        if (i < 48) {
            /* Deep black/navy -> dark blue */
            r = (uint8_t)(i / 8);
            g = (uint8_t)(i / 4);
            b = (uint8_t)(16 + i * 2);
        } else if (i < 104) {
            /* Dark blue -> bright cyan-blue */
            int t = i - 48;
            r = (uint8_t)(6);
            g = (uint8_t)(12 + t * 3);
            b = (uint8_t)(112 + (t * 143) / 56);
        } else if (i < 160) {
            /* Cyan -> green/yellow */
            int t = i - 104;
            r = (uint8_t)((t * 250) / 56);
            g = (uint8_t)(180 + (t * 75) / 56);
            b = (uint8_t)(255 - (t * 255) / 56);
        } else if (i < 216) {
            /* Yellow -> orange/red */
            int t = i - 160;
            r = 255;
            g = (uint8_t)(255 - (t * 200) / 56);
            b = 0;
        } else {
            /* Red -> hot white peak */
            int t = i - 216;
            r = 255;
            g = (uint8_t)(55 + (t * 200) / 40);
            b = (uint8_t)((t * 255) / 40);
        }
        s_lut[i] = rgb565(r, g, b);
    }
    s_lut_ready = true;
}

lv_obj_t *waterfall_create(lv_obj_t *parent)
{
    build_lut();

    const size_t bytes = (size_t)WF_WIDTH * (size_t)WF_HEIGHT * sizeof(uint16_t);
    s_buf = (uint16_t *)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_buf) {
        ESP_LOGW(TAG, "PSRAM alloc failed for waterfall (%u B), falling back to default heap", (unsigned)bytes);
        s_buf = (uint16_t *)malloc(bytes);
    }
    if (!s_buf) {
        ESP_LOGE(TAG, "Failed to allocate waterfall buffer");
        return NULL;
    }

    /* Clear to dark scope background */
    const uint16_t bg = rgb565(8, 12, 24);
    for (int i = 0; i < WF_WIDTH * WF_HEIGHT; i++) {
        s_buf[i] = bg;
    }

    s_canvas = lv_canvas_create(parent);
    lv_canvas_set_buffer(s_canvas, s_buf, WF_WIDTH, WF_HEIGHT, LV_COLOR_FORMAT_RGB565);
    lv_obj_set_style_border_width(s_canvas, 1, 0);
    lv_obj_set_style_border_color(s_canvas, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_radius(s_canvas, 6, 0);
    lv_obj_set_style_clip_corner(s_canvas, true, 0);

    ESP_LOGI(TAG, "Waterfall canvas created (%dx%d, %u B in PSRAM)",
             WF_WIDTH, WF_HEIGHT, (unsigned)bytes);
    return s_canvas;
}

void waterfall_push_line(const uint8_t bins[WF_WIDTH])
{
    if (!s_canvas || !s_buf || !bins) {
        return;
    }

    const uint16_t spec_bg = rgb565(7, 13, 28);
    const uint16_t grid_col = rgb565(20, 32, 54);
    const uint16_t trace_col = rgb565(56, 189, 248);
    const uint16_t fill_col = rgb565(14, 72, 118);
    const uint16_t center_col = rgb565(239, 68, 68);
    const uint16_t passband_col = rgb565(22, 42, 68);

    /* 1. Clear top spectrum slice */
    for (int y = 0; y < WF_SPEC_HEIGHT; y++) {
        uint16_t *row = &s_buf[y * WF_WIDTH];
        uint16_t base = ((y % 15) == 0) ? grid_col : spec_bg;
        for (int x = 0; x < WF_WIDTH; x++) {
            /* Subtle passband highlight around center */
            if (x >= (WF_WIDTH / 2 - 12) && x <= (WF_WIDTH / 2 + 12) && base == spec_bg) {
                row[x] = passband_col;
            } else {
                row[x] = base;
            }
        }
    }

    /* 2. Draw spectrum filled bars + bright crest */
    for (int x = 0; x < WF_WIDTH; x++) {
        int h = (int)((uint32_t)bins[x] * (WF_SPEC_HEIGHT - 2) / 255U);
        int y_top = (WF_SPEC_HEIGHT - 1) - h;
        for (int y = y_top; y < WF_SPEC_HEIGHT; y++) {
            s_buf[y * WF_WIDTH + x] = (y <= y_top + 1) ? trace_col : fill_col;
        }
    }

    /* 3. Center tuning reticle */
    const int cx = WF_WIDTH / 2;
    for (int y = 0; y < WF_SPEC_HEIGHT; y++) {
        s_buf[y * WF_WIDTH + cx] = center_col;
    }

    /* 4. Scroll waterfall down by 1 row */
    uint16_t *wf_start = &s_buf[WF_SPEC_HEIGHT * WF_WIDTH];
    const size_t row_bytes = (size_t)WF_WIDTH * sizeof(uint16_t);
    memmove(&wf_start[WF_WIDTH], wf_start, (size_t)(WF_FALL_HEIGHT - 1) * row_bytes);

    /* 5. Write new waterfall line at top of waterfall slice */
    for (int x = 0; x < WF_WIDTH; x++) {
        wf_start[x] = s_lut[bins[x]];
    }
    wf_start[cx] = center_col;

    lv_obj_invalidate(s_canvas);
}

void waterfall_push_demo_line(uint32_t frame_idx, int64_t vfo_hz, int32_t span_khz)
{
    (void)vfo_hz; /* demo carriers are locked to the VFO; the span drives the zoom */
    uint8_t bins[WF_WIDTH];
    float t = (float)frame_idx * 0.08f;

    /* Zoom-aware synthetic spectrum. Carriers sit at fixed frequency offsets from the
       VFO, so a narrower span spreads them apart (pushing off-span ones out of view)
       and a wider span compresses them toward the centre reticle - the same way a real
       radio resamples its scope around the tuned frequency. */
    static const int32_t off_hz[3] = { 2000, 8500, -12000 }; /* CW, SSB voice, beacon */
    static const float   sig_hz[3] = {  220, 2400,   350 };  /* approximate -3 dB width */
    static const float   amp[3]    = {  175,  130,     95 };
    const double span_hz   = (double)span_khz * 1000.0;      /* total span in Hz */
    const double px_per_hz = (double)WF_WIDTH / span_hz;     /* pixels per Hz */
    const int    cx        = WF_WIDTH / 2;

    for (int x = 0; x < WF_WIDTH; x++) {
        /* Noise floor with slight deterministic ripple */
        uint32_t h = (uint32_t)((x * 37 + frame_idx * 17) ^ (x * 13 + frame_idx * 29));
        int v = 24 + (int)(h % 26);

        for (int c = 0; c < 3; c++) {
            double px    = (double)cx + (double)off_hz[c] * px_per_hz;
            double sigma = (double)sig_hz[c] * px_per_hz;
            if (sigma < 1.0) sigma = 1.0; /* keep narrow signals visible when zoomed out */
            double d = (double)x - px;
            float g = expf(-(float)((d * d) / (2.0 * sigma * sigma)));
            v += (int)(amp[c] * g * (0.75f + 0.25f * sinf(t + (float)c)));
        }

        if (v < 0) v = 0;
        if (v > 255) v = 255;
        bins[x] = (uint8_t)v;
    }

    waterfall_push_line(bins);
}
