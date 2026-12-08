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

/* The procedural avatar's name in the picker and in the saved setting. */
#define MUSE_PIXEL_ARTPACK_BUILTIN_NAME "Built-in"

int         muse_pixel_artpack_count(void);            /* registered packs (Built-in apart) */
const char *muse_pixel_artpack_name(int index);        /* NULL when out of range */
int         muse_pixel_artpack_active(void);           /* active pack index, -1 = Built-in */
const char *muse_pixel_artpack_active_name(void);      /* pack name, or "Built-in" */
bool        muse_pixel_artpack_select(int index);      /* -1 selects Built-in */
bool        muse_pixel_artpack_select_name(const char *name);

#endif
