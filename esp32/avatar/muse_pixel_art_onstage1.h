/* AUTO-GENERATED - DO NOT EDIT.
 * Round 26: TemaOnStage1 ("Luna say maybe" stage
 * outfit), rebuilt from the lossless Space slot-2
 * editor download (states26/tema_slot2_pc.png) with
 * brow cover cells + full-rect eye tables
 * (gen_r26_headers.py). Source: states26/tables26.npz.
 */
#ifndef MUSE_PIXEL_ART_ONSTAGE_H
#define MUSE_PIXEL_ART_ONSTAGE_H

#include <stdint.h>
#include "muse_pixel_artpack.h"

static const uint16_t ONSTAGE_BASE_RGB565[16384] = { 0 };

static const uint8_t ONSTAGE_PART[16384] = { 0 };

static const uint16_t ONSTAGE_EYE_SHUT_L[986] = { 0 };

static const uint16_t ONSTAGE_EYE_SHUT_R[986] = { 0 };

static const uint16_t ONSTAGE_EYE_HAPPY_L[986] = { 0 };

static const uint16_t ONSTAGE_EYE_HAPPY_R[986] = { 0 };

static const uint16_t ONSTAGE_EYE_WIDE_L[986] = { 0 };

static const uint16_t ONSTAGE_EYE_WIDE_R[986] = { 0 };

static const uint16_t ONSTAGE_EYE_SPIRAL_0_L[986] = { 0 };

static const uint16_t ONSTAGE_EYE_SPIRAL_0_R[986] = { 0 };

static const uint16_t ONSTAGE_EYE_SPIRAL_1_L[986] = { 0 };

static const uint16_t ONSTAGE_EYE_SPIRAL_1_R[986] = { 0 };

static const uint16_t ONSTAGE_EYE_SPIRAL_2_L[986] = { 0 };

static const uint16_t ONSTAGE_EYE_SPIRAL_2_R[986] = { 0 };

static const uint16_t ONSTAGE_EYE_SPIRAL_3_L[986] = { 0 };

static const uint16_t ONSTAGE_EYE_SPIRAL_3_R[986] = { 0 };

static const uint16_t ONSTAGE_MOUTH_SMILE_565[204] = { 0 };

static const uint16_t ONSTAGE_MOUTH_GRIN_565[204] = { 0 };

static const uint16_t ONSTAGE_MOUTH_O_565[204] = { 0 };

static const uint16_t ONSTAGE_MOUTH_HMM_565[204] = { 0 };

static const uint16_t ONSTAGE_MOUTH_FLAT_565[204] = { 0 };

static const uint16_t ONSTAGE_PROP_HAND_565[132] = { 0 };

static const uint16_t ONSTAGE_PROP_MIC_565[576] = { 0 };

/* Round-15 expression brow overlays (SPEC section 18),
 * decoded from the Dot Space vbrow_* stamps (stamps10
 * palettes) from the fresh pull of 2026-12-09T08:06:40Z.
 * 0xF81F = transparent. */
static const uint16_t ONSTAGE_BROW_HAPPY_L[250] = { 0 };
static const uint16_t ONSTAGE_BROW_HAPPY_R[230] = { 0 };
static const uint16_t ONSTAGE_BROW_SURPRISED_L[250] = { 0 };
static const uint16_t ONSTAGE_BROW_SURPRISED_R[230] = { 0 };
static const uint16_t ONSTAGE_BROW_THINKING_L[250] = { 0 };
static const uint16_t ONSTAGE_BROW_THINKING_R[230] = { 0 };
/* Round-15 hair-on-top rule: figure-space hair mask
 * of the Tema base. 1 = hair (tones 0x7CD3/0x6C10 plus
 * the 0x0000 outline cells 8-connected to them,
 * rows 0..69). */
static const uint8_t ONSTAGE_HAIR_MASK[128 * 128] = { 0 };

