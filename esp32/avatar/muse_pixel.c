// Copyright (c) Meta Platforms, Inc. and affiliates.

/*
 * Tema, the Muse of this board, as 128x128 pixel art.
 *
 * Shape: a chibi plush figure that is almost all head. A wide slate-teal
 * bob makes up the top ~80% of her height: a broad, flattish crown with
 * two small whorl bumps, sides that fall nearly straight, and a pointed
 * flick kicking OUT on both sides at cheek level (her widest point, ~55%
 * of the way down). Two pointed strands hang in front of her shoulders,
 * and the back hair ends in dark pointed flaps. A zigzag fringe with one
 * long point right of centre cuts into a wide pale face. Below the chin
 * is a small stub of a body, about half the hair's width: a beige jacket
 * over a navy top with a white collar and a thin chain belt, black
 * shorts and small dark boots.
 *
 * Colours: slate-teal hair (#7b9b9c) with a deep teal outline, pale
 * peach skin, pink blush, a tiny orange mouth. Her eyes are the
 * giveaway: huge upright ovals, black above and pale green below, one
 * white shine, a thick upper lash with a flick at the outer corner, thin
 * brows.
 *
 * Personality: deadpan and sharp-tongued on the surface, earnest
 * underneath. The resting mouth is a tiny flat line; only the pet
 * reaction (^^ eyes, a grin, floating hearts) lets the softer side show.
 *
 * The outline of the hair, the face and the body comes from polygons
 * traced from her reference artwork (in 1/8 grid px), rasterised every
 * frame through a small deformation (breathing, squash, lean, bob, hop),
 * so the silhouette stays hers while she moves.
 */

#include "muse_pixel.h"
#include "muse_speaking.h"

/* ==== PIXEL-ART PATCH: optional generated art (tools/convert.py) ====
 * When muse_pixel_art.h sits next to this file, the base composition and
 * the eye / mouth / cheek stamps come from the art PNGs instead of the
 * built-in polygons and tables. All state logic is unchanged; without the
 * header this file renders exactly as before. */
#if defined(__has_include) && __has_include("muse_pixel_art.h")
#include "muse_pixel_art.h"
#define MUSE_PIXEL_HAVE_ART 1
#endif

/* ==== PIXEL-ART PATCH: grid geometry (tools/convert.py, non-128 grids) ====
 * A header generated for a non-128 grid carries ART_GRID_W/H and scaled
 * placement constants. When present, the art path and the stamp placement
 * use them; the grid must match the compile-time MUSE_PX_W/H. */
#if defined(MUSE_PIXEL_HAVE_ART) && defined(ART_GRID_W)
#define MUSE_PIXEL_ART_GEOMETRY 1
#if ART_GRID_W != MUSE_PX_W || ART_GRID_H != MUSE_PX_H
#error "muse_pixel_art.h was generated for a different grid than MUSE_PX_W/H"
#endif
#endif

/* ==== MULTI-ART: switchable art packs ====
 * What the renderer draws with is an art pack (muse_pixel_artpack.h):
 * the generated header's set, any packs an aggregator header registers,
 * or the Built-in tables further down. Switching is a pointer swap; the
 * animation state machine never notices. */
#include "muse_pixel_artpack.h"
#if defined(MUSE_PIXEL_PACK_BLOBS)
/* CONFIG_MUSE_PIXEL_PACK_BLOBS (2026-12-14): the registry's packs are
 * compressed blobs in the `packs` partition, not rodata (which runs from
 * PSRAM here). tools/muse/pack_build.py generates this header from the same
 * muse_pixel_artpacks.h + muse_pixel_art_*.h; only the active pack is
 * decoded, once, at switch (muse_pixel_packs.c). */
#include "muse_pixel_packs.h"
#include "muse_pixel_packs_meta.h"
#define MUSE_PIXEL_HAVE_ARTPACKS 1
#elif defined(__has_include) && __has_include("muse_pixel_artpacks.h")
#include "muse_pixel_artpacks.h"
#define MUSE_PIXEL_HAVE_ARTPACKS 1
#endif

/* Round 16: the pristine upstream stock renderer (Built-in). */
#include "muse_pixel_stock.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define W MUSE_PX_W
#define H MUSE_PX_H
#define TAU 6.2831853f

/* ---------------------------------------------------------------------------
 * Palette
 * ------------------------------------------------------------------------- */

enum {
    C_BG = 0,
    C_OUT,       /* outline */
    C_OUT2,      /* inner hair lines, where the hair meets the face */
    C_BD,        /* hair dark */
    C_BM,        /* hair mid */
    C_BL,        /* hair light */
    C_BH,        /* hair highlight */
    C_RIM,       /* state-tinted rim light */
    C_SKIND,     /* face shade */
    C_SKIN,
    C_BELT,      /* light blue: zip and belt chain */
    C_IRIS,      /* eye, black upper half; shorts, boots */
    C_IRIS2,     /* eye, pale green lower half */
    C_SHINE,
    C_BROW,
    C_BLUSH,
    C_MOUTH,
    C_TONGUE,
    C_G0,        /* state glow ramp, bright ... */
    C_G1,
    C_G2,
    C_G3,        /* ... deep */
    C_AURA1,
    C_AURA2,
    C_SPK,
    C_ACC,
    C_SHADOW,
    C_HEART,
    C_WHITE,
    C_COAT,      /* jacket */
    C_COATD,     /* jacket shade */
    C_DRESS,     /* navy top */
    C_COUNT,
};

typedef struct {
    float r, g, b;
} rgb_t;

/* Per-mode glow ramp (bright -> deep) and accent. */
typedef struct {
    uint32_t f[4];
    uint32_t acc;
} scheme_t;

static const scheme_t SCHEMES[MUSE_MODE_COUNT] = {
    [MUSE_MODE_BOOT]      = { { 0xffffff, 0xcfe0ff, 0x8fa8ff, 0x5a5fe0 }, 0xa9c0ff },
    [MUSE_MODE_IDLE]      = { { 0xf4e8ff, 0xc7a4ff, 0x9a6bff, 0x5b3fd9 }, 0xa77dff },
    [MUSE_MODE_LISTENING] = { { 0xe8faff, 0x8fdcff, 0x3fa2ff, 0x2a5bd7 }, 0x5cb8ff },
    [MUSE_MODE_THINKING]  = { { 0xffe6ff, 0xff9cf0, 0xd35bff, 0x7a2bd9 }, 0xe07bff },
    [MUSE_MODE_SPEAKING]  = { { 0xeafff4, 0x9ff5cf, 0x3fd9a0, 0x1f9a7a }, 0x6ff0bf },
    [MUSE_MODE_ERROR]     = { { 0xffd6d6, 0xff6b6b, 0xc7304a, 0x6b1a3a }, 0xff5c5c },
    [MUSE_MODE_OFF]       = { { 0xd8d4ff, 0x8f86d9, 0x5a4fb0, 0x2e2870 }, 0x7c72d0 },
};

/* THINKING while Muse works on a call (pose->working): warm and busy. */
static const scheme_t WORKING_SCHEME = { { 0xfff4dc, 0xffcf7a, 0xffa23f, 0xc9651f }, 0xffb54d };

/* Slate-teal hair, a pale face, and the beige-and-navy outfit. */
static const uint32_t FIXED[C_COUNT] = {
    [C_BG] = 0x000000,
    [C_OUT] = 0x16525b,
    [C_OUT2] = 0x3e6c70,
    [C_BD] = 0x3b6567,
    [C_BM] = 0x7b9b9c,
    [C_BL] = 0x90afaf,
    [C_BH] = 0xa9c4c2,
    [C_SKIND] = 0xf4c6ae,
    [C_SKIN] = 0xfce2cd,
    [C_BELT] = 0x8ccbe6,
    [C_IRIS] = 0x221f25,
    [C_IRIS2] = 0xd2e394,
    [C_SHINE] = 0xffffff,
    [C_BROW] = 0x33464a,
    [C_BLUSH] = 0xf7b4c0,
    [C_MOUTH] = 0xec955a,
    [C_TONGUE] = 0xe86a7a,
    [C_SHADOW] = 0x16101f,
    [C_HEART] = 0xff4f8b,
    [C_WHITE] = 0xffffff,
    [C_COAT] = 0xded0c0,
    [C_COATD] = 0xbcab98,
    [C_DRESS] = 0x2f5574,
};

static rgb_t s_scheme[5];      /* live, blended: f0..f3, acc */
static bool s_scheme_init;
static uint32_t s_background;
void muse_pixel_set_background(uint32_t rgb)
{
    s_background = rgb & 0xffffff;
    muse_pixel_stock_set_background(rgb);
}
static uint16_t s_pal[C_COUNT];
static uint16_t s_pal_dim[C_COUNT];

static uint8_t s_fb[W * H];
static uint8_t s_mask[W * H];
static uint16_t s_fb565[W * H];
static bool s_use_rgb565;
static bool s_stock_frame;   /* the last frame was the stock renderer's (Built-in) */

static const uint8_t BAYER4[4][4] = {
    { 0, 8, 2, 10 },
    { 12, 4, 14, 6 },
    { 3, 11, 1, 9 },
    { 15, 7, 13, 5 },
};

/*
 * The per-pixel work is fixed point (Q12: ONE = 1.0), with a table for the
 * square root: chips without an FPU (ESP32-C6) emulate float in software.
 * Floats are used per frame, per row and per polygon edge only.
 */
#define Q 12
#define ONE (1 << Q)
#define QF(v) ((int32_t)((v) * ONE))
#define SQRT_LUT_N 1024                 /* indexed by x >> 2 */
static int16_t s_sqrt[SQRT_LUT_N + 1];

static void init_luts(void)
{
    for (int i = 0; i <= SQRT_LUT_N; i++) {
        s_sqrt[i] = (int16_t)(sqrtf((float)i / SQRT_LUT_N) * ONE);
    }
}

/* sqrt of x in [0, ONE] */
static inline int32_t sqrt_q(int32_t x)
{
    return s_sqrt[x >> 2];
}

static inline int32_t bayer_q(int x, int y)
{
    return BAYER4[y & 3][x & 3] * (ONE / 16) + ONE / 32;
}

static inline float bayer(int x, int y)
{
    return (BAYER4[y & 3][x & 3] + 0.5f) / 16.0f;
}

static inline rgb_t hex_rgb(uint32_t c)
{
    return (rgb_t){ (float)((c >> 16) & 0xff), (float)((c >> 8) & 0xff), (float)(c & 0xff) };
}

static inline rgb_t mix(rgb_t a, rgb_t b, float t)
{
    return (rgb_t){ a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t };
}

static inline rgb_t scale_rgb(rgb_t a, float k)
{
    return (rgb_t){ a.r * k, a.g * k, a.b * k };
}

