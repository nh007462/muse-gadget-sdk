/* muse_pixel_art_tema.h - faithful full-body "Tema" art pack.
 *
 * Generated verbatim from CHIBI_OUT/tema_grid128.png (crisp grid-recovered
 * 128x128 conversion of CHIBI_TASK/tema_original_1600.webp).
 * Silhouette: 8603 foreground pixels (background removed cleanly).
 * Uses MUSE_PACK_F_RGB565 for exact pixel-for-pixel neutral reproduction
 * and matched part-swap overlays + rigid motion for animation.
 */
#pragma once

#include <stdint.h>
#include "muse_pixel_artpack.h"

static const uint16_t TEMA_BASE_RGB565[16384] = { 0 };

static const uint8_t TEMA_BASE[16384] = { 0 };

static const uint8_t TEMA_PART[16384] = { 0 };

static const uint16_t TEMA_EYE_PATCH_L[437] = { 0 };

static const uint16_t TEMA_EYE_PATCH_R[437] = { 0 };

static const char *const TEMA_EYE[] = {
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
};
#define TEMA_EYE_N 18

static const char *const TEMA_EYEW[] = {
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
};
#define TEMA_EYEW_N 19

static const char *const TEMA_SHUT[] = {
    "",
    "",
    "",
    "",
    "",
};
#define TEMA_SHUT_N 5

static const char *const TEMA_HAPPY[] = {
    "",
    "",
    "",
    "",
    "",
    "",
    "",
};
#define TEMA_HAPPY_N 7

static const char *const TEMA_XS[] = {
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
};
#define TEMA_XS_N 15

static const char *const TEMA_SPIRAL_0[] = {
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
};
#define TEMA_SPIRAL_0_N 15

static const char *const TEMA_SPIRAL_1[] = {
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
};
#define TEMA_SPIRAL_1_N 15

static const char *const TEMA_SPIRAL_2[] = {
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
};
#define TEMA_SPIRAL_2_N 15

static const char *const TEMA_SPIRAL_3[] = {
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
};
#define TEMA_SPIRAL_3_N 15

static const char *const TEMA_CHEEK[] = {
    "",
};
#define TEMA_CHEEK_N 1

static const char *const TEMA_M_SMILE[] = {
    "",
    "",
    "",
};
#define TEMA_M_SMILE_N 3

static const char *const TEMA_M_O[] = {
    "",
    "",
    "",
    "",
    "",
    "",
};
#define TEMA_M_O_N 6

static const char *const TEMA_M_HMM[] = {
    "",
    "",
};
#define TEMA_M_HMM_N 2

static const char *const TEMA_M_GRIN[] = {
    "",
    "",
    "",
    "",
};
#define TEMA_M_GRIN_N 4

static const char *const TEMA_M_FLAT[] = {
    "",
};
#define TEMA_M_FLAT_N 1

static const char *const TEMA_M_TINY[] = {
    "",
};
#define TEMA_M_TINY_N 1

static const char *const TEMA_PROP_HAND[] = {
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
};
#define TEMA_PROP_HAND_N 13

static const char *const TEMA_PROP_MIC[] = {
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
    "",
};
#define TEMA_PROP_MIC_N 26

static const muse_pixel_artpack_t MUSE_ART_TEMA = {
    .name = "Tema",
    .base = TEMA_BASE, .part = TEMA_PART,
    .eye = TEMA_EYE, .eye_n = TEMA_EYE_N, .eyew = TEMA_EYEW, .eyew_n = TEMA_EYEW_N,
    .shut = TEMA_SHUT, .shut_n = TEMA_SHUT_N, .happy = TEMA_HAPPY, .happy_n = TEMA_HAPPY_N,
    .xs = TEMA_XS, .xs_n = TEMA_XS_N,
    .spiral = { TEMA_SPIRAL_0, TEMA_SPIRAL_1, TEMA_SPIRAL_2, TEMA_SPIRAL_3 },
    .spiral_n = TEMA_SPIRAL_0_N,
    .cheek = TEMA_CHEEK, .cheek_n = TEMA_CHEEK_N, .cheek_w = 1,
    .m_smile = TEMA_M_SMILE, .m_smile_n = TEMA_M_SMILE_N,
    .m_o = TEMA_M_O, .m_o_n = TEMA_M_O_N,
    .m_hmm = TEMA_M_HMM, .m_hmm_n = TEMA_M_HMM_N,
    .m_grin = TEMA_M_GRIN, .m_grin_n = TEMA_M_GRIN_N,
    .m_flat = TEMA_M_FLAT, .m_flat_n = TEMA_M_FLAT_N,
    .m_tiny = TEMA_M_TINY, .m_tiny_n = TEMA_M_TINY_N,
    .eye_x0_l = 12, .eye_x0_r = 9, .eye_top_n = 8, .eye_top_w = 9, .eye_band = 7,
    .happy_dx = 10, .happy_dy = 3, .xs_dx = 7, .xs_dy = 7,
    .spiral_dx = 7, .spiral_dy = 7,
    .shut_dx_l = 11, .shut_dx_r = 10, .shut_dy = 1,
    .m_smile_dx = 4, .m_smile_dy = 1, .m_o_dx = 3, .m_o_dy = 2,
    .m_hmm_dx = 3, .m_hmm_dy = 1, .m_grin_dx = 5, .m_grin_dy = 1,
    .m_flat_dx = 4, .m_flat_dy = 0, .m_tiny_dx = 3, .m_tiny_dy = 0,
    .flags = MUSE_PACK_F_GEO | MUSE_PACK_F_NO_ARMS | MUSE_PACK_F_NO_BROWS |
             MUSE_PACK_F_NO_BLUSH | MUSE_PACK_F_OWN_LINES | MUSE_PACK_F_PROPS |
             MUSE_PACK_F_RGB565,
    .fig_h = 123, .foot = 124, .fig_a = 49,
    .eye_dx = 16, .eye_dy = 67, .mouth_dx = 0, .mouth_dy = 80,
    .brow_dy = 56, .blush_dx = 21, .blush_dy = 78,
    .eye_iris_l = 5, .eye_iris_r = 17,
    .prop_hand = TEMA_PROP_HAND, .prop_hand_n = TEMA_PROP_HAND_N,
    .prop_mic = TEMA_PROP_MIC, .prop_mic_n = TEMA_PROP_MIC_N,
    .prop_hand_dx = 44, .prop_hand_dy = 64,
    .prop_mic_dx = 12, .prop_mic_dy = 91,
    .base_rgb565 = TEMA_BASE_RGB565,
    .eye_patch_l = TEMA_EYE_PATCH_L, .eye_patch_r = TEMA_EYE_PATCH_R,
    .eye_lx = 35, .eye_ly = 58, .eye_rx = 70, .eye_ry = 58,
    .eye_pw = 23, .eye_ph = 19,
    .mouth_px = 61, .mouth_py = 80, .mouth_pw = 7, .mouth_ph = 2,
    .skin_rgb565 = 0xff19,
    .mouth_rgb565 = 0xecaa,
    .tongue_rgb565 = 0xeb4f,
    .eye_dark_rgb565 = 0x0000,
    .eye_green_rgb565 = 0xd712,
};
