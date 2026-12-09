/* muse_pixel_artpack.h - switchable pixel-avatar art packs (multi-art).
 *
 * One art pack is everything the pixel renderer draws the avatar with
 * besides the palette and the per-mode colour schemes, which stay in the
 * renderer: a pack is palette-index bitmaps (base composition + part map)
 * plus the eye / mouth / cheek stamp tables and the placement geometry
 * they were authored at. Because a pack is data only, the active pack can
 * be swapped at runtime with a pointer change; the animation state
 * machine (blink, speech, gaze) never notices.
 *
 * The strong implementation lives in the pixel renderer
 * (esp32/avatar/muse_pixel.c); muse_ui.c carries weak defaults so the UI
 * links unchanged in builds without the renderer, where the pack list is
 * just the Built-in procedural avatar.
 */
#ifndef MUSE_PIXEL_ARTPACK_H
#define MUSE_PIXEL_ARTPACK_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    const char *name;              /* display name (UTF-8, NUL-terminated) */
    const uint8_t *base;           /* W*H palette indices (ART_BASE alike); NULL: Built-in */
    const uint8_t *part;           /* W*H part ids (ART_PART alike); NULL: Built-in */
    const char *const *eye;    uint8_t eye_n;
    const char *const *eyew;   uint8_t eyew_n;
    const char *const *shut;   uint8_t shut_n;
    const char *const *happy;  uint8_t happy_n;
    const char *const *xs;     uint8_t xs_n;
    /* Dizzy (shake) spiral eyes: four phase tables (0/90/180/270
     * degrees) of spiral_n rows each at the eye_open footprint,
     * drawn unmirrored in C_IRIS at both eyes. All four NULL when
     * the pack carries none; the renderer then keeps the X eyes
     * for the dizzy state. */
    const char *const *spiral[4]; uint8_t spiral_n;
    const char *const *cheek;  uint8_t cheek_n; uint8_t cheek_w;
    const char *const *m_smile; uint8_t m_smile_n;
    const char *const *m_o;     uint8_t m_o_n;
    const char *const *m_hmm;   uint8_t m_hmm_n;
    const char *const *m_grin;  uint8_t m_grin_n;
    const char *const *m_flat;  uint8_t m_flat_n;
    const char *const *m_tiny;  uint8_t m_tiny_n;
    /* Placement geometry (grid cells), the values the stamps were
     * authored with. The eye bitmaps are centred on the iris. */
    int8_t eye_x0_l, eye_x0_r;     /* eye bitmap left edge = centre x - this */
    int8_t eye_top_n, eye_top_w;   /* normal/wide bitmap top = centre y - this */
    int8_t eye_band;               /* lash rows at the top of each eye bitmap */
    int8_t happy_dx, happy_dy;
    int8_t xs_dx, xs_dy;
    int8_t spiral_dx, spiral_dy;
    int8_t shut_dx_l, shut_dx_r, shut_dy;  /* shut top = ey + shut_dy */
    int8_t m_smile_dx, m_smile_dy;
    int8_t m_o_dx, m_o_dy;
    int8_t m_hmm_dx, m_hmm_dy;
    int8_t m_grin_dx, m_grin_dy;
    int8_t m_flat_dx, m_flat_dy;
    int8_t m_tiny_dx, m_tiny_dy;
    /* Per-pack figure geometry and procedural-layer switches
     * (extension, 2026-12-08). flags == 0 — the value in every pack
     * authored before this extension — means all fields below are
     * ignored and the renderer uses its shared constants, so existing
     * packs render bit-identically. A pack whose art does not fit the
     * shared face chassis (e.g. a full-body composition drawn at its
     * own scale) sets MUSE_PACK_F_GEO and carries its own figure
     * metrics and feature anchors, in figure units like the shared
     * constants they replace. */
    uint8_t flags;
    int16_t fig_h;          /* figure height (shared: 98) */
    int16_t foot;           /* soles row at rest (shared: 112) */
    int16_t fig_a;          /* figure half width (shared: 38) */
    int16_t eye_dx, eye_dy;         /* eye centres (shared: 11.6, 53) */
    int16_t mouth_dx, mouth_dy;     /* mouth centre (shared: 0.4, 62.6) */
    int16_t brow_dy;                /* brow line (shared: 43) */
    int16_t blush_dx, blush_dy;     /* cheek centres (shared: 16.8, 61.4) */
    int16_t eye_iris_l, eye_iris_r; /* shine columns of the eye bitmaps
                                     * for the mirror repositioning in
                                     * stamp_eye (0 = shared 5 / 15) */
    /* V3 extension (Chibi pack v3, SPEC section 7): wider procedural
     * brows and prop stamps. brow_hw == 0 keeps the shared brow half
     * width 5; the prop tables are NULL unless the pack sets
     * MUSE_PACK_F_PROPS. The anchors are figure units like the GEO
     * fields above: the hand anchor is the stamp centre beside the
     * face (drawn at -dx for the left hand, +dx mirrored for the
     * right), the mic anchor is the mic stamp's centre. */
    int16_t brow_hw;            /* brow half width (shared: 5) */
    const char *const *prop_hand; uint8_t prop_hand_n;
    const char *const *prop_mic;  uint8_t prop_mic_n;
    int16_t prop_hand_dx, prop_hand_dy;
    int16_t prop_mic_dx, prop_mic_dy;
    /* V4 extension (Tema pack v4, SPEC section 8): VERBATIM mode.
     * The tables below are whole rectangles cut from the pack's own
     * base picture (both eyes separately, as drawn), encoded as row
     * strings where '.' is transparent, '0'-'9' are palette indices
     * 0-9 and 'a'-'v' are indices 10-31 - any palette index is
     * representable, so the rectangles are the picture's own pixels.
     * The origins/anchors are grid coordinates (eye/mouth origins are
     * rectangle top-lefts; prop anchors are stamp top-lefts). All
     * fields are zero/NULL for packs authored before this extension,
     * which never set MUSE_PACK_F_VERBATIM. */
    const char *const *veye_open_l;  const char *const *veye_open_r;
    const char *const *veye_shut_l;  const char *const *veye_shut_r;
    const char *const *veye_happy_l; const char *const *veye_happy_r;
    const char *const *veye_wide_l;  const char *const *veye_wide_r;
    const char *const *veye_x_l;     const char *const *veye_x_r;
    /* V7 extension (Tema pack v7, SPEC section 11): verbatim spiral
     * (dizzy) eyes - four phase tables per eye, veye_n rows each,
     * full eye-rect rectangles in the verbatim alphabet. A verbatim
     * pack carrying these draws them for the dizzy style at the
     * renderer's latched spiral phase instead of the veye_x tables;
     * all NULL (the value in every pack authored before v7) keeps
     * the X behaviour bit-identically. */
    const char *const *vspiral_l[4]; const char *const *vspiral_r[4];
    uint8_t veye_n;
    int16_t v_eye_l_x, v_eye_l_y, v_eye_r_x, v_eye_r_y;
    const char *const *vmouth_tiny;  const char *const *vmouth_smile;
    const char *const *vmouth_o;     const char *const *vmouth_hmm;
    const char *const *vmouth_grin;  const char *const *vmouth_flat;
    uint8_t vmouth_n;
    int16_t v_mouth_x, v_mouth_y;
    const char *const *vprop_hand; uint8_t vprop_hand_n;
    const char *const *vprop_mic;  uint8_t vprop_mic_n;
    int16_t v_hand_face_l_x, v_hand_face_l_y, v_hand_face_r_x, v_hand_face_r_y;
    int16_t v_hand_chin_x, v_hand_chin_y;
    int16_t v_hand_waist_l_x, v_hand_waist_l_y, v_hand_waist_r_x, v_hand_waist_r_y;
    int16_t v_hand_belly_l_x, v_hand_belly_l_y, v_hand_belly_r_x, v_hand_belly_r_y;
    int16_t v_mic_x, v_mic_y;
    /* Verbatim RGB565 pack extension (MUSE_PACK_F_RGB565): exact RGB565
     * base pixels with rigid integer motion and matched part-swap overlays
     * for non-neutral eyes/mouth/props. NULL/0 on all palette-indexed packs. */
    const uint16_t *base_rgb565;       /* W*H RGB565 pixels; silhouette in .part */
    const uint16_t *eye_patch_l;       /* legacy eye patch (unused when full overlays set) */
    const uint16_t *eye_patch_r;
    uint8_t eye_lx, eye_ly;            /* left eye rect top-left (grid px) */
    uint8_t eye_rx, eye_ry;            /* right eye rect top-left (grid px) */
    uint8_t eye_pw, eye_ph;            /* eye rect width, height */
    const uint16_t *eye_shut_l;        /* eye_pw * eye_ph, 0xF81F = transparent */
    const uint16_t *eye_shut_r;
    const uint16_t *eye_happy_l;
    const uint16_t *eye_happy_r;
    const uint16_t *eye_wide_l;
    const uint16_t *eye_wide_r;
    const uint16_t *eye_spiral_l[4];   /* 4 phases, same swirl direction both eyes */
    const uint16_t *eye_spiral_r[4];
    /* Round-27 extension (SPEC section 23): complete open-eye
     * tables for featureless-base packs. NULL on packs whose base
     * carries the open eyes (they render bit-identically). */
    const uint16_t *eye_open_l;
    const uint16_t *eye_open_r;
    uint8_t mouth_px, mouth_py;        /* mouth rect top-left (grid px) */
    uint8_t mouth_pw, mouth_ph;        /* mouth rect width, height */
    const uint16_t *mouth_tiny_565;   /* round-27: default mouth (featureless-base packs) */
    const uint16_t *mouth_smile_565;   /* mouth_pw * mouth_ph, 0xF81F = transparent */
    const uint16_t *mouth_grin_565;
    const uint16_t *mouth_o_565;
    const uint16_t *mouth_hmm_565;
    const uint16_t *mouth_flat_565;
    const uint16_t *prop_hand_565;     /* prop_hand_w * prop_hand_h, 0xF81F = transparent */
    uint8_t prop_hand_w, prop_hand_h;
    const uint16_t *prop_mic_565;      /* prop_mic_w * prop_mic_h, 0xF81F = transparent */
    uint8_t prop_mic_w, prop_mic_h;
    uint8_t mic_ax, mic_ay;            /* mic top-left anchor (grid px) */
    uint8_t hand_face_lx, hand_face_ly;
    uint8_t hand_face_rx, hand_face_ry;
    uint8_t hand_chin_x, hand_chin_y;
    uint8_t hand_waist_lx, hand_waist_ly;
    uint8_t hand_waist_rx, hand_waist_ry;
    uint8_t hand_belly_lx, hand_belly_ly;
    uint8_t hand_belly_rx, hand_belly_ry;
    uint16_t skin_rgb565;              /* exact skin RGB565 around mouth */
    uint16_t mouth_rgb565;             /* exact mouth line RGB565 */
    uint16_t tongue_rgb565;            /* tongue fill RGB565 */
    uint16_t eye_dark_rgb565;          /* exact dark eye/lash RGB565 */
    uint16_t eye_green_rgb565;         /* exact lower-iris green RGB565 */
    /* Full-frame canvas framing (round 12, SPEC section 15): a pack
     * whose art fills the whole grid (a full-body figure rather than
     * a face) carries the canvas size and centre offset (from the
     * panel centre) the UI must use while it is active, so the whole
     * figure stays inside the round panel. frame_px == 0 on every
     * face pack keeps the UI's face layout. */
    int16_t frame_px;
    int16_t frame_y;
    /* Round-15 extension (SPEC section 18): expression brow overlays
     * for RGB565 packs. The brow_* tables are brow_lw / brow_rw by
     * brow_ph RGB565 stamps (0xF81F = transparent) blitted over the
     * base at (brow_lx, brow_ly) / (brow_rx, brow_ly) in figure
     * coordinates for the states the renderer pairs them with
     * (happy / thinking / wide-eyed / error). hair_mask is a W*H
     * figure-space mask (1 = hair): raised brows (surprised) never
     * paint over hair cells. hand_ear_* are the listening hand
     * anchors (hands at the ears); hand_ear_ly == 0 keeps the
     * hand_face anchors. All NULL/0 on every pack authored before
     * this extension, which then renders bit-identically. */
    const uint16_t *brow_neutral_l;   const uint16_t *brow_neutral_r;   /* round-27 */
    const uint16_t *brow_happy_l;     const uint16_t *brow_happy_r;
    const uint16_t *brow_surprised_l; const uint16_t *brow_surprised_r;
    const uint16_t *brow_thinking_l;  const uint16_t *brow_thinking_r;
    const uint8_t *hair_mask;         /* W*H figure space, 1 = hair */
    uint8_t brow_lx, brow_rx, brow_ly;
    uint8_t brow_lw, brow_rw, brow_ph;
    uint8_t hand_ear_lx, hand_ear_rx, hand_ear_ly;
    /* Round-24 extension (SPEC section 20): content hash of the
     * pack's canonical art data (FNV-1a 32 over the base grid, part
     * map, every part table, hair mask and framing, in the order
     * documented in the pixel-avatar repo's DESIGN.md section 9),
     * baked in at generation time so the displayed pack is
     * identifiable from Muse by name + hash (artpack.list /
     * artpack.select report it). 0 on packs authored before this
     * extension. */
    uint32_t pack_hash;
} muse_pixel_artpack_t;