static inline uint16_t to565(rgb_t c)
{
    int r = (int)(c.r + 0.5f), g = (int)(c.g + 0.5f), b = (int)(c.b + 0.5f);
    r = r < 0 ? 0 : (r > 255 ? 255 : r);
    g = g < 0 ? 0 : (g > 255 ? 255 : g);
    b = b < 0 ? 0 : (b > 255 ? 255 : b);
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

uint32_t muse_pixel_accent(muse_mode_t mode)
{
    return SCHEMES[mode < MUSE_MODE_COUNT ? mode : MUSE_MODE_IDLE].acc;
}

uint32_t muse_pixel_working_accent(void)
{
    return WORKING_SCHEME.acc;
}

static void update_palette(const scheme_t *target, float dt)
{
    rgb_t tgt[5];
    for (int i = 0; i < 4; i++) {
        tgt[i] = hex_rgb(target->f[i]);
    }
    tgt[4] = hex_rgb(target->acc);

    float k = s_scheme_init ? 1.0f - expf(-dt * 7.0f) : 1.0f;
    for (int i = 0; i < 5; i++) {
        s_scheme[i] = mix(s_scheme[i], tgt[i], k);
    }
    s_scheme_init = true;

    rgb_t pal[C_COUNT];
    for (int i = 0; i < C_COUNT; i++) {
        pal[i] = hex_rgb(FIXED[i]);
    }
    pal[C_BG] = hex_rgb(s_background);
    rgb_t acc = s_scheme[4];
    pal[C_G0] = s_scheme[0];
    pal[C_G1] = s_scheme[1];
    pal[C_G2] = s_scheme[2];
    pal[C_G3] = s_scheme[3];
    pal[C_ACC] = acc;
    pal[C_RIM] = mix(pal[C_BL], acc, 0.45f);
    pal[C_AURA1] = mix(pal[C_BG], acc, 0.16f);
    pal[C_AURA2] = mix(pal[C_BG], acc, 0.34f);
    pal[C_SPK] = mix(acc, pal[C_WHITE], 0.45f);

    for (int i = 0; i < C_COUNT; i++) {
        s_pal[i] = to565(pal[i]);
        /* The block edge shade gives the enlarged pixels a faint grid texture. */
        s_pal_dim[i] = i == C_BG ? s_pal[i] : to565(scale_rgb(pal[i], 0.72f));
    }
}

/* ---------------------------------------------------------------------------
 * Primitive helpers
 * ------------------------------------------------------------------------- */

static inline void px(int x, int y, uint8_t c)
{
    if ((unsigned)x < W && (unsigned)y < H) {
        s_fb[y * W + x] = c;
    }
}

static inline uint8_t get_px(int x, int y)
{
    if ((unsigned)x < W && (unsigned)y < H) {
        return s_fb[y * W + x];
    }
    return C_BG;
}

static inline uint8_t get_mask(int x, int y)
{
    if ((unsigned)x < W && (unsigned)y < H) {
        return s_mask[y * W + x];
    }
    return 0;
}

static inline void px565(int x, int y, uint16_t c)
{
    if ((unsigned)x < W && (unsigned)y < H) {
        s_fb565[y * W + x] = c;
    }
}

static inline uint16_t dim565(uint16_t c)
{
    if (c == s_pal[C_BG]) {
        return c;
    }
    uint32_t r = (((c >> 11) & 31) * 184) >> 8;
    uint32_t g = (((c >> 5) & 63) * 184) >> 8;
    uint32_t b = ((c & 31) * 184) >> 8;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

/* Upstream fast path (muse_pixel.h): the current cell's palette-resolved,
 * undimmed RGB565. The singing renderer keeps its own palette (s_pal) and
 * cell store (get_px), so the stock implementation applies verbatim. */
uint16_t muse_pixel_cell_rgb565(int x, int y)
{
    if (s_stock_frame) {
        return ((unsigned)x < W && (unsigned)y < H)
                   ? muse_pixel_stock_cell_rgb565(x >> 1, y >> 1)
                   : s_pal[C_BG];
    }
    if (s_use_rgb565) {
        return ((unsigned)x < W && (unsigned)y < H) ? s_fb565[y * W + x] : s_pal[C_BG];
    }
    return s_pal[get_px(x, y)];
}

static inline int iround(float v)
{
    return (int)floorf(v + 0.5f);
}

static inline float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline float fracf(float v)
{
    return v - floorf(v);
}

/* Cheap deterministic pseudo-random for idle behaviour. */
static uint32_t s_rng = 0x9e3779b9u;
static float frand(void)
{
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return (float)(s_rng & 0xffffff) / (float)0x1000000;
}

/* Draw a small bitmap given as rows of '.'/'#'/'o' characters. */
static void stamp(const char *const *rows, int nrows, int x0, int y0, uint8_t fill, uint8_t alt)
{
    for (int r = 0; r < nrows; r++) {
        for (int c = 0; rows[r][c]; c++) {
            char ch = rows[r][c];
            if (ch == '#') {
                px(x0 + c, y0 + r, fill);
            } else if (ch == 'o') {
                px(x0 + c, y0 + r, alt);
            }
        }
    }
}

/* ---------------------------------------------------------------------------
 * Idle behaviour: blinking and gaze
 * ------------------------------------------------------------------------- */

typedef struct {
    float next_blink;
    float blink_start;
    float next_gaze;
    float gx, gy;          /* current gaze, -1..1 */
    float tgx, tgy;        /* target gaze */
    float last_t;
} eyes_t;

static eyes_t s_eyes = { .next_blink = 1.5f, .blink_start = -10, .next_gaze = 1.0f };

static float eyes_update(const muse_pose_t *p, float dt)
{
    eyes_t *e = &s_eyes;

    if (p->t >= e->next_blink) {
        e->blink_start = p->t;
        /* Occasionally double-blink. */
        e->next_blink = p->t + (frand() < 0.2f ? 0.28f : 2.2f + frand() * 3.0f);
    }

    if (p->t >= e->next_gaze) {
        e->next_gaze = p->t + 1.2f + frand() * 2.4f;
        if (frand() < 0.35f) {
            e->tgx = 0;
            e->tgy = 0;
        } else {
            e->tgx = frand() * 2 - 1;
            e->tgy = (frand() * 2 - 1) * 0.6f;
        }
    }

    float tgx = e->tgx, tgy = e->tgy;
    if (p->mode == MUSE_MODE_THINKING && p->working > 0.5f) {
        /* Eyes down on the busy hands, scanning along. */
        tgx = 0.35f * sinf(p->mode_t * 2.1f);
        tgy = 0.45f;
    } else switch (p->mode) {
    case MUSE_MODE_LISTENING:
        tgx = 0;
        tgy = 0.1f;
        break;
    case MUSE_MODE_THINKING:
        tgx = 0.75f * sinf(p->mode_t * 1.3f) + 0.25f;
        tgy = -0.85f;
        break;
    case MUSE_MODE_SPEAKING:
        tgx *= 0.55f;
        tgy = 0;
        break;
    default:
        break;
    }
    float k = 1.0f - expf(-dt * 14.0f);
    e->gx += (tgx - e->gx) * k;
    e->gy += (tgy - e->gy) * k;

    /* Blink curve: 0 = open, 1 = shut. */
    float bt = (p->t - e->blink_start) / 0.16f;
    if (bt < 0 || bt > 1) {
        return 0;
    }
    return 1.0f - fabsf(bt * 2 - 1);
}

/* ---------------------------------------------------------------------------
 * Scene layers
 * ------------------------------------------------------------------------- */

static void draw_aura(float cx, float cy, float radius, float strength)
{
    int x0 = (int)(cx - radius - 1), x1 = (int)(cx + radius + 1);
    int y0 = (int)(cy - radius - 1), y1 = (int)(cy + radius + 1);
    /* Distances in 1/16 px; the root of d2 / r2 comes from the table. */
    int32_t cx16 = (int32_t)(cx * 16), r2 = (int32_t)(radius * radius * 256);
    int32_t to_idx = (int32_t)((float)SQRT_LUT_N * 65536 / r2);
    int32_t str = QF(strength);
    for (int y = y0; y <= y1; y++) {
        int32_t dy = (int32_t)((y + 0.5f - cy) * 1.1f * 16);
        int32_t dy2 = dy * dy;
        if (dy2 >= r2) {
            continue;
        }
        for (int x = x0; x <= x1; x++) {
            int32_t dx = x * 16 + 8 - cx16;
            int32_t d2 = dx * dx + dy2;
            if (d2 >= r2) {
                continue;
            }
            int32_t i = ((ONE - s_sqrt[(d2 * to_idx) >> 16]) * str) >> Q;
            int32_t b = bayer_q(x, y);
            if (i > QF(0.55f) + ((b * QF(0.35f)) >> Q)) {
                px(x, y, C_AURA2);
            } else if (i > (b * QF(0.9f)) >> Q) {
                px(x, y, C_AURA1);
            }
        }
    }
}

/* Expanding dotted rings (listening / speaking). */
static void draw_rings(float cx, float cy, float t, float level, float speed)
{
    for (int k = 0; k < 2; k++) {
        float ph = fracf(t * speed + k * 0.5f);
        float r = 44 + ph * 18;
        float fade = (1 - ph) * (0.35f + level);
        int n = (int)(r * 2.2f);
        for (int i = 0; i < n; i++) {
            float a = i * TAU / n;
            int x = iround(cx + cosf(a) * r);
            int y = iround(cy + sinf(a) * r * 0.92f);
            if (get_px(x, y) == C_BG || get_px(x, y) == C_AURA1) {
                if (bayer(x, y) < fade) {
                    px(x, y, fade > 0.6f ? C_ACC : C_AURA2);
                }
            }
        }
    }
}

static void draw_shadow(float cx, float y, float half_w)
{
    for (int row = 0; row < 3; row++) {
        float hw = half_w * (row == 1 ? 1.0f : 0.72f);
        for (int x = iround(cx - hw); x <= iround(cx + hw); x++) {
            float edge = fabsf(x + 0.5f - cx) / hw;
            if (bayer(x, (int)y + row) > edge * 0.8f) {
                px(x, (int)y + row, C_SHADOW);
            }
        }
    }
}

/* Stable per-position hash (0..65535) so hair strands don't shimmer as she moves. */
static inline int32_t hash16(int x, int y)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (int32_t)((h ^ (h >> 16)) & 0xffff);
}

/* ---------------------------------------------------------------------------
 * The figure
 *
 * Outlines traced from the reference, in 1/8 grid px relative to the top
 * centre of the figure (x: 0 = centre line, y: 0 = top of the hair). The
 * whole figure is FIG_H = 98 px tall and 76.5 px wide (w/h = 0.78), so on
 * the 128 stage it stands centred at x = 64 from y = 14 to its soles at
 * y = 112. The hair is widest (the cheek flicks, x = +-38) at y ~ 55, 57%
 * of the way down; below the chin (~72%) only the body stub (half the
 * hair's width) and the two front strands remain.
 * ------------------------------------------------------------------------- */

#define FIG_H 98.0f
#define FIG_HAIR_A 38.0f      /* hair half width at the flicks */

static const int16_t HAIR_PT[][2] = {
    { 40, 1 }, { 61, 2 }, { 82, 9 }, { 173, 72 }, { 223, 119 }, { 258, 170 }, { 278, 220 },
    { 291, 301 }, { 292, 388 }, { 306, 441 }, { 303, 449 }, { 285, 456 }, { 296, 480 },
    { 287, 486 }, { 257, 490 }, { 244, 517 }, { 241, 556 }, { 232, 580 }, { 209, 607 },
    { 178, 625 }, { 170, 622 }, { 171, 602 }, { 166, 598 }, { 135, 628 }, { 117, 631 },
    { 109, 610 }, { 96, 608 }, { 85, 599 }, { 88, 581 }, { 70, 540 }, { -90, 540 },
    { -106, 571 }, { -110, 574 }, { -120, 629 }, { -153, 624 }, { -182, 602 }, { -190, 614 },
    { -197, 615 }, { -220, 599 }, { -243, 570 }, { -250, 547 }, { -251, 506 }, { -257, 490 },
    { -295, 482 }, { -296, 476 }, { -285, 455 }, { -303, 449 }, { -306, 444 }, { -285, 361 },
    { -280, 259 }, { -258, 177 }, { -240, 138 }, { -212, 100 }, { -183, 68 }, { -149, 43 },
    { -63, 3 }, { -39, 2 }, { -3, 12 },
};

/* The face: wide and pale, cut at the top by the zigzag fringe (its long
 * point sits right of centre, at x ~ +1). Traced, then widened by one grid
 * px a side at the cheeks for a broader face. */
static const int16_t FACE_PT[][2] = {
    { -127, 228 }, { -122, 230 }, { -117, 255 }, { -102, 294 }, { -75, 330 }, { -48, 350 },
    { -38, 349 }, { -25, 341 }, { 2, 367 }, { 9, 370 }, { 28, 369 }, { 38, 363 }, { 58, 319 },
    { 79, 258 }, { 85, 261 }, { 86, 290 }, { 76, 331 }, { 79, 340 }, { 88, 346 }, { 97, 346 },
    { 105, 342 }, { 112, 329 }, { 134, 307 }, { 147, 282 }, { 152, 282 }, { 167, 313 },
    { 203, 357 }, { 207, 367 }, { 206, 403 }, { 200, 424 }, { 186, 463 }, { 168, 495 },
    /* the chin: a smooth arc (the raw trace was ragged here) */
    { 171, 506 }, { 165, 522 }, { 150, 534 }, { 125, 544 }, { 94, 553 }, { 63, 560 },
    { 31, 565 }, { 0, 567 }, { -31, 566 }, { -63, 562 }, { -94, 555 }, { -125, 545 },
    { -151, 532 }, { -167, 518 }, { -169, 502 }, { -162, 486 }, { -183, 435 },
    { -193, 395 }, { -193, 356 }, { -187, 326 }, { -175, 300 }, { -162, 274 },
};

/* The body stub below the chin, down to the two small boots. Its top runs
 * up behind the chin so the head sits on the collar, never floating. */
static const int16_t BODY_PT[][2] = {
    { -108, 571 }, { -100, 536 }, { 86, 536 }, { 88, 582 }, { 85, 599 }, { 96, 608 },
    { 109, 610 }, { 114, 628 }, { 121, 635 }, { 133, 723 }, { 130, 746 }, { 121, 768 },
    { 107, 777 }, { 92, 782 }, { 62, 783 }, { 46, 776 }, { 11, 743 }, { -1, 739 }, { -13, 742 },
    { -36, 761 }, { -46, 775 }, { -65, 783 }, { -94, 782 }, { -119, 772 }, { -133, 746 },
    { -136, 721 }, { -127, 654 }, { -123, 632 }, { -116, 620 },
};

#define NPT(a) ((int)(sizeof(a) / sizeof((a)[0])))
#define POLY_MAX 64

/* Inner hair lines (strand partings and the two whorls), figure units. */
static const int8_t STRANDS[][4][2] = {
    /* x, y pairs; a polyline of up to 4 points, unused points = {0, 0} */
    { { -21, 16 }, { -24, 28 }, { -26, 45 }, { 0, 0 } },
    { { 18, 14 }, { 24, 22 }, { 26, 36 }, { 0, 0 } },
    { { -12, 22 }, { -15, 30 }, { 0, 0 }, { 0, 0 } },
    { { 9, 26 }, { 10, 33 }, { 0, 0 }, { 0, 0 } },
    { { -9, 3 }, { -7, 2 }, { -4, 3 }, { 0, 0 } },
    { { 5, 3 }, { 7, 2 }, { 10, 3 }, { 0, 0 } },
};

typedef struct {
    float cx;          /* centre line */
    float foot;        /* soles */
    float sx, sy;      /* breathing / squash */
    float lean;        /* sideways shift of the head (a shear) */
    float bob;         /* vertical motion of the head only */
    float hop;         /* whole-figure lift */
    float top;         /* top of the hair */
    float cy;          /* centre of the hair mass */
    float a;           /* hair half width */
    float fig_h;       /* figure height (FIG_H, or the active pack's) */
} avatar_t;

/* Figure units -> grid. The soles stay planted; lean and bob grow toward
 * the top of the head. */
static void avatar_xf(const avatar_t *j, float dx, float dy, float *ox, float *oy)
{
    float w = clampf((j->fig_h - dy) / j->fig_h, 0, 1);
    *ox = j->cx + dx * j->sx + j->lean * w;
    *oy = j->foot + (dy - j->fig_h) * j->sy + j->bob * w - j->hop;
}

/* Scanline fill (even-odd, pixel centres) of a traced outline into the part mask. */
static void fill_poly(const avatar_t *j, const int16_t (*pt)[2], int n, uint8_t id)
{
    float vx[POLY_MAX], vy[POLY_MAX], xs[POLY_MAX];
    float ymin = 1e9f, ymax = -1e9f;
    if (n > POLY_MAX) {
        n = POLY_MAX;
    }
    for (int i = 0; i < n; i++) {
        avatar_xf(j, pt[i][0] * 0.125f, pt[i][1] * 0.125f, &vx[i], &vy[i]);
        ymin = fminf(ymin, vy[i]);
        ymax = fmaxf(ymax, vy[i]);
    }
    int y0 = (int)floorf(ymin), y1 = (int)ceilf(ymax);
    y0 = y0 < 0 ? 0 : y0;
    y1 = y1 >= H ? H - 1 : y1;
    for (int y = y0; y <= y1; y++) {
        float yc = y + 0.5f;
        int nx = 0;
        for (int i = 0; i < n; i++) {
            int k = i + 1 == n ? 0 : i + 1;
            float ya = vy[i], yb = vy[k];
            if ((ya <= yc) == (yb <= yc)) {
                continue;
            }
            float x = vx[i] + (yc - ya) / (yb - ya) * (vx[k] - vx[i]);
            int s = nx++;
            while (s > 0 && xs[s - 1] > x) {
                xs[s] = xs[s - 1];
                s--;
            }
            xs[s] = x;
        }
        for (int i = 0; i + 1 < nx; i += 2) {
            int xa = (int)ceilf(xs[i] - 0.5f), xb = (int)ceilf(xs[i + 1] - 0.5f) - 1;
            xa = xa < 0 ? 0 : xa;
            xb = xb >= W ? W - 1 : xb;
            for (int x = xa; x <= xb; x++) {
                s_mask[y * W + x] = id;
            }
        }
    }
}

/* Hair tone from a fake surface normal, with vertical streaks for strands.
 * Her hair reads as one flat slate-teal, so the ramp stays mostly mid. */
static uint8_t fur(int32_t nx, int32_t ny, int x, int y, int ox, int oy)
{
    int32_t r2 = (nx * nx + ny * ny) >> Q;
    int32_t nz = r2 >= ONE ? 0 : sqrt_q(ONE - r2);
    int32_t l = (-QF(0.40f) * nx - QF(0.50f) * ny + QF(0.76f) * nz) >> Q;
    int32_t b = bayer_q(x, y);
    int rx = x - ox, ry = y - oy;
    int32_t streak = (hash16(rx, (ry + (rx & 1) * 2) / 3) >> 4) - ONE / 2;
    int32_t lv = l + QF(0.15f) + (((b - ONE / 2) * QF(0.2f)) >> Q) + ((streak * QF(0.16f)) >> Q);
    return lv > QF(1.40f) ? C_BH : lv > QF(1.15f) ? C_BL : lv > QF(0.05f) ? C_BM : C_BD;
}

/* Jacket tone from the same fake normal: two flat tones are enough. */
static uint8_t coat(int32_t nx, int32_t ny, int x, int y)
{
    int32_t r2 = (nx * nx + ny * ny) >> Q;
    int32_t nz = r2 >= ONE ? 0 : sqrt_q(ONE - r2);
    int32_t l = (-QF(0.40f) * nx - QF(0.50f) * ny + QF(0.76f) * nz) >> Q;
    int32_t b = bayer_q(x, y);
    int32_t lv = l + (((b - ONE / 2) * QF(0.2f)) >> Q);
    return lv > QF(0.30f) ? C_COAT : C_COATD;
}

/* The outfit, by region, in figure units (Q12; dx from the centre line,
 * dy from the top of the hair). The chin covers the stub down to dy ~ 70. */
static uint8_t outfit(int32_t dx, int32_t dy, int x, int y)
{
    int32_t ax = dx < 0 ? -dx : dx;
    if (dy >= QF(94.6f)) {
        return C_BROW;                         /* boots, dark slate */
    }
    if (dy >= QF(93.6f)) {
        return C_IRIS;                         /* boot tops: one straight line under the skin */
    }
    if (dy >= QF(91.6f)) {
        /* below the jacket hem: a glimpse of leg above the boots */
        return ax > QF(1.6f) ? C_SKIN : C_IRIS;
    }
    if (ax < QF(7.4f)) {
        if (dy < QF(72.6f) && ax > QF(1.6f)) {
            return C_WHITE;                    /* collar points either side of the neck */
        }
        if (dy < QF(81.0f)) {
            return ax < QF(0.8f) && dy > QF(71.0f) && dy < QF(78.6f) ? C_BELT : C_DRESS;   /* zip */
        }
        return C_IRIS;                         /* shorts (the belt is stamped on later) */
    }
    if (ax < QF(8.2f)) {
        return C_COATD;                        /* lapel edge */
    }
    int32_t adx = ax - QF(10.6f), ddy = dy - QF(78.6f), ddy2 = dy - QF(81.6f);
    if (adx > -QF(0.7f) && adx < QF(0.7f) &&
        ((ddy > -QF(0.7f) && ddy < QF(0.7f)) || (ddy2 > -QF(0.7f) && ddy2 < QF(0.7f)))) {
        return C_COATD;                        /* buttons */
    }
    if (dy > QF(86.0f) && dy < QF(86.9f) && ax > QF(9.4f) && ax < QF(14.6f)) {
        return C_COATD;                        /* pocket flap */
    }
    int32_t nx = (dx * QF(1.0f / 17.0f)) >> Q, ny = ((dy - QF(84.0f)) * QF(1.0f / 15.0f)) >> Q;
    return coat(nx, ny, x, y);
}

typedef struct {
    float x, y;
    float angle;    /* radians; the hand end points along (-sin, cos): 0 = straight down */
} limb_t;

/* A limb ellipse, set up for Q12 hit tests. */
typedef struct {
    int32_t x, y, c, s, inv_rx, inv_ry, r;
} limb_q_t;

static void limb_setup(const limb_t *l, float rx, float ry, limb_q_t *q)
{
    q->x = QF(l->x);
    q->y = QF(l->y);
    q->c = QF(cosf(l->angle));
    q->s = QF(sinf(l->angle));
    q->inv_rx = QF(1.0f / rx);
    q->inv_ry = QF(1.0f / ry);
    q->r = QF(rx > ry ? rx : ry);
}

static inline bool in_limb(const limb_q_t *l, int32_t x, int32_t y, int32_t *lx, int32_t *ly)
{
    int32_t dx = x - l->x, dy = y - l->y;
    if (abs(dx) > l->r || abs(dy) > l->r) {
        return false;
    }
    int32_t u = ((((dx * l->c) >> Q) + ((dy * l->s) >> Q)) * l->inv_rx) >> Q;
    int32_t v = ((((dy * l->c) >> Q) - ((dx * l->s) >> Q)) * l->inv_ry) >> Q;
    *lx = u;
    *ly = v;
    return u * u + v * v <= ONE * ONE;
}

/* M_BACK is the dark back hair, split off from M_HAIR while shading so
 * the front locks get an outline where they cross it. */
enum { M_NONE, M_BODY, M_HAIR, M_FACE, M_ARM, M_BACK };

#define ARM_RX 4.2f
#define ARM_RY 8.4f

static void draw_line_on(float x0, float y0, float x1, float y1, uint8_t on, uint8_t c)
{
    int n = (int)(fmaxf(fabsf(x1 - x0), fabsf(y1 - y0)) + 1);
    for (int i = 0; i <= n; i++) {
        float t = (float)i / n;
        int x = iround(x0 + (x1 - x0) * t - 0.5f), y = iround(y0 + (y1 - y0) * t - 0.5f);
        if (get_mask(x, y) == on) {
            px(x, y, c);
        }
    }
}



/* ==== MULTI-ART: the pack registry ====
 * Built-in is not a pack: it is the procedural figure and the tables
 * below, described by s_builtin_pack so the stamp code has one shape for
 * every source. s_active == NULL selects it. The default active pack -
 * pack 0 when the build carries any, else Built-in - is exactly what the
 * pre-multi-art build drew in each configuration. */
static const char *const BI_EYE[] = {
    ".....#............",
    ".#....##..........",
    "..###########.....",
    ".##############...",
    "################..",
    ".##..######ooo##..",
    ".##..######ooo##..",
    "..#..#######o###..",
    "...#.###########..",
    ".....###########..",
    ".....##gggggggg#..",
    "......#ggggggg##..",
    "......##gggggg#...",
    ".......##ggg##....",
    "........#####.....",
};
static const char *const BI_EYEW[] = {
    ".....#............",
    ".#....##..........",
    "..###########.....",
    ".##############...",
    "################..",
    ".##..######ooo##..",
    ".##..######ooo##..",
    "..#..#######o###..",
    "...#.###########..",
    ".....###########..",
    ".....###########..",
    ".....##gggggggg#..",
    ".....#ggggggggg#..",
    "......#ggggggg##..",
    "......##gggggg#...",
    ".......##ggg##....",
    "........#####.....",
};
static const char *const BI_HAPPY[] = { "...#####...", ".##.....##.", "##.......##" };
static const char *const BI_XS[] = {
    "#.....#",
    ".#...#.",
    "..#.#..",
    "...#...",
    "..#.#..",
    ".#...#.",
    "#.....#",
};
static const char *const BI_SHUT[] = { "#...............", ".############...", "...#########...." };
static const char *const BI_CHEEK[] = { ".#####.", "#######", "#######", ".#####." };
static const char *const BI_M_SMILE[] = { "#...#", ".###." };
static const char *const BI_M_O[] = { ".##.", "#oo#", "#oo#", ".##." };
static const char *const BI_M_HMM[] = { "...##", "###.." };
static const char *const BI_M_GRIN[] = { "#######", ".##o##.", "..###.." };
static const char *const BI_M_FLAT[] = { "#####" };
static const char *const BI_M_TINY[] = { "####" };

static const muse_pixel_artpack_t s_builtin_pack = {
    .name = MUSE_PIXEL_ARTPACK_BUILTIN_NAME,
    .base = NULL, .part = NULL,
    .eye = BI_EYE, .eye_n = 15, .eyew = BI_EYEW, .eyew_n = 17,
    .shut = BI_SHUT, .shut_n = 3, .happy = BI_HAPPY, .happy_n = 3,
    .xs = BI_XS, .xs_n = 7, .cheek = BI_CHEEK, .cheek_n = 4, .cheek_w = 7,
    .m_smile = BI_M_SMILE, .m_smile_n = 2, .m_o = BI_M_O, .m_o_n = 4,
    .m_hmm = BI_M_HMM, .m_hmm_n = 2, .m_grin = BI_M_GRIN, .m_grin_n = 3,
    .m_flat = BI_M_FLAT, .m_flat_n = 1, .m_tiny = BI_M_TINY, .m_tiny_n = 1,
    .eye_x0_l = 10, .eye_x0_r = 7, .eye_top_n = 8, .eye_top_w = 9, .eye_band = 5,
    .happy_dx = 5, .happy_dy = 1, .xs_dx = 3, .xs_dy = 3,
    .shut_dx_l = 8, .shut_dx_r = 7, .shut_dy = 1,
    .m_smile_dx = 2, .m_smile_dy = 1, .m_o_dx = 2, .m_o_dy = 1,
    .m_hmm_dx = 2, .m_hmm_dy = 1, .m_grin_dx = 3, .m_grin_dy = 1,
    .m_flat_dx = 2, .m_flat_dy = 0, .m_tiny_dx = 2, .m_tiny_dy = 0,
    .pack_hash = 0xE2F750F7,   /* FNV-1a over the BI_* tables above */
};

/* The generated header's set as a pack: the legacy single-pack form,
 * used when no aggregator is compiled in (the aggregator carries its own
 * copy of this descriptor as MUSE_ART_LEGACY). The name is the header's
 * ART_PACK_NAME when it carries one, else "TemaOld". Geometry comes from
 * the header's ART_* constants on geometry headers, else the authored
 * 128-grid literals. */
#if defined(MUSE_PIXEL_HAVE_ART) && !defined(MUSE_PIXEL_HAVE_ARTPACKS)
#ifdef MUSE_PIXEL_ART_GEOMETRY
#define LG(v, lit) (v)
#else
#define LG(v, lit) (lit)
#endif
#ifdef ART_PACK_NAME
#define MUSE_ART_LEGACY_NAME ART_PACK_NAME
#else
/* Renamed "TemaOld" (Hayashi, 2026-12-08): the name/persistence key
 * "Tema" now belongs to the new full-body Tema pack (v4); this
 * pixel-face pack is kept under the old key until the new pack is
 * flashed and verified, then discarded. */
#define MUSE_ART_LEGACY_NAME "TemaOld"
#endif
static const muse_pixel_artpack_t s_legacy_pack = {
    .name = MUSE_ART_LEGACY_NAME,
    .base = ART_BASE, .part = ART_PART,
    .eye = ART_EYE, .eye_n = ART_EYE_N, .eyew = ART_EYEW, .eyew_n = ART_EYEW_N,
    .shut = ART_SHUT, .shut_n = ART_SHUT_N, .happy = ART_HAPPY, .happy_n = ART_HAPPY_N,
    .xs = ART_XS, .xs_n = ART_XS_N, .cheek = ART_CHEEK, .cheek_n = ART_CHEEK_N,
#ifdef ART_HAS_SPIRAL
    .spiral = { ART_SPIRAL_0, ART_SPIRAL_1, ART_SPIRAL_2, ART_SPIRAL_3 },
    .spiral_n = ART_SPIRAL_N,
#endif
    .cheek_w = LG(ART_CHEEK_W, 7),
    .m_smile = ART_M_SMILE, .m_smile_n = ART_M_SMILE_N,
    .m_o = ART_M_O, .m_o_n = ART_M_O_N,
    .m_hmm = ART_M_HMM, .m_hmm_n = ART_M_HMM_N,
    .m_grin = ART_M_GRIN, .m_grin_n = ART_M_GRIN_N,
    .m_flat = ART_M_FLAT, .m_flat_n = ART_M_FLAT_N,
    .m_tiny = ART_M_TINY, .m_tiny_n = ART_M_TINY_N,
    .eye_x0_l = LG(ART_EYE_X0_L, 10), .eye_x0_r = LG(ART_EYE_X0_R, 7),
    .eye_top_n = LG(ART_EYE_TOP_N, 8), .eye_top_w = LG(ART_EYE_TOP_W, 9),
    .eye_band = LG(ART_EYE_BAND, 5),
    .happy_dx = LG(ART_HAPPY_DX, 5), .happy_dy = LG(ART_HAPPY_DY, 1),
    .xs_dx = LG(ART_XS_DX, 3), .xs_dy = LG(ART_XS_DY, 3),
#ifdef ART_HAS_SPIRAL
    .spiral_dx = LG(ART_SPIRAL_DX, 9), .spiral_dy = LG(ART_SPIRAL_DY, 7),
#endif
    .shut_dx_l = LG(ART_SHUT_DX_L, 8), .shut_dx_r = LG(ART_SHUT_DX_R, 7),
    .shut_dy = LG(ART_SHUT_DY, 1),
    .m_smile_dx = LG(ART_M_SMILE_DX, 2), .m_smile_dy = LG(ART_M_SMILE_DY, 1),
    .m_o_dx = LG(ART_M_O_DX, 2), .m_o_dy = LG(ART_M_O_DY, 1),
    .m_hmm_dx = LG(ART_M_HMM_DX, 2), .m_hmm_dy = LG(ART_M_HMM_DY, 1),
    .m_grin_dx = LG(ART_M_GRIN_DX, 3), .m_grin_dy = LG(ART_M_GRIN_DY, 1),
    .m_flat_dx = LG(ART_M_FLAT_DX, 2), .m_flat_dy = LG(ART_M_FLAT_DY, 0),
    .m_tiny_dx = LG(ART_M_TINY_DX, 2), .m_tiny_dy = LG(ART_M_TINY_DY, 0),
};
#undef LG
#endif

#if defined(MUSE_PIXEL_PACK_BLOBS)
#define MUSE_PACK_COUNT MUSE_PACK_META_COUNT
/* Name and hash only: a pack's tables exist only in its decoded block. */
#define MUSE_PACK_AT(i) (MUSE_PACK_META[i].desc)
#elif defined(MUSE_PIXEL_HAVE_ARTPACKS)
#define MUSE_PACK_COUNT MUSE_ARTPACKS_COUNT
#define MUSE_PACK_AT(i) (MUSE_ARTPACKS[i])
#elif defined(MUSE_PIXEL_HAVE_ART)
static const muse_pixel_artpack_t *const s_pack_list[] = { &s_legacy_pack };
#define MUSE_PACK_COUNT 1
#define MUSE_PACK_AT(i) (s_pack_list[i])
#else
#define MUSE_PACK_COUNT 0
#define MUSE_PACK_AT(i) ((const muse_pixel_artpack_t *)NULL)
#endif

static int s_active_idx = -2;   /* -2: default unresolved; -1: Built-in */
static const muse_pixel_artpack_t *s_active;   /* NULL: Built-in */

#if defined(MUSE_PIXEL_PACK_BLOBS)
/* Reads, checks and decodes pack `index` (no lock held: the slow part).
 * NULL when its blob is missing, stale (CRC) or malformed, or PSRAM is
 * short; the caller keeps what it had. */
static const muse_pixel_artpack_t *pack_load(int index)
{
    const muse_pack_meta_t *m = &MUSE_PACK_META[index];
    int64_t t0 = muse_pack_now_us();
    uint8_t *blob = muse_pack_blob_read(m);
    int64_t t1 = muse_pack_now_us();
    const muse_pixel_artpack_t *pk = NULL;
    if (blob && muse_pack_crc32(blob, m->blob_len) == m->blob_crc) {
        pk = muse_pack_decode(m, blob, m->blob_len, muse_pack_alloc);
    }
    int64_t t2 = muse_pack_now_us();
    muse_pack_free(blob);
    muse_pack_report(m->desc->name, pk != NULL, (unsigned)m->blob_len,
                     (unsigned)(((sizeof(muse_pixel_artpack_t) + 3u) & ~3u) + m->tables_bytes), t1 - t0, t2 - t1);
    return pk;
}

/* Makes a decoded pack the active one. Frames hold the lock for their
 * whole draw, so once the pointer is swapped no frame can still be
 * reading the block it replaces: that one is freed. */
static void pack_swap(int index, const muse_pixel_artpack_t *pk)
{
    muse_pack_lock();
    const muse_pixel_artpack_t *old = s_active;
    s_active_idx = index;
    s_active = pk;
    muse_pack_unlock();
    if (old) muse_pack_free((void *)old);
}
#endif

static void artpack_resolve(void)
{
#if defined(MUSE_PIXEL_PACK_BLOBS)
    if (s_active_idx != -2) return;
    muse_pack_lock();   /* recursive: a frame resolves with the lock already held */
    if (s_active_idx == -2) {
        const muse_pixel_artpack_t *pk = MUSE_PACK_COUNT > 0 ? pack_load(0) : NULL;
        pack_swap(pk ? 0 : -1, pk);   /* a failed default shows Built-in rather than retrying every frame */
    }
    muse_pack_unlock();
#else
    if (s_active_idx == -2) {
        s_active_idx = MUSE_PACK_COUNT > 0 ? 0 : -1;
        s_active = s_active_idx >= 0 ? MUSE_PACK_AT(s_active_idx) : NULL;
    }
#endif
}

/* The descriptor the stamp code reads: the active pack, or Built-in's. */
static const muse_pixel_artpack_t *cur_pack(void)
{
    artpack_resolve();
    return s_active ? s_active : &s_builtin_pack;
}

int muse_pixel_artpack_count(void)
{
    return MUSE_PACK_COUNT;
}

const char *muse_pixel_artpack_name(int index)
{
    return index >= 0 && index < MUSE_PACK_COUNT ? MUSE_PACK_AT(index)->name : NULL;
}

/* Round 24: content hash of a pack's canonical art data (descriptor
 * .pack_hash, baked at generation time). index -1 = Built-in. */
uint32_t muse_pixel_artpack_hash(int index)
{
    if (index == -1) {
        return s_builtin_pack.pack_hash;
    }
    return index >= 0 && index < MUSE_PACK_COUNT ? MUSE_PACK_AT(index)->pack_hash : 0;
}

#if defined(MUSE_PIXEL_PACK_BLOBS)
/* Readers outside a frame hold the lock while they read the decoded block
 * (a switch frees the old one). */
#define PACK_LOCK() muse_pack_lock()
#define PACK_UNLOCK() muse_pack_unlock()
#else
#define PACK_LOCK() ((void)0)
#define PACK_UNLOCK() ((void)0)
#endif

uint32_t muse_pixel_artpack_active_hash(void)
{
    artpack_resolve();
    PACK_LOCK();
    uint32_t h = s_active ? s_active->pack_hash : s_builtin_pack.pack_hash;
    PACK_UNLOCK();
    return h;
}

int muse_pixel_artpack_active(void)
{
    artpack_resolve();
    return s_active_idx;
}

bool muse_pixel_artpack_framing(int *px, int *y)
{
    PACK_LOCK();
    const muse_pixel_artpack_t *pk = cur_pack();
    bool framed = pk && pk->frame_px;
    if (framed) {
        *px = pk->frame_px;
        *y = pk->frame_y;
    }
    PACK_UNLOCK();
    return framed;
}

const char *muse_pixel_artpack_active_name(void)
{
    artpack_resolve();
    PACK_LOCK();
    /* The name is the descriptor's string literal (rodata), not the block. */
    const char *name = s_active ? s_active->name : MUSE_PIXEL_ARTPACK_BUILTIN_NAME;
    PACK_UNLOCK();
    return name;
}

bool muse_pixel_artpack_select(int index)
{
    if (index == -1) {
        /* Round 30 (Hayashi): Built-in left the registry. With packs
         * compiled in it is no longer selectable; the stock renderer
         * remains only as the pack-less build's face (count 0), where
         * -1 stays valid. select_name("Built-in") funnels here, so it
         * is rejected by the same guard. */
        if (MUSE_PACK_COUNT > 0) {
            return false;
        }
        s_active_idx = -1;
        s_active = NULL;
        return true;
    }
    if (index < 0 || index >= MUSE_PACK_COUNT) {
        return false;
    }
#if defined(MUSE_PIXEL_PACK_BLOBS)
    if (index == s_active_idx && s_active) {
        return true;   /* already decoded: nothing to do */
    }
    /* Decode once, at the switch, outside the lock; then swap. */
    const muse_pixel_artpack_t *pk = pack_load(index);
    if (!pk) {
        return false;   /* logged; the current pack stays */
    }
    pack_swap(index, pk);
#else
    s_active_idx = index;
    s_active = MUSE_PACK_AT(index);
#endif
    return true;
}

bool muse_pixel_artpack_select_name(const char *name)
{
    if (!name) {
        return false;
    }
    if (!strcmp(name, MUSE_PIXEL_ARTPACK_BUILTIN_NAME)) {
        return muse_pixel_artpack_select(-1);
    }
    for (int i = 0; i < MUSE_PACK_COUNT; i++) {
        if (!strcmp(name, MUSE_PACK_AT(i)->name)) {
            return muse_pixel_artpack_select(i);
        }
    }
    return false;
}
/* ==== /MULTI-ART ==== */

/* ==== PIXEL-ART PATCH: bitmap base composition ====
 * The polygons' replacement: ART_PART / ART_BASE hold the figure in rest
 * pose grid coordinates (centre 64, soles 112, unit scale). Sampling runs
 * through the closed-form inverse of avatar_xf, so the bitmap breathes,
 * leans and bobs with the same deformation the polygons had; at the rest
 * pose the inverse is the identity. The arms and the outline pass below
 * are behaviour-identical to draw_avatar()'s: the outline is a function
 * of the mask only, so re-running it over the art mask (arms included)
 * reproduces the outline baked into the bitmap and adds the arm seams. */
#if defined(MUSE_PIXEL_HAVE_ART) || defined(MUSE_PIXEL_HAVE_ARTPACKS)
static void art_sample_pos(const avatar_t *j, int x, int y, int *col, int *row)
{
    float z = (y + 0.5f + j->hop - j->foot) / j->sy + j->fig_h;   /* dy + (bob/sy) * w(dy) */
    float bs = j->bob / j->sy;
    float dy;
    if (z >= j->fig_h) {
        dy = z;                    /* w = 0 below the soles */
    } else if (z <= bs) {
        dy = z - bs;               /* w = 1 above the crown */
    } else {
        dy = (z - bs) / (1.0f - bs / j->fig_h);
    }
    float w = clampf((j->fig_h - dy) / j->fig_h, 0, 1);
    float dx = (x + 0.5f - j->cx - j->lean * w) / j->sx;
#ifdef MUSE_PIXEL_ART_GEOMETRY
    /* The legacy header's grid mapping, unless the active pack carries
     * its own geometry (then the pack mapping below wins). */
    if (!(s_active && (s_active->flags & MUSE_PACK_F_GEO))) {
        *col = (int)floorf(ART_CX + dx * ART_PX_PER_UNIT);
        *row = (int)floorf(ART_TOP + dy * ART_PX_PER_UNIT);
        return;
    }
#endif
    *col = (int)floorf(64.0f + dx);
    *row = (int)floorf(j->foot - j->fig_h + dy);
}

static void draw_avatar_art(const avatar_t *j, const limb_t arms[2])
{
    memset(s_mask, 0, sizeof(s_mask));

    limb_q_t arm_q[2];
    for (int i = 0; i < 2; i++) {
        limb_setup(&arms[i], ARM_RX, ARM_RY, &arm_q[i]);
    }
    /* Only rows/columns that can hold the figure are sampled. */
    int x0 = (int)(j->cx - j->a - 6), x1 = (int)(j->cx + j->a + 6);
    int y0 = (int)(j->top - 3), y1 = (int)(j->foot - j->hop + 3);
    for (int i = 0; i < 2; i++) {
        int lx = (int)(arms[i].x - 11), rx = (int)(arms[i].x + 11);
        int ty = (int)(arms[i].y - 11), by = (int)(arms[i].y + 11);
        if (lx < x0) x0 = lx;
        if (rx > x1) x1 = rx;
        if (ty < y0) y0 = ty;
        if (by > y1) y1 = by;
    }
    x0 = x0 < 0 ? 0 : x0;
    y0 = y0 < 0 ? 0 : y0;
    x1 = x1 >= W ? W - 1 : x1;
    y1 = y1 >= H ? H - 1 : y1;

    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            int col, row;
            art_sample_pos(j, x, y, &col, &row);
            if ((unsigned)col >= (unsigned)W || (unsigned)row >= (unsigned)H) {
                continue;
            }
            uint8_t part = s_active->part[row * W + col];
            if (part == M_NONE) {
                continue;
            }
            s_mask[y * W + x] = part;
            px(x, y, s_active->base[row * W + col]);
        }
    }

    /* Arms sit in front of everything: jacket sleeves (as draw_avatar).
     * A pack whose art is a complete composition (MUSE_PACK_F_NO_ARMS)
     * skips them: the sleeves and hands are part of its picture. */
    if (!(s_active->flags & MUSE_PACK_F_NO_ARMS)) {
        for (int y = y0; y <= y1; y++) {
            int32_t fy = y * ONE + ONE / 2;
            for (int x = x0; x <= x1; x++) {
                int32_t fx = x * ONE + ONE / 2;
                int32_t lx, ly;
                for (int a = 0; a < 2; a++) {
                    if (in_limb(&arm_q[a], fx, fy, &lx, &ly)) {
                        s_mask[y * W + x] = M_ARM;
                        /* The +v end of the ellipse is the hand: a jacket sleeve,
                         * a cuff, and a round skin-coloured tip like the plush. */
                        uint8_t c;
                        if (ly > QF(0.46f)) {
                            c = (a ? lx : -lx) > QF(0.35f) ? C_SKIND : C_SKIN;
                        } else if (ly > QF(0.28f)) {
                            c = C_COATD;
                        } else {
                            int32_t nx = ((lx * QF(0.85f)) >> Q) + (a ? QF(0.25f) : -QF(0.25f));
                            c = coat(nx, (ly * QF(0.8f)) >> Q, x, y);
                        }
                        px(x, y, c);
                        break;
                    }
                }
            }
        }
    }

    /* Hard outline on the silhouette, and seams where parts overlap:
     * the same pass as draw_avatar(). Packs with MUSE_PACK_F_OWN_LINES
     * keep only the silhouette rule: their part seams and inner lines
     * are the art's own (drawn in the base bitmap) and must not be
     * repainted over it (Chibi v3, SPEC 7.2). */
    const bool own_lines = (cur_pack()->flags & MUSE_PACK_F_OWN_LINES) != 0;
    static const int8_t N4[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
    for (int y = y0 > 0 ? y0 - 1 : 0; y <= y1 && y < H; y++) {
        for (int x = x0 > 0 ? x0 - 1 : 0; x <= x1 && x < W; x++) {
            uint8_t m = s_mask[y * W + x];
            if (m == M_NONE) {
                continue;
            }
            for (int k = 0; k < 4; k++) {
                uint8_t n = get_mask(x + N4[k][0], y + N4[k][1]);
                if (n == m) {
                    continue;
                }
                if (n == M_NONE) {
                    px(x, y, C_OUT);
                    break;
                }
                if (own_lines) {
                    continue;   /* keep scanning for a silhouette edge */
                }
                if (m == M_ARM && n == M_BODY) {
                    px(x, y, C_COATD);   /* a sleeve over the jacket: a soft seam */
                    break;
                }
                /* Every edge of the hair gets the same dark line: against the
                 * body, the face, and where a front lock crosses the back hair. */
                if (m == M_ARM || ((m == M_HAIR || m == M_BACK) && n == M_BODY) ||
                    (m == M_HAIR && (n == M_FACE || n == M_BACK))) {
                    px(x, y, C_OUT);
                    break;
                }
                if (m == M_FACE && n == M_BODY) {
                    px(x, y, C_SKIND);   /* the soft line under the chin */
                    break;
                }
            }
        }
    }
}
#endif
/* ==== /PIXEL-ART PATCH ==== */

