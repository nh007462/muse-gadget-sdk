/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/* muse_gif.c — see muse_gif.h. Written for this component (the GIF
 * format per the CompuServe GIF89a spec); the LZW decoder follows the
 * spec's appendix. Pixel output is composited directly into the
 * caller's single canvas: no frame buffer of its own, and the only
 * heap state is the LZW dictionary (~16 KB in PSRAM), freed at close.
 *
 * Disposal mode 3 (restore to the pre-frame canvas) is the one mode
 * not implemented as specified: it would need the frame rect's prior
 * pixels saved aside — a second, rect-sized canvas — so it falls
 * back to mode 1 (leave). Modes 0/1/2 are exact; mode 2 restores to
 * the GIF background colour, which muse_gif_reset() paints over the
 * logical screen at the start of every pass. */

#include "muse_gif.h"

#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"

#define GIF_MAX_CODE 4096

struct muse_gif {
    const uint8_t *data;
    size_t len;
    size_t pos;          /* cursor of the decode walk */
    size_t first_block;  /* offset just past the header + GCT */
    int w, h;            /* logical screen */
    int gct_n;           /* colours in the global table (0 = none) */
    uint16_t pal_gct[256];
    uint16_t bg565;
    int frames;          /* image frames found by the pre-scan */
    int loop_count;      /* NETSCAPE2.0: -1 none, 0 forever, >0 repeats */
    /* Previous frame of the current pass, for disposal. */
    int prev_x, prev_y, prev_w, prev_h;
    uint8_t prev_disposal;
    bool prev_valid;
    /* LZW working state (allocated at open, freed at close). */
    uint16_t *lzw_prefix;   /* GIF_MAX_CODE entries */
    uint8_t *lzw_suffix;    /* GIF_MAX_CODE entries */
    uint8_t *lzw_stack;     /* GIF_MAX_CODE entries */
};

static uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    /* Plain RGB565 values — the same convention as the slideshow's
     * JPEG path (LVGL swaps to the display format on blit). */
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

static int rd16(const uint8_t *p) { return p[0] | (p[1] << 8); }

static void build_pal(uint16_t *pal, const uint8_t *rgb, int n)
{
    for (int i = 0; i < n; i++) {
        pal[i] = rgb565(rgb[3 * i], rgb[3 * i + 1], rgb[3 * i + 2]);
    }
}

/* Skip a sub-block chain at the cursor. False on truncation. */
static bool skip_sub_blocks(muse_gif_t *g)
{
    for (;;) {
        if (g->pos >= g->len) return false;
        uint8_t n = g->data[g->pos++];
        if (n == 0) return true;
        if (g->pos + n > g->len) return false;
        g->pos += n;
    }
}

static void fill_rect(uint16_t *canvas, int cw, int ch, int x, int y, int w, int h,
                      uint16_t px)
{
    for (int row = 0; row < h; row++) {
        int dy = y + row;
        if (dy < 0 || dy >= ch) continue;
        for (int col = 0; col < w; col++) {
            int dx = x + col;
            if (dx < 0 || dx >= cw) continue;
            canvas[dy * cw + dx] = px;
        }
    }
}

