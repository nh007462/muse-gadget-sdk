/*
 * Feature package (2026-11-25) — see muse_extra.h. Slideshow, clock and
 * weather, short-video playback, an MP3 player and a notes list, as tiles.
 *
 * Threading: LVGL objects are only touched from muse_extra_build / _tick /
 * _tile_changed (LVGL context). A worker task owns SNTP, HTTPS fetches,
 * JPEG/H.264 decoding and the reply-history capture; it hands results over
 * through flags and double buffers.
 */
#include "muse_stack.h"   /* audit M-04/M-09: the worker's stack */
#include "muse_extra.h"

#include "muse_bigpool.h"   /* PORT3: shared arena for slide/video buffers */
#include "muse_gif.h"       /* PORT4: animated GIF slides */

#include <dirent.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "rom/tjpgd.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "mbedtls/base64.h"
#include "muse_avatar.h"
#include "muse_audio.h"
#include "muse_wakeword_glue.h"
#include "minimp3.h"
#include "freertos/idf_additions.h"
#include "muse_lang.h"
#include "muse_pixel.h"
#include "muse_review.h"
#include "muse_settings.h"
#include "muse_state.h"
#include "muse_text.h"
#include "muse_theme_lvgl.h"
#include "muse_vdec.h"
#include "muse_vstream.h"
#include "nvs.h"

static const char *TAG = "extra";

#define SLIDES_DIR "/files/slides"
#define VIDEO_DIR "/files/video"
#define NOTES_DIR "/files/notes"
#define NOTES_FILE "/files/notes/history.txt"
#define VIDEO_FILE "/files/video/clip.h264"
#define MP3_DIR "/files/mp3"
#define MP3_BUDGET (1700 * 1024)   /* PORT2: user cut to ~1.7 MB - just enough for the current track (order_fake.mp3, 1,505,309 B) */
#define MAX_MP3 24
#define SLIDES_BUDGET (1000 * 1024)
#define MAX_SLIDES 48
#define IMG_W 466
#define IMG_H 466
#define VID_W 240
#define VID_H 240
#define NOTES_KEEP 10
#define NOTE_BYTES 700
#define WEATHER_URL \
    "https://api.open-meteo.com/v1/forecast?latitude=34.6937&longitude=135.5023" \
    "&current=temperature_2m,weather_code&timezone=Asia%2FTokyo"

static uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static bool online(void)
{
    esp_netif_t *nif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (!nif) return false;
    esp_netif_ip_info_t ip;
    return esp_netif_get_ip_info(nif, &ip) == ESP_OK && ip.ip.addr != 0;
}

static void ensure_dirs(void)
{
    muse_avatar_files_mount();
    mkdir(SLIDES_DIR, 0775);
    mkdir(VIDEO_DIR, 0775);
    mkdir(NOTES_DIR, 0775);
    mkdir(MP3_DIR, 0775);
}

static bool name_ok(const char *name)
{
    if (!name || !*name || strlen(name) > 60) return false;
    if (strstr(name, "..")) return false;
    for (const char *p = name; *p; p++) {
        char c = *p;
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
        if (!ok) return false;
    }
    return true;
}

static bool has_jpg_ext(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot && (!strcasecmp(dot, ".jpg") || !strcasecmp(dot, ".jpeg"));
}

static bool has_gif_ext(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot && !strcasecmp(dot, ".gif");
}

/* PORT4: the slideshow takes animated GIF slides alongside JPEGs. */
static bool has_slide_ext(const char *name)
{
    return has_jpg_ext(name) || has_gif_ext(name);
}

/* ---- JPEG decode via the ROM TJpgDec, the same decoder main/'s
 * image_fetch.c uses on this target (the S3 has no JPEG peripheral). ---- */
typedef struct {
    const uint8_t *data;
    size_t len, pos;
    uint16_t *out;
    int ox, oy;
} jpgdec_t;

static UINT extra_jpeg_in(JDEC *jd, BYTE *buf, UINT len)
{
    jpgdec_t *d = jd->device;
    size_t avail = d->len - d->pos;
    if (len > avail) len = (UINT)avail;
    if (buf) memcpy(buf, d->data + d->pos, len);
    d->pos += len;
    return len;
}

static UINT extra_jpeg_out(JDEC *jd, void *bitmap, JRECT *rect)
{
    jpgdec_t *d = jd->device;
    int w = rect->right - rect->left + 1;
    int h = rect->bottom - rect->top + 1;
    if (w <= 0 || h <= 0) return 0;
    const uint8_t *rgb = bitmap;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++, rgb += 3) {
            uint16_t px = (uint16_t)(((rgb[0] & 0xF8) << 8) | ((rgb[1] & 0xFC) << 3) | (rgb[2] >> 3));
            int dx = d->ox + rect->left + x, dy = d->oy + rect->top + y;
            if (dx >= 0 && dx < IMG_W && dy >= 0 && dy < IMG_H) {
                /* LVGL image buffers hold plain RGB565 values: the display
                 * format is RGB565_SWAPPED and LVGL swaps on blit (the same
                 * convention muse_ui_image_draw uses). Pre-swapping here
                 * double-swaps and garbles the colours. */
                d->out[dy * IMG_W + dx] = px;
            }
        }
    }
    return 1;
}

/* Decode the JPEG at `path` into out (IMG_W x IMG_H), centred on black.
 * Worker context. */
static bool decode_jpeg_file(const char *path, uint16_t *out)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsize <= 0 || fsize > SLIDES_BUDGET) {
        fclose(f);
        return false;
    }
    uint8_t *in = heap_caps_malloc((size_t)fsize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!in) {
        fclose(f);
        return false;
    }
    size_t got = fread(in, 1, (size_t)fsize, f);
    fclose(f);
    if (got != (size_t)fsize) {
        heap_caps_free(in);
        return false;
    }
    void *pool = malloc(3100);   /* the ROM decoder's documented pool size */
    if (!pool) {
        heap_caps_free(in);
        return false;
    }
    JDEC jd = { 0 };
    jpgdec_t d = { .data = in, .len = (size_t)fsize, .pos = 0, .out = out, .ox = 0, .oy = 0 };
    bool ok = false;
    JRESULT rc = jd_prepare(&jd, extra_jpeg_in, pool, 3100, &d);
    if (rc == JDR_OK) {
        uint8_t scale = 0;
        while (scale < 3 && ((int)(jd.width >> scale) > IMG_W || (int)(jd.height >> scale) > IMG_H)) {
            scale++;
        }
        int w = (int)(jd.width >> scale), h = (int)(jd.height >> scale);
        if (w <= IMG_W && h <= IMG_H) {
            memset(out, 0, IMG_W * IMG_H * 2);
            d.ox = (IMG_W - w) / 2;
            d.oy = (IMG_H - h) / 2;
            /* TJpgDec is a streaming decoder: jd_prepare has already
             * consumed the header through extra_jpeg_in, and jd_decomp
             * must continue from that stream position. Rewinding d.pos
             * here feeds the header back as entropy data and every
             * decode fails (the bug behind "No photos yet"). */
            rc = jd_decomp(&jd, extra_jpeg_out, scale);
            ok = rc == JDR_OK;
            if (!ok) ESP_LOGW(TAG, "slideshow: %s decomp rc=%d", path, (int)rc);
        } else {
            ESP_LOGW(TAG, "slideshow: %s too large (%ux%u)", path, jd.width, jd.height);
        }
    } else {
        ESP_LOGW(TAG, "slideshow: %s not a decodable JPEG (prepare rc=%d)", path, (int)rc);
    }
    free(pool);
    heap_caps_free(in);
    return ok;
}

/* ---- Shared state ---- */
static SemaphoreHandle_t s_lock;
static lv_obj_t *s_tile_slide, *s_tile_clock, *s_tile_video, *s_tile_notes, *s_tile_pomo;
static int s_col_slide = -1, s_col_clock = -1, s_col_video = -1, s_col_notes = -1, s_col_pomo = -1;
static lv_obj_t *s_active;   /* tileview's active tile, from tile_changed */

/* ---- Slideshow ---- */
static char s_slide_names[MAX_SLIDES][64];
static int s_slide_count;
static int s_slide_idx = -1;          /* index currently shown */
static uint16_t *s_slide_buf[2];
static bool s_slide_busy;   /* PORT3: the worker is decoding into the back buffer */
static int s_slide_front;             /* buffer index on screen */
static lv_image_dsc_t s_slide_dsc;
static lv_obj_t *s_slide_img, *s_slide_label, *s_slide_counter;
static volatile bool s_slide_req;     /* worker: decode s_slide_req_name */
static char s_slide_req_name[64];
static volatile bool s_slide_ready;   /* worker: back buffer holds a frame */
static volatile bool s_slide_failed;  /* worker: last decode attempt failed */
static volatile bool s_gif_dirty;     /* PORT4: worker composited a new GIF frame into the displayed canvas */
static volatile bool s_slides_dirty = true;
static uint32_t s_slide_last_ms;

static void slides_rescan(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_slide_count = 0;
    DIR *d = opendir(SLIDES_DIR);
    if (d) {
        struct dirent *ent;
        while ((ent = readdir(d)) && s_slide_count < MAX_SLIDES) {
            if (!has_slide_ext(ent->d_name)) continue;
            /* Insertion sort by name: stable order across reboots. */
            int pos = s_slide_count;
            while (pos > 0 && strcmp(s_slide_names[pos - 1], ent->d_name) > 0) {
                memcpy(s_slide_names[pos], s_slide_names[pos - 1], 64);
                pos--;
            }
            snprintf(s_slide_names[pos], 64, "%.63s", ent->d_name);
            s_slide_count++;
        }
        closedir(d);
    }
    if (s_slide_idx >= s_slide_count) s_slide_idx = s_slide_count - 1;
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "slideshow: %d image(s)", s_slide_count);
}

static size_t slides_bytes(void)
{
    size_t total = 0;
    DIR *d = opendir(SLIDES_DIR);
    if (!d) return 0;
    struct dirent *ent;
    char path[128];
    struct stat st;
    while ((ent = readdir(d))) {
        if (!has_slide_ext(ent->d_name)) continue;
        snprintf(path, sizeof(path), "%s/%.100s", SLIDES_DIR, ent->d_name);
        if (stat(path, &st) == 0) total += (size_t)st.st_size;
    }
    closedir(d);
    return total;
}

/* PORT3: large per-operation buffers are borrowed from the shared arena
 * (heap fallback when the arena cannot serve) and released the moment
 * the operation ends — never allocate-once-hold-forever. */