static void draw_avatar(const avatar_t *j, const limb_t arms[2])
{
#if defined(MUSE_PIXEL_HAVE_ART) || defined(MUSE_PIXEL_HAVE_ARTPACKS)
    /* MULTI-ART: the base composition comes from the active pack's bitmap. */
    artpack_resolve();
    if (s_active) {
        draw_avatar_art(j, arms);
        return;
    }
#endif
    memset(s_mask, 0, sizeof(s_mask));
    fill_poly(j, BODY_PT, NPT(BODY_PT), M_BODY);
    fill_poly(j, HAIR_PT, NPT(HAIR_PT), M_HAIR);
    fill_poly(j, FACE_PT, NPT(FACE_PT), M_FACE);

    limb_q_t arm_q[2];
    for (int i = 0; i < 2; i++) {
        limb_setup(&arms[i], ARM_RX, ARM_RY, &arm_q[i]);
    }
    /* Only rows/columns that can hold the figure are shaded. */
    int x0 = (int)(j->cx - j->a - 6), x1 = (int)(j->cx + j->a + 6);
    int y0 = (int)(j->top - 3), y1 = (int)(j->foot - j->hop + 3);
    for (int i = 0; i < 2; i++) {
        int lx = (int)(arms[i].x - 11), rx = (int)(arms[i].x + 11);
        int ty = (int)(arms[i].y - 11), by = (int)(arms[i].y + 11);
        if (lx < x0) x0 = lx;
        if (rx > x1) x1 = rx;
        if (ty < y0) y0 = ty;
        if (by > y1) y1 = by;
    }
    x0 = x0 < 0 ? 0 : x0;
    y0 = y0 < 0 ? 0 : y0;
    x1 = x1 >= W ? W - 1 : x1;
    y1 = y1 >= H ? H - 1 : y1;

    int ox = iround(j->cx), oy = iround(j->cy);
    int32_t cxq = QF(j->cx);
    int32_t inv_sx = QF(1.0f / j->sx), inv_a = QF(1.0f / j->a);
    float hair_hb = 40.0f * j->sy;

    for (int y = y0; y <= y1; y++) {
        float yc = y + 0.5f;
        int32_t ny = QF(clampf((yc - j->cy) / hair_hb, -1, 1));
        /* Figure-space y of this row (the head's bob is small enough to ignore here). */
        int32_t dyl = QF((yc - j->foot + j->hop) / j->sy + j->fig_h);
        int32_t fy = y * ONE + ONE / 2;
        for (int x = x0; x <= x1; x++) {
            int32_t fx = x * ONE + ONE / 2;
            int32_t lx, ly;

            /* Arms sit in front of everything: jacket sleeves. */
            bool done = false;
            for (int a = 0; a < 2 && !done; a++) {
                if (in_limb(&arm_q[a], fx, fy, &lx, &ly)) {
                    s_mask[y * W + x] = M_ARM;
                    /* The +v end of the ellipse is the hand: a jacket sleeve,
                     * a cuff, and a round skin-coloured tip like the plush. */
                    uint8_t c;
                    if (ly > QF(0.46f)) {
                        c = (a ? lx : -lx) > QF(0.35f) ? C_SKIND : C_SKIN;
                    } else if (ly > QF(0.28f)) {
                        c = C_COATD;
                    } else {
                        int32_t nx = ((lx * QF(0.85f)) >> Q) + (a ? QF(0.25f) : -QF(0.25f));
                        c = coat(nx, (ly * QF(0.8f)) >> Q, x, y);
                    }
                    px(x, y, c);
                    done = true;
                }
            }
            if (done) {
                continue;
            }

            uint8_t m = s_mask[y * W + x];
            if (m == M_NONE) {
                continue;
            }
            int32_t dxl = ((fx - cxq) * inv_sx) >> Q;   /* Q12 figure x (|fx - cx| < 64 px: no overflow) */
            if (m == M_HAIR) {
                int32_t nx = ((fx - cxq) * inv_a) >> Q;
                nx = nx > ONE ? ONE : nx < -ONE ? -ONE : nx;
                int32_t adx = dxl < 0 ? -dxl : dxl;
                if (dyl > QF(60.0f) && adx > QF(31.0f) - ((dyl - QF(60.0f)) * 3) / 5) {
                    /* The back hair hanging behind, below the cheek flicks:
                     * a dark outer band that widens toward the bottom, as in
                     * the artwork. The front locks stay light. */
                    s_mask[y * W + x] = M_BACK;
                    px(x, y, C_BD);
                } else {
                    px(x, y, fur((nx * QF(0.95f)) >> Q, (ny * QF(0.95f)) >> Q, x, y, ox, oy));
                }
            } else if (m == M_FACE) {
                /* The fringe and the side hair cast a soft shade on the face. */
                int near = 0;
                for (int k = 1; k <= 2; k++) {
                    near |= get_mask(x, y - k) == M_HAIR || get_mask(x - k, y) == M_HAIR ||
                            get_mask(x + k, y) == M_HAIR;
                }
                int32_t b = bayer_q(x, y);
                uint8_t c = C_SKIN;
                if (near && b < QF(0.6f)) {
                    c = C_SKIND;
                }
                px(x, y, c);
            } else {
                px(x, y, outfit(dxl, dyl, x, y));
            }
        }
    }

    /* The belt is stamped as fixed pixels, centred on the figure, so it is
     * the same rows and the same links in every pose: a dark row, then two
     * rows of light-blue chain links set off against each other. */
    {
        float bx, by;
        avatar_xf(j, 0, 81.0f, &bx, &by);
        int bcx = iround(bx), bty = iround(by);
        for (int r = 0; r < 3; r++) {
            for (int k = -7; k <= 6; k++) {
                int x = bcx + k, y = bty + r;
                if (get_mask(x, y) != M_BODY) {
                    continue;
                }
                int m = k < 0 ? -k - 1 : k;   /* mirrored: 0 at the centre line */
                bool link = (r == 1 && m <= 5 && (m & 3) != 3) || (r == 2 && m <= 6 && ((m + 2) & 3) != 3);
                px(x, y, link ? C_BELT : C_OUT);
            }
        }
    }

    /* Strand partings and the two whorls on the crown. */
    for (int s = 0; s < NPT(STRANDS); s++) {
        for (int k = 0; k + 1 < 4; k++) {
            if (STRANDS[s][k + 1][0] == 0 && STRANDS[s][k + 1][1] == 0) {
                break;
            }
            float ax, ay, bx, by;
            avatar_xf(j, STRANDS[s][k][0], STRANDS[s][k][1], &ax, &ay);
            avatar_xf(j, STRANDS[s][k + 1][0], STRANDS[s][k + 1][1], &bx, &by);
            draw_line_on(ax, ay, bx, by, M_HAIR, C_OUT2);
        }
    }

    /* Hard outline on the silhouette, and seams where parts overlap. */
    static const int8_t N4[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
    for (int y = y0 > 0 ? y0 - 1 : 0; y <= y1 && y < H; y++) {
        for (int x = x0 > 0 ? x0 - 1 : 0; x <= x1 && x < W; x++) {
            uint8_t m = s_mask[y * W + x];
            if (m == M_NONE) {
                continue;
            }
            for (int k = 0; k < 4; k++) {
                uint8_t n = get_mask(x + N4[k][0], y + N4[k][1]);
                if (n == m) {
                    continue;
                }
                if (n == M_NONE) {
                    px(x, y, C_OUT);
                    break;
                }
                if (m == M_ARM && n == M_BODY) {
                    px(x, y, C_COATD);   /* a sleeve over the jacket: a soft seam */
                    break;
                }
                /* Every edge of the hair gets the same dark line: against the
                 * body, the face, and where a front lock crosses the back hair. */
                if (m == M_ARM || ((m == M_HAIR || m == M_BACK) && n == M_BODY) ||
                    (m == M_HAIR && (n == M_FACE || n == M_BACK))) {
                    px(x, y, C_OUT);
                    break;
                }
                if (m == M_FACE && n == M_BODY) {
                    px(x, y, C_SKIND);   /* the soft line under the chin */
                    break;
                }
            }
        }
    }
}

typedef enum {
    EYES_NORMAL,
    EYES_WIDE,
    EYES_HAPPY,
    EYES_X,
    EYES_SPIRAL,
} eye_style_t;

/* Eye bitmaps use '#' for black (iris and lash), 'g' for the pale green
 * lower iris and 'o' for the white shine. They are drawn for the
 * screen-left eye and mirrored for the other. */
#define EYE_IRIS_L 5    /* the iris's columns in the left-eye bitmaps */
#define EYE_IRIS_R 15

/* When mirrored for the other eye the shine is not mirrored: both shines
 * sit at the upper right, lit from the same side as in the artwork.
 * iris_l / iris_r are the shine's columns in the bitmap (the pack's, or
 * EYE_IRIS_L / EYE_IRIS_R for the shared tables). */
static void stamp_eye(const char *const *rows, int nrows, int x0, int y0, bool lid, bool mirror,
                      int iris_l, int iris_r)
{
    for (int r = 0; r < nrows; r++) {
        int len = (int)strlen(rows[r]);
        for (int c = 0; c < len; c++) {
            char ch = rows[r][mirror ? len - 1 - c : c];
            if (ch == 'o' && mirror) {
                ch = '#';
            }
            if (ch == '#') {
                px(x0 + c, y0 + r, C_IRIS);
            } else if (ch == 'g') {
                px(x0 + c, y0 + r, C_IRIS2);
            } else if (ch == 'o') {
                px(x0 + c, y0 + r, lid ? C_IRIS : C_SHINE);
            }
        }
        if (mirror && !lid) {
            for (int c = 0; c < len; c++) {
                if (rows[r][c] == 'o') {
                    px(x0 + (len - 1 - iris_r) + (c - iris_l), y0 + r, C_SHINE);
                }
            }
        }
    }
}

/* Spiral-eye animation for the dizzy state: the renderer latches
 * the start of each dizzy spell (s_dizzy_since), so the phase is a
 * pure function of the elapsed dizzy time - one quarter turn
 * every ~120 ms. */
static float s_dizzy_since = -1.0f;   /* pose time the spell began; <0: none */
static int s_spiral_phase;            /* phase of the frame being drawn */

/* Tema's eyes, sampled from her artwork at grid size: nearly round, a thick
 * upper lash that slants down toward the nose and hooks down at the outer
 * corner (the sharp, deadpan look), black above with one shine at the
 * upper right, a pale green half-disc below. `side` is -1 for the
 * screen-left eye, +1 for the other (drawn mirrored). */
static void draw_eye(float ex, float ey, float openness, eye_style_t style, float gx, float gy, int side)
{
    int cx = iround(ex + gx * 1.2f), cy = iround(ey + gy * 1.0f);
    bool mirror = side > 0;
    const muse_pixel_artpack_t *pk = cur_pack();
    int x0 = mirror ? cx - pk->eye_x0_r : cx - pk->eye_x0_l;  /* the 18-wide bitmaps, centred on the iris */

    if (style == EYES_HAPPY) {
        stamp(pk->happy, pk->happy_n, iround(ex) - pk->happy_dx, iround(ey) - pk->happy_dy, C_IRIS, C_IRIS);
        return;
    }
    if (style == EYES_X) {
        stamp(pk->xs, pk->xs_n, iround(ex) - pk->xs_dx, iround(ey) - pk->xs_dy, C_IRIS, C_IRIS);
        return;
    }
    if (style == EYES_SPIRAL) {
        /* The approved spiral: same chirality at both eyes (the
         * stamp is not mirrored), placed on the eye centre like
         * the X. A pack whose later phases are missing reuses
         * phase 0; with no spiral at all this falls back to X. */
        const char *const *rows = pk->spiral[s_spiral_phase & 3];
        if (!rows) rows = pk->spiral[0];
        if (rows) {
            stamp(rows, pk->spiral_n, iround(ex) - pk->spiral_dx, iround(ey) - pk->spiral_dy, C_IRIS, C_IRIS);
            return;
        }
        stamp(pk->xs, pk->xs_n, iround(ex) - pk->xs_dx, iround(ey) - pk->xs_dy, C_IRIS, C_IRIS);
        return;
    }
    int iris_l = pk->eye_iris_l ? pk->eye_iris_l : EYE_IRIS_L;
    int iris_r = pk->eye_iris_r ? pk->eye_iris_r : EYE_IRIS_R;
    if (openness < 0.3f) {
        stamp_eye(pk->shut, pk->shut_n, iround(ex) - (mirror ? pk->shut_dx_r : pk->shut_dx_l), iround(ey) + pk->shut_dy, false, mirror, iris_l, iris_r);
        return;
    }

    const char *const *rows = style == EYES_WIDE ? pk->eyew : pk->eye;
    int n = style == EYES_WIDE ? pk->eyew_n : pk->eye_n;
    int top = cy - (style == EYES_WIDE ? pk->eye_top_w : pk->eye_top_n);
    /* Lids close from the top: the lid's skin covers the upper rows as
     * openness drops, but the lash band (rows 0..4) is the lid's edge, so
     * it travels down with the lid instead of being erased by it. Draw
     * the iris rows still visible below the lid, then stamp the whole
     * lash band — flick included — at the lid's edge. */
    int skip = iround((1 - openness) * (n - 2));
    const int band = pk->eye_band;   /* lash rows at the top of each bitmap */
    int first = band + skip;         /* first iris row below the lid */
    if (first < n) {
        stamp_eye(rows + first, n - first, x0, top + first, skip != 0, mirror, iris_l, iris_r);
    }
    stamp_eye(rows, band, x0, top + skip, false, mirror, iris_l, iris_r);
}

static void draw_blush(int x, int y, float strength)
{
    const muse_pixel_artpack_t *pk = cur_pack();
    const char *const *CHEEK = pk->cheek;
    for (int j = 0; j < pk->cheek_n; j++) {
        for (int i = 0; i < pk->cheek_w; i++) {
            if (CHEEK[j][i] != '#') {
                continue;
            }
            float b = bayer(x + i, y + j);
            if (b < strength && get_px(x - (pk->cheek_w - 1) / 2 + i, y + j) == C_SKIN) {
                px(x - (pk->cheek_w - 1) / 2 + i, y + j, C_BLUSH);
            }
        }
    }
}

typedef enum {
    MOUTH_SMILE,
    MOUTH_O,
    MOUTH_HMM,
    MOUTH_TALK,
    MOUTH_GRIN,
    MOUTH_FLAT,
    MOUTH_TINY,
} mouth_t;

/* (x, y) is the centre of the mouth line. */
static void draw_mouth(int x, int y, mouth_t m, float open)
{
    const muse_pixel_artpack_t *pk = cur_pack();
    switch (m) {
    case MOUTH_SMILE: {
        const char *const *S = pk->m_smile;
        stamp(S, pk->m_smile_n, x - pk->m_smile_dx, y - pk->m_smile_dy, C_MOUTH, C_MOUTH);
        break;
    }
    case MOUTH_O: {
        const char *const *S = pk->m_o;
        stamp(S, pk->m_o_n, x - pk->m_o_dx, y - pk->m_o_dy, C_MOUTH, C_TONGUE);
        break;
    }
    case MOUTH_HMM: {
        const char *const *S = pk->m_hmm;
        stamp(S, pk->m_hmm_n, x - pk->m_hmm_dx, y - pk->m_hmm_dy, C_MOUTH, C_MOUTH);
        break;
    }
    case MOUTH_TALK: {
        int h = 1 + iround(clampf(open, 0, .45f) * 7.0f);
        int w = h > 3 ? 7 : 5;
        for (int j = 0; j < h; j++) {
            int inset = (j == 0 || j == h - 1) && h > 2 ? 1 : 0;
            for (int i = inset; i < w - inset; i++) {
                bool tongue = h >= 3 && j == h - 2 && i > inset && i < w - inset - 1;
                px(x - w / 2 + i, y - 1 + j, tongue ? C_TONGUE : C_MOUTH);
            }
        }
        break;
    }
    case MOUTH_GRIN: {
        const char *const *S = pk->m_grin;
        stamp(S, pk->m_grin_n, x - pk->m_grin_dx, y - pk->m_grin_dy, C_MOUTH, C_TONGUE);
        break;
    }
    case MOUTH_FLAT: {
        const char *const *S = pk->m_flat;
        stamp(S, pk->m_flat_n, x - pk->m_flat_dx, y - pk->m_flat_dy, C_MOUTH, C_MOUTH);
        break;
    }
    case MOUTH_TINY: {
        /* Tema's usual mouth: a tiny flat line. */
        const char *const *S = pk->m_tiny;
        stamp(S, pk->m_tiny_n, x - pk->m_tiny_dx, y - pk->m_tiny_dy, C_MOUTH, C_MOUTH);
        break;
    }
    }
}

static void draw_sparkle(int x, int y, float twinkle, bool front)
{
    uint8_t arm = front ? C_ACC : C_AURA2;
    uint8_t core = front ? C_WHITE : C_SPK;
    if (twinkle > 0.8f) {
        px(x, y, core);
        for (int k = 1; k <= 3; k++) {
            uint8_t c = k == 1 ? (front ? C_SPK : arm) : arm;
            px(x + k, y, c);
            px(x - k, y, c);
            px(x, y + k, c);
            px(x, y - k, c);
        }
    } else if (twinkle > 0.45f) {
        px(x, y, front ? C_SPK : arm);
        px(x + 1, y, arm);
        px(x - 1, y, arm);
        px(x, y + 1, arm);
        px(x, y - 1, arm);
    } else if (twinkle > 0.15f) {
        px(x, y, arm);
    }
}

static void draw_sparkles(const muse_pose_t *p, float cx, float cy, bool front, float speed, int count)
{
    for (int i = 0; i < count; i++) {
        float a = p->t * speed + i * TAU / count;
        float s = sinf(a);
        if ((s > 0) != front) {
            continue;
        }
        float rr = 52.0f + 4.0f * sinf(i * 1.9f + p->t * 0.7f);
        int x = iround(cx + cosf(a) * rr);
        int y = iround(cy - 6 + s * rr * 0.42f);
        float tw = 0.5f + 0.5f * sinf(p->t * 5.0f + i * 1.7f);
        draw_sparkle(x, y, tw, front);
    }
}

/* Sound waves either side of the head. */
static void draw_waves(float cx, float cy, float body_rx, float level, float t)
{
    int n = 1 + (int)(clampf(level, 0, 1) * 3.2f);
    if (n > 3) {
        n = 3;
    }
    for (int k = 0; k < n; k++) {
        float r = body_rx + 8.0f + k * 6.0f;
        int span = 4 + k * 2;
        float flick = 0.5f + 0.5f * sinf(t * 12.0f - k * 1.4f);
        for (int side = -1; side <= 1; side += 2) {
            for (int j = -span; j <= span; j += 2) {
                float xo = r - (float)(j * j) / (2.0f * r) * 3.0f;
                int x = iround(cx + side * xo);
                int y = iround(cy - 4 + j);
                if (k == 0 || bayer(x, y) < 0.35f + flick * 0.65f) {
                    px(x, y, k == 0 ? C_ACC : (k == 1 ? C_G1 : C_G2));
                }
            }
        }
    }
}

static void draw_thought_dots(float x, float y, float t)
{
    int active = (int)(fracf(t * 1.6f) * 3.0f);
    for (int i = 0; i < 3; i++) {
        int bx = iround(x + i * 8);
        int by = iround(y - i * 6) - (i == active ? 2 : 0);
        uint8_t c = i == active ? C_G0 : C_ACC;
        for (int dj = 0; dj < 3; dj++) {
            for (int di = 0; di < 3; di++) {
                px(bx + di, by + dj, (di == 2 && dj == 2) ? (i == active ? C_G1 : C_G2) : c);
            }
        }
    }
}

/* A loading spinner: eight dots round a centre, one bright with a short tail. */
static void draw_spinner(float x, float y, float t)
{
    static const int8_t RING[8][2] = { { 0, -6 }, { 4, -4 }, { 6, 0 }, { 4, 4 }, { 0, 6 }, { -4, 4 }, { -6, 0 }, { -4, -4 } };
    int head = (int)(fracf(t * 1.25f) * 8.0f);
    int cx = iround(x), cy = iround(y);
    for (int i = 0; i < 8; i++) {
        int behind = (head - i + 8) % 8;
        uint8_t c = behind == 0 ? C_G0 : behind == 1 ? C_G1 : behind == 2 ? C_G2 : C_G3;
        px(cx + RING[i][0], cy + RING[i][1], c);
        px(cx + RING[i][0] + 1, cy + RING[i][1], c);
        px(cx + RING[i][0], cy + RING[i][1] + 1, c);
        px(cx + RING[i][0] + 1, cy + RING[i][1] + 1, c);
    }
}

/* A little keyboard under the hands; the key under the tapping hand lights up. */
static void draw_keys(float cx, float y, float t)
{
    int x0 = iround(cx) - 15, y0 = iround(y);
    for (int c = 0; c < 30; c++) {
        px(x0 + c, y0, C_G1);
        px(x0 + c, y0 + 1, C_G1);
        px(x0 + c, y0 + 2, C_G3);
        px(x0 + c, y0 + 3, C_G3);
    }
    int lit = sinf(t * 11.0f) > 0 ? 8 : 20;
    lit += (int)(fracf(t * 0.9f) * 4.0f);
    px(x0 + lit, y0, C_WHITE);
    px(x0 + lit + 1, y0, C_WHITE);
}

static void draw_hearts(float cx, float top, float t, float amount)
{
    static const char *const HEART[] = { ".##...##.", "#oo######", "#########", "#########",
                                         ".#######.", "..#####..", "...###...", "....#...." };
    for (int i = 0; i < 2; i++) {
        float ph = fracf(t * 0.9f + i * 0.5f);
        if (ph > amount) {
            continue;
        }
        int hx = iround(cx + (i ? 30 : -40) + sinf(ph * TAU + i) * 4);
        int hy = iround(top + 10 - ph * 18);
        stamp(HEART, 8, hx, hy, C_HEART, C_WHITE);
    }
}

static void draw_alert(int x, int y)
{
    static const char *const BANG[] = { ".####.", ".####.", ".####.", ".####.", ".####.",
                                        ".####.", ".####.", "......", ".####.", ".####." };
    stamp(BANG, 10, x - 3, y, C_ACC, C_ACC);
}

/* Feature package: two Z's rising in turn while she is sleepy. */
static void draw_zzz(float cx, float top, float t)
{
    static const char *const Z_BIG[] = { "#####", "....#", "...#.", "..#..", ".#...", "#####" };
    static const char *const Z_SMALL[] = { "###", "..#", ".#.", "#..", "###" };
    float ph = fracf(t * 0.45f);
    for (int i = 0; i < 2; i++) {
        float u = ph + i * 0.5f;
        if (u > 1.0f) u -= 1.0f;
        int x = iround(cx + i * 10 + u * 3);
        int y = iround(top - u * 13);
        if (i == 0) {
            stamp(Z_SMALL, 5, x, y, C_ACC, C_ACC);
        } else {
            stamp(Z_BIG, 6, x, y, C_ACC, C_ACC);
        }
    }
}

/* ---------------------------------------------------------------------------
 * Frame
 * ------------------------------------------------------------------------- */

/*
 * Screen pixel -> grid cell, with 0x80 set on a cell's last screen pixel. When
 * cells are 3+ pixels, that edge is drawn dimmer so the pixel grid shows.
 */
#define MAP_MAX 1024   /* the 128 grid: a 640 px host render exceeds the stock 512 cap */
static uint8_t s_map[MAP_MAX];
static int s_size;

void muse_pixel_set_size(int px)
{
    s_size = px < MAP_MAX ? px : MAP_MAX;
    bool grid = s_size >= 3 * W;
    for (int i = 0; i < s_size; i++) {
        int cell = i * W / s_size;
        bool edge = grid && (i + 1) * W / s_size != cell;
        s_map[i] = (uint8_t)(cell | (edge ? 0x80 : 0));
    }
}

void muse_pixel_scale(uint16_t *dst, int stride_px, int x0, int x1, int y0, int y1)
{
    if (s_stock_frame) {
        /* Built-in (round 16): the frame is the stock renderer's
         * 64x64 grid blown up by exactly 2; the block-edge shade
         * follows the same map rule as the palette path below. */
        int n = x1 - x0 + 1;
        const uint8_t *xmap = &s_map[x0];
        for (int y = y0; y <= y1; y++, dst += stride_px) {
            uint8_t m = s_map[y];
            int sy = (m & 0x7f) >> 1;
            if (m & 0x80) {
                for (int i = 0; i < n; i++) {
                    dst[i] = dim565(muse_pixel_stock_cell_rgb565((xmap[i] & 0x7f) >> 1, sy));
                }
            } else {
                for (int i = 0; i < n; i++) {
                    uint8_t xm = xmap[i];
                    uint16_t c = muse_pixel_stock_cell_rgb565((xm & 0x7f) >> 1, sy);
                    dst[i] = (xm & 0x80) ? dim565(c) : c;
                }
            }
        }
        return;
    }
    int n = x1 - x0 + 1;
    const uint8_t *xmap = &s_map[x0];
    const uint16_t *prev = NULL;
    uint8_t prev_m = 0;
    if (s_use_rgb565) {
        for (int y = y0; y <= y1; y++, dst += stride_px) {
            uint8_t m = s_map[y];
            if (prev && m == prev_m) {
                memcpy(dst, prev, n * sizeof(uint16_t));
                continue;
            }
            const uint16_t *row = &s_fb565[(m & 0x7f) * W];
            if (m & 0x80) {
                for (int i = 0; i < n; i++) {
                    dst[i] = dim565(row[xmap[i] & 0x7f]);
                }
            } else {
                for (int i = 0; i < n; i++) {
                    uint8_t xm = xmap[i];
                    uint16_t c = row[xm & 0x7f];
                    dst[i] = (xm & 0x80) ? dim565(c) : c;
                }
            }
            prev = dst;
            prev_m = m;
        }
        return;
    }
    for (int y = y0; y <= y1; y++, dst += stride_px) {
        uint8_t m = s_map[y];
        if (prev && m == prev_m) {
            memcpy(dst, prev, n * sizeof(uint16_t));
            continue;
        }
        const uint8_t *row = &s_fb[(m & 0x7f) * W];
        if (m & 0x80) {
            for (int i = 0; i < n; i++) {
                dst[i] = s_pal_dim[row[xmap[i] & 0x7f]];
            }
        } else {
            for (int i = 0; i < n; i++) {
                uint8_t xm = xmap[i];
                uint8_t c = row[xm & 0x7f];
                dst[i] = xm & 0x80 ? s_pal_dim[c] : s_pal[c];
            }
        }
        prev = dst;
        prev_m = m;
    }
}

/* Face features in figure units (measured from the reference). */
#define EYE_DX 11.6f      /* eye centres from the centre line */
#define EYE_DY 53.0f
#define BROW_DY 43.0f
#define MOUTH_DX 0.4f       /* +1 px right per user tweak 2026-11-24 (was -0.6f) */
#define MOUTH_DY 62.6f
#define BLUSH_DX 16.8f
#define BLUSH_DY 61.4f

/* A straight run of pixels in stage space (draw_line_on is mask-gated;
 * foreground props are not). */
static void plot_line(float x0, float y0, float x1, float y1, uint8_t c)
{
    int n = (int)(fmaxf(fabsf(x1 - x0), fabsf(y1 - y0)) + 1);
    for (int i = 0; i <= n; i++) {
        float f = n ? (float)i / n : 0;
        px(iround(x0 + (x1 - x0) * f - 0.5f), iround(y0 + (y1 - y0) * f - 0.5f), c);
    }
}

/* Singing variant (feature package): a hand mic for MP3 playback,
 * modelled on a classic vocal mic (SM58 style): a large spherical
 * mesh grille with a light band around its equator, a short black
 * neck and a long, slightly tapered black handle — no lettering.
 * The head sits in front of her chin, centred on the face with its
 * centre a little below the mouth, and lowers toward her chest as
 * the singing value fades; the handle always runs from the head
 * through the raised hand's tip, so the grip stays connected at
 * every blend. Colours are borrowed from the existing palette
 * (hair greys C_BH/C_BL/C_BM for the grille, near-black C_IRIS for
 * the body) — no new roles. */
static void draw_mic(const avatar_t *j, const limb_t *arm, float s, float bob)
{
    float hfx = 1.5f + (8.0f - 1.5f) * (1.0f - s);
    float hfy = 67.6f + (76.5f - 67.6f) * (1.0f - s);
    float hx, hy;
    avatar_xf(j, hfx, hfy, &hx, &hy);
    hy += bob;
    /* The grip: the hand end of the arm ellipse. */
    float tx = arm->x - sinf(arm->angle) * ARM_RY;
    float ty = arm->y + cosf(arm->angle) * ARM_RY;
    float dx = tx - hx, dy = ty - hy;
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 1.0f) {
        dx = 0.55f;
        dy = 0.83f;
    } else {
        dx /= len;
        dy /= len;
    }
    float pxn = -dy, pyn = dx;   /* handle perpendicular */

    const float R = 5.4f;   /* grille ball radius */

    /* Neck and handle: a stepped fill along the head -> hand axis.
     * The neck is a short wider collar tucked under the ball; the
     * handle runs from it through the hand and a little past it,
     * tapering as it goes. Drawn first, so the ball covers the top
     * of the neck. */
    float total = len + 3.4f;   /* end cap past the hand */
    for (float d = R * 0.35f; d < total; d += 0.5f) {
        float hw;
        if (d < R + 1.6f) {
            hw = 2.5f;   /* neck collar */
        } else {
            float f = (d - (R + 1.6f)) / fmaxf(total - (R + 1.6f), 1.0f);
            hw = 1.7f - 0.85f * f;   /* taper */
        }
        float cxp = hx + dx * d, cyp = hy + dy * d;
        plot_line(cxp - pxn * hw, cyp - pyn * hw, cxp + pxn * hw, cyp + pyn * hw, C_IRIS);
    }

    /* Head: a big mesh ball — silver-grey dither, a light band around
     * its equator standing slightly proud of the silhouette, shading
     * toward the lower right, and a small shine. Outlined so it reads
     * against both skin and hair. */
    int x0 = (int)floorf(hx - R - 2), x1 = (int)ceilf(hx + R + 2);
    int y0 = (int)floorf(hy - R - 1), y1 = (int)ceilf(hy + R + 1);
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            float ddx = x + 0.5f - hx, ddy = y + 0.5f - hy;
            float d = sqrtf(ddx * ddx + ddy * ddy);
            uint8_t c;
            if (fabsf(ddy) <= 0.8f && d <= R + 0.9f) {
                /* The equator band, slightly proud of the ball. */
                c = d > R + 0.35f ? C_BH : C_WHITE;
            } else if (d > R + 0.4f) {
                continue;
            } else if (d > R - 0.9f) {
                c = C_OUT;
            } else if (ddx < -1.6f && ddx > -3.6f && ddy < -2.2f && ddy > -4.2f) {
                c = C_WHITE;   /* shine */
            } else if (ddy > 0.8f && ddy <= 1.7f) {
                c = C_BM;   /* groove under the band */
            } else if (ddx * 0.6f + ddy * 0.8f > R * 0.42f) {
                c = ((x + y) & 1) ? C_BM : C_BL;   /* shaded mesh */
            } else {
                c = ((x + y) & 1) ? C_BL : C_BH;   /* mesh */
            }
            px(x, y, c);
        }
    }
}