/* ---- Pre-scan: count frames, read the NETSCAPE2.0 loop count ---- */
static bool scan(muse_gif_t *g)
{
    size_t pos = g->first_block;
    g->frames = 0;
    g->loop_count = -1;
    while (pos < g->len) {
        uint8_t intro = g->data[pos++];
        if (intro == 0x3B) break;   /* trailer */
        if (intro == 0x21) {        /* extension */
            if (pos >= g->len) return false;
            uint8_t label = g->data[pos++];
            if (label == 0xFF) {    /* application extension */
                /* First sub-block: 11-byte identifier; a NETSCAPE2.0
                 * block's second sub-block is {3, 0x01, lo, hi}. */
                size_t save = pos;
                bool netscape = false;
                if (pos < g->len) {
                    uint8_t n = g->data[pos];
                    if (n == 11 && pos + 1 + 11 <= g->len &&
                        memcmp(g->data + pos + 1, "NETSCAPE2.0", 11) == 0) {
                        netscape = true;
                    }
                }
                g->pos = pos;
                if (!skip_sub_blocks(g)) return false;
                if (netscape && g->loop_count < 0) {
                    /* Re-walk the two sub-blocks from the saved spot. */
                    size_t p = save;
                    if (p < g->len) {
                        uint8_t n1 = g->data[p++];
                        p += n1;
                        if (p < g->len) {
                            uint8_t n2 = g->data[p++];
                            if (n2 == 3 && p + 3 <= g->len && g->data[p] == 0x01) {
                                g->loop_count = g->data[p + 1] | (g->data[p + 2] << 8);
                            }
                        }
                    }
                }
                pos = g->pos;
                continue;
            }
            g->pos = pos;
            if (!skip_sub_blocks(g)) return false;
            pos = g->pos;
            continue;
        }
        if (intro == 0x2C) {        /* image descriptor */
            if (pos + 9 > g->len) return false;
            uint8_t packed = g->data[pos + 8];
            pos += 9;
            if (packed & 0x80) {    /* local colour table */
                size_t bytes = 3u * (1u << ((packed & 7) + 1));
                if (pos + bytes > g->len) return false;
                pos += bytes;
            }
            if (pos >= g->len) return false;
            pos++;                  /* LZW minimum code size */
            g->pos = pos;
            if (!skip_sub_blocks(g)) return false;
            pos = g->pos;
            g->frames++;
            continue;
        }
        return false;               /* unknown block: cannot resync */
    }
    g->pos = g->first_block;
    return g->frames > 0;
}