static const muse_pixel_artpack_t MUSE_ART_ONSTAGE1 = {
    .name = "TemaOnStage1",
    .base = ONSTAGE_PART,
    .part = ONSTAGE_PART,
    .flags = MUSE_PACK_F_GEO | MUSE_PACK_F_NO_ARMS | MUSE_PACK_F_NO_BROWS |
             MUSE_PACK_F_NO_BLUSH | MUSE_PACK_F_OWN_LINES | MUSE_PACK_F_PROPS |
             MUSE_PACK_F_RGB565,
    .fig_h = 124,
    .foot = 125,
    .fig_a = 49,
    .eye_dx = 17,
    .eye_dy = 68,
    .mouth_dx = 0,
    .mouth_dy = 81,
    .base_rgb565 = ONSTAGE_BASE_RGB565,
    .eye_lx = 30, .eye_ly = 54,
    .eye_rx = 65, .eye_ry = 54,
    .eye_pw = 34, .eye_ph = 29,
    .eye_shut_l = ONSTAGE_EYE_SHUT_L,
    .eye_shut_r = ONSTAGE_EYE_SHUT_R,
    .eye_happy_l = ONSTAGE_EYE_HAPPY_L,
    .eye_happy_r = ONSTAGE_EYE_HAPPY_R,
    .eye_wide_l = ONSTAGE_EYE_WIDE_L,
    .eye_wide_r = ONSTAGE_EYE_WIDE_R,
    .eye_spiral_l = { ONSTAGE_EYE_SPIRAL_0_L, ONSTAGE_EYE_SPIRAL_1_L, ONSTAGE_EYE_SPIRAL_2_L, ONSTAGE_EYE_SPIRAL_3_L },
    .eye_spiral_r = { ONSTAGE_EYE_SPIRAL_0_R, ONSTAGE_EYE_SPIRAL_1_R, ONSTAGE_EYE_SPIRAL_2_R, ONSTAGE_EYE_SPIRAL_3_R },
    .mouth_px = 56, .mouth_py = 76,
    .mouth_pw = 17, .mouth_ph = 12,
    .mouth_smile_565 = ONSTAGE_MOUTH_SMILE_565,
    .mouth_grin_565 = ONSTAGE_MOUTH_GRIN_565,
    .mouth_o_565 = ONSTAGE_MOUTH_O_565,
    .mouth_hmm_565 = ONSTAGE_MOUTH_HMM_565,
    .mouth_flat_565 = ONSTAGE_MOUTH_FLAT_565,
    .prop_hand_565 = ONSTAGE_PROP_HAND_565,
    .prop_hand_w = 12, .prop_hand_h = 11,
    .prop_mic_565 = ONSTAGE_PROP_MIC_565,
    .prop_mic_w = 24, .prop_mic_h = 24,
    .mic_ax = 66, .mic_ay = 83,
    .hand_face_lx = 7, .hand_face_ly = 60,
    .hand_face_rx = 112, .hand_face_ry = 60,
    .hand_chin_x = 74, .hand_chin_y = 86,
    .hand_waist_lx = 29, .hand_waist_ly = 97,
    .hand_waist_rx = 88, .hand_waist_ry = 97,
    .hand_belly_lx = 47, .hand_belly_ly = 101,
    .hand_belly_rx = 71, .hand_belly_ry = 101,
    .skin_rgb565 = 0xFF19,
    .mouth_rgb565 = 0xECAA,
    .tongue_rgb565 = 0xEB4F,
    .eye_dark_rgb565 = 0x0000,
    .eye_green_rgb565 = 0xD712,
    .frame_px = 376, .frame_y = 20,
    .pack_hash = 0x7A000987,
    .brow_happy_l = ONSTAGE_BROW_HAPPY_L,
    .brow_happy_r = ONSTAGE_BROW_HAPPY_R,
    .brow_surprised_l = ONSTAGE_BROW_SURPRISED_L,
    .brow_surprised_r = ONSTAGE_BROW_SURPRISED_R,
    .brow_thinking_l = ONSTAGE_BROW_THINKING_L,
    .brow_thinking_r = ONSTAGE_BROW_THINKING_R,
    .hair_mask = ONSTAGE_HAIR_MASK,
    .brow_lx = 34, .brow_rx = 71, .brow_ly = 52,
    .brow_lw = 25, .brow_rw = 23, .brow_ph = 10,
    .hand_ear_lx = 15, .hand_ear_rx = 101, .hand_ear_ly = 61,
};

#endif