/* ==== pack prop stamps (Chibi v3, SPEC 7.6) ====
 * A full-body pack cannot wear the shared ellipse arms - the arm
 * pass is sized for a face close-up, and on a small full-body figure
 * it only paints floating sleeve blobs. Instead the pack carries
 * small hand / hand+mic stamps drawn in the art's own idiom, placed
 * in the foreground at figure anchors (through avatar_xf, like the
 * eyes and mouth) with a pose table that translates the shared
 * avatar's gestures to full-body scale:
 *   tap / pet reaction - both hands up beside the face, wiggling;
 *   listening          - both hands up beside the face, still;
 *   thinking           - one hand to the chin;
 *   thinking + working - both hands tapping at the belly, alternating;
 *   speaking           - both hands at the waist, small speech bobs;
 *   singing            - the mic held at the mouth's side with
 *                        draw_mic's bob (sin(1.8t) * 0.45 * singing),
 *                        the free hand swaying with the level;
 *   error              - both hands up beside the face (startled);
 *   off                - one hand waving while the glow lasts;
 *   idle / boot / dizzy / sleepy - no props (hands stay in the art).
 * Opt-in per pack (MUSE_PACK_F_PROPS); packs without the flag never
 * reach this code and render bit-identically. */
static uint8_t prop_colour(char ch)
{
    switch (ch) {
    case '#': return C_IRIS;
    case 'S': return C_SKIN;
    case 's': return C_SKIND;
    case 'C': return C_COAT;
    case 'D': return C_COATD;
    case 'B': return C_BM;
    case 'b': return C_BH;
    case '2': return C_OUT2;
    case 'W': return C_WHITE;
    case 'G': return C_IRIS2;
    default:  return 0xFF;
    }
}