/* muse_pixel_artpack_t.flags bits. */
#define MUSE_PACK_F_GEO      0x01   /* the geometry fields above are authoritative */
#define MUSE_PACK_F_NO_ARMS  0x02   /* no procedural arms (or held mic) over the art */
#define MUSE_PACK_F_NO_BROWS 0x04   /* no procedural brow lines (brows are in the art) */
#define MUSE_PACK_F_NO_BLUSH 0x08   /* no dithered blush pass (blush is in the art) */
#define MUSE_PACK_F_OWN_LINES 0x10  /* outline pass paints the outer silhouette only:
                                     * the art's own part seams and inner lines stay
                                     * as drawn (Chibi v3, SPEC 7.2) */
#define MUSE_PACK_F_PROPS     0x20  /* draw the pack's prop stamps (hand / hand+mic)
                                     * for the state gestures instead of the ellipse
                                     * arms (Chibi v3, SPEC 7.6) */
#define MUSE_PACK_F_VERBATIM  0x40  /* the picture is the picture: base blit 1:1 plus
                                     * rectangle part swaps from the pack's own art;
                                     * no deformation, no procedural layers, no
                                     * outline pass, no state glyphs (Tema v4,
                                     * SPEC section 8) */
#define MUSE_PACK_F_RGB565    0x80  /* verbatim RGB565 base bitmap (base_rgb565) with
                                     * rigid integer motion and part-swap animation */

/* The procedural avatar's name in the picker and in the saved setting. */
#define MUSE_PIXEL_ARTPACK_BUILTIN_NAME "Built-in"

int         muse_pixel_artpack_count(void);            /* registered packs (Built-in apart) */
const char *muse_pixel_artpack_name(int index);        /* NULL when out of range */
int         muse_pixel_artpack_active(void);           /* active pack index, -1 = Built-in */
uint32_t    muse_pixel_artpack_hash(int index);        /* pack content hash, -1 = Built-in (round 24) */
uint32_t    muse_pixel_artpack_active_hash(void);      /* active pack's content hash (round 24) */
const char *muse_pixel_artpack_active_name(void);      /* pack name, or "Built-in" */
bool        muse_pixel_artpack_select(int index);      /* -1 selects Built-in */
bool        muse_pixel_artpack_select_name(const char *name);
bool        muse_pixel_artpack_framing(int *px, int *y);  /* active pack's canvas framing, when it carries one */

#endif