muse_gif_t *muse_gif_open(const uint8_t *data, size_t len)
{
    if (!data || len < 14) return NULL;
    if (memcmp(data, "GIF8", 4) != 0 || (data[4] != '7' && data[4] != '9') ||
        data[5] != 'a') {
        return NULL;
    }
    muse_gif_t *g = heap_caps_calloc(1, sizeof(*g), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g) return NULL;
    g->lzw_prefix = heap_caps_malloc(GIF_MAX_CODE * sizeof(uint16_t),
                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    g->lzw_suffix = heap_caps_malloc(GIF_MAX_CODE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    g->lzw_stack = heap_caps_malloc(GIF_MAX_CODE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g->lzw_prefix || !g->lzw_suffix || !g->lzw_stack) {
        muse_gif_close(g);
        return NULL;
    }
    g->data = data;
    g->len = len;
    g->w = rd16(data + 6);
    g->h = rd16(data + 8);
    uint8_t packed = data[10];
    uint8_t bg_index = data[11];
    size_t pos = 13;
    g->gct_n = 0;
    if (packed & 0x80) {
        g->gct_n = 1 << ((packed & 7) + 1);
        if (pos + 3u * (size_t)g->gct_n > len) {
            muse_gif_close(g);
            return NULL;
        }
        build_pal(g->pal_gct, data + pos, g->gct_n);
        pos += 3u * (size_t)g->gct_n;
    }
    g->bg565 = (g->gct_n > 0 && bg_index < g->gct_n) ? g->pal_gct[bg_index] : 0;
    g->first_block = pos;
    g->pos = pos;
    if (g->w <= 0 || g->h <= 0 || !scan(g)) {
        muse_gif_close(g);
        return NULL;
    }
    return g;
}

void muse_gif_close(muse_gif_t *g)
{
    if (!g) return;
    heap_caps_free(g->lzw_prefix);
    heap_caps_free(g->lzw_suffix);
    heap_caps_free(g->lzw_stack);
    heap_caps_free(g);
}

int muse_gif_width(const muse_gif_t *g) { return g->w; }
int muse_gif_height(const muse_gif_t *g) { return g->h; }
int muse_gif_frames(const muse_gif_t *g) { return g->frames; }
int muse_gif_loop_count(const muse_gif_t *g) { return g->loop_count; }
uint16_t muse_gif_bg_rgb565(const muse_gif_t *g) { return g->bg565; }

void muse_gif_reset(muse_gif_t *g, uint16_t *canvas, int cw, int ch, int ox, int oy)
{
    g->pos = g->first_block;
    g->prev_valid = false;
    fill_rect(canvas, cw, ch, ox, oy, g->w, g->h, g->bg565);
}

/* ---- LZW ---- */

/* Bit reader over the image data's sub-block chain. */
typedef struct {
    const uint8_t *data;
    size_t len;
    size_t pos;
    size_t block_left;   /* bytes unread in the current sub-block */
    uint32_t acc;
    int acc_bits;
} bitread_t;

static int br_byte(bitread_t *b)
{
    if (b->block_left == 0) {
        if (b->pos >= b->len) return -1;
        uint8_t n = b->data[b->pos++];
        if (n == 0) return -1;   /* chain terminator: no more data */
        b->block_left = n;
    }
    if (b->pos >= b->len) return -1;
    b->block_left--;
    return b->data[b->pos++];
}

static int br_code(bitread_t *b, int size)
{
    while (b->acc_bits < size) {
        int byte = br_byte(b);
        if (byte < 0) return -1;
        b->acc |= (uint32_t)byte << b->acc_bits;
        b->acc_bits += 8;
    }
    int code = (int)(b->acc & ((1u << size) - 1u));
    b->acc >>= size;
    b->acc_bits -= size;
    return code;
}

/* After the pixel data: land the main cursor just past the sub-block
 * chain (the bits already pulled into the accumulator count as read). */
static void br_finish(muse_gif_t *g, const bitread_t *b)
{
    size_t pos = b->pos + b->block_left;
    for (;;) {
        if (pos >= g->len) {
            g->pos = g->len;
            return;
        }
        uint8_t n = g->data[pos++];
        if (n == 0) break;
        if (pos + n > g->len) {
            g->pos = g->len;
            return;
        }
        pos += n;
    }
    g->pos = pos;
}

/* Interlaced row order: passes at rows 0/8, 4/8, 2/4, 1/2. */
static int interlaced_row(int r, int h)
{
    int c0 = (h + 7) / 8;
    if (r < c0) return r * 8;
    r -= c0;
    int c1 = h > 4 ? (h - 4 + 7) / 8 : 0;
    if (r < c1) return 4 + r * 8;
    r -= c1;
    int c2 = h > 2 ? (h - 2 + 3) / 4 : 0;
    if (r < c2) return 2 + r * 4;
    r -= c2;
    return 1 + r * 2;
}

typedef struct {
    int fx, fy, fw, fh;
    bool interlace;
    const uint16_t *pal;
    int trans_index;   /* -1 = no transparency */
    long npix;         /* pixels emitted so far */
    uint16_t *canvas;
    int cw, ch, ox, oy;
} frame_ctx_t;

static void emit(muse_gif_t *g, frame_ctx_t *fc, uint8_t idx)
{
    (void)g;
    long n = fc->npix++;
    if (n >= (long)fc->fw * fc->fh) return;
    if (fc->trans_index >= 0 && idx == fc->trans_index) return;
    int row = (int)(n / fc->fw);
    int col = (int)(n % fc->fw);
    int y = fc->interlace ? interlaced_row(row, fc->fh) : row;
    int dx = fc->ox + fc->fx + col;
    int dy = fc->oy + fc->fy + y;
    if (dx < 0 || dx >= fc->cw || dy < 0 || dy >= fc->ch) return;
    fc->canvas[dy * fc->cw + dx] = fc->pal[idx];
}

/* Decode one image's LZW stream into the canvas. Consumes the whole
 * sub-block chain (g->pos lands on the next block). Returns false on
 * a corrupt stream (whatever was emitted stays on the canvas). */
static bool lzw_decode(muse_gif_t *g, frame_ctx_t *fc, int min_code)
{
    const int clear = 1 << min_code;
    const int eoi = clear + 1;
    int code_size = min_code + 1;
    int next = eoi + 1;
    int old = -1;
    uint8_t first_char = 0;
    bitread_t br = { .data = g->data, .len = g->len, .pos = g->pos };
    const long total = (long)fc->fw * fc->fh;
    bool ok = true;
    for (;;) {
        int code = br_code(&br, code_size);
        if (code < 0) {
            ok = false;
            break;
        }
        if (code == clear) {
            code_size = min_code + 1;
            next = eoi + 1;
            old = -1;
            continue;
        }
        if (code == eoi) break;
        if (old < 0) {
            if (code >= clear) {   /* first code must be a literal */
                ok = false;
                break;
            }
            emit(g, fc, (uint8_t)code);
            first_char = (uint8_t)code;
            old = code;
            continue;
        }
        int incode = code;
        int sp = 0;
        if (code > next) {   /* beyond the dictionary: corrupt */
            ok = false;
            break;
        }
        if (code == next) {   /* KwKwK: string is old's + its first char */
            g->lzw_stack[sp++] = first_char;
            code = old;
        }
        while (code > eoi) {
            if (sp >= GIF_MAX_CODE) {
                ok = false;
                break;
            }
            g->lzw_stack[sp++] = g->lzw_suffix[code];
            code = g->lzw_prefix[code];
        }
        if (!ok) break;
        if (code >= clear) {   /* chain did not end on a literal */
            ok = false;
            break;
        }
        first_char = (uint8_t)code;
        g->lzw_stack[sp++] = (uint8_t)code;
        while (sp > 0) {
            emit(g, fc, g->lzw_stack[--sp]);
        }
        if (fc->npix >= total) break;
        if (next < GIF_MAX_CODE) {
            g->lzw_prefix[next] = (uint16_t)old;
            g->lzw_suffix[next] = first_char;
            next++;
            if (next == (1 << code_size) && code_size < 12) code_size++;
        }
        old = incode;
    }
    br_finish(g, &br);
    return ok;
}

int muse_gif_next(muse_gif_t *g, uint16_t *canvas, int cw, int ch, int ox, int oy)
{
    /* The previous frame's disposal, applied as this frame starts. */
    if (g->prev_valid && g->prev_disposal == 2) {
        fill_rect(canvas, cw, ch, ox + g->prev_x, oy + g->prev_y,
                  g->prev_w, g->prev_h, g->bg565);
    }
    g->prev_valid = false;

    int delay_cs = 0, disposal = 0, trans_index = -1;
    for (;;) {
        if (g->pos >= g->len) return -1;
        uint8_t intro = g->data[g->pos++];
        if (intro == 0x3B) return -1;   /* trailer */
        if (intro == 0x21) {            /* extension */
            if (g->pos >= g->len) return -1;
            uint8_t label = g->data[g->pos++];
            if (label == 0xF9) {        /* graphic control */
                if (g->pos + 6 <= g->len && g->data[g->pos] == 4) {
                    uint8_t packed = g->data[g->pos + 1];
                    delay_cs = g->data[g->pos + 2] | (g->data[g->pos + 3] << 8);
                    disposal = (packed >> 2) & 7;
                    trans_index = (packed & 1) ? g->data[g->pos + 4] : -1;
                    g->pos += 6;   /* size, 4 payload bytes, terminator */
                } else if (!skip_sub_blocks(g)) {
                    return -1;
                }
            } else if (!skip_sub_blocks(g)) {
                return -1;
            }
            continue;
        }
        if (intro != 0x2C) return -1;   /* unknown block: cannot resync */
        if (g->pos + 9 > g->len) return -1;
        frame_ctx_t fc = { 0 };
        fc.fx = rd16(g->data + g->pos);
        fc.fy = rd16(g->data + g->pos + 2);
        fc.fw = rd16(g->data + g->pos + 4);
        fc.fh = rd16(g->data + g->pos + 6);
        uint8_t packed = g->data[g->pos + 8];
        g->pos += 9;
        fc.interlace = (packed & 0x40) != 0;
        fc.pal = g->pal_gct;
        int pal_n = g->gct_n;
        uint16_t lct[256];
        if (packed & 0x80) {
            int n = 1 << ((packed & 7) + 1);
            if (g->pos + 3u * (size_t)n > g->len) return -1;
            build_pal(lct, g->data + g->pos, n);
            g->pos += 3u * (size_t)n;
            fc.pal = lct;
            pal_n = n;
        }
        if (g->pos >= g->len) return -1;
        int min_code = g->data[g->pos++];
        int delay_ms = delay_cs * 10;
        if (delay_ms < 20) delay_ms = 20;   /* browser-style tiny-delay clamp */
        if (fc.fw <= 0 || fc.fh <= 0 || pal_n == 0 || min_code < 2 || min_code > 8) {
            /* An unusable frame still owns a data chain: skip it and
             * let the frame count as shown for its delay. */
            if (!skip_sub_blocks(g)) return -1;
            g->prev_valid = false;
            return delay_ms;
        }
        fc.trans_index = trans_index;
        fc.canvas = canvas;
        fc.cw = cw;
        fc.ch = ch;
        fc.ox = ox;
        fc.oy = oy;
        lzw_decode(g, &fc, min_code);
        g->prev_x = fc.fx;
        g->prev_y = fc.fy;
        g->prev_w = fc.fw;
        g->prev_h = fc.fh;
        g->prev_disposal = (uint8_t)disposal;
        g->prev_valid = true;
        return delay_ms;
    }
}