static void draw_prop_stamp(const char *const *rows, int n, float cx, float cy, bool mirror)
{
    for (int r = 0; r < n; r++) {
        int len = (int)strlen(rows[r]);
        int x0 = iround(cx) - len / 2;
        int y0 = iround(cy) - n / 2;
        for (int c = 0; c < len; c++) {
            uint8_t col = prop_colour(rows[r][mirror ? len - 1 - c : c]);
            if (col != 0xFF) {
                px(x0 + c, y0 + r, col);
            }
        }
    }
}

static void draw_pack_props(const muse_pixel_artpack_t *pk, const avatar_t *j,
                            muse_mode_t mode, float t, float happy, float level,
                            float singing, float speech_energy, bool working,
                            float sleepy, float dizzy, float fade)
{
    if (!pk->prop_hand) {
        return;
    }
    float lx, ly, rx, ry;
    avatar_xf(j, -(float)pk->prop_hand_dx, (float)pk->prop_hand_dy, &lx, &ly);
    avatar_xf(j, (float)pk->prop_hand_dx, (float)pk->prop_hand_dy, &rx, &ry);
    const char *const *hand = pk->prop_hand;
    const int hn = pk->prop_hand_n;

    if (mode == MUSE_MODE_OFF) {
        if (fade > 0.25f) {   /* the wave goodbye */
            draw_prop_stamp(hand, hn, rx + sinf(t * 5.0f) * 2.0f, ry - 6.0f, true);
        }
        return;
    }
    if (dizzy > 0.0f || sleepy > 0.3f) {
        return;
    }
    if (happy > 0.5f) {       /* tap / pet: both hands up, wiggling */
        float w = sinf(t * 14.0f) * 1.5f;
        draw_prop_stamp(hand, hn, lx + w, ly - fabsf(w), false);
        draw_prop_stamp(hand, hn, rx - w, ry - fabsf(w), true);
        return;
    }
    switch (mode) {
    case MUSE_MODE_LISTENING:
        draw_prop_stamp(hand, hn, lx, ly + 6.0f, false);
        draw_prop_stamp(hand, hn, rx, ry + 6.0f, true);
        break;
    case MUSE_MODE_THINKING:
        if (working) {        /* belly taps, alternating at 11 Hz */
            float b = sinf(t * 11.0f) * 1.5f;
            draw_prop_stamp(hand, hn, lx + 16.0f, ly + 34.0f + b, false);
            draw_prop_stamp(hand, hn, rx - 16.0f, ry + 34.0f - b, true);
        } else {              /* one hand to the chin */
            float cx, cy;
            avatar_xf(j, 18.0f, 76.0f, &cx, &cy);
            draw_prop_stamp(hand, hn, cx, cy, true);
        }
        break;
    case MUSE_MODE_SPEAKING:
        if (singing > 0.02f && pk->prop_mic) {
            float mx, my;
            avatar_xf(j, (float)pk->prop_mic_dx, (float)pk->prop_mic_dy, &mx, &my);
            my += sinf(t * 1.8f) * 0.45f * singing - level * 1.5f * singing;
            draw_prop_stamp(pk->prop_mic, pk->prop_mic_n, mx, my, false);
            draw_prop_stamp(hand, hn, lx + 18.0f + sinf(t * 2.2f) * 3.0f * singing,
                            ly + 30.0f, false);
        } else {
            float b = sinf(t * 9.0f) * 1.5f * speech_energy;
            draw_prop_stamp(hand, hn, lx + 20.0f, ly + 28.0f + b, false);
            draw_prop_stamp(hand, hn, rx - 20.0f, ry + 28.0f - b, true);
        }
        break;
    case MUSE_MODE_ERROR:
        draw_prop_stamp(hand, hn, lx, ly - 2.0f, false);
        draw_prop_stamp(hand, hn, rx, ry - 2.0f, true);
        break;
    default:
        break;
    }
}