static void *bp_alloc(size_t n)
{
    void *p = muse_bigpool_alloc(n);
    return p ? p : heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

static void slide_request(int idx)
{
    if (idx < 0 || idx >= s_slide_count || s_slide_req) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    snprintf(s_slide_req_name, sizeof(s_slide_req_name), "%s", s_slide_names[idx]);
    xSemaphoreGive(s_lock);
    s_slide_idx = idx;
    s_slide_failed = false;
    s_slide_req = true;
}

static void slide_tick(void)
{
    if (s_gif_dirty) {
        /* PORT4: the worker composited the next GIF frame into the
         * displayed canvas in place; force a redraw of the same dsc. */
        s_gif_dirty = false;
        if (s_slide_img) lv_obj_invalidate(s_slide_img);
    }
    if (s_slides_dirty) {
        s_slides_dirty = false;
        slides_rescan();
        if (s_slide_count > 0 && s_slide_idx < 0) slide_request(0);
        if (s_slide_count == 0) {
            lv_label_set_text(s_slide_label, "No photos yet");
            lv_obj_remove_flag(s_slide_label, LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text(s_slide_counter, "");
        }
    }
    if (s_slide_ready) {
        s_slide_ready = false;
        s_slide_failed = false;
        s_slide_front ^= 1;
        s_slide_dsc.data = (const uint8_t *)s_slide_buf[s_slide_front];
        lv_image_set_src(s_slide_img, &s_slide_dsc);
        /* PORT2 (GEMINI3 pattern): the other buffer is neither displayed nor
         * needed now: return its 434 KB to the pool (the worker reallocates
         * it on the next slide request). */
        {
            int back = s_slide_front ^ 1;
            if (s_slide_buf[back]) {
                muse_bigpool_release(s_slide_buf[back]);
                s_slide_buf[back] = NULL;
            }
        }
        ESP_LOGI(TAG, "slideshow: showing %s (%d/%d)", s_slide_names[s_slide_idx],
                 s_slide_idx + 1, s_slide_count);
        lv_obj_add_flag(s_slide_label, LV_OBJ_FLAG_HIDDEN);
        if (s_slide_count > 0) {
            char buf[32];
            snprintf(buf, sizeof(buf), "%d / %d", s_slide_idx + 1, s_slide_count);
            lv_label_set_text(s_slide_counter, buf);
        }
    } else if (s_slide_failed) {
        /* A stored photo that will not decode is not "no photos". */
        s_slide_failed = false;
        lv_label_set_text(s_slide_label, "Could not show photo");
        lv_obj_remove_flag(s_slide_label, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_active != s_tile_slide || !muse_settings_slideshow_on()) return;
    if (muse_state_asleep() || s_slide_count < 2) return;
    uint32_t t = now_ms();
    if (t - s_slide_last_ms < 6000) return;
    s_slide_last_ms = t;
    slide_request((s_slide_idx + 1) % s_slide_count);
}

/* ---- Clock / weather ---- */
static lv_obj_t *s_clock_time, *s_clock_date, *s_clock_wx, *s_clock_cond;
static bool s_time_valid;
static int s_wx_temp = INT_MIN;       /* INT_MIN = none yet */
static char s_wx_text[40];
static uint32_t s_clock_last_ms;

/* CLOCKFIX2 fonts (generated subsets, lv_font_conv; see fonts/):
 * time_108 = Montserrat Medium digits+colon at 108 px, date_30 =
 * Noto Sans CJK JP at 30 px, wx_46/wx_34 = Noto Sans CJK JP Bold
 * for the temperature/condition row. */
LV_FONT_DECLARE(muse_font_time_108)
LV_FONT_DECLARE(muse_font_date_30)
LV_FONT_DECLARE(muse_font_wx_46)
LV_FONT_DECLARE(muse_font_wx_34)

/* Open-Meteo (WMO) weather code -> short Japanese label, shown on the
 * clock tile next to the city name and reported by @extra.status.
 * This LVGL's symbol set has no weather glyph (no SUN/CLOUD/...), so
 * the condition is text-only. */
static const char *wx_text_for(int code)
{
    switch (code) {
    case 0: return "晴れ";                 /* clear sky */
    case 1: return "おおむね晴れ";   /* mainly clear */
    case 2: return "おおむね晴れ";   /* partly cloudy */
    case 3: return "曇り";                 /* overcast */
    case 45: case 48: return "霧";         /* fog */
    case 51: case 53: case 55: return "小雨"; /* drizzle */
    case 56: case 57: return "小雨";       /* freezing drizzle */
    case 61: return "小雨";                /* slight rain */
    case 63: case 65: return "雨";         /* moderate / heavy rain */
    case 66: case 67: return "雨";         /* freezing rain */
    case 71: case 73: case 75: return "雪"; /* snow fall */
    case 77: return "雪";                  /* snow grains */
    case 80: return "小雨";                /* slight rain shower */
    case 81: case 82: return "雨";         /* rain showers */
    case 85: case 86: return "雪";         /* snow showers */
    case 95: case 96: case 99: return "雷雨"; /* thunderstorm (incl. hail) */
    default: return "";
    }
}

bool muse_extra_local_time(int *hour, int *minute)
{
    if (!s_time_valid) return false;
    time_t now = time(NULL);
    struct tm tmv;
    localtime_r(&now, &tmv);
    if (hour) *hour = tmv.tm_hour;
    if (minute) *minute = tmv.tm_min;
    return true;
}

float muse_extra_sleepy(void)
{
    int h;
    if (!muse_extra_local_time(&h, NULL)) return 0;
    /* R37 (Hayashi, 2026-12-12): Saki keeps her own hours. While her pack
     * is showing, her night window is 20:00-04:00 instead of the default
     * 23:00-06:00. Same step shape (hour-granular 0/1) and the same
     * renderer-side easing either way; the settings cache is updated
     * synchronously by every pack-switch path, so the window follows the
     * active pack on the next frame. */
    const char *pack = muse_settings_pixel_art();
    bool saki = pack && strcmp(pack, "Saki") == 0;
    float v = saki ? ((h >= 20 || h < 4) ? 1.0f : 0.0f)
                   : ((h >= 23 || h < 6) ? 1.0f : 0.0f);
    static int s_last_key = -1;
    int key = (saki ? 2 : 0) + (v > 0.5f ? 1 : 0);
    if (key != s_last_key) {
        s_last_key = key;
        ESP_LOGI(TAG, "sleepy: pack=%s window=%s h=%02d -> %.1f",
                 pack && *pack ? pack : "?", saki ? "20-04" : "23-06",
                 h, (double)v);
    }
    return v;
}

static void clock_tick(void)
{
    uint32_t t = now_ms();
    if (t - s_clock_last_ms < 500) return;
    s_clock_last_ms = t;
    if (!s_time_valid) {
        lv_label_set_text(s_clock_time, "--:--");
        lv_label_set_text(s_clock_date, "時刻同期中");
    } else {
        time_t now = time(NULL);
        struct tm tmv;
        localtime_r(&now, &tmv);
        static const char *const wdays[] = { "日", "月", "火", "水", "木", "金", "土" };
        char buf[64];
        snprintf(buf, sizeof(buf), "%02d:%02d", tmv.tm_hour, tmv.tm_min);
        lv_label_set_text(s_clock_time, buf);
        snprintf(buf, sizeof(buf), "%d月%d日（%s）", tmv.tm_mon + 1, tmv.tm_mday,
                 wdays[tmv.tm_wday]);
        lv_label_set_text(s_clock_date, buf);
    }
    if (s_wx_temp != INT_MIN) {
        char buf[64];
        /* Bottom row (CLOCKFIX2, approved sample layout): temperature
         * and condition side by side at the same visual size, centred
         * as one group at y +129 (centre 362/466). The single glyph
         * U+2103 is in neither font, so the unit is spelled "°C".
         * The 6-glyph おおむね晴れ uses the smaller wx font so the
         * row stays inside the round panel's chord at that height.
         * No city name: the sample's row is temperature + condition
         * only (the weather fetch itself stays fixed to Osaka). */
        snprintf(buf, sizeof(buf), "%d°C", s_wx_temp);
        lv_label_set_text(s_clock_wx, buf);
        const char *cond = s_wx_text[0] ? s_wx_text : "--";
        lv_label_set_text(s_clock_cond, cond);
        const lv_font_t *cond_font = &muse_font_wx_46;
        if (strcmp(cond, "おおむね晴れ") == 0) cond_font = &muse_font_wx_34;
        lv_obj_set_style_text_font(s_clock_cond, cond_font, 0);
        lv_obj_update_layout(s_clock_wx);
        lv_obj_update_layout(s_clock_cond);
        const int32_t gap = 28;
        int32_t w_temp = lv_obj_get_width(s_clock_wx);
        int32_t w_cond = lv_obj_get_width(s_clock_cond);
        int32_t total = w_temp + gap + w_cond;
        lv_obj_align(s_clock_wx, LV_ALIGN_CENTER, -total / 2 + w_temp / 2, 129);
        lv_obj_align(s_clock_cond, LV_ALIGN_CENTER, total / 2 - w_cond / 2, 129);
    }
}

/* ---- Video ---- */
static uint16_t *s_vid_buf[2];
static bool s_vid_done;   /* PORT3: the player task finished; the UI side releases the frame buffers */
static int s_vid_front;
static lv_image_dsc_t s_vid_dsc;
static lv_obj_t *s_vid_img, *s_vid_label;
static volatile bool s_vid_ready;
static volatile bool s_video_playing;
/* Audit M-01: a realtime voice call is starting or running. Its buffer
 * set is budgeted to the whole 500 KB arena, so the slideshow frames and
 * the video player's frames (both arena borrows) give way for it. */
static volatile bool s_call_hold;
static volatile bool s_slide_visible;   /* PORT4: the slideshow tile is the active tile */

/* Voice task: on at call start, off when the call is over. */
void muse_extra_call_hold(bool on)
{
    s_call_hold = on;
    if (on) {
        s_video_playing = false;   /* the player task ends and sets s_vid_done; the tick releases its frames */
        s_slide_visible = false;   /* the GIF player stops; the tick releases the slide frames */
    }
}

bool muse_extra_call_held_ready(void)
{
    /* Nothing of ours still holds the arena: no slide frames, no video
     * frames, no decode in flight. */
    return !s_slide_buf[0] && !s_slide_buf[1] && !s_vid_buf[0] && !s_vid_buf[1] && !s_video_playing;
}

static void video_tick(void)
{
    if (s_vid_ready) {
        s_vid_ready = false;
        s_vid_front ^= 1;
        s_vid_dsc.data = (const uint8_t *)s_vid_buf[s_vid_front];
        lv_image_set_src(s_vid_img, &s_vid_dsc);
        lv_obj_add_flag(s_vid_label, LV_OBJ_FLAG_HIDDEN);
    }
}

static void on_video_tap(lv_event_t *e)
{
    (void)e;
    struct stat st;
    if (stat(VIDEO_FILE, &st) != 0) {
        lv_label_set_text(s_vid_label, "No clip stored");
        lv_obj_remove_flag(s_vid_label, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    s_video_playing = !s_video_playing;
    lv_label_set_text(s_vid_label, s_video_playing ? "" : "Tap to play");
    lv_obj_set_flag(s_vid_label, LV_OBJ_FLAG_HIDDEN, s_video_playing);
    ESP_LOGI(TAG, "video %s", s_video_playing ? "play" : "stop");
}

/* ---- Notes ---- */
#if CONFIG_MUSE_CJK_FONT_NOTO
LV_FONT_DECLARE(muse_font_cjk_noto_16)
#define EXTRA_CJK_FONT muse_font_cjk_noto_16
#elif CONFIG_MUSE_CJK_FONT
LV_FONT_DECLARE(muse_font_cjk_16)
#define EXTRA_CJK_FONT muse_font_cjk_16
#endif

/* The notes label's font: Montserrat 20 with the CJK font as LVGL
 * fallback, the same pattern muse_ui.c's caption_font() uses.
 * muse_lang_label_font() is NOT this: it only substitutes a Latin
 * accent font (CONFIG_MUSE_LATIN_FONT) and returns the plain font
 * otherwise, so Japanese notes rendered in bare Montserrat — which
 * has no CJK glyphs — came out as placeholder garbage. */
static const lv_font_t *notes_font(void)
{
#if CONFIG_MUSE_CJK_FONT
    static lv_font_t font;
    if (!font.get_glyph_dsc) {
        font = lv_font_montserrat_20;
        font.fallback = &EXTRA_CJK_FONT;
    }
    return &font;
#else
    return &lv_font_montserrat_20;
#endif
}

static char s_notes[NOTES_KEEP][NOTE_BYTES + 1];
static int s_notes_count;
static volatile bool s_notes_dirty = true;
static lv_obj_t *s_notes_label;

static void notes_refresh_label(void)
{
    if (!s_notes_dirty) return;
    s_notes_dirty = false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_notes_count == 0) {
        lv_label_set_text(s_notes_label, "No replies captured yet");
    } else {
        /* Newest first; entries joined by a blank line. */
        size_t cap = NOTES_KEEP * (NOTE_BYTES + 2);
        char *all = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (all) {
            all[0] = '\0';
            size_t used = 0;
            for (int i = 0; i < s_notes_count; i++) {
                size_t n = strlen(s_notes[i]);
                if (used + n + 3 > cap) break;
                memcpy(all + used, s_notes[i], n);
                used += n;
                memcpy(all + used, "\n\n", 3);
                used += 2;
            }
            lv_label_set_text(s_notes_label, all);
            heap_caps_free(all);
        }
    }
    xSemaphoreGive(s_lock);
}

static void notes_save_locked(void)
{
    FILE *f = fopen(NOTES_FILE, "wb");
    if (!f) return;
    for (int i = 0; i < s_notes_count; i++) {
        fwrite(s_notes[i], 1, strlen(s_notes[i]), f);
        fputc('\x1e', f);
    }
    fclose(f);
}

static void notes_load(void)
{
    FILE *f = fopen(NOTES_FILE, "rb");
    if (!f) return;
    char *all = heap_caps_malloc(NOTES_KEEP * (NOTE_BYTES + 1), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!all) {
        fclose(f);
        return;
    }
    size_t n = fread(all, 1, NOTES_KEEP * (NOTE_BYTES + 1) - 1, f);
    fclose(f);
    all[n] = '\0';
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_notes_count = 0;
    char *p = all;
    while (*p && s_notes_count < NOTES_KEEP) {
        char *sep = strchr(p, '\x1e');
        size_t len = sep ? (size_t)(sep - p) : strlen(p);
        if (len > NOTE_BYTES) len = NOTE_BYTES;
        memcpy(s_notes[s_notes_count], p, len);
        s_notes[s_notes_count][len] = '\0';
        s_notes_count++;
        if (!sep) break;
        p = sep + 1;
    }
    xSemaphoreGive(s_lock);
    heap_caps_free(all);
    s_notes_dirty = true;
}

/* Append a captured reply (worker context). */
static void notes_append(const char *text)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_notes_count == NOTES_KEEP) s_notes_count--;
    for (int i = s_notes_count; i > 0; i--) {
        memcpy(s_notes[i], s_notes[i - 1], NOTE_BYTES + 1);
    }
    snprintf(s_notes[0], NOTE_BYTES + 1, "%s", text);
    s_notes_count++;
    notes_save_locked();
    xSemaphoreGive(s_lock);
    s_notes_dirty = true;
}

/* ---- Worker: HTTP, time, weather, pull, notes, video ---- */
static volatile bool s_pull_req;

/* GET a small text body. Returns a heap buffer (caller frees) or NULL. */
static char *http_get_text(const char *url, size_t cap)
{
    char *buf = heap_caps_malloc(cap + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) return NULL;
    esp_http_client_config_t cfg = { .url = url, .timeout_ms = 10000,
                                     .crt_bundle_attach = esp_crt_bundle_attach };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) {
        heap_caps_free(buf);
        return NULL;
    }
    size_t used = 0;
    if (esp_http_client_open(client, 0) == ESP_OK) {
        esp_http_client_fetch_headers(client);
        int r;
        while (used < cap && (r = esp_http_client_read(client, buf + used, cap - used)) > 0) {
            used += (size_t)r;
        }
    }
    esp_http_client_cleanup(client);
    if (used == 0) {
        heap_caps_free(buf);
        return NULL;
    }
    buf[used] = '\0';
    return buf;
}

/* Stream a URL to a file. Returns bytes written, or -1. */
static long http_get_file(const char *url, const char *path)
{
    esp_http_client_config_t cfg = { .url = url, .timeout_ms = 15000,
                                     .crt_bundle_attach = esp_crt_bundle_attach };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return -1;
    FILE *f = NULL;
    long total = -1;
    if (esp_http_client_open(client, 0) == ESP_OK && esp_http_client_fetch_headers(client) >= 0 &&
        esp_http_client_get_status_code(client) == 200) {
        f = fopen(path, "wb");
        if (f) {
            char chunk[1024];
            total = 0;
            int r;
            while ((r = esp_http_client_read(client, chunk, sizeof(chunk))) > 0) {
                if (fwrite(chunk, 1, (size_t)r, f) != (size_t)r) {
                    total = -1;
                    break;
                }
                total += r;
                if (total > SLIDES_BUDGET) {
                    total = -1;
                    break;
                }
            }
        }
    }
    if (f) fclose(f);
    esp_http_client_cleanup(client);
    if (total < 0) unlink(path);
    return total;
}

static void weather_fetch(void)
{
    char *body = http_get_text(WEATHER_URL, 2048);
    if (!body) {
        ESP_LOGW(TAG, "weather fetch failed");
        return;
    }
    cJSON *root = cJSON_Parse(body);
    heap_caps_free(body);
    if (!root) return;
    cJSON *cur = cJSON_GetObjectItem(root, "current");
    cJSON *temp = cur ? cJSON_GetObjectItem(cur, "temperature_2m") : NULL;
    cJSON *code = cur ? cJSON_GetObjectItem(cur, "weather_code") : NULL;
    if (temp && cJSON_IsNumber(temp)) {
        s_wx_temp = (int)lrint(cJSON_GetNumberValue(temp));
        snprintf(s_wx_text, sizeof(s_wx_text), "%s",
                 code && cJSON_IsNumber(code) ? wx_text_for((int)cJSON_GetNumberValue(code)) : "");
        ESP_LOGI(TAG, "weather: Osaka %d degC %s", s_wx_temp, s_wx_text);
    }
    cJSON_Delete(root);
}

static void pull_url_get(char *out, size_t cap)
{
    out[0] = '\0';
    nvs_handle_t h;
    if (nvs_open("extra", NVS_READONLY, &h) == ESP_OK) {
        size_t len = cap;
        if (nvs_get_str(h, "pull_url", out, &len) != ESP_OK) out[0] = '\0';
        nvs_close(h);
    }
}

static void pull_run(void)
{
    char url[512];
    pull_url_get(url, sizeof(url));
    if (!url[0]) {
        ESP_LOGW(TAG, "pull: no URL set (slideshow.url=...)");
        printf("@slideshow pull error no-url\n");
        fflush(stdout);
        return;
    }
    char *list = http_get_text(url, 8192);
    if (!list) {
        printf("@slideshow pull error fetch\n");
        fflush(stdout);
        return;
    }
    int added = 0;
    char *save = NULL;
    for (char *line = strtok_r(list, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        while (*line == ' ' || *line == '\r') line++;
        char *end = line + strlen(line);
        while (end > line && (end[-1] == ' ' || end[-1] == '\r')) *--end = '\0';
        if (!*line || *line == '#') continue;
        const char *base = strrchr(line, '/');
        base = base ? base + 1 : line;
        char name[64];
        snprintf(name, sizeof(name), "%s", base);
        if (!name_ok(name) || !has_slide_ext(name)) continue;
        char path[128];
        snprintf(path, sizeof(path), "%s/%s", SLIDES_DIR, name);
        struct stat st;
        if (stat(path, &st) == 0) continue;   /* already stored */
        if (slides_bytes() > SLIDES_BUDGET - 65536) {
            ESP_LOGW(TAG, "pull: budget full");
            break;
        }
        char part[160];
        snprintf(part, sizeof(part), "%s.part", path);
        long n = http_get_file(line, part);
        if (n > 0 && rename(part, path) == 0) {
            added++;
            ESP_LOGI(TAG, "pull: stored %s (%ld B)", name, n);
        } else {
            unlink(part);
        }
    }
    heap_caps_free(list);
    if (added) s_slides_dirty = true;
    printf("@slideshow pull ok added=%d\n", added);
    fflush(stdout);
}

/* Capture the latest reply into the on-device history (design §3: the
 * list is built from what the gadget itself received — no push channel). */
static uint32_t s_last_revision;
static void notes_poll(void)
{
    muse_review_snapshot_t snap;
    muse_review_snapshot(NULL, 0, &snap);
    if (!snap.available || snap.revision == s_last_revision) return;
    s_last_revision = snap.revision;
    char *buf = heap_caps_malloc(4096, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) return;
    muse_review_snapshot(buf, 4096, &snap);
    muse_text_strip_markdown(buf, 0);
    /* Single-line the entry and trim to NOTE_BYTES on a UTF-8 boundary. */
    for (char *p = buf; *p; p++) {
        if (*p == '\n' || *p == '\r') *p = ' ';
    }
    size_t len = strlen(buf);
    if (len > NOTE_BYTES) {
        len = NOTE_BYTES;
        while (len && ((unsigned char)buf[len] & 0xc0) == 0x80) len--;
        buf[len] = '\0';
    }
    if (buf[0]) {
        notes_append(buf);
        ESP_LOGI(TAG, "notes: captured reply #%d", s_notes_count);
    }
    heap_caps_free(buf);
}

static int clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

/* Nearest-neighbour scale of a decoded picture to VID_W x VID_H,
 * BT.601 limited range — the same coefficients and U/V order as the
 * SDK's muse_yuv.c (which is only compiled with CONFIG_MUSE_VIDEO, and
 * enabling that config pulls in the whole phone-video stack, so the
 * conversion lives here). Output is plain RGB565 values for an LVGL
 * image buffer: LVGL swaps to the display's RGB565_SWAPPED format on
 * blit. muse_yuv's big-endian output targets the direct-draw path
 * (muse_ui_image_draw's input), NOT an LVGL descriptor — writing
 * byte-swapped pixels here double-swaps and garbles the colours. */
static void yuv_pic_to_buf(const muse_pic_t *pic, uint16_t *out)
{
    for (int dy = 0; dy < VID_H; dy++) {
        int sy = dy * pic->h / VID_H;
        const uint8_t *yrow = pic->y + sy * pic->y_stride;
        const uint8_t *urow = pic->u + (sy / 2) * pic->c_stride;
        const uint8_t *vrow = pic->v + (sy / 2) * pic->c_stride;
        for (int dx = 0; dx < VID_W; dx++) {
            int sx = dx * pic->w / VID_W;
            int yy = yrow[sx] - 16;
            if (yy < 0) yy = 0;
            int u = urow[sx / 2] - 128, v = vrow[sx / 2] - 128;
            int r = clamp255((298 * yy + 409 * v) >> 8);
            int g = clamp255((298 * yy - 100 * u - 208 * v) >> 8);
            int b = clamp255((298 * yy + 516 * u) >> 8);
            uint16_t px = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
            out[dy * VID_W + dx] = px;
        }
    }
}

/* PORT4: animated GIF playback (worker context; blocks like
 * video_play_file while the GIF is the current slide).
 *
 * Memory discipline: the GIF file is borrowed from the arena for
 * exactly the playback and released on every exit; the frames are
 * composited in place onto the ONE slide canvas (the same 434,312 B
 * arena borrow the JPEG path displays — no second canvas). Frame 0
 * goes through the normal ready/flip handshake so the tick releases
 * the previous slide's buffer as usual; later frames are composited
 * into the displayed buffer and flagged s_gif_dirty for the tick to
 * invalidate. Playback ends when a new slide is requested, the tile
 * is left, a video play starts, the device sleeps, or the NETSCAPE
 * loop count runs out (no loop block = play once, then hold the last
 * frame like a still). */
static void slide_play_gif(const char *path, const char *name)
{
    s_slide_busy = true;
    FILE *f = fopen(path, "rb");
    long fsize = 0;
    uint8_t *data = NULL;
    muse_gif_t *gif = NULL;
    if (f) {
        fseek(f, 0, SEEK_END);
        fsize = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (fsize > 0 && fsize <= SLIDES_BUDGET) {
            data = bp_alloc((size_t)fsize);
            if (data && fread(data, 1, (size_t)fsize, f) != (size_t)fsize) {
                muse_bigpool_release(data);
                data = NULL;
            }
        }
        fclose(f);
    }
    if (data) gif = muse_gif_open(data, (size_t)fsize);
    if (!gif) {
        ESP_LOGW(TAG, "slideshow: %s not a decodable GIF", name);
        muse_bigpool_release(data);
        s_slide_failed = true;
        s_slide_busy = false;
        return;
    }
    ESP_LOGI(TAG, "slideshow: gif %s %dx%d %d frames", name,
             muse_gif_width(gif), muse_gif_height(gif), muse_gif_frames(gif));
    int back = s_slide_front ^ 1;
    if (!s_slide_buf[back]) {
        s_slide_buf[back] = bp_alloc(IMG_W * IMG_H * 2);
    }
    if (!s_slide_buf[back]) {
        muse_gif_close(gif);
        muse_bigpool_release(data);
        s_slide_failed = true;
        s_slide_busy = false;
        return;
    }
    uint16_t *canvas = s_slide_buf[back];
    memset(canvas, 0, IMG_W * IMG_H * 2);   /* centred on black, as JPEGs */
    const int ox = (IMG_W - muse_gif_width(gif)) / 2;
    const int oy = (IMG_H - muse_gif_height(gif)) / 2;
    const int loop_count = muse_gif_loop_count(gif);   /* -1 none, 0 forever */
    const int frames = muse_gif_frames(gif);
    bool stop = false;
    bool first = true;
    int plays = 0;
    while (!stop) {
        muse_gif_reset(gif, canvas, IMG_W, IMG_H, ox, oy);
        for (;;) {
            int delay = muse_gif_next(gif, canvas, IMG_W, IMG_H, ox, oy);
            if (delay < 0) break;   /* end of this pass */
            if (first) {
                first = false;
                s_slide_ready = true;
                /* The tick flips the canvas to the front and releases
                 * the old front buffer; wait for that handshake (or
                 * an exit cue) before compositing in place into the
                 * displayed buffer. */
                while (s_slide_ready && !s_slide_req && s_slide_visible &&
                       !s_video_playing) {
                    vTaskDelay(pdMS_TO_TICKS(10));
                }
                canvas = s_slide_buf[s_slide_front];
                if (!canvas) {
                    stop = true;
                    break;
                }
            } else {
                s_gif_dirty = true;
            }
            uint32_t t0 = now_ms();
            while (now_ms() - t0 < (uint32_t)delay) {
                if (s_slide_req || !s_slide_visible || s_video_playing ||
                    muse_state_asleep()) {
                    stop = true;
                    break;
                }
                vTaskDelay(pdMS_TO_TICKS(10));
            }
            if (stop) break;
        }
        if (first) {
            /* No frame decoded at all: not a playable GIF after all. */
            s_slide_failed = true;
            break;
        }
        plays++;
        if (frames <= 1) break;                 /* a still: one pass is the picture */
        if (loop_count == 0) continue;          /* NETSCAPE: loop forever */
        if (loop_count > 0 && plays <= loop_count) continue;   /* NETSCAPE repeats */
        break;                                  /* no loop block: play once */
    }
    muse_gif_close(gif);
    muse_bigpool_release(data);
    s_slide_busy = false;
}

/* Annex B access-unit playback of VIDEO_FILE at ~20 fps while enabled. */
static bool nal_is_vcl(const uint8_t *d, size_t n)
{
    /* Find the first start code; its NAL type decides. */
    for (size_t i = 0; i + 3 < n; i++) {
        if (d[i] == 0 && d[i + 1] == 0 && (d[i + 2] == 1 || (i + 3 < n && d[i + 2] == 0 && d[i + 3] == 1))) {
            size_t hdr = d[i + 2] == 1 ? i + 3 : i + 4;
            if (hdr < n) {
                int type = d[hdr] & 0x1F;
                return type == 1 || type == 5;
            }
            return false;
        }
    }
    return false;
}

static void video_play_file(void)
{
    FILE *f = fopen(VIDEO_FILE, "rb");
    if (!f) {
        s_video_playing = false;
        return;
    }
    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsize <= 0 || fsize > 1500000) {
        ESP_LOGW(TAG, "video: bad size %ld", fsize);
        fclose(f);
        s_video_playing = false;
        return;
    }
    uint8_t *data = bp_alloc((size_t)fsize);
    if (!data || fread(data, 1, (size_t)fsize, f) != (size_t)fsize) {
        fclose(f);
        muse_bigpool_release(data);
        s_video_playing = false;
        return;
    }
    fclose(f);
    /* PORT3: the two frame buffers are borrowed for this play only; the
     * UI side releases them once s_vid_done says this task is finished. */
    if (s_vid_buf[0] || s_vid_buf[1]) {   /* a finished play not yet swept */
        muse_bigpool_release(s_vid_buf[0]);
        muse_bigpool_release(s_vid_buf[1]);
        s_vid_buf[0] = s_vid_buf[1] = NULL;
    }
    /* PORT4: this play owns the frame buffers from here on — the
     * previous play's s_vid_done must not let the UI sweep free them
     * from under the decoder (every exit below sets it again). */
    s_vid_done = false;
    s_vid_buf[0] = bp_alloc(VID_W * VID_H * 2);
    s_vid_buf[1] = bp_alloc(VID_W * VID_H * 2);
    if (!s_vid_buf[0] || !s_vid_buf[1]) {
        ESP_LOGE(TAG, "video: no memory for frame buffers");
        muse_bigpool_release(s_vid_buf[0]);
        muse_bigpool_release(s_vid_buf[1]);
        s_vid_buf[0] = s_vid_buf[1] = NULL;
        muse_bigpool_release(data);
        s_video_playing = false;
        s_vid_done = true;
        return;
    }
    if (!muse_vdec_has(MUSE_VIDEO_CODEC_H264)) {
        ESP_LOGW(TAG, "video: H.264 decoder not in this build");
        muse_bigpool_release(data);
        s_video_playing = false;
        s_vid_done = true;
        return;
    }
    muse_vdec_t *dec = muse_vdec_open(MUSE_VIDEO_CODEC_H264, VID_W, VID_H);
    if (!dec) {
        muse_bigpool_release(data);
        s_video_playing = false;
        s_vid_done = true;
        return;
    }
    long shown = 0;
    int no_pic_streak = 0;      /* PORT4: consecutive non-PICTURE results */
    bool stuck_warned = false;  /* PORT4: the stuck warning fires once per play */
    ESP_LOGI(TAG, "video: playing %ld B", fsize);
    while (s_video_playing) {
        /* Walk NAL units; an access unit ends where the next VCL NAL
         * starts after one was already collected. */
        size_t au_start = 0, i = 0;
        bool au_vcl = false;
        while (s_video_playing) {
            /* Find the next start code at or after i. */
            size_t sc = (size_t)fsize, sc_len = 0;
            for (size_t k = i; k + 3 < (size_t)fsize; k++) {
                if (data[k] == 0 && data[k + 1] == 0 && data[k + 2] == 1) {
                    sc = k;
                    sc_len = 3;
                    break;
                }
                if (k + 4 < (size_t)fsize && data[k] == 0 && data[k + 1] == 0 &&
                    data[k + 2] == 0 && data[k + 3] == 1) {
                    sc = k;
                    sc_len = 4;
                    break;
                }
            }
            bool flush = false, last = false;
            if (sc == (size_t)fsize) {
                flush = au_start < (size_t)fsize;
                last = true;
            } else if (sc > au_start || au_start == 0) {
                int type = data[sc + sc_len] & 0x1F;
                bool vcl = type == 1 || type == 5;
                if (vcl && au_vcl) flush = true;
                if (vcl) au_vcl = true;
            }
            if (flush) {
                size_t au_end = last ? (size_t)fsize : sc;
                if (au_end > au_start) {
                    muse_pic_t pic;
                    muse_vdec_result_t r =
                        muse_vdec_decode(dec, data + au_start, au_end - au_start, &pic);
                    if (r == MUSE_VDEC_PICTURE) {
                        no_pic_streak = 0;
                    } else if (++no_pic_streak >= 200 && !stuck_warned) {
                        /* PORT4: the PORT3 black screen spun in this
                         * loop silently forever (the decoder produced
                         * no picture and nothing said so); log it once
                         * per play. */
                        stuck_warned = true;
                        ESP_LOGW(TAG, "video: decode stuck (no picture)");
                    }
                    if (r == MUSE_VDEC_PICTURE && pic.w > 0 && pic.h > 0 &&
                        pic.w <= VID_W && pic.h <= VID_H) {
                        int back = s_vid_front ^ 1;
                        yuv_pic_to_buf(&pic, s_vid_buf[back]);
                        s_vid_ready = true;
                        if (++shown % 50 == 0) {
                            ESP_LOGI(TAG, "video: %ld frames shown", shown);
                        }
                        /* Pace ~20 fps; proceed anyway if the UI stalls. */
                        for (int w = 0; w < 6 && s_vid_ready && s_video_playing; w++) {
                            vTaskDelay(pdMS_TO_TICKS(10));
                        }
                    }
                }
                au_start = sc;
                au_vcl = nal_is_vcl(data + sc, (size_t)fsize - sc > 64 ? 64 : (size_t)fsize - sc);
            }
            if (last) break;
            i = sc + sc_len;
        }
    }
    muse_vdec_close(dec);
    muse_bigpool_release(data);
    ESP_LOGI(TAG, "video: stopped, %ld frames shown", shown);
    s_vid_done = true;
}

static bool s_sntp_started;
static uint32_t s_sntp_last_try, s_wx_last_ms, s_notes_last_ms;

/* PORT5: the Pomodoro section (below) raises this when a phase ends;
 * the worker plays the two-tone beep so the LVGL tick never blocks. */
static volatile bool s_pomo_beep_req;
static void pomo_beep_run(void);

static void worker(void *arg)
{
    (void)arg;
    ensure_dirs();
    notes_load();
    slides_rescan();
    for (;;) {
        if (s_slide_req) {
            s_slide_req = false;
            char path[128];
            xSemaphoreTake(s_lock, portMAX_DELAY);
            char name[64];
            snprintf(name, sizeof(name), "%s", s_slide_req_name);
            xSemaphoreGive(s_lock);
            snprintf(path, sizeof(path), "%s/%s", SLIDES_DIR, name);
            if (has_gif_ext(name)) {
                slide_play_gif(path, name);   /* PORT4: blocks while it animates */
            } else {
                int back = s_slide_front ^ 1;
                s_slide_busy = true;
                if (!s_slide_buf[back]) {
                    s_slide_buf[back] = bp_alloc(IMG_W * IMG_H * 2);
                    if (s_slide_buf[back]) memset(s_slide_buf[back], 0, IMG_W * IMG_H * 2);
                }
                bool ok = s_slide_buf[back] && decode_jpeg_file(path, s_slide_buf[back]);
                if (ok) {
                    s_slide_ready = true;
                } else {
                    s_slide_failed = true;
                }
                s_slide_busy = false;
                ESP_LOGI(TAG, "slideshow: decoded %s ok=%d", name, ok ? 1 : 0);
            }
        }
        if (s_video_playing) {
            video_play_file();   /* blocks until stopped */
        }
        if (s_pull_req) {
            s_pull_req = false;
            if (online()) pull_run();
        }
        if (s_pomo_beep_req) {
            s_pomo_beep_req = false;
            pomo_beep_run();   /* PORT5: ~0.5 s two-tone phase-end beep */
        }
        uint32_t t = now_ms();
        if (!s_time_valid) {
            if (online() && t - s_sntp_last_try > 15000) {
                s_sntp_last_try = t;
                if (!s_sntp_started) {
                    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
                    if (esp_netif_sntp_init(&cfg) == ESP_OK) {
                        s_sntp_started = true;
                        setenv("TZ", "JST-9", 1);
                        tzset();
                        ESP_LOGI(TAG, "SNTP started");
                    }
                }
            }
            if (s_sntp_started && time(NULL) > 1700000000) {
                s_time_valid = true;
                ESP_LOGI(TAG, "time synced");
            }
        }
        if (online() && (s_wx_last_ms == 0 || t - s_wx_last_ms > 45u * 60u * 1000u)) {
            s_wx_last_ms = t;
            weather_fetch();
        }
        if (t - s_notes_last_ms > 2000) {
            s_notes_last_ms = t;
            if (!muse_state_asleep()) notes_poll();
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

/* ---- MP3 player ----
 * A manual tile between Video and Notes. MP3 files live in /files/mp3
 * (2.5 MB budget, like the slideshow) and arrive over the serial console
 * (mp3.begin/chunk/commit, mirroring slideshow.*), so tracks can be
 * added later without reflashing.
 *
 * Playback: a dedicated task (PSRAM stack — minimp3 wants ~16 KB)
 * decodes with minimp3 and the same linear resampler the reply path
 * uses (copied here as mp3_rs_*; the original is static inside
 * muse_chat_session.cpp), downmixes to mono 16 kHz and writes through
 * muse_audio_write, wrapped in muse_wakeword_set_playback() exactly
 * like the MP3 self-test in muse_voice.c — a path proven audible on
 * this device.
 *
 * While a track plays, the face sings: the worker feeds
 * muse_state_set_level(muse_audio_level(...)) on every chunk and holds
 * the state mode at MUSE_MODE_SPEAKING — precisely the voice path's
 * speaking contract. The pixel renderer's speaking animation (mouth
 * driven by level, the level-linked body squash and aura in
 * avatar/muse_pixel.c) does the rest; the My Muse still gets the
 * level-linked bounce its transform applies in SPEAKING. No tile is
 * auto-selected: the singing shows when the user is on the face tile.
 *
 * A push-to-talk turn (mode LISTENING/THINKING) stops playback at the
 * next chunk and the state is left to the voice task; a track may not
 * start during a turn. Playback otherwise continues across tile
 * swipes; it stops on tap-toggle, mp3.stop, track end, turn start,
 * or sleep.
 */
static lv_obj_t *tile_title(lv_obj_t *tile, const char *text);
static lv_obj_t *extra_tile(lv_obj_t *tv, int col, lv_dir_t dir);

static lv_obj_t *s_tile_mp3;
static int s_col_mp3 = -1;
static lv_obj_t *s_mp3_btns[MAX_MP3];
static lv_obj_t *s_mp3_labels[MAX_MP3];
static lv_obj_t *s_mp3_status;
static char s_mp3_names[MAX_MP3][96];
static int s_mp3_count;
static volatile bool s_mp3_dirty = true;
static volatile bool s_mp3_playing;
static volatile bool s_mp3_stop_req;
static volatile bool s_mp3_req_pending;
static char s_mp3_req_name[96];
static char s_mp3_current[96];
static volatile uint32_t s_mp3_pos_ms, s_mp3_total_ms;
static uint32_t s_mp3_status_ms;
static TaskHandle_t s_mp3_task_handle;

static bool mp3_name_ok(const char *name)
{
    if (!name || !*name || strlen(name) > 95) return false;
    if (name[0] == '.') return false;
    if (strstr(name, "..")) return false;
    const char *dot = strrchr(name, '.');
    if (!dot || strcasecmp(dot, ".mp3")) return false;
    for (const unsigned char *p = (const unsigned char *)name; *p; p++) {
        if (*p < 0x20 || *p == '/' || *p == '\\' || *p == ':') return false;
    }
    return true;
}

static void mp3_rescan(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_mp3_count = 0;
    DIR *d = opendir(MP3_DIR);
    if (d) {
        struct dirent *ent;
        while ((ent = readdir(d)) && s_mp3_count < MAX_MP3) {
            if (!mp3_name_ok(ent->d_name)) continue;
            int pos = s_mp3_count;
            while (pos > 0 && strcmp(s_mp3_names[pos - 1], ent->d_name) > 0) {
                memcpy(s_mp3_names[pos], s_mp3_names[pos - 1], 96);
                pos--;
            }
            snprintf(s_mp3_names[pos], 96, "%.95s", ent->d_name);
            s_mp3_count++;
        }
        closedir(d);
    }
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "mp3: %d track(s)", s_mp3_count);
}

static size_t mp3_bytes(void)
{
    size_t total = 0;
    DIR *d = opendir(MP3_DIR);
    if (!d) return 0;
    struct dirent *ent;
    char path[192];
    struct stat st;
    while ((ent = readdir(d))) {
        const char *dot = strrchr(ent->d_name, '.');
        if (!dot || strcasecmp(dot, ".mp3")) continue;
        snprintf(path, sizeof(path), "%s/%.100s", MP3_DIR, ent->d_name);
        if (stat(path, &st) == 0) total += (size_t)st.st_size;
    }
    closedir(d);
    return total;
}

static bool mp3_turn_active(void)
{
    muse_mode_t m = muse_state_mode(NULL);
    return m == MUSE_MODE_LISTENING || m == MUSE_MODE_THINKING;
}

static void mp3_play(const char *name)
{
    if (!s_mp3_task_handle) {
        ESP_LOGW(TAG, "mp3: player task not running");
        return;
    }
    if (mp3_turn_active() || muse_state_asleep()) {
        ESP_LOGW(TAG, "mp3: not starting during a turn / asleep");
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    snprintf(s_mp3_req_name, sizeof(s_mp3_req_name), "%s", name);
    xSemaphoreGive(s_lock);
    s_mp3_stop_req = false;
    s_mp3_req_pending = true;
}

static void mp3_stop(void)
{
    s_mp3_req_pending = false;
    s_mp3_stop_req = true;
}

/* The reply path's resampler (muse_chat_session.cpp), verbatim logic:
 * Q16 linear interpolation, state carries across calls. */
typedef struct {
    uint32_t step;
    uint32_t pos;
    int16_t prev;
} mp3_rs_t;

static void mp3_rs_init(mp3_rs_t *r, int in_rate, int out_rate)
{
    r->step = (uint32_t)(((uint64_t)in_rate << 16) / out_rate);
    r->pos = 0;
    r->prev = 0;
}

static size_t mp3_rs_push(mp3_rs_t *r, const int16_t *in, size_t n, int16_t *out)
{
    size_t o = 0;
    if (!n) return 0;
    while ((r->pos >> 16) < n) {
        size_t i = r->pos >> 16;
        int32_t a = i ? in[i - 1] : r->prev;
        int32_t b = in[i];
        out[o++] = (int16_t)(a + (int32_t)(((int64_t)(b - a) * (int64_t)(r->pos & 0xffff)) >> 16));
        r->pos += r->step;
    }
    r->pos -= n << 16;
    r->prev = in[n - 1];
    return o;
}

/* Decode and play one file end to end (mp3 task context). The file is
 * streamed through a small buffer of MP3 bytes: free PSRAM on this
 * firmware is only ~700 KB (the heartbeat's psram figure is
 * heap_caps_get_free_size(SPIRAM)), so the whole-file buffering the
 * short reply path uses cannot fit a multi-MB track. */
#define MP3_INBUF (32 * 1024)

static void mp3_play_file(const char *name)
{
    if (mp3_turn_active() || muse_state_asleep()) return;
    char path[192];
    snprintf(path, sizeof(path), "%s/%s", MP3_DIR, name);
    FILE *f = fopen(path, "rb");
    if (!f) {
        ESP_LOGW(TAG, "mp3: cannot open %s", path);
        return;
    }
    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsize <= 0) {
        ESP_LOGW(TAG, "mp3: bad size %ld", fsize);
        fclose(f);
        return;
    }
    mp3dec_t *dec = heap_caps_malloc(sizeof(mp3dec_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int16_t *pcm = heap_caps_malloc(MINIMP3_MAX_SAMPLES_PER_FRAME * sizeof(int16_t),
                                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int16_t *out = heap_caps_malloc(4096 * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t *inbuf = heap_caps_malloc(MP3_INBUF, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!dec || !pcm || !out || !inbuf) {
        ESP_LOGW(TAG, "mp3: alloc failed (dec=%p pcm=%p out=%p in=%p, free psram %u KB)",
                 (void *)dec, (void *)pcm, (void *)out, (void *)inbuf,
                 (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
        fclose(f);
        heap_caps_free(dec);
        heap_caps_free(pcm);
        heap_caps_free(out);
        heap_caps_free(inbuf);
        return;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    snprintf(s_mp3_current, sizeof(s_mp3_current), "%s", name);
    xSemaphoreGive(s_lock);
    s_mp3_pos_ms = 0;
    s_mp3_total_ms = 0;
    s_mp3_playing = true;
    s_mp3_dirty = true;
    mp3dec_init(dec);
    mp3_rs_t rs;
    mp3_rs_init(&rs, MUSE_AUDIO_RATE, MUSE_AUDIO_RATE);   /* re-inited on the first frame */
    int rate = 0;
    muse_wakeword_set_playback(true);   /* never trigger on our own audio */
    muse_state_set_mode(MUSE_MODE_SPEAKING);
    muse_state_set_level(0);
    muse_state_set_singing(true);   /* pixel face picks up the mic variant */
    ESP_LOGI(TAG, "mp3: playing %s (%ld B)", name, fsize);

    size_t inlen = 0;
    bool eof = false;
    uint32_t played = 0, last_poke = 0;
    bool aborted = false;
    for (;;) {
        if (s_mp3_stop_req || s_mp3_req_pending || mp3_turn_active() || muse_state_asleep()) {
            aborted = true;
            break;
        }
        if (!eof && inlen < MP3_INBUF / 2) {
            size_t r = fread(inbuf + inlen, 1, MP3_INBUF - inlen, f);
            if (r == 0) eof = true;
            else inlen += r;
        }
        if (inlen == 0) break;   /* EOF, fully drained */
        mp3dec_frame_info_t info;
        int samples = mp3dec_decode_frame(dec, inbuf, (int)inlen, pcm, &info);
        if (!info.frame_bytes) {
            if (eof) break;
            if (inlen >= MP3_INBUF) {
                /* A full buffer with no frame start: skip a byte to resync. */
                memmove(inbuf, inbuf + 1, inlen - 1);
                inlen--;
            }
            continue;   /* needs more input; the loop head refills */
        }
        memmove(inbuf, inbuf + info.frame_bytes, inlen - (size_t)info.frame_bytes);
        inlen -= (size_t)info.frame_bytes;
        if (!samples) continue;
        if (s_mp3_total_ms == 0 && info.bitrate_kbps > 0) {
            /* VBR makes this an estimate; good enough for the display. */
            s_mp3_total_ms = (uint32_t)((uint64_t)fsize * 8 / (unsigned)info.bitrate_kbps);
        }
        if (info.channels == 2) {
            for (int k = 0; k < samples; k++) pcm[k] = (int16_t)((pcm[2 * k] + pcm[2 * k + 1]) / 2);
        }
        if (rate != info.hz) {
            rate = info.hz;
            mp3_rs_init(&rs, info.hz, MUSE_AUDIO_RATE);
        }
        size_t n = mp3_rs_push(&rs, pcm, (size_t)samples, out);
        for (size_t i = 0; i < n && !aborted;) {
            if (s_mp3_stop_req || s_mp3_req_pending || mp3_turn_active() || muse_state_asleep()) {
                aborted = true;
                break;
            }
            size_t c = n - i < MUSE_AUDIO_CHUNK ? n - i : MUSE_AUDIO_CHUNK;
            /* Sing: the level of the very chunk about to be written. */
            muse_state_set_level(muse_audio_level(out + i, c));
            if (muse_audio_write(out + i, c) != ESP_OK) {
                ESP_LOGW(TAG, "mp3: audio write failed");
                aborted = true;
                break;
            }
            played += (uint32_t)c;
            i += c;
            s_mp3_pos_ms = (uint32_t)((uint64_t)played * 1000 / MUSE_AUDIO_RATE);
            if (s_mp3_total_ms) {
                float pr = (float)s_mp3_pos_ms / (float)s_mp3_total_ms;
                muse_state_set_progress(pr > 1.0f ? 1.0f : pr);
            }
            uint32_t t = now_ms();
            if (t - last_poke > 1000) {
                last_poke = t;
                muse_state_poke();   /* a playing track is activity */
                if (muse_state_mode(NULL) == MUSE_MODE_IDLE) {
                    muse_state_set_mode(MUSE_MODE_SPEAKING);
                    muse_state_set_singing(true);
                }
            }
        }
    }
    fclose(f);

    /* Leave the singing state. The singing flag is ours alone — clear it
     * unconditionally, so a turn that took the face over never inherits
     * the mic variant on its own replies. Mode/level/progress, though,
     * belong to the voice task in that case — touch nothing of those. */
    muse_state_set_singing(false);
    if (!mp3_turn_active()) {
        muse_state_set_level(0);
        muse_state_set_progress(0);
        if (muse_state_mode(NULL) == MUSE_MODE_SPEAKING) {
            muse_state_set_mode(MUSE_MODE_IDLE);
        }
    }
    muse_wakeword_set_playback(false);
    s_mp3_playing = false;
    s_mp3_stop_req = false;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_mp3_current[0] = '\0';
    xSemaphoreGive(s_lock);
    heap_caps_free(dec);
    heap_caps_free(pcm);
    heap_caps_free(out);
    heap_caps_free(inbuf);
    s_mp3_dirty = true;
    ESP_LOGI(TAG, "mp3: %s at %u ms", aborted ? "stopped" : "ended", (unsigned)s_mp3_pos_ms);
}

static void mp3_task(void *arg)
{
    (void)arg;
    for (;;) {
        if (!s_mp3_req_pending) {
            vTaskDelay(pdMS_TO_TICKS(80));
            continue;
        }
        char name[96];
        xSemaphoreTake(s_lock, portMAX_DELAY);
        snprintf(name, sizeof(name), "%s", s_mp3_req_name);
        xSemaphoreGive(s_lock);
        s_mp3_req_pending = false;
        mp3_play_file(name);
    }
}

static void on_mp3_btn(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= s_mp3_count) return;
    char name[96], cur[96];
    xSemaphoreTake(s_lock, portMAX_DELAY);
    snprintf(name, sizeof(name), "%s", s_mp3_names[idx]);
    snprintf(cur, sizeof(cur), "%s", s_mp3_current);
    xSemaphoreGive(s_lock);
    if (s_mp3_playing && !strcmp(name, cur)) mp3_stop();
    else mp3_play(name);
}

/* LVGL context: refresh the track list (on change) and the status line. */
static void mp3_tick(void)
{
    if (s_mp3_dirty) {
        s_mp3_dirty = false;
        mp3_rescan();
        char cur[96];
        xSemaphoreTake(s_lock, portMAX_DELAY);
        snprintf(cur, sizeof(cur), "%s", s_mp3_current);
        xSemaphoreGive(s_lock);
        for (int i = 0; i < MAX_MP3; i++) {
            if (i < s_mp3_count) {
                lv_obj_remove_flag(s_mp3_btns[i], LV_OBJ_FLAG_HIDDEN);
                lv_label_set_text(s_mp3_labels[i], s_mp3_names[i]);
                bool playing_this = s_mp3_playing && !strcmp(s_mp3_names[i], cur);
                muse_theme_set_style_bg_color(s_mp3_btns[i],
                                              lv_color_hex(playing_this ? 0x1f9a7a : 0x2a2440), 0);
            } else {
                lv_obj_add_flag(s_mp3_btns[i], LV_OBJ_FLAG_HIDDEN);
            }
        }
    }
    uint32_t t = now_ms();
    if (t - s_mp3_status_ms < 500) return;
    s_mp3_status_ms = t;
    char buf[64];
    if (s_mp3_playing) {
        unsigned pos = s_mp3_pos_ms / 1000, tot = s_mp3_total_ms / 1000;
        if (tot) {
            snprintf(buf, sizeof(buf), "Playing %u:%02u / %u:%02u", pos / 60, pos % 60, tot / 60, tot % 60);
        } else {
            snprintf(buf, sizeof(buf), "Playing %u:%02u", pos / 60, pos % 60);
        }
    } else if (s_mp3_count == 0) {
        snprintf(buf, sizeof(buf), "No MP3 files yet");
    } else {
        snprintf(buf, sizeof(buf), "Tap a track to play");
    }
    lv_label_set_text(s_mp3_status, buf);
}

static void mp3_build_tile(lv_obj_t *tileview, int col, lv_dir_t dir)
{
    s_tile_mp3 = extra_tile(tileview, col, dir);
    s_col_mp3 = col;
    tile_title(s_tile_mp3, "MP3");
    lv_obj_t *scroll = lv_obj_create(s_tile_mp3);
    lv_obj_remove_style_all(scroll);
    lv_obj_set_size(scroll, 400, 268);
    lv_obj_align(scroll, LV_ALIGN_TOP_MID, 0, 100);
    lv_obj_set_scroll_dir(scroll, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(scroll, LV_SCROLLBAR_MODE_ACTIVE);
    lv_obj_set_flex_flow(scroll, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(scroll, 6, 0);
    for (int i = 0; i < MAX_MP3; i++) {
        lv_obj_t *btn = lv_button_create(scroll);
        lv_obj_set_size(btn, 384, 46);
        muse_theme_set_style_bg_color(btn, lv_color_hex(0x2a2440), 0);
        lv_obj_t *label = lv_label_create(btn);
        lv_obj_set_width(label, 364);
        lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_font(label, notes_font(), 0);
        muse_theme_set_style_text_color(label, lv_color_hex(0xd8d2ff), 0);
        lv_obj_center(label);
        lv_obj_add_event_cb(btn, on_mp3_btn, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_add_flag(btn, LV_OBJ_FLAG_HIDDEN);
        s_mp3_btns[i] = btn;
        s_mp3_labels[i] = label;
    }
    s_mp3_status = lv_label_create(s_tile_mp3);
    lv_label_set_text(s_mp3_status, "No MP3 files yet");
    lv_obj_set_style_text_font(s_mp3_status, notes_font(), 0);
    muse_theme_set_style_text_color(s_mp3_status, lv_color_hex(0x8b84a8), 0);
    lv_obj_align(s_mp3_status, LV_ALIGN_BOTTOM_MID, 0, -16);
    mp3_rescan();
    if (xTaskCreatePinnedToCoreWithCaps(mp3_task, "mp3", 32768, NULL, 5,
                                        &s_mp3_task_handle, 0, MALLOC_CAP_SPIRAM) != pdPASS) {
        s_mp3_task_handle = NULL;
        ESP_LOGE(TAG, "mp3: player task creation failed");
    }
}

/* ---- MP3 console ingest (mirrors the slideshow chunking) ---- */
static FILE *s_mp3ing_fp;
static char s_mp3ing_path[224];
static char s_mp3ing_final[192];
static size_t s_mp3ing_expect, s_mp3ing_got;

static bool mp3_ingest_begin(const char *arg)
{
    const char *colon = strrchr(arg, ':');
    if (!colon) return false;
    size_t nl = (size_t)(colon - arg);
    if (nl >= 96) return false;
    char name[96];
    memcpy(name, arg, nl);
    name[nl] = '\0';
    size_t size = (size_t)strtoul(colon + 1, NULL, 10);
    if (!mp3_name_ok(name) || size == 0 || size > MP3_BUDGET) return false;
    if (mp3_bytes() + size > MP3_BUDGET) {
        printf("@mp3 error budget\n");
        fflush(stdout);
        return true;
    }
    ensure_dirs();
    if (s_mp3ing_fp) {
        fclose(s_mp3ing_fp);
        s_mp3ing_fp = NULL;
    }
    snprintf(s_mp3ing_final, sizeof(s_mp3ing_final), "%s/%s", MP3_DIR, name);
    snprintf(s_mp3ing_path, sizeof(s_mp3ing_path), "%s.part", s_mp3ing_final);
    s_mp3ing_fp = fopen(s_mp3ing_path, "wb");
    if (!s_mp3ing_fp) return false;
    s_mp3ing_expect = size;
    s_mp3ing_got = 0;
    printf("@mp3 begin ok size=%u\n", (unsigned)size);
    fflush(stdout);
    return true;
}

static bool mp3_ingest_chunk(const char *arg)
{
    if (!s_mp3ing_fp) return false;
    const char *colon = strchr(arg, ':');
    if (!colon) return false;
    size_t offset = (size_t)strtoul(arg, NULL, 10);
    const char *b64 = colon + 1;
    uint8_t raw[600];
    size_t olen = 0;
    if (mbedtls_base64_decode(raw, sizeof(raw), &olen, (const unsigned char *)b64, strlen(b64)) != 0) {
        return false;
    }
    if (offset != s_mp3ing_got) {
        printf("@mp3 error offset want=%u got=%u\n", (unsigned)s_mp3ing_got, (unsigned)offset);
        fflush(stdout);
        return true;
    }
    if (fwrite(raw, 1, olen, s_mp3ing_fp) != olen) return false;
    s_mp3ing_got += olen;
    return true;
}

static bool mp3_ingest_commit(void)
{
    if (!s_mp3ing_fp) return false;
    fclose(s_mp3ing_fp);
    s_mp3ing_fp = NULL;
    if (s_mp3ing_got != s_mp3ing_expect) {
        printf("@mp3 error size want=%u got=%u\n", (unsigned)s_mp3ing_expect, (unsigned)s_mp3ing_got);
        fflush(stdout);
        unlink(s_mp3ing_path);
        return true;
    }
    rename(s_mp3ing_path, s_mp3ing_final);
    s_mp3_dirty = true;
    printf("@mp3 commit ok size=%u\n", (unsigned)s_mp3ing_got);
    fflush(stdout);
    return true;
}


/* ---- Tiles ---- */
static lv_obj_t *tile_title(lv_obj_t *tile, const char *text)
{
    lv_obj_t *title = lv_label_create(tile);
    lv_label_set_text(title, muse_lang_menu(text));
    lv_obj_set_style_text_font(title, muse_lang_label_font(lv_label_get_text(title), &lv_font_unscii_16), 0);
    muse_theme_set_style_text_color(title, lv_color_hex(0x8b84a8), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 55);
    return title;
}

static lv_obj_t *extra_tile(lv_obj_t *tv, int col, lv_dir_t dir)
{
    lv_obj_t *tile = lv_tileview_add_tile(tv, col, 0, dir);
    muse_theme_set_style_bg_color(tile, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
    lv_obj_set_scrollbar_mode(tile, LV_SCROLLBAR_MODE_OFF);
    return tile;
}

/* One-time shared setup for the feature build steps below. */
static void extra_prep(void)
{
    if (!s_lock) s_lock = xSemaphoreCreateMutex();
    muse_bigpool_init();   /* PORT3: take the shared arena while the heap is whole */
    ensure_dirs();
}

void muse_extra_build_notes(lv_obj_t *tileview, int col)
{
    extra_prep();

    s_tile_notes = extra_tile(tileview, col, col == 0 ? LV_DIR_RIGHT : LV_DIR_HOR);
    s_col_notes = col;
    tile_title(s_tile_notes, "NOTES");
    lv_obj_t *scroll = lv_obj_create(s_tile_notes);
    lv_obj_remove_style_all(scroll);
    lv_obj_set_size(scroll, 400, 300);
    lv_obj_align(scroll, LV_ALIGN_TOP_MID, 0, 106);
    lv_obj_set_scroll_dir(scroll, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(scroll, LV_SCROLLBAR_MODE_ACTIVE);
    s_notes_label = lv_label_create(scroll);
    lv_obj_set_width(s_notes_label, 388);
    lv_label_set_long_mode(s_notes_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(s_notes_label, notes_font(), 0);
    muse_theme_set_style_text_color(s_notes_label, lv_color_hex(0xd8d2ff), 0);
    lv_obj_set_style_text_line_space(s_notes_label, 6, 0);
    lv_label_set_text(s_notes_label, "No replies captured yet");
    lv_obj_remove_flag(s_notes_label, LV_OBJ_FLAG_CLICKABLE);
}

void muse_extra_build_mp3(lv_obj_t *tileview, int col)
{
    extra_prep();
    mp3_build_tile(tileview, col, LV_DIR_HOR);
}

/* ---- Pomodoro timer (PORT5) ----
 * A manual tile immediately after Clock. Work/break durations are
 * picked with chips, then スタート; the countdown runs off now_ms()
 * deadlines, so swiping away never cancels it — the tick keeps the
 * state alive like the MP3 player keeps playing. Phase changes raise
 * s_pomo_beep_req and the worker plays a short two-tone beep; the
 * beep's PCM buffer is allocated per beep and freed when it ends.
 * Nothing else is allocated: the running UI is LVGL objects only. */
LV_FONT_DECLARE(muse_font_pomo_30)

#define POMO_SETS 4
static const int POMO_WORK_OPTS[3] = {15, 25, 50};
static const int POMO_BREAK_OPTS[2] = {5, 10};
enum { POMO_IDLE = 0, POMO_WORK, POMO_BREAK };
static int s_pomo_work_sel = 1;    /* 25 min */
static int s_pomo_break_sel = 0;   /* 5 min */
static int s_pomo_phase = POMO_IDLE;
static bool s_pomo_paused;
static uint32_t s_pomo_deadline;   /* now_ms() when the phase ends (running) */
static uint32_t s_pomo_remain_ms;  /* remaining; frozen while paused */
static uint32_t s_pomo_total_ms;   /* full length of the current phase */
static int s_pomo_sets_done;       /* completed work phases in this run */
static volatile int s_pomo_cmd;    /* console: 1 = start, 2 = stop */
static volatile int s_pomo_debug_remain = -1;   /* console test hook (s) */
static bool s_pomo_ui_dirty = true;
static int s_pomo_last_shown_s = -1;

static lv_obj_t *s_pomo_sel_box, *s_pomo_run_box;
static lv_obj_t *s_pomo_work_chips[3], *s_pomo_break_chips[2];
static lv_obj_t *s_pomo_arc, *s_pomo_time_lbl, *s_pomo_phase_lbl, *s_pomo_hint_lbl;
static lv_obj_t *s_pomo_dots[POMO_SETS];

/* Two-tone phase-end beep (880 Hz, gap, 1318 Hz; ~0.44 s of tone),
 * synthesized into a per-beep PSRAM buffer and written through
 * muse_audio_write wrapped in muse_wakeword_set_playback, exactly
 * like the MP3 player. Runs in the worker task. Skipped — never
 * queued over — when the audio path is busy or the device sleeps. */
static void pomo_beep_run(void)
{
    if (s_mp3_playing || mp3_turn_active() || muse_state_asleep()) {
        ESP_LOGI(TAG, "pomodoro: beep skipped (audio busy or asleep)");
        return;
    }
    const int rate = MUSE_AUDIO_RATE;
    const int n1 = rate * 140 / 1000, gap = rate * 60 / 1000, n2 = rate * 240 / 1000;
    const int total = n1 + gap + n2;
    int16_t *buf = heap_caps_malloc((size_t)total * sizeof(int16_t),
                                    MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) {
        ESP_LOGW(TAG, "pomodoro: beep alloc failed");
        return;
    }
    const int fade = rate * 12 / 1000;
    for (int i = 0; i < total; i++) {
        int f = 0, pos = i, len = 0;
        if (i < n1) { f = 880; pos = i; len = n1; }
        else if (i >= n1 + gap) { f = 1318; pos = i - n1 - gap; len = n2; }
        if (!f) { buf[i] = 0; continue; }
        float env = 1.0f;
        if (pos < fade) env = (float)pos / (float)fade;
        else if (pos > len - fade) env = (float)(len - pos) / (float)fade;
        buf[i] = (int16_t)(sinf(6.2831853f * (float)f * (float)pos / (float)rate)
                           * 9000.0f * env);
    }
    muse_wakeword_set_playback(true);   /* never trigger on our own audio */
    esp_err_t err = ESP_OK;
    for (int off = 0; off < total && err == ESP_OK;) {
        int c = total - off < MUSE_AUDIO_CHUNK ? total - off : MUSE_AUDIO_CHUNK;
        err = muse_audio_write(buf + off, (size_t)c);
        off += c;
    }
    muse_wakeword_set_playback(false);
    heap_caps_free(buf);
    ESP_LOGI(TAG, "pomodoro: beep played (err %d)", (int)err);
}

static void pomo_start(void)
{
    s_pomo_phase = POMO_WORK;
    s_pomo_paused = false;
    s_pomo_sets_done = 0;
    s_pomo_total_ms = (uint32_t)POMO_WORK_OPTS[s_pomo_work_sel] * 60000u;
    s_pomo_remain_ms = s_pomo_total_ms;
    s_pomo_deadline = now_ms() + s_pomo_total_ms;
    s_pomo_last_shown_s = -1;
    s_pomo_ui_dirty = true;
    ESP_LOGI(TAG, "pomodoro: start work %d min, break %d min",
             POMO_WORK_OPTS[s_pomo_work_sel], POMO_BREAK_OPTS[s_pomo_break_sel]);
}

static void pomo_stop(void)
{
    if (s_pomo_phase != POMO_IDLE)
        ESP_LOGI(TAG, "pomodoro: stop (was %s, sets done %d)",
                 s_pomo_phase == POMO_WORK ? "work" : "break", s_pomo_sets_done);
    s_pomo_phase = POMO_IDLE;
    s_pomo_paused = false;
    s_pomo_remain_ms = 0;
    s_pomo_total_ms = 0;
    s_pomo_last_shown_s = -1;
    s_pomo_ui_dirty = true;
}

/* One phase boundary (LVGL context): beep, then advance or finish.
 * The next deadline anchors at now, so a device that slept through a
 * boundary resumes the new phase fresh instead of cascading. After
 * the 4th break the run ends back at the select state. */
static void pomo_phase_end(void)
{
    s_pomo_beep_req = true;
    uint32_t t = now_ms();
    if (s_pomo_phase == POMO_WORK) {
        s_pomo_sets_done++;
        ESP_LOGI(TAG, "pomodoro: work done (set %d/%d) -> break %d min",
                 s_pomo_sets_done, POMO_SETS, POMO_BREAK_OPTS[s_pomo_break_sel]);
        s_pomo_phase = POMO_BREAK;
        s_pomo_total_ms = (uint32_t)POMO_BREAK_OPTS[s_pomo_break_sel] * 60000u;
    } else if (s_pomo_sets_done >= POMO_SETS) {
        ESP_LOGI(TAG, "pomodoro: run complete (%d sets)", POMO_SETS);
        pomo_stop();
        return;
    } else {
        ESP_LOGI(TAG, "pomodoro: break done -> work %d min",
                 POMO_WORK_OPTS[s_pomo_work_sel]);
        s_pomo_phase = POMO_WORK;
        s_pomo_total_ms = (uint32_t)POMO_WORK_OPTS[s_pomo_work_sel] * 60000u;
    }
    s_pomo_remain_ms = s_pomo_total_ms;
    s_pomo_deadline = t + s_pomo_total_ms;
    s_pomo_last_shown_s = -1;
    s_pomo_ui_dirty = true;
}

static void pomo_toggle_pause(void)
{
    if (s_pomo_phase == POMO_IDLE) return;
    uint32_t t = now_ms();
    if (s_pomo_paused) {
        s_pomo_deadline = t + s_pomo_remain_ms;
        s_pomo_paused = false;
        ESP_LOGI(TAG, "pomodoro: resume (%u s left)", (unsigned)(s_pomo_remain_ms / 1000));
    } else {
        s_pomo_remain_ms = (int32_t)(s_pomo_deadline - t) > 0 ? s_pomo_deadline - t : 0;
        s_pomo_paused = true;
        ESP_LOGI(TAG, "pomodoro: pause (%u s left)", (unsigned)(s_pomo_remain_ms / 1000));
    }
    s_pomo_last_shown_s = -1;
    s_pomo_ui_dirty = true;
}

static void pomo_chip_paint(lv_obj_t *btn, bool selected, lv_color_t accent)
{
    lv_obj_t *lbl = lv_obj_get_child(btn, 0);
    if (selected) {
        muse_theme_set_style_bg_color(btn, accent, 0);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(btn, 0, 0);
        if (lbl) muse_theme_set_style_text_color(lbl, lv_color_hex(0x141014), 0);
    } else {
        lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_color(btn, lv_color_hex(0x5a5a62), 0);
        lv_obj_set_style_border_width(btn, 2, 0);
        if (lbl) muse_theme_set_style_text_color(lbl, lv_color_white(), 0);
    }
}

static void pomo_refresh(void)
{
    if (!s_tile_pomo) return;
    bool idle = s_pomo_phase == POMO_IDLE;
    if (s_pomo_ui_dirty) {
        lv_obj_set_flag(s_pomo_sel_box, LV_OBJ_FLAG_HIDDEN, !idle);
        lv_obj_set_flag(s_pomo_run_box, LV_OBJ_FLAG_HIDDEN, idle);
        for (int i = 0; i < 3; i++)
            pomo_chip_paint(s_pomo_work_chips[i], i == s_pomo_work_sel, lv_color_hex(0xff5a4e));
        for (int i = 0; i < 2; i++)
            pomo_chip_paint(s_pomo_break_chips[i], i == s_pomo_break_sel, lv_color_hex(0x2dd4bf));
    }
    if (idle) {
        s_pomo_ui_dirty = false;
        return;
    }
    int remain_s = (int)((s_pomo_remain_ms + 999) / 1000);
    if (s_pomo_ui_dirty || remain_s != s_pomo_last_shown_s) {
        s_pomo_last_shown_s = remain_s;
        char buf[16];
        snprintf(buf, sizeof(buf), "%02d:%02d", remain_s / 60, remain_s % 60);
        lv_label_set_text(s_pomo_time_lbl, buf);
        lv_color_t accent = s_pomo_phase == POMO_WORK ? lv_color_hex(0xff5a4e)
                                                      : lv_color_hex(0x2dd4bf);
        lv_obj_set_style_arc_color(s_pomo_arc, accent, LV_PART_INDICATOR);
        int frac = s_pomo_total_ms ? (int)(s_pomo_remain_ms * 1000u / s_pomo_total_ms) : 0;
        lv_arc_set_value(s_pomo_arc, frac);
        if (s_pomo_paused) {
            lv_label_set_text(s_pomo_phase_lbl, "一時停止中");
            muse_theme_set_style_text_color(s_pomo_phase_lbl, lv_color_hex(0x96969e), 0);
            lv_label_set_text(s_pomo_hint_lbl, "タップで再開");
        } else {
            lv_label_set_text(s_pomo_phase_lbl, s_pomo_phase == POMO_WORK ? "作業中" : "休憩中");
            muse_theme_set_style_text_color(s_pomo_phase_lbl, accent, 0);
            lv_label_set_text(s_pomo_hint_lbl, "タップで一時停止");
        }
        for (int i = 0; i < POMO_SETS; i++)
            muse_theme_set_style_bg_color(s_pomo_dots[i],
                lv_color_hex(i < s_pomo_sets_done ? 0xf5f5f7 : 0x26262c), 0);
    }
    s_pomo_ui_dirty = false;
}

static void pomo_tick(void)
{
    if (!s_tile_pomo) return;
    if (s_pomo_cmd) {
        int cmd = s_pomo_cmd;
        s_pomo_cmd = 0;
        if (cmd == 1 && s_pomo_phase == POMO_IDLE) pomo_start();
        else if (cmd == 2) pomo_stop();
    }
    if (s_pomo_debug_remain >= 0) {
        int s = s_pomo_debug_remain;
        s_pomo_debug_remain = -1;
        if (s_pomo_phase != POMO_IDLE) {
            if (s_pomo_paused) s_pomo_remain_ms = (uint32_t)s * 1000u;
            else s_pomo_deadline = now_ms() + (uint32_t)s * 1000u;
            s_pomo_last_shown_s = -1;
            s_pomo_ui_dirty = true;
            ESP_LOGI(TAG, "pomodoro: debug_remain set to %d s", s);
        }
    }
    if (s_pomo_phase != POMO_IDLE && !s_pomo_paused) {
        uint32_t t = now_ms();
        if ((int32_t)(t - s_pomo_deadline) >= 0) pomo_phase_end();
        else s_pomo_remain_ms = s_pomo_deadline - t;
    }
    pomo_refresh();
}

static void on_pomo_work_chip(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx > 2 || s_pomo_phase != POMO_IDLE) return;
    s_pomo_work_sel = idx;
    s_pomo_ui_dirty = true;
}

static void on_pomo_break_chip(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx > 1 || s_pomo_phase != POMO_IDLE) return;
    s_pomo_break_sel = idx;
    s_pomo_ui_dirty = true;
}

static void on_pomo_start(lv_event_t *e)
{
    (void)e;
    if (s_pomo_phase == POMO_IDLE) pomo_start();
}

static void on_pomo_tile_click(lv_event_t *e)
{
    (void)e;
    pomo_toggle_pause();
}

static void on_pomo_tile_long(lv_event_t *e)
{
    (void)e;
    if (s_pomo_phase != POMO_IDLE) pomo_stop();
}

static lv_obj_t *pomo_chip(lv_obj_t *parent, int dx, int y, const char *text,
                           lv_event_cb_t cb, int idx)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, 96, 54);
    lv_obj_align(btn, LV_ALIGN_TOP_MID, dx, y);
    lv_obj_set_style_radius(btn, 27, 0);
    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, text);
    lv_obj_set_style_text_font(lbl, &muse_font_pomo_30, 0);
    lv_obj_center(lbl);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, (void *)(intptr_t)idx);
    return btn;
}

static void pomo_build_tile(lv_obj_t *tileview, int col)
{
    s_tile_pomo = extra_tile(tileview, col, LV_DIR_HOR);
    s_col_pomo = col;

    /* --- select state --- */
    s_pomo_sel_box = lv_obj_create(s_tile_pomo);
    lv_obj_remove_style_all(s_pomo_sel_box);
    lv_obj_set_size(s_pomo_sel_box, LV_PCT(100), LV_PCT(100));
    lv_obj_clear_flag(s_pomo_sel_box, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title = lv_label_create(s_pomo_sel_box);
    lv_label_set_text(title, "ポモドロ");
    lv_obj_set_style_text_font(title, &muse_font_pomo_30, 0);
    muse_theme_set_style_text_color(title, lv_color_hex(0xf5f5f7), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 62);

    lv_obj_t *wl = lv_label_create(s_pomo_sel_box);
    lv_label_set_text(wl, "作業");
    lv_obj_set_style_text_font(wl, &muse_font_pomo_30, 0);
    muse_theme_set_style_text_color(wl, lv_color_hex(0x96969e), 0);
    lv_obj_align(wl, LV_ALIGN_TOP_MID, 0, 116);

    char txt[16];
    for (int i = 0; i < 3; i++) {
        snprintf(txt, sizeof(txt), "%d分", POMO_WORK_OPTS[i]);
        s_pomo_work_chips[i] = pomo_chip(s_pomo_sel_box, (i - 1) * 112, 158,
                                         txt, on_pomo_work_chip, i);
    }
    lv_obj_t *bl = lv_label_create(s_pomo_sel_box);
    lv_label_set_text(bl, "休憩");
    lv_obj_set_style_text_font(bl, &muse_font_pomo_30, 0);
    muse_theme_set_style_text_color(bl, lv_color_hex(0x96969e), 0);
    lv_obj_align(bl, LV_ALIGN_TOP_MID, 0, 240);

    for (int i = 0; i < 2; i++) {
        snprintf(txt, sizeof(txt), "%d分", POMO_BREAK_OPTS[i]);
        s_pomo_break_chips[i] = pomo_chip(s_pomo_sel_box, i == 0 ? -58 : 58, 282,
                                          txt, on_pomo_break_chip, i);
    }
    lv_obj_t *start = lv_button_create(s_pomo_sel_box);
    lv_obj_set_size(start, 200, 56);
    lv_obj_align(start, LV_ALIGN_TOP_MID, 0, 362);
    lv_obj_set_style_radius(start, 28, 0);
    muse_theme_set_style_bg_color(start, lv_color_hex(0xf5f5f7), 0);
    lv_obj_set_style_bg_opa(start, LV_OPA_COVER, 0);
    lv_obj_t *sl = lv_label_create(start);
    lv_label_set_text(sl, "スタート");
    lv_obj_set_style_text_font(sl, &muse_font_pomo_30, 0);
    muse_theme_set_style_text_color(sl, lv_color_hex(0x101014), 0);
    lv_obj_center(sl);
    lv_obj_add_event_cb(start, on_pomo_start, LV_EVENT_CLICKED, NULL);

    /* --- running state --- */
    s_pomo_run_box = lv_obj_create(s_tile_pomo);
    lv_obj_remove_style_all(s_pomo_run_box);
    lv_obj_set_size(s_pomo_run_box, LV_PCT(100), LV_PCT(100));
    lv_obj_clear_flag(s_pomo_run_box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_pomo_run_box, LV_OBJ_FLAG_EVENT_BUBBLE);

    s_pomo_arc = lv_arc_create(s_pomo_run_box);
    lv_obj_set_size(s_pomo_arc, 396, 396);
    lv_obj_center(s_pomo_arc);
    lv_arc_set_rotation(s_pomo_arc, 270);
    lv_arc_set_bg_angles(s_pomo_arc, 0, 360);
    lv_arc_set_range(s_pomo_arc, 0, 1000);
    lv_arc_set_value(s_pomo_arc, 1000);
    lv_obj_remove_style(s_pomo_arc, NULL, LV_PART_KNOB);
    lv_obj_set_style_bg_opa(s_pomo_arc, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_obj_clear_flag(s_pomo_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(s_pomo_arc, 15, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_pomo_arc, 15, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_pomo_arc, lv_color_hex(0x26262c), LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_pomo_arc, lv_color_hex(0xff5a4e), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(s_pomo_arc, true, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(s_pomo_arc, true, LV_PART_INDICATOR);

    s_pomo_phase_lbl = lv_label_create(s_pomo_run_box);
    lv_label_set_text(s_pomo_phase_lbl, "作業中");
    lv_obj_set_style_text_font(s_pomo_phase_lbl, &muse_font_pomo_30, 0);
    lv_obj_align(s_pomo_phase_lbl, LV_ALIGN_CENTER, 0, -106);
    lv_obj_add_flag(s_pomo_phase_lbl, LV_OBJ_FLAG_EVENT_BUBBLE);

    s_pomo_time_lbl = lv_label_create(s_pomo_run_box);
    lv_label_set_text(s_pomo_time_lbl, "25:00");
    lv_obj_set_style_text_font(s_pomo_time_lbl, &muse_font_time_108, 0);
    muse_theme_set_style_text_color(s_pomo_time_lbl, lv_color_hex(0xf5f5f7), 0);
    lv_obj_align(s_pomo_time_lbl, LV_ALIGN_CENTER, 0, -6);
    lv_obj_add_flag(s_pomo_time_lbl, LV_OBJ_FLAG_EVENT_BUBBLE);

    for (int i = 0; i < POMO_SETS; i++) {
        lv_obj_t *d = lv_obj_create(s_pomo_run_box);
        lv_obj_remove_style_all(d);
        lv_obj_set_size(d, 13, 13);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        muse_theme_set_style_bg_color(d, lv_color_hex(0x26262c), 0);
        lv_obj_align(d, LV_ALIGN_CENTER, i * 30 - 45, 94);
        lv_obj_clear_flag(d, LV_OBJ_FLAG_CLICKABLE);
        s_pomo_dots[i] = d;
    }

    s_pomo_hint_lbl = lv_label_create(s_pomo_run_box);
    lv_label_set_text(s_pomo_hint_lbl, "タップで一時停止");
    lv_obj_set_style_text_font(s_pomo_hint_lbl, &muse_font_pomo_30, 0);
    muse_theme_set_style_text_color(s_pomo_hint_lbl, lv_color_hex(0x96969e), 0);
    lv_obj_align(s_pomo_hint_lbl, LV_ALIGN_CENTER, 0, 130);
    lv_obj_add_flag(s_pomo_hint_lbl, LV_OBJ_FLAG_EVENT_BUBBLE);

    /* Tap toggles pause, long-press stops — the same event surface
     * the video tile's tap uses. Chips/buttons take their own clicks. */
    lv_obj_add_flag(s_tile_pomo, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_tile_pomo, on_pomo_tile_click, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(s_tile_pomo, on_pomo_tile_long, LV_EVENT_LONG_PRESSED, NULL);
    lv_obj_add_flag(s_pomo_run_box, LV_OBJ_FLAG_HIDDEN);
    s_pomo_ui_dirty = true;
}

void muse_extra_build(lv_obj_t *tileview, int first_col)
{
    extra_prep();

    /* Clock / weather */
    s_tile_clock = extra_tile(tileview, first_col, LV_DIR_HOR);
    s_col_clock = first_col;
    tile_title(s_tile_clock, "CLOCK");
    s_clock_time = lv_label_create(s_tile_clock);
    lv_label_set_text(s_clock_time, "--:--");
    lv_obj_set_style_text_font(s_clock_time, &muse_font_time_108, 0);
    muse_theme_set_style_text_color(s_clock_time, lv_color_hex(0xd8d2ff), 0);
    lv_obj_align(s_clock_time, LV_ALIGN_CENTER, 0, 7);
    s_clock_date = lv_label_create(s_tile_clock);
    lv_label_set_text(s_clock_date, "");
    lv_obj_set_style_text_font(s_clock_date, &muse_font_date_30, 0);
    muse_theme_set_style_text_color(s_clock_date, lv_color_hex(0xd8d2ff), 0);
    lv_obj_align(s_clock_date, LV_ALIGN_CENTER, 0, -125);
    s_clock_wx = lv_label_create(s_tile_clock);
    lv_label_set_text(s_clock_wx, "--°C");
    lv_obj_set_style_text_font(s_clock_wx, &muse_font_wx_46, 0);
    muse_theme_set_style_text_color(s_clock_wx, lv_color_hex(0xd8d2ff), 0);
    lv_obj_align(s_clock_wx, LV_ALIGN_CENTER, -52, 129);
    s_clock_cond = lv_label_create(s_tile_clock);
    lv_label_set_text(s_clock_cond, "--");
    lv_obj_set_style_text_font(s_clock_cond, &muse_font_wx_46, 0);
    muse_theme_set_style_text_color(s_clock_cond, lv_color_hex(0xd8d2ff), 0);
    lv_obj_align(s_clock_cond, LV_ALIGN_CENTER, 52, 129);

    /* Pomodoro (PORT5): immediately after Clock. */
    pomo_build_tile(tileview, first_col + 1);

    /* Slideshow */
    s_tile_slide = extra_tile(tileview, first_col + 2, LV_DIR_HOR);
    s_col_slide = first_col + 2;
    /* PORT3: no slide frame buffer at build. Both buffers are borrowed
     * from the shared arena while the slideshow tile is on screen (the
     * displayed one for as long as it is shown, the decode one per swap)
     * and handed back when the tile is left — the PORT2 build still held
     * the displayed buffer's 434 KB forever. */
    s_slide_buf[0] = NULL;
    s_slide_buf[1] = NULL;
    s_slide_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    s_slide_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    s_slide_dsc.header.w = IMG_W;
    s_slide_dsc.header.h = IMG_H;
    s_slide_dsc.data_size = IMG_W * IMG_H * 2;
    s_slide_dsc.data = NULL;
    s_slide_img = lv_image_create(s_tile_slide);   /* src set at the first swap */
    lv_obj_center(s_slide_img);
    s_slide_label = lv_label_create(s_tile_slide);
    lv_label_set_text(s_slide_label, "No photos yet");
    lv_obj_set_style_text_font(s_slide_label, &lv_font_montserrat_20, 0);
    muse_theme_set_style_text_color(s_slide_label, lv_color_hex(0xd8d2ff), 0);
    lv_obj_center(s_slide_label);
    s_slide_counter = lv_label_create(s_tile_slide);
    lv_obj_set_style_text_font(s_slide_counter, &lv_font_montserrat_20, 0);
    muse_theme_set_style_text_color(s_slide_counter, lv_color_hex(0x8b84a8), 0);
    lv_obj_align(s_slide_counter, LV_ALIGN_BOTTOM_MID, 0, -18);

    /* Video */
    s_tile_video = extra_tile(tileview, first_col + 3, LV_DIR_HOR);
    s_col_video = first_col + 3;
    tile_title(s_tile_video, "VIDEO");
    /* PORT3: no video frame buffers at build — borrowed per play. */
    s_vid_buf[0] = NULL;
    s_vid_buf[1] = NULL;
    s_vid_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    s_vid_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    s_vid_dsc.header.w = VID_W;
    s_vid_dsc.header.h = VID_H;
    s_vid_dsc.data_size = VID_W * VID_H * 2;
    s_vid_dsc.data = NULL;
    s_vid_img = lv_image_create(s_tile_video);   /* src set by video_tick on the first frame */
    lv_obj_center(s_vid_img);
    s_vid_label = lv_label_create(s_tile_video);
    lv_label_set_text(s_vid_label, "Tap to play");
    lv_obj_set_style_text_font(s_vid_label, &lv_font_montserrat_20, 0);
    muse_theme_set_style_text_color(s_vid_label, lv_color_hex(0xd8d2ff), 0);
    lv_obj_align(s_vid_label, LV_ALIGN_BOTTOM_MID, 0, -30);
    lv_obj_add_flag(s_tile_video, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_tile_video, on_video_tap, LV_EVENT_CLICKED, NULL);

    /* Audit M-09: checked. Audit M-04: muse_task_create puts the 12 KB stack
     * in PSRAM under CONFIG_MUSE_STACKS_IN_PSRAM (this file maps no flash:
     * tests/test_muse_stack.py FOREVER_TASKS), internal otherwise. */
    if (muse_task_create(worker, "extra", 12288, NULL, 5, NULL, tskNO_AFFINITY) != pdPASS) {
        ESP_LOGE(TAG, "extra worker not started: notes, MP3, slideshow and video tiles stay idle (internal free %u, largest %u)",
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    }
    ESP_LOGI(TAG, "feature tiles built: notes col %d, mp3 col %d, clock/pomodoro/slideshow/video cols %d..%d",
             s_col_notes, s_col_mp3, first_col, first_col + 3);
}

void muse_extra_tick(void)
{
    pomo_tick();   /* PORT5: deadline-driven; runs on any tile */
    if (!s_tile_slide) return;
    /* PORT3: slideshow frames live only while the tile is on screen.
     * Leaving the tile hands both back (once no decode is in flight), so
     * the 434 KB never sits resident; re-entering re-decodes. */
    static bool s_was_held;
    if (s_call_hold && !s_was_held && s_vid_label) {
        lv_label_set_text(s_vid_label, "Tap to play");
        lv_obj_remove_flag(s_vid_label, LV_OBJ_FLAG_HIDDEN);
    }
    if (!s_call_hold && s_was_held) {
        s_was_held = false;
        muse_extra_tile_changed(s_active);   /* audit M-01: the call is over: the tile comes back as entered */
    }
    s_was_held = s_call_hold;
    if ((s_active != s_tile_slide || s_call_hold) && !s_slide_req && !s_slide_busy &&
        (s_slide_buf[0] || s_slide_buf[1])) {
        if (s_slide_img) {
            lv_image_set_src(s_slide_img, NULL);
        }
        for (int i = 0; i < 2; i++) {
            muse_bigpool_release(s_slide_buf[i]);
            s_slide_buf[i] = NULL;
        }
        s_slide_ready = false;
        s_slide_failed = false;
        s_slide_idx = -1;
    }
    /* PORT3: the video player's frame buffers are released here, on the
     * UI side, once the player task has finished with them. */
    if (s_vid_done) {
        s_vid_done = false;
        if (s_vid_img) {
            lv_image_set_src(s_vid_img, NULL);
        }
        muse_bigpool_release(s_vid_buf[0]);
        muse_bigpool_release(s_vid_buf[1]);
        s_vid_buf[0] = s_vid_buf[1] = NULL;
    }
    if (s_active == s_tile_slide && !s_call_hold) slide_tick();
    else if (s_active != s_tile_slide && s_slides_dirty) {
        s_slides_dirty = false;
        slides_rescan();
    }
    if (s_active == s_tile_clock) clock_tick();
    if (s_active == s_tile_video) video_tick();
    if (s_active == s_tile_mp3) mp3_tick();
    if (s_active == s_tile_notes) notes_refresh_label();
}

void muse_extra_tile_changed(lv_obj_t *active)
{
    s_active = active;
    s_slide_visible = (active == s_tile_slide);   /* PORT4: the GIF player's cue */
    if (active != s_tile_video && s_video_playing) {
        s_video_playing = false;
        lv_label_set_text(s_vid_label, "Tap to play");
        lv_obj_remove_flag(s_vid_label, LV_OBJ_FLAG_HIDDEN);
    }
    if (active == s_tile_slide) {
        s_slide_last_ms = now_ms();
        if (s_slide_count > 0 && s_slide_idx < 0) slide_request(0);
        if (!muse_settings_slideshow_on()) {
            lv_label_set_text(s_slide_label, "Slideshow is off (Settings)");
            lv_obj_remove_flag(s_slide_label, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (active == s_tile_mp3) s_mp3_dirty = true;
    if (active == s_tile_notes) s_notes_dirty = true;
}

int muse_extra_tile_index(lv_obj_t *tile)
{
    if (!tile) return -1;
    if (tile == s_tile_notes) return s_col_notes;
    if (tile == s_tile_mp3) return s_col_mp3;
    if (tile == s_tile_clock) return s_col_clock;
    if (tile == s_tile_pomo) return s_col_pomo;
    if (tile == s_tile_slide) return s_col_slide;
    if (tile == s_tile_video) return s_col_video;
    return -1;
}

/* Serial decode check for one stored slide (slideshow.test): a JPEG
 * goes through TJpgDec, a GIF through muse_gif's first frame, into a
 * scratch canvas borrowed from the arena — so both decode paths can
 * be verified over serial without touch. */
static void slideshow_test_one(const char *name)
{
    char path[128];
    snprintf(path, sizeof(path), "%s/%s", SLIDES_DIR, name);
    uint16_t *scratch = bp_alloc(IMG_W * IMG_H * 2);
    if (!scratch) {
        printf("@slideshow test nomem\n");
        fflush(stdout);
        return;
    }
    if (has_gif_ext(name)) {
        FILE *f = fopen(path, "rb");
        long fsize = 0;
        uint8_t *data = NULL;
        if (f) {
            fseek(f, 0, SEEK_END);
            fsize = ftell(f);
            fseek(f, 0, SEEK_SET);
            if (fsize > 0 && fsize <= SLIDES_BUDGET) {
                data = bp_alloc((size_t)fsize);
                if (data && fread(data, 1, (size_t)fsize, f) != (size_t)fsize) {
                    muse_bigpool_release(data);
                    data = NULL;
                }
            }
            fclose(f);
        }
        muse_gif_t *gif = data ? muse_gif_open(data, (size_t)fsize) : NULL;
        if (gif) {
            memset(scratch, 0, IMG_W * IMG_H * 2);
            int ox = (IMG_W - muse_gif_width(gif)) / 2;
            int oy = (IMG_H - muse_gif_height(gif)) / 2;
            muse_gif_reset(gif, scratch, IMG_W, IMG_H, ox, oy);
            bool ok = muse_gif_next(gif, scratch, IMG_W, IMG_H, ox, oy) >= 0;
            printf("@slideshow test %s gif %dx%d frames=%d ok=%d\n", name,
                   muse_gif_width(gif), muse_gif_height(gif),
                   muse_gif_frames(gif), ok ? 1 : 0);
            muse_gif_close(gif);
        } else {
            printf("@slideshow test %s gif ok=0\n", name);
        }
        muse_bigpool_release(data);
    } else {
        bool ok = decode_jpeg_file(path, scratch);
        printf("@slideshow test %s ok=%d\n", name, ok ? 1 : 0);
    }
    muse_bigpool_release(scratch);
    fflush(stdout);
}

/* ---- Console ingest (mirrors avatar.motion.* chunking) ---- */
static FILE *s_ingest_fp;
static char s_ingest_path[176];
static char s_ingest_final[160];
static size_t s_ingest_expect, s_ingest_got;
static bool s_ingest_video;

static bool ingest_begin(const char *arg, bool video)
{
    char name[64] = "";
    size_t size = 0;
    if (video) {
        size = (size_t)strtoul(arg, NULL, 10);
        snprintf(name, sizeof(name), "clip.h264");
    } else {
        const char *colon = strrchr(arg, ':');
        if (!colon) return false;
        size_t nl = (size_t)(colon - arg);
        if (nl >= sizeof(name)) return false;
        memcpy(name, arg, nl);
        name[nl] = '\0';
        size = (size_t)strtoul(colon + 1, NULL, 10);
    }
    if (!name_ok(name) || size == 0) return false;
    if (!video && !has_slide_ext(name)) return false;
    if (!video && slides_bytes() + size > SLIDES_BUDGET) {
        printf("@slideshow error budget\n");
        fflush(stdout);
        return true;
    }
    if (video && size > 1500000) {
        printf("@video error too-large\n");
        fflush(stdout);
        return true;
    }
    ensure_dirs();
    if (s_ingest_fp) {
        fclose(s_ingest_fp);
        s_ingest_fp = NULL;
    }
    snprintf(s_ingest_final, sizeof(s_ingest_final), "%s/%s", video ? VIDEO_DIR : SLIDES_DIR, name);
    snprintf(s_ingest_path, sizeof(s_ingest_path), "%s.part", s_ingest_final);
    s_ingest_fp = fopen(s_ingest_path, "wb");
    if (!s_ingest_fp) return false;
    s_ingest_expect = size;
    s_ingest_got = 0;
    s_ingest_video = video;
    printf("@%s begin ok size=%u\n", video ? "video" : "slideshow", (unsigned)size);
    fflush(stdout);
    return true;
}

static bool ingest_chunk(const char *arg, bool video)
{
    if (!s_ingest_fp || s_ingest_video != video) return false;
    const char *colon = strchr(arg, ':');
    if (!colon) return false;
    size_t offset = (size_t)strtoul(arg, NULL, 10);
    const char *b64 = colon + 1;
    uint8_t raw[600];
    size_t olen = 0;
    if (mbedtls_base64_decode(raw, sizeof(raw), &olen, (const unsigned char *)b64, strlen(b64)) != 0) {
        return false;
    }
    if (offset != s_ingest_got) {
        printf("@%s error offset want=%u got=%u\n", video ? "video" : "slideshow",
               (unsigned)s_ingest_got, (unsigned)offset);
        fflush(stdout);
        return true;
    }
    if (fwrite(raw, 1, olen, s_ingest_fp) != olen) return false;
    s_ingest_got += olen;
    return true;
}

static bool ingest_commit(bool video)
{
    if (!s_ingest_fp || s_ingest_video != video) return false;
    fclose(s_ingest_fp);
    s_ingest_fp = NULL;
    if (s_ingest_got != s_ingest_expect) {
        printf("@%s error size want=%u got=%u\n", video ? "video" : "slideshow",
               (unsigned)s_ingest_expect, (unsigned)s_ingest_got);
        fflush(stdout);
        unlink(s_ingest_path);
        return true;
    }
    rename(s_ingest_path, s_ingest_final);
    if (!video) s_slides_dirty = true;
    printf("@%s commit ok size=%u\n", video ? "video" : "slideshow", (unsigned)s_ingest_got);
    fflush(stdout);
    return true;
}

bool muse_extra_console(const char *line)
{
    if (!s_lock) return false;   /* UI not built yet */
    if (!strncmp(line, "slideshow.begin=", 16)) return ingest_begin(line + 16, false);
    if (!strncmp(line, "slideshow.chunk=", 16)) return ingest_chunk(line + 16, false);
    if (!strcmp(line, "slideshow.commit")) return ingest_commit(false);
    if (!strncmp(line, "video.begin=", 12)) return ingest_begin(line + 12, true);
    if (!strncmp(line, "video.chunk=", 12)) return ingest_chunk(line + 12, true);
    if (!strcmp(line, "video.commit")) return ingest_commit(true);
    if (!strncmp(line, "slideshow.url=", 14)) {
        nvs_handle_t h;
        if (nvs_open("extra", NVS_READWRITE, &h) == ESP_OK) {
            nvs_set_str(h, "pull_url", line + 14);
            nvs_commit(h);
            nvs_close(h);
            printf("@slideshow url ok\n");
        } else {
            printf("@slideshow url error\n");
        }
        fflush(stdout);
        return true;
    }
    if (!strcmp(line, "slideshow.pull")) {
        s_pull_req = true;
        printf("@slideshow pull queued\n");
        fflush(stdout);
        return true;
    }
    if (!strncmp(line, "slideshow.delete=", 17)) {
        const char *name = line + 17;
        if (name_ok(name)) {
            char path[128];
            snprintf(path, sizeof(path), "%s/%s", SLIDES_DIR, name);
            unlink(path);
            s_slides_dirty = true;
            printf("@slideshow delete ok\n");
        } else {
            printf("@slideshow delete error\n");
        }
        fflush(stdout);
        return true;
    }
    if (!strcmp(line, "slideshow.list")) {
        slides_rescan();
        printf("@slideshow list count=%d bytes=%u\n", s_slide_count, (unsigned)slides_bytes());
        xSemaphoreTake(s_lock, portMAX_DELAY);
        for (int i = 0; i < s_slide_count; i++) printf("@slideshow file %s\n", s_slide_names[i]);
        xSemaphoreGive(s_lock);
        fflush(stdout);
        return true;
    }
    if (!strcmp(line, "slideshow.test")) {
        /* Decode the first stored slide into a scratch buffer. */
        slides_rescan();
        if (s_slide_count == 0) {
            printf("@slideshow test none\n");
            fflush(stdout);
        } else {
            char name[64];
            xSemaphoreTake(s_lock, portMAX_DELAY);
            snprintf(name, sizeof(name), "%s", s_slide_names[0]);
            xSemaphoreGive(s_lock);
            slideshow_test_one(name);
        }
        return true;
    }
    if (!strncmp(line, "slideshow.test=", 15)) {
        /* PORT4: decode a named slide (GIF or JPEG) as above. */
        const char *name = line + 15;
        if (name_ok(name)) {
            slideshow_test_one(name);
        } else {
            printf("@slideshow test error\n");
            fflush(stdout);
        }
        return true;
    }
    if (!strcmp(line, "notes.dump")) {
        /* Raw bytes of the persisted history, for UTF-8 validation. */
        FILE *f = fopen(NOTES_FILE, "rb");
        if (!f) {
            printf("@notes dump nofile\n");
        } else {
            char chunk[512];
            size_t n;
            printf("@notes dump begin\n");
            while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0) {
                fwrite(chunk, 1, n, stdout);
            }
            fclose(f);
            printf("\n@notes dump end\n");
        }
        fflush(stdout);
        return true;
    }
    if (!strncmp(line, "mp3.begin=", 10)) return mp3_ingest_begin(line + 10);
    if (!strncmp(line, "mp3.chunk=", 10)) return mp3_ingest_chunk(line + 10);
    if (!strcmp(line, "mp3.commit")) return mp3_ingest_commit();
    if (!strcmp(line, "mp3.list")) {
        mp3_rescan();
        printf("@mp3 list count=%d bytes=%u\n", s_mp3_count, (unsigned)mp3_bytes());
        xSemaphoreTake(s_lock, portMAX_DELAY);
        for (int i = 0; i < s_mp3_count; i++) printf("@mp3 file %s\n", s_mp3_names[i]);
        xSemaphoreGive(s_lock);
        fflush(stdout);
        return true;
    }
    if (!strncmp(line, "mp3.delete=", 11)) {
        const char *name = line + 11;
        if (mp3_name_ok(name)) {
            char cur[96];
            xSemaphoreTake(s_lock, portMAX_DELAY);
            snprintf(cur, sizeof(cur), "%s", s_mp3_current);
            xSemaphoreGive(s_lock);
            if (s_mp3_playing && !strcmp(cur, name)) mp3_stop();
            char path[192];
            snprintf(path, sizeof(path), "%s/%s", MP3_DIR, name);
            unlink(path);
            s_mp3_dirty = true;
            printf("@mp3 delete ok\n");
        } else {
            printf("@mp3 delete error\n");
        }
        fflush(stdout);
        return true;
    }
    if (!strncmp(line, "mp3.play=", 9)) {
        const char *name = line + 9;
        bool found = false;
        if (mp3_name_ok(name)) {
            mp3_rescan();
            xSemaphoreTake(s_lock, portMAX_DELAY);
            for (int i = 0; i < s_mp3_count; i++) {
                if (!strcmp(s_mp3_names[i], name)) found = true;
            }
            xSemaphoreGive(s_lock);
        }
        if (found) {
            mp3_play(name);
            printf("@mp3 play ok %s\n", name);
        } else {
            printf("@mp3 play error not-found\n");
        }
        fflush(stdout);
        return true;
    }
    if (!strcmp(line, "mp3.stop")) {
        mp3_stop();
        printf("@mp3 stop ok\n");
        fflush(stdout);
        return true;
    }
    if (!strcmp(line, "mp3.status")) {
        char cur[96];
        xSemaphoreTake(s_lock, portMAX_DELAY);
        snprintf(cur, sizeof(cur), "%s", s_mp3_current);
        xSemaphoreGive(s_lock);
        printf("@mp3 {\"count\":%d,\"playing\":%s,\"current\":\"%s\",\"pos_ms\":%u,\"total_ms\":%u}\n",
               s_mp3_count, s_mp3_playing ? "true" : "false", cur,
               (unsigned)s_mp3_pos_ms, (unsigned)s_mp3_total_ms);
        fflush(stdout);
        return true;
    }
    if (!strcmp(line, "pomodoro.start")) {
        s_pomo_cmd = 1;
        printf("@pomodoro start queued\n");
        fflush(stdout);
        return true;
    }
    if (!strcmp(line, "pomodoro.stop")) {
        s_pomo_cmd = 2;
        printf("@pomodoro stop queued\n");
        fflush(stdout);
        return true;
    }
    if (!strncmp(line, "pomodoro.debug_remain=", 22)) {
        s_pomo_debug_remain = atoi(line + 22);
        printf("@pomodoro debug_remain %d\n", s_pomo_debug_remain);
        fflush(stdout);
        return true;
    }
    if (!strcmp(line, "extra.status")) {
        int hh = -1, mm = -1;
        bool tv = muse_extra_local_time(&hh, &mm);
        const char *pomo_st = s_pomo_phase == POMO_IDLE ? "idle"
                            : s_pomo_paused ? "paused"
                            : s_pomo_phase == POMO_WORK ? "work" : "break";
        unsigned pomo_rem = s_pomo_phase == POMO_IDLE ? 0
                            : (unsigned)((s_pomo_remain_ms + 999) / 1000);
        const char *pack = muse_settings_pixel_art();
        bool saki_win = pack && strcmp(pack, "Saki") == 0;
        printf("@extra {\"time_valid\":%s,\"time\":\"%02d:%02d\",\"pack\":\"%s\",\"sleepy\":%.1f,\"sleep_window\":\"%s\",\"wx_temp\":%d,\"wx\":\"%s\","
               "\"slides\":%d,\"notes\":%d,\"video_playing\":%s,\"mp3\":%d,\"mp3_playing\":%s,"
               "\"face_frames\":%u,\"arena_free\":%u,\"arena_largest\":%u,"
               "\"pomodoro\":\"%s\",\"pomodoro_remain\":%u,\"pomodoro_sets\":%d}\n",
               tv ? "true" : "false", hh, mm, pack ? pack : "",
               (double)muse_extra_sleepy(), saki_win ? "20-04" : "23-06",
               s_wx_temp, s_wx_text, s_slide_count,
               s_notes_count, s_video_playing ? "true" : "false", s_mp3_count,
               s_mp3_playing ? "true" : "false", muse_pixel_frame_count(),
               (unsigned)muse_bigpool_free_total(), (unsigned)muse_bigpool_largest(),
               pomo_st, pomo_rem, s_pomo_sets_done);
        fflush(stdout);
        return true;
    }
    return false;
}