/* ==== Verbatim RGB565 pack renderer (MUSE_PACK_F_RGB565) ====
 * Renders packs carrying an exact RGB565 base bitmap without palette
 * quantization, procedural outline repaint, or squash/stretch distortion.
 * In neutral rest pose the silhouette matches the source artwork verbatim;
 * animation is achieved via rigid integer translation, full-rect supplied
 * part-swap overlays for non-neutral eyes/mouth, supplied prop stamps, and
 * silhouette-safe background/perimeter decorations (never covering the face). */
#define RGB565_TRANSPARENT 0xF81F

static void blit_rect565(const uint16_t *src, int x0, int y0, int w, int h, bool mirror)
{
    if (!src) {
        return;
    }
    for (int r = 0; r < h; r++) {
        for (int c = 0; c < w; c++) {
            uint16_t v = src[r * w + (mirror ? (w - 1 - c) : c)];
            if (v != RGB565_TRANSPARENT) {
                px565(x0 + c, y0 + r, v);
            }
        }
    }
}

static void draw_eyes_overlay565(const muse_pixel_artpack_t *pk, int ox, int oy,
                                 float open, eye_style_t style)
{
    const uint16_t *el = NULL;
    const uint16_t *er = NULL;

    if (style == EYES_HAPPY) {
        el = pk->eye_happy_l;
        er = pk->eye_happy_r;
    } else if (style == EYES_SPIRAL) {
        int ph = s_spiral_phase & 3;
        el = pk->eye_spiral_l[ph] ? pk->eye_spiral_l[ph] : pk->eye_spiral_l[0];
        er = pk->eye_spiral_r[ph] ? pk->eye_spiral_r[ph] : pk->eye_spiral_r[0];
    } else if (style == EYES_X) {
        /* Main-line error state: spiral phase 0 held static (same swirl both eyes). */
        el = pk->eye_spiral_l[0];
        er = pk->eye_spiral_r[0];
    } else if (open < 0.5f) {
        el = pk->eye_shut_l;
        er = pk->eye_shut_r;
    } else if (style == EYES_WIDE) {
        el = pk->eye_wide_l;
        er = pk->eye_wide_r;
    } else if (pk->eye_open_l) {
        /* Round-27 featureless-base packs: the open eyes are a
         * complete table, not part of the base. */
        el = pk->eye_open_l;
        er = pk->eye_open_r;
    }

    if (el) {
        blit_rect565(el, pk->eye_lx + ox, pk->eye_ly + oy, pk->eye_pw, pk->eye_ph, false);
    }
    if (er) {
        blit_rect565(er, pk->eye_rx + ox, pk->eye_ry + oy, pk->eye_pw, pk->eye_ph, false);
    }
}

static void draw_mouth_overlay565(const muse_pixel_artpack_t *pk, int ox, int oy,
                                  mouth_t m, float open, float singing, float t)
{
    const uint16_t *ov = NULL;
    switch (m) {
    case MOUTH_TINY:
        ov = pk->mouth_tiny_565; /* NULL on base-mouth packs: no-op */
        break;
    case MOUTH_SMILE:
        ov = pk->mouth_smile_565;
        break;
    case MOUTH_GRIN:
        ov = pk->mouth_grin_565;
        break;
    case MOUTH_O:
        ov = pk->mouth_o_565;
        break;
    case MOUTH_HMM:
        ov = pk->mouth_hmm_565;
        break;
    case MOUTH_FLAT:
        ov = pk->mouth_flat_565;
        break;
    case MOUTH_TALK:
        if (singing > 0.3f) {
            /* Round 13 (SPEC 16.3): pakupaku - a lively open/close
             * alternation between his o mouth (open) and the
             * verbatim tiny mouth (closed) at ~2.4 Hz, with his
             * smile at the transitions. The voice openness biases
             * the cycle phase, so loud passages sit open a little
             * longer. (The old envelope-only cycle sat on the o
             * mouth almost permanently at a steady level: 119 of
             * 120 harness frames.) */
            float ph = t * 2.4f + open * 0.30f;
            float frac = ph - floorf(ph);
            if (frac < 0.52f) {
                ov = pk->mouth_o_565;
            } else if (frac < 0.64f) {
                ov = pk->mouth_smile_565;
            } else {
                ov = pk->mouth_tiny_565; /* closed phase */
            }
        } else {
            if (open >= 0.27f) {
                ov = pk->mouth_o_565;
            } else if (open >= 0.17f) {
                ov = pk->mouth_grin_565;
            } else if (open >= 0.08f) {
                ov = pk->mouth_smile_565;
            } else {
                ov = pk->mouth_tiny_565;
            }
        }
        break;
    }
    if (ov) {
        blit_rect565(ov, pk->mouth_px + ox, pk->mouth_py + oy, pk->mouth_pw, pk->mouth_ph, false);
    }
}

/* Round-15 expression brow overlays (SPEC section 18). Pairing
 * (his rule): the surprised brows belong to wide-open eyes and to
 * the ERROR "!" state; happy brows to the tap-happy expression;
 * thinking brows to the thinking state. Raised brows obey the
 * hair-on-top rule: a stamp cell whose figure-space base pixel is
 * hair is skipped, so the hair renders over the brow. */
static void blit_brow_hairclip(const muse_pixel_artpack_t *pk,
                               const uint16_t *src, int x0, int y0,
                               int w, int h, int ox, int oy)
{
    if (!src || !pk->hair_mask) {
        return;
    }
    for (int r = 0; r < h; r++) {
        for (int c = 0; c < w; c++) {
            uint16_t v = src[r * w + c];
            if (v == RGB565_TRANSPARENT) {
                continue;
            }
            int fx = x0 + c - ox, fy = y0 + r - oy;
            if (fx >= 0 && fx < W && fy >= 0 && fy < H &&
                pk->hair_mask[fy * W + fx]) {
                continue;
            }
            px565(x0 + c, y0 + r, v);
        }
    }
}

static void draw_brows_overlay565(const muse_pixel_artpack_t *pk,
                                  int ox, int oy, muse_mode_t mode,
                                  eye_style_t style, float happy,
                                  int working)
{
    const uint16_t *bl = NULL, *br = NULL;
    int raised = 0;
    if (happy > 0.2f) {
        bl = pk->brow_happy_l; br = pk->brow_happy_r;
    } else if (mode == MUSE_MODE_ERROR) {
        bl = pk->brow_surprised_l; br = pk->brow_surprised_r; raised = 1;
    } else if (style == EYES_WIDE) {
        bl = pk->brow_surprised_l; br = pk->brow_surprised_r; raised = 1;
    } else if (mode == MUSE_MODE_THINKING && !working) {
        bl = pk->brow_thinking_l; br = pk->brow_thinking_r;
    }
    if (!bl || !br) {
        /* Round-27 featureless-base packs: fall back to the neutral
         * brows so the face is never browless. Plain blit below (not
         * hair-clipped): the neutral footprint is the base's own
         * brow, repainted exactly. */
        bl = pk->brow_neutral_l; br = pk->brow_neutral_r;
        if (!bl || !br) {
            return;
        }
    }
    if (raised) {
        blit_brow_hairclip(pk, bl, pk->brow_lx + ox, pk->brow_ly + oy,
                           pk->brow_lw, pk->brow_ph, ox, oy);
        blit_brow_hairclip(pk, br, pk->brow_rx + ox, pk->brow_ly + oy,
                           pk->brow_rw, pk->brow_ph, ox, oy);
        return;
    }
    blit_rect565(bl, pk->brow_lx + ox, pk->brow_ly + oy,
                 pk->brow_lw, pk->brow_ph, false);
    blit_rect565(br, pk->brow_rx + ox, pk->brow_ly + oy,
                 pk->brow_rw, pk->brow_ph, false);
}

static void draw_pack_props565(const muse_pixel_artpack_t *pk, int ox, int oy,
                               muse_mode_t mode, float t, float happy, float level,
                               float singing, float speech_energy, bool working,
                               float sleepy, float dizzy, float fade)
{
    (void)level;
    const uint16_t *hand = pk->prop_hand_565;
    int hw = pk->prop_hand_w, hh = pk->prop_hand_h;
    if (!hand) {
        return;
    }

    if (mode == MUSE_MODE_OFF) {
        if (fade > 0.25f) {
            int wx = iround(sinf(t * 5.0f) * 2.0f);
            blit_rect565(hand, pk->hand_face_rx + ox + wx, pk->hand_face_ry + oy - 4, hw, hh, true);
        }
        return;
    }
    if (dizzy > 0.0f || sleepy > 0.3f) {
        return;
    }
    if (happy > 0.2f) {
        float amp = happy > 0.6f ? 2.0f : 1.0f;
        float w = sinf(t * 14.0f) * amp;
        int wx = iround(w), wy = iround(fabsf(w));
        blit_rect565(hand, pk->hand_face_lx + ox + wx, pk->hand_face_ly + oy - wy, hw, hh, false);
        blit_rect565(hand, pk->hand_face_rx + ox - wx, pk->hand_face_ry + oy - wy, hw, hh, true);
        return;
    }
    switch (mode) {
    case MUSE_MODE_LISTENING: {
        int b = iround(sinf(t * 3.0f) * 1.0f);
        /* Round 15 (SPEC section 18): packs carrying ear
         * anchors put both hands at the ears (approved
         * positions, +/-1 bob kept); other packs keep the
         * face anchors. */
        if (pk->hand_ear_ly) {
            blit_rect565(hand, pk->hand_ear_lx + ox, pk->hand_ear_ly + oy + b, hw, hh, false);
            blit_rect565(hand, pk->hand_ear_rx + ox, pk->hand_ear_ly + oy + b, hw, hh, true);
        } else {
            blit_rect565(hand, pk->hand_face_lx + ox, pk->hand_face_ly + oy + 4 + b, hw, hh, false);
            blit_rect565(hand, pk->hand_face_rx + ox, pk->hand_face_ry + oy + 4 + b, hw, hh, true);
        }
        break;
    }
    case MUSE_MODE_THINKING:
        if (working) {
            int b = iround(sinf(t * 11.0f) * 1.5f);
            blit_rect565(hand, pk->hand_belly_lx + ox, pk->hand_belly_ly + oy + b, hw, hh, false);
            blit_rect565(hand, pk->hand_belly_rx + ox, pk->hand_belly_ry + oy - b, hw, hh, true);
        } else {
            int b = iround(sinf(t * 2.4f) * 0.8f);
            blit_rect565(hand, pk->hand_chin_x + ox, pk->hand_chin_y + oy + b, hw, hh, true);
        }
        break;
    case MUSE_MODE_SPEAKING:
        if (singing > 0.02f && pk->prop_mic_565) {
            /* Mic at authoritative anchor (66, 83): bobs by {0, +1} px only
             * so it stays at mouth height with zero pixels inside either eye rect. */
            int mic_bob = sinf(t * 3.6f) > 0.0f ? 1 : 0;
            blit_rect565(pk->prop_mic_565, pk->mic_ax + ox, pk->mic_ay + oy + mic_bob,
                         pk->prop_mic_w, pk->prop_mic_h, false);
            int sway_x = iround(sinf(t * 2.2f) * 2.0f * singing);
            blit_rect565(hand, pk->hand_waist_lx + ox + sway_x, pk->hand_waist_ly + oy, hw, hh, false);
        } else {
            int b = iround(sinf(t * 9.0f) * 1.5f * speech_energy);
            blit_rect565(hand, pk->hand_waist_lx + ox, pk->hand_waist_ly + oy + b, hw, hh, false);
            blit_rect565(hand, pk->hand_waist_rx + ox, pk->hand_waist_ry + oy - b, hw, hh, true);
        }
        break;
    case MUSE_MODE_ERROR:
        blit_rect565(hand, pk->hand_face_lx + ox, pk->hand_face_ly + oy - 2, hw, hh, false);
        blit_rect565(hand, pk->hand_face_rx + ox, pk->hand_face_ry + oy - 2, hw, hh, true);
        break;
    default:
        break;
    }
}

/* Perimeter ambient twinkles for RGB565 idle/active states (drawn into s_fb
 * and composited with skip_mask=true so they never touch the silhouette). */
static void draw_idle_twinkles565(float t, float fade)
{
    static const int8_t PTS[6][2] = {
        { 14, 24 }, { 112, 22 }, { 8, 52 }, { 119, 50 }, { 16, 108 }, { 111, 106 }
    };
    if (fade < 0.2f) {
        return;
    }
    for (int i = 0; i < 6; i++) {
        float tw = 0.5f + 0.5f * sinf(t * 3.1f + i * 1.15f);
        draw_sparkle(PTS[i][0], PTS[i][1], tw * fade, (i & 1) != 0);
    }
}

/* Singing equalizer bars + floating pixel eighth notes, strictly in the
 * background/perimeter outside the character silhouette (skip_mask=true). */
static void draw_singing_eq565(float t, float level, float singing)
{
    static const uint8_t BAR_X[10] = { 10, 13, 16, 19, 22, 104, 107, 110, 113, 116 };
    static const char *const NOTE[] = {
        "..##.",
        "..#.#",
        "..#..",
        "..#..",
        ".##..",
        "###..",
        ".##.."
    };
    float amp = clampf(0.45f + level * 0.65f, 0.35f, 1.0f) * singing;
    int base_y = 99;
    for (int i = 0; i < 10; i++) {
        int band = i < 5 ? i : (9 - i);
        float wave = 0.5f + 0.5f * sinf(t * (6.2f + band * 2.1f) + i * 1.45f);
        int h = 6 + iround((0.25f + 0.75f * wave) * 22.0f * amp);
        if (h > 28) h = 28;
        int x = BAR_X[i];
        for (int r = 0; r < h; r++) {
            int y = base_y - r;
            uint8_t col = r < 7 ? C_G3 : r < 14 ? C_G2 : r < 21 ? C_G1 : C_G0;
            px(x, y, col);
            px(x + 1, y, col);
        }
        /* Bright peak cap */
        px(x, base_y - h, C_WHITE);
        px(x + 1, base_y - h, C_WHITE);
    }
    /* Two floating eighth notes in upper-left and upper-right perimeter */
    for (int i = 0; i < 2; i++) {
        float ph = fracf(t * 0.55f + i * 0.5f);
        int nx = i == 0 ? (15 + iround(sinf(ph * TAU) * 3.0f))
                        : (106 + iround(cosf(ph * TAU) * 3.0f));
        int ny = iround(30.0f - ph * 16.0f);
        stamp(NOTE, 7, nx, ny, i == 0 ? C_ACC : C_G0, C_WHITE);
    }
}

/* Orbiting dizzy stars above the crown (strictly outside silhouette). */
static void draw_dizzy_stars565(float cx, float top_y, float t, float dizzy)
{
    if (dizzy < 0.3f) {
        return;
    }
    for (int i = 0; i < 3; i++) {
        float a = t * 4.5f + i * (TAU / 3.0f);
        int sx = iround(cx + cosf(a) * 36.0f);
        int sy = iround(top_y + 7.0f + sinf(a) * 4.0f);
        uint8_t col = i == 0 ? C_WHITE : (i == 1 ? C_G0 : C_ACC);
        px(sx, sy, col);
        px(sx - 1, sy, col);
        px(sx + 1, sy, col);
        px(sx, sy - 1, col);
        px(sx, sy + 1, col);
    }
}

/* Hearts placed in the open upper-left/right arc outside Tema's hair. */
static void draw_hearts565(float cx, float top, float t, float amount)
{
    static const char *const HEART[] = { ".##...##.", "#oo######", "#########", "#########",
                                         ".#######.", "..#####..", "...###...", "....#...." };
    for (int i = 0; i < 2; i++) {
        float ph = fracf(t * 0.9f + i * 0.5f);
        if (ph > amount) {
            continue;
        }
        int hx = iround(cx + (i ? 38 : -46) + sinf(ph * TAU + i) * 3);
        int hy = iround(top + 12 - ph * 14);
        stamp(HEART, 8, hx, hy, C_HEART, C_WHITE);
    }
}

/* Crisp pixel crescent moon in upper-left background when sleepy. */
static void draw_sleep_moon565(int x0, int y0)
{
    static const char *const MOON[] = {
        "..###.",
        ".##...",
        "##....",
        "##....",
        ".##...",
        "..###."
    };
    stamp(MOON, 6, x0, y0, C_G0, C_WHITE);
}

static void composite_fb_to_rgb565(bool skip_mask)
{
    for (int i = 0; i < W * H; i++) {
        uint8_t c = s_fb[i];
        if (c != 0xFF && (!skip_mask || s_mask[i] == M_NONE)) {
            s_fb565[i] = s_pal[c];
        }
    }
}

/* Observability: frames rendered so far, read by the console status
 * (a frozen face shows a counter that stops advancing). */
static unsigned s_frame_count;

unsigned muse_pixel_frame_count(void)
{
    return s_frame_count;
}

/* ---- VERBATIM packs (Tema v4, SPEC section 8) -----------------------
 * A pack flagged MUSE_PACK_F_VERBATIM is the picture itself: the base
 * bitmap is blitted 1:1 and the states are whole-rectangle swaps of
 * parts cut from that same picture (eyes, mouth, hand/mic props), at
 * the picture's own coordinates. No deformation, no procedural face
 * parts, no outline pass, no aura/sparkles, no state glyphs. Motion is
 * part swaps plus integer-cell stamp shifts only. The state SELECTION
 * mirrors the shared path's rules; only the drawing differs. The
 * verbatim stamp alphabet covers the whole palette: '.' transparent,
 * '0'-'9' indices 0-9, 'a'-'v' indices 10-31. */
static void v_stamp(const char *const *rows, int n, int x0, int y0)
{
    if (!rows) {
        return;
    }
    for (int r = 0; r < n; r++) {
        const char *row = rows[r];
        if (!row) {
            continue;
        }
        for (int c = 0; row[c]; c++) {
            char ch = row[c];
            if (ch == '.') {
                continue;
            }
            int v = (ch >= '0' && ch <= '9') ? ch - '0' : ch - 'a' + 10;
            px(x0 + c, y0 + r, (uint8_t)v);
        }
    }
}

static void draw_verbatim_frame(const muse_pixel_artpack_t *pk,
                                const muse_pose_t *p, muse_mode_t mode,
                                float blink, float happy, float sleepy,
                                float weak, float dizzy, float singing,
                                bool working, float fade, float t,
                                float level, const muse_speaking_t *speech)
{
    /* 1. the picture, verbatim (identity sampling; the background was
     * already filled with C_BG by the caller). */
    for (int i = 0; i < W * H; i++) {
        if (pk->part[i] != M_NONE) {
            s_fb[i] = pk->base[i];
        }
    }

    /* 2. eyes: state selection mirrors the shared path; the swap is a
     * whole-rectangle stamp, blink included (no lid band). */
    float open = 1.0f - blink;
    int style = 0;   /* 0 normal, 1 wide, 2 happy, 3 x */
    switch (mode) {
    case MUSE_MODE_BOOT:
        open = p->mode_t < 0.9f ? 0.0f : clampf((p->mode_t - 0.9f) / 0.3f, 0, 1);
        break;
    case MUSE_MODE_LISTENING:
        style = 1;
        break;
    case MUSE_MODE_THINKING:
        open *= working ? 1.0f : 0.85f;
        break;
    case MUSE_MODE_SPEAKING:
        if (speech->heard_voice && speech->quiet > .52f) {
            style = 2;
        }
        if (speech->eye_wide > .4f) {
            style = 1;
        }
        break;
    case MUSE_MODE_ERROR:
        style = 3;
        break;
    case MUSE_MODE_OFF:
        open = clampf((1.0f - p->mode_t / 1.0f) * 1.5f, 0, 1);
        break;
    default:
        break;
    }
    if (happy > 0.2f) {
        style = 2;
    }
    if (sleepy > 0) {
        open *= 1.0f - 0.85f * sleepy;
    }
    if (weak > 0) {
        open *= 1.0f - 0.45f * weak;
    }
    if (dizzy > 0.5f) {
        style = 3;
    }
    const char *const *el, *const *er;
    if (style == 2) {
        el = pk->veye_happy_l; er = pk->veye_happy_r;
    } else if (style == 3) {
        /* Dizzy: a pack carrying verbatim spiral tables (v7, SPEC
         * section 11) draws them at the renderer's latched spiral
         * phase - the same 4-phase / ~120 ms contract as the shared
         * path - with the X tables as the fallback for packs without
         * spirals. The phase is 0 outside a dizzy spell, so ERROR
         * (which also selects this style) shows the static phase-0
         * spiral on such packs. Packs without vspiral tables take
         * the veye_x branch exactly as before. */
        int ph = s_spiral_phase & 3;
        if (pk->vspiral_l[ph] && pk->vspiral_r[ph]) {
            el = pk->vspiral_l[ph]; er = pk->vspiral_r[ph];
        } else if (pk->vspiral_l[0] && pk->vspiral_r[0]) {
            el = pk->vspiral_l[0]; er = pk->vspiral_r[0];
        } else {
            el = pk->veye_x_l; er = pk->veye_x_r;
        }
    } else if (style == 1 && open >= 0.5f) {
        el = pk->veye_wide_l; er = pk->veye_wide_r;
    } else if (open >= 0.5f) {
        el = pk->veye_open_l; er = pk->veye_open_r;
    } else {
        el = pk->veye_shut_l; er = pk->veye_shut_r;
    }
    v_stamp(el, pk->veye_n, pk->v_eye_l_x, pk->v_eye_l_y);
    v_stamp(er, pk->veye_n, pk->v_eye_r_x, pk->v_eye_r_y);

    /* 3. mouth: the art's own mouth rectangle and its pixel edits. */
    const char *const *mo = pk->vmouth_tiny;
    switch (mode) {
    case MUSE_MODE_LISTENING:
        mo = pk->vmouth_o;
        break;
    case MUSE_MODE_THINKING:
        mo = working ? pk->vmouth_tiny : pk->vmouth_hmm;
        break;
    case MUSE_MODE_SPEAKING: {
        float mopen = clampf(speech->mouth * (speech->heard_voice ? 2.0f / 3.0f : .5f),
                             0, .45f + .13f * singing);
        if (speech->heard_voice && speech->quiet > .52f) {
            mo = pk->vmouth_smile;
        } else if (mopen > .16f &&
                   (!speech->heard_voice || level < speech->energy * .8f)) {
            mo = pk->vmouth_o;
        }
        break;
    }
    case MUSE_MODE_ERROR:
        mo = pk->vmouth_flat;
        break;
    case MUSE_MODE_OFF:
        mo = pk->vmouth_smile;
        break;
    default:
        break;
    }
    if (happy > 0.2f) {
        mo = pk->vmouth_grin;
    }
    if (weak > 0.4f && happy <= 0.2f) {
        mo = pk->vmouth_flat;
    }
    v_stamp(mo, pk->vmouth_n, pk->v_mouth_x, pk->v_mouth_y);

    /* 4. props at fixed anchors; animation is integer-cell shifts. */
    const char *const *hand = pk->vprop_hand;
    int hn = pk->vprop_hand_n;
    if (hand && !(dizzy > 0.0f || sleepy > 0.3f)) {
        if (happy > 0.5f) {          /* tap / pet: both hands up, wiggling */
            int wig = ((int)(t * 7.0f) % 2) ? 1 : -1;
            v_stamp(hand, hn, pk->v_hand_face_l_x, pk->v_hand_face_l_y + wig);
            v_stamp(hand, hn, pk->v_hand_face_r_x, pk->v_hand_face_r_y - wig);
        } else if (mode == MUSE_MODE_LISTENING || mode == MUSE_MODE_ERROR) {
            v_stamp(hand, hn, pk->v_hand_face_l_x, pk->v_hand_face_l_y);
            v_stamp(hand, hn, pk->v_hand_face_r_x, pk->v_hand_face_r_y);
        } else if (mode == MUSE_MODE_THINKING) {
            if (working) {           /* belly taps, alternating */
                int alt = (int)(t * 11.0f) % 2;
                v_stamp(hand, hn, pk->v_hand_belly_l_x, pk->v_hand_belly_l_y + (alt ? 1 : 0));
                v_stamp(hand, hn, pk->v_hand_belly_r_x, pk->v_hand_belly_r_y + (alt ? 0 : 1));
            } else {                 /* one hand at the chin */
                v_stamp(hand, hn, pk->v_hand_chin_x, pk->v_hand_chin_y);
            }
        } else if (mode == MUSE_MODE_SPEAKING) {
            if (singing > 0.02f && pk->vprop_mic) {
                int bob = (int)(t * 3.6f) % 2;
                int sway = ((int)(t * 2.2f) % 2) ? 1 : -1;
                v_stamp(hand, hn, pk->v_hand_waist_l_x + sway, pk->v_hand_waist_l_y);
                v_stamp(pk->vprop_mic, pk->vprop_mic_n, pk->v_mic_x, pk->v_mic_y + bob);
            } else {
                v_stamp(hand, hn, pk->v_hand_waist_l_x, pk->v_hand_waist_l_y);
                v_stamp(hand, hn, pk->v_hand_waist_r_x, pk->v_hand_waist_r_y);
            }
        } else if (mode == MUSE_MODE_OFF) {
            if (fade > 0.25f) {      /* waving goodbye */
                int wv = (int)(t * 5.0f) % 2;
                v_stamp(hand, hn, pk->v_hand_face_r_x + wv, pk->v_hand_face_r_y);
            }
        }
    }
}

#if defined(MUSE_PIXEL_PACK_BLOBS)
/* A frame holds the pack lock for its whole draw: a switch can swap the
 * active pack and free the old block only between frames. */
static void render_frame(const muse_pose_t *p);

void muse_pixel_render(const muse_pose_t *p)
{
    muse_pack_lock();
    render_frame(p);
    muse_pack_unlock();
}

static void render_frame(const muse_pose_t *p)
#else
void muse_pixel_render(const muse_pose_t *p)
#endif
{
    static muse_speaking_t speech;
    s_frame_count++;
    /* Round 16 (SPEC 19.3): Built-in is the pristine upstream stock
     * renderer, which owns its whole animation state; delegate
     * before any of this file's state moves. Pack frames clear the
     * flag and take the shared path below, untouched. */
    artpack_resolve();
    if (!s_active) {
        muse_pixel_stock_render(p);
        s_stock_frame = true;
        return;
    }
    s_stock_frame = false;
    static bool s_luts;
    if (!s_luts) {
        init_luts();
        s_luts = true;
    }
    float dt = s_eyes.last_t > 0 ? clampf(p->t - s_eyes.last_t, 0, 0.2f) : 0.04f;
    s_eyes.last_t = p->t;

    muse_mode_t mode = p->mode;
    /* Powering down: she waves, then nods off as the glow fades. */
    float fade = mode == MUSE_MODE_OFF ? clampf(1.0f - p->mode_t / 1.3f, 0, 1) : 1.0f;
    float happy = mode == MUSE_MODE_ERROR ? 0.0f : p->happy;
    /* Feature package reactions (2026-11-25). The coefficients are 0 unless
     * the UI feeds them, so every existing frame is bit-identical while
     * they are inactive (verified against v3 on the host renderer). */
    float dizzy = mode == MUSE_MODE_ERROR ? 0.0f : clampf(p->dizzy, 0, 1);
    float tilt = clampf(p->tilt, -1, 1);
    float sleepy = mode == MUSE_MODE_IDLE ? clampf(p->sleepy, 0, 1) : 0.0f;
    float weak = mode == MUSE_MODE_IDLE ? clampf(p->weak, 0, 1) : 0.0f;
    static float s_weak_s, s_sleepy_s;
    float ease = clampf(dt * 1.5f, 0, 1);
    s_weak_s += (weak - s_weak_s) * ease;
    s_sleepy_s += (sleepy - s_sleepy_s) * ease;
    weak = s_weak_s;
    sleepy = s_sleepy_s;
    /* Singing variant (feature package): raised by the MP3 worker while
     * music plays. Voice replies never set it, and the smoothed value
     * stays exactly 0 while it is unset, so every frame with
     * singing == 0 is bit-identical to the plain SPEAKING path. */
    float singing = mode == MUSE_MODE_SPEAKING ? clampf(p->singing, 0, 1) : 0.0f;
    static float s_sing_s;
    s_sing_s += (singing - s_sing_s) * clampf(dt * 4.0f, 0, 1);
    if (singing == 0 && s_sing_s < 0.002f) s_sing_s = 0;
    singing = s_sing_s;
    /* Smoothed level for the singing free-hand gesture; it is read
     * only while singing, so it never affects a singing == 0 frame. */
    static float s_sing_lvl;
    s_sing_lvl += (clampf(p->level, 0, 1) - s_sing_lvl) * clampf(dt * 5.0f, 0, 1);
    float level = p->level;
    float t = p->t;
    /* Latch the dizzy spell's start so the spiral phase is a pure
     * function of the elapsed dizzy time. */
    if (dizzy > 0.5f) {
        if (s_dizzy_since < 0) s_dizzy_since = t;
    } else {
        s_dizzy_since = -1.0f;
    }
    s_spiral_phase = s_dizzy_since >= 0 ? (int)((t - s_dizzy_since) / 0.12f) % 4 : 0;
    bool working = mode == MUSE_MODE_THINKING && p->working > 0.5f;
    muse_speaking_update(&speech, mode == MUSE_MODE_SPEAKING, dt, p->mode_t, level);

    update_palette(working ? &WORKING_SCHEME : &SCHEMES[mode], dt);
    float blink = eyes_update(p, dt);

    memset(s_fb, C_BG, sizeof(s_fb));

    /* VERBATIM packs (SPEC section 8): the picture is the picture -
     * base blit plus rectangle part swaps only. The whole shared path
     * below (deformation, procedural layers, state glyphs) is skipped;
     * packs without the flag never take this branch. */
    {
        const muse_pixel_artpack_t *vpk = cur_pack();
        if (vpk->flags & MUSE_PACK_F_VERBATIM) {
            draw_verbatim_frame(vpk, p, mode, blink, happy, sleepy, weak,
                                dizzy, singing, working, fade, t, level, &speech);
            return;
        }
    }

    /* ---- body motion ---- */
    float bob, breathe_rate = 2.0f, lean = 0, hop = 0;
    switch (mode) {
    case MUSE_MODE_LISTENING:
        bob = (sinf(t * 3.0f) - 1.0f) * 0.3f;
        break;
    case MUSE_MODE_THINKING:
        if (working) {
            bob = (sinf(t * 4.2f) - 1.0f) * 0.25f;
        } else {
            bob = (sinf(t * 2.4f) - 1.0f) * 0.4f;
            lean = sinf(t * 1.3f) * 1.2f;
        }
        break;
    case MUSE_MODE_SPEAKING:
        bob = (sinf(t * 2.5f) - 1.0f) * 0.15f - speech.energy * 0.3f;
        lean = (speech.lift[1] - speech.lift[0]) * .65f;
        if (singing > 0) {
            /* Music groove instead of speech gestures: a slow sway and
             * a dip that follows the level. */
            lean = lean * (1.0f - singing) + sinf(t * 2.2f) * 0.5f * singing;
            bob -= level * 0.35f * singing;
        }
        break;
    case MUSE_MODE_ERROR:
        bob = 1.0f;
        lean = sinf(t * 18.0f) * (p->mode_t < 0.6f ? 1.0f : 0.0f);
        break;
    default:
        bob = (sinf(t * 1.8f) - 1.0f) * 0.5f;   /* rises from the traced pose */
        break;
    }
    if (happy > 0) {
        hop = fabsf(sinf(t * 9.0f)) * 3.0f * happy;
    }
    if (dizzy > 0) {
        lean += sinf(t * 6.0f) * 2.2f * dizzy;   /* wobble while shaken */
    }
    if (tilt != 0) {
        lean += tilt * 2.0f;                     /* lean with the device */
    }
    if (sleepy > 0) {
        bob += sleepy * (sinf(t * 0.9f) * 0.9f + 0.5f);   /* slow nod + droop */
    }
    if (weak > 0) {
        bob *= 1.0f - 0.5f * weak;               /* shallower breathing */
    }

    /* Boot: she pops up from a squash, then opens her eyes. */
    float boot = mode == MUSE_MODE_BOOT ? clampf(p->mode_t / 1.4f, 0, 1) : 1.0f;
    float pop = mode == MUSE_MODE_BOOT ? clampf(p->mode_t / 0.6f, 0, 1) : 1.0f;
    float squash = 1.0f - (1.0f - pop) * 0.35f + sinf(pop * 3.1416f) * 0.06f;

    float breathe = sinf(t * breathe_rate + 1.0f) * 0.03f;
    lean *= 2.0f;
    bob *= 2.0f;
    hop *= 2.0f;
    if (mode == MUSE_MODE_SPEAKING) {
        bob += speech.nod * 1.6f;
    }

    /* The active pack may carry its own figure geometry (MUSE_PACK_F_GEO);
     * with any other pack — and for the Built-in avatar — every value
     * below is the shared constant it replaces, so frames are unchanged. */
    const muse_pixel_artpack_t *pk = cur_pack();
    bool geo = (pk->flags & MUSE_PACK_F_GEO) != 0;
    s_use_rgb565 = (pk->flags & MUSE_PACK_F_RGB565) && pk->base_rgb565 != NULL;

    avatar_t j;
    j.cx = 64.0f + tilt * 3.0f;
    j.foot = geo ? pk->foot : 112.0f;
    j.fig_h = geo ? pk->fig_h : FIG_H;
    j.sx = (1 + breathe) * (2.0f - squash) + level * 0.04f;
    j.sy = (1 - breathe) * squash;
    j.lean = lean;
    j.bob = bob;
    j.hop = hop;
    j.top = j.foot - j.fig_h * j.sy + bob - hop;
    j.cy = j.top + 40.0f * j.sy;
    j.a = (geo ? pk->fig_a : FIG_HAIR_A) * j.sx;

    float face_x, face_y;   /* the face's anchor, for rings and waves */
    avatar_xf(&j, 0, geo ? pk->eye_dy - 1.0f : 52.0f, &face_x, &face_y);

    /* ---- background layers ---- */
    float aura_r = 56.0f + level * 8.0f + sinf(t * 1.5f) * 2.0f;
    float aura_s = (0.75f * boot + level * 0.4f) * fade;
    draw_aura(j.cx + lean * 0.5f, j.cy + 6, aura_r, aura_s);
    if (mode == MUSE_MODE_LISTENING) {
        draw_rings(face_x, face_y, t, level, 0.9f);
    } else if (mode == MUSE_MODE_SPEAKING) {
        draw_rings(face_x, face_y, t, level, 0.6f);
    }
    draw_shadow(j.cx, 115.0f, 20.0f - hop * 0.8f);

    float spk_speed = working ? 1.8f : mode == MUSE_MODE_THINKING ? 2.8f : mode == MUSE_MODE_LISTENING ? 1.2f
                    : mode == MUSE_MODE_SPEAKING ? 1.5f : 0.6f;
    int spk_count = mode == MUSE_MODE_BOOT ? (int)(boot * 6) : working ? 3 : (int)(6 * fade);
    draw_sparkles(p, j.cx, j.cy, false, spk_speed, spk_count);

    /* ---- arms: jacket sleeves ---- */
    limb_t arms[2];
    float ay = j.foot - 20.0f - hop;   /* resting sleeve centre: hands at the hip, like the plush */
    float sadx = 12.2f;                /* resting sleeves line up with the stub's edge */
    switch (mode) {
    case MUSE_MODE_LISTENING:
        /* Hands raised beside the face, like cupping an ear. */
        arms[0] = (limb_t){ face_x - j.a + 3.0f, face_y + 8.0f, -2.6f };
        arms[1] = (limb_t){ face_x + j.a - 3.0f, face_y + 8.0f, 2.6f };
        break;
    case MUSE_MODE_THINKING:
        if (working) {
            /* Both hands in front, tapping away in turn. */
            float tap_l = fmaxf(0, sinf(t * 11.0f)) * 3.2f;
            float tap_r = fmaxf(0, -sinf(t * 11.0f)) * 3.2f;
            arms[0] = (limb_t){ j.cx - 10.0f, ay + 2.0f - tap_l, -1.15f };
            arms[1] = (limb_t){ j.cx + 10.0f, ay + 2.0f - tap_r, 1.15f };
        } else {
            /* One hand up to the chin. */
            arms[0] = (limb_t){ j.cx - sadx, ay, -0.06f };
            arms[1] = (limb_t){ face_x + 13.0f, face_y + 21.0f, 1.9f };
        }
        break;
    case MUSE_MODE_OFF: {
        float w = sinf(t * 12.0f) * 0.35f * fade;
        arms[0] = (limb_t){ j.cx - sadx, ay, -0.06f };
        arms[1] = (limb_t){ j.cx + j.a + 3.0f, face_y + 2.0f, -2.3f - w };
        break;
    }
    case MUSE_MODE_SPEAKING: {
        for (int i = 0; i < 2; i++) {
            float side = i ? 1 : -1;
            arms[i] = (limb_t){ j.cx + side * (sadx + 3.0f + speech.extend[i] * 8.0f - speech.inward[i] * 13.0f),
                                ay - speech.lift[i] * 10.0f - speech.extend[i] * 4.0f,
                                -side * (.10f + speech.lift[i] * 1.2f) + side * speech.inward[i] * 1.8f +
                                    speech.wrist[i] * .4f };
            /* Cap the gesture at chin height: the top of the hand end (the
             * cuff and skin tip, the part of the arm ellipse with v >= 0.28)
             * must stay at or below the chin (stage y 85), so a raised hand
             * sweeps at chin level instead of crossing the eyes. The cap
             * only pushes the arm down; angle and sideways travel are kept,
             * and the gentler lift (10, was 20) and swing (1.2, was 2.0)
             * mean it only bites at the peaks of a gesture. */
            float sn = sinf(arms[i].angle), cs = cosf(arms[i].angle);
            float n = sqrtf((ARM_RX * sn) * (ARM_RX * sn) + (ARM_RY * cs) * (ARM_RY * cs));
            float vstar = n > 0 ? -(ARM_RY * cs) / n : 1.0f;
            float top = vstar >= 0.28f
                            ? -n
                            : fminf(-0.96f * fabsf(ARM_RX * sn) + 0.28f * ARM_RY * cs, ARM_RY * cs);
            if (arms[i].y + top < 85.0f) {
                arms[i].y = 85.0f - top;
            }
        }
        if (singing > 0) {
            /* Singing poses, blended by the smoothed singing value so
             * both hands rise and settle instead of snapping.
             * The mic hand (screen-right) is pinned at its resting
             * shoulder anchor — the shoulder end of arms[1]'s resting
             * pose, the mirror of the free hand's anchor below — and
             * rotates from there toward the grip (the hand tip of the
             * earlier pose: centre figure (8.0, 83.1), angle 2.62).
             * The rigid arm is longer than the anchor-to-grip
             * distance, so the tip lands a little past the grip along
             * the same ray; draw_mic draws the handle head -> tip, so
             * the hand still grips it. The bob rides on the grip
             * target, keeping the shoulder exactly pinned while hand
             * and mic head bob as before.
             * The free hand swings from its shoulder: its target is
             * the resting arm rotated about the resting shoulder end
             * by an angle that follows the smoothed level, so the
             * shoulder end stays pinned while the hand travels. */
            float mbob = sinf(t * 1.8f) * 0.45f * singing;
            float s1x = (j.cx + sadx) + sinf(0.06f) * ARM_RY;
            float s1y = ay - cosf(0.06f) * ARM_RY;
            float mgx, mgy;
            avatar_xf(&j, 8.0f, 83.1f, &mgx, &mgy);
            float gpx = mgx - sinf(2.62f) * ARM_RY;
            float gpy = mgy + cosf(2.62f) * ARM_RY + mbob;
            float gdx = gpx - s1x, gdy = gpy - s1y;
            float glen = sqrtf(gdx * gdx + gdy * gdy);
            float ux = gdx / glen, uy = gdy / glen;
            float mang = atan2f(-ux, uy);
            arms[1].x += (s1x + ux * ARM_RY - arms[1].x) * singing;
            arms[1].y += (s1y + uy * ARM_RY - arms[1].y) * singing;
            arms[1].angle += (mang - arms[1].angle) * singing;
            float shx = (j.cx - sadx) + sinf(-0.06f) * ARM_RY;
            float shy = ay - cosf(-0.06f) * ARM_RY;
            float gl = s_sing_lvl;
            float sway = sinf(t * 1.8f + 0.6f);
            float th = -0.02f + 0.70f * gl + sway * (0.10f + 0.16f * gl);
            arms[0].x += ((shx - sinf(th) * ARM_RY) - arms[0].x) * singing * 0.85f;
            arms[0].y += ((shy + cosf(th) * ARM_RY) - arms[0].y) * singing * 0.85f;
            arms[0].angle += (th - arms[0].angle) * singing * 0.85f;
        }
        break;
    }
    default: {
        float sway = sinf(t * 1.8f + 0.6f) * 0.08f;
        if (happy > 0) {
            /* Arms up and wiggling. */
            float wig = sinf(t * 14.0f) * 0.25f;
            arms[0] = (limb_t){ j.cx - j.a - 1.0f, face_y + 2.0f, 2.4f + wig };
            arms[1] = (limb_t){ j.cx + j.a + 1.0f, face_y + 2.0f, -2.4f - wig };
        } else {
            /* Sleeves rest at the stub's sides. */
            arms[0] = (limb_t){ j.cx - sadx, ay, -0.06f + sway };
            arms[1] = (limb_t){ j.cx + sadx, ay, 0.06f - sway };
        }
        break;
    }
    }
    /* Blend from the last visible hand positions when entering or leaving
     * speaking, including a cut-off short reply. Other states retain their poses. */
    static limb_t previous_arms[2], from_arms[2];
    static muse_mode_t previous_mode;
    static float previous_t, arm_transition = 1;
    if (previous_t > 0 && p->t - previous_t < .25f && mode != previous_mode &&
        (mode == MUSE_MODE_SPEAKING || previous_mode == MUSE_MODE_SPEAKING)) {
        memcpy(from_arms, previous_arms, sizeof(from_arms));
        arm_transition = 0;
    }
    if (p->t - previous_t > .25f) arm_transition = 1;
    if (arm_transition < 1) {
        arm_transition = clampf(arm_transition + dt / .28f, 0, 1);
        float blend = muse_speak_ease(arm_transition);
        for (int i = 0; i < 2; i++) {
            arms[i].x = from_arms[i].x + (arms[i].x - from_arms[i].x) * blend;
            arms[i].y = from_arms[i].y + (arms[i].y - from_arms[i].y) * blend;
            arms[i].angle = from_arms[i].angle + (arms[i].angle - from_arms[i].angle) * blend;
        }
    }
    memcpy(previous_arms, arms, sizeof(arms));
    previous_mode = mode;
    previous_t = p->t;
    if (!s_use_rgb565) {
        draw_avatar(&j, arms);
    }

    /* ---- face ---- */
    eye_style_t style = EYES_NORMAL;
    float open = 1.0f - blink;
    mouth_t mouth = MOUTH_TINY;
    float mouth_open = 0;

    switch (mode) {
    case MUSE_MODE_BOOT:
        open = p->mode_t < 0.9f ? 0.0f : clampf((p->mode_t - 0.9f) / 0.3f, 0, 1);
        break;
    case MUSE_MODE_LISTENING:
        style = EYES_WIDE;
        mouth = MOUTH_O;
        break;
    case MUSE_MODE_THINKING:
        open *= working ? 1.0f : 0.85f;
        mouth = working ? MOUTH_TINY : MOUTH_HMM;
        break;
    case MUSE_MODE_SPEAKING:
        mouth = MOUTH_TALK;
        /* Real audio drives articulation; caption-only replies have a visual
         * speaking rhythm so their mouth no longer stays fixed shut. Her
         * mouth stays small: muse_speaking.h's 0..1 range is shared with
         * other avatars, so the scaling stays here. */
        mouth_open = clampf(speech.mouth * (speech.heard_voice ? 2.0f / 3.0f : .5f), 0, .45f + .13f * singing);
        if (speech.heard_voice && speech.quiet > .52f) {
            /* A small closed-eye smile softens a genuine pause in speech. */
            style = EYES_HAPPY;
            mouth = MOUTH_SMILE;
            mouth_open = 0;
        } else if (mouth_open > .16f &&
                   (!speech.heard_voice || level < speech.energy * .8f)) {
            mouth = MOUTH_O;
        }
        if (speech.eye_wide > .4f) style = EYES_WIDE;
        break;
    case MUSE_MODE_ERROR:
        style = EYES_X;
        mouth = MOUTH_FLAT;
        break;
    case MUSE_MODE_OFF:
        open = clampf((1.0f - p->mode_t / 1.0f) * 1.5f, 0, 1);
        mouth = MOUTH_SMILE;
        break;
    default:
        break;
    }
    if (happy > 0.2f) {
        style = EYES_HAPPY;
        mouth = MOUTH_GRIN;
    }
    if (sleepy > 0) {
        open *= 1.0f - 0.85f * sleepy;           /* heavy eyelids */
    }
    if (weak > 0) {
        open *= 1.0f - 0.45f * weak;
        if (weak > 0.4f && happy <= 0.2f) mouth = MOUTH_FLAT;
    }
    if (dizzy > 0.5f) {
        /* Shaken: spiral eyes when the active pack carries them,
         * otherwise the >< eyes. */
        style = cur_pack()->spiral[0] ? EYES_SPIRAL : EYES_X;
    }

    float gaze_x = s_eyes.gx;
    float gaze_y = s_eyes.gy;
    if (mode == MUSE_MODE_SPEAKING) gaze_x = clampf(gaze_x + speech.gaze, -1, 1);
    if (dizzy > 0) {                             /* gaze swirls while dizzy */
        gaze_x = clampf(gaze_x + sinf(t * 5.0f) * dizzy, -1, 1);
        gaze_y = clampf(gaze_y + cosf(t * 5.0f) * 0.7f * dizzy, -1, 1);
    }
    if (s_use_rgb565) {
        /* Verbatim RGB565 path: background (already in s_fb) -> s_fb565,
         * verbatim character blitted at rigid integer offset (ox, oy), then
         * full-rect supplied part-swap overlays for non-neutral eyes/mouth,
         * and silhouette-safe perimeter decorations (never covering the face). */
        if (dizzy > 0.5f && pk->eye_spiral_l[0]) {
            style = EYES_SPIRAL;
        }
        for (int i = 0; i < W * H; i++) {
            s_fb565[i] = s_pal[s_fb[i]];
        }
        int ox = iround(lean * 0.5f + tilt * 3.0f);
        int oy = iround(bob * 0.35f - hop);
        if (ox < -6) ox = -6;
        if (ox > 6) ox = 6;
        /* Round 13 (SPEC 16.3): the -2 floor strangled the happy
         * hop on this path (hop reaches 6 after the shared doubling,
         * so the lift saturated at 2 cells and read as weak next to
         * the shared path's whole-figure hop). The lift may now use
         * the full hop; nothing else drives oy below -1 (bob * 0.35
         * stays within [-0.7, +0.7] in every mode). */
        if (oy < -6) oy = -6;
        if (oy > 2) oy = 2;

        memset(s_mask, 0, sizeof(s_mask));
        for (int y = 0; y < H; y++) {
            int dy = y + oy;
            if ((unsigned)dy >= H) continue;
            for (int x = 0; x < W; x++) {
                uint8_t part = pk->part[y * W + x];
                if (part == M_NONE) continue;
                int dx = x + ox;
                if ((unsigned)dx >= W) continue;
                s_mask[dy * W + dx] = part;
                s_fb565[dy * W + dx] = pk->base_rgb565[y * W + x];
            }
        }

        draw_eyes_overlay565(pk, ox, oy, open, style);
        draw_mouth_overlay565(pk, ox, oy, mouth, mouth_open, singing, t);
        draw_brows_overlay565(pk, ox, oy, mode, style, happy, working);

        /* Silhouette-safe foreground/perimeter decorations (skip_mask=true):
         * sparkles, ambient idle twinkles, equalizer bars, music notes,
         * sound waves, hearts, thought dots, spinner, dizzy stars, zzz/moon,
         * alert — none of these ever touch a pixel inside Tema's silhouette
         * or face. */
        memset(s_fb, 0xFF, sizeof(s_fb));
        float top565 = (float)(2 + oy);
        draw_sparkles(p, j.cx, j.cy, true, spk_speed, spk_count);
        draw_idle_twinkles565(t, fade);
        if (mode == MUSE_MODE_SPEAKING && singing > 0.1f) {
            draw_singing_eq565(t, level, singing);
        } else if (mode == MUSE_MODE_LISTENING || mode == MUSE_MODE_SPEAKING) {
            draw_waves(64.0f + ox, (float)(pk->eye_dy + oy + 4), (float)pk->fig_a, level, t);
        }
        if (working) {
            draw_spinner(64.0f + ox + 42, top565 + 10, t);
        } else if (mode == MUSE_MODE_THINKING) {
            draw_thought_dots(64.0f + ox + 32, top565 + 14, t);
        }
        if (happy > 0) {
            draw_hearts565(64.0f + ox, top565 + 4.0f, t, happy);
        }
        if (dizzy > 0.3f) {
            draw_dizzy_stars565(64.0f + ox, top565, t, dizzy);
        }
        if (sleepy > 0.3f) {
            draw_zzz(64.0f + ox + 34, top565 + 12, t);
            draw_sleep_moon565(14, 16);
        }
        if (mode == MUSE_MODE_ERROR) {
            draw_alert(64 + ox + 44, (int)top565 + 4);
        }
        composite_fb_to_rgb565(true);

        /* Working keyboard sits at the bottom waist/belly (y~111), far below face. */
        if (working) {
            memset(s_fb, 0xFF, sizeof(s_fb));
            draw_keys(64.0f + ox, ay + 6.0f, t);
            composite_fb_to_rgb565(false);
        }

        if (pk->flags & MUSE_PACK_F_PROPS) {
            draw_pack_props565(pk, ox, oy, mode, t, happy, level, singing, speech.energy,
                               working, sleepy, dizzy, fade);
        }
        return;
    }

    /* Feature anchors: the active pack's when it carries its own
     * geometry, else the shared constants (pk / geo were resolved with
     * the figure setup above). */
    float eye_dx = geo ? pk->eye_dx : EYE_DX;
    float eye_dy = geo ? pk->eye_dy : EYE_DY;
    float elx, ely, erx, ery;
    avatar_xf(&j, -eye_dx, eye_dy, &elx, &ely);
    avatar_xf(&j, eye_dx, eye_dy, &erx, &ery);
    draw_eye(elx, ely, open, style, gaze_x, gaze_y, -1);
    draw_eye(erx, ery, open, style, gaze_x, gaze_y, 1);

    /* Thin brows, rising a touch toward the outer ends. A pack whose
     * art already carries its brows (MUSE_PACK_F_NO_BROWS) skips the
     * procedural lines. */
    if (!(pk->flags & MUSE_PACK_F_NO_BROWS)) {
        float blx, bly, brx, bry;
        avatar_xf(&j, -eye_dx - 1.0f, geo ? pk->brow_dy : BROW_DY, &blx, &bly);
        avatar_xf(&j, eye_dx + 1.0f, geo ? pk->brow_dy : BROW_DY, &brx, &bry);
        int ldy = 0, rdy = 0, raise = 0;
        if (working || mode == MUSE_MODE_LISTENING) {
            raise = -2;   /* brows up a touch */
        } else if (mode == MUSE_MODE_THINKING) {
            ldy = 1;
            rdy = -2;
        } else if (mode == MUSE_MODE_SPEAKING) {
            raise = -iround(speech.brow * 3);
        } else if (mode == MUSE_MODE_ERROR) {
            ldy = 1;
            rdy = 1;
        }
        /* Thin and long, a touch lower toward the nose (her sharp look).
         * A pack may widen the line (brow_hw, Chibi v3 SPEC 7.4); the
         * slope step scales with it, and brow_hw == 0 keeps the shared
         * half width 5 with the step at 3, bit-identically. */
        const int bhw = pk->brow_hw ? pk->brow_hw : 5;
        const int bth = (bhw * 3 + 2) / 5;
        for (int k = -bhw; k <= bhw; k++) {
            int lo = k >= bth ? 1 : 0, ro = k <= -bth ? 1 : 0;
            px(iround(blx) + k, iround(bly) + raise + ldy + lo, C_BROW);
            px(iround(brx) + k, iround(bry) + raise + rdy + ro, C_BROW);
        }
    }

    if (!(pk->flags & MUSE_PACK_F_NO_BLUSH)) {
        float blush = 0.45f + happy * 0.45f + (mode == MUSE_MODE_SPEAKING ? 0.15f : 0.0f);
        float bx, by;
        avatar_xf(&j, -(geo ? pk->blush_dx : BLUSH_DX), geo ? pk->blush_dy : BLUSH_DY, &bx, &by);
        draw_blush(iround(bx), iround(by) - 2, blush);
        avatar_xf(&j, geo ? pk->blush_dx : BLUSH_DX, geo ? pk->blush_dy : BLUSH_DY, &bx, &by);
        draw_blush(iround(bx), iround(by) - 2, blush);
    }

    float mx, my;
    avatar_xf(&j, geo ? pk->mouth_dx : MOUTH_DX, geo ? pk->mouth_dy : MOUTH_DY, &mx, &my);
    draw_mouth(iround(mx), iround(my), mouth, mouth_open);

    /* ---- foreground ---- */
    draw_sparkles(p, j.cx, j.cy, true, spk_speed, spk_count);

    float top = j.top;
    if (mode == MUSE_MODE_LISTENING || mode == MUSE_MODE_SPEAKING) {
        draw_waves(face_x, face_y + 4, j.a, level, t);
    }
    if (working) {
        draw_keys(j.cx, ay + 6.0f, t);
        draw_spinner(j.cx + 36, top + 8, t);
    } else if (mode == MUSE_MODE_THINKING) {
        draw_thought_dots(j.cx + 30, top + 6, t);
    }
    if (happy > 0) {
        draw_hearts(j.cx, top, t, happy);
    }
    if (sleepy > 0.3f) {
        draw_zzz(j.cx + 34, top + 6, t);
    }
    if (mode == MUSE_MODE_ERROR) {
        draw_alert(iround(j.cx + 40), iround(top + 2));
    }
    if (singing > 0.02f && !(pk->flags & MUSE_PACK_F_NO_ARMS)) {
        draw_mic(&j, &arms[1], singing, sinf(t * 1.8f) * 0.45f * singing);
    }
    if (pk->flags & MUSE_PACK_F_PROPS) {
        draw_pack_props(pk, &j, mode, t, happy, level, singing, speech.energy,
                        working, sleepy, dizzy, fade);
    }
}
