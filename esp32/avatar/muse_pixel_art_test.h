/* muse_pixel_art_test.h - TEST PACK, VERIFICATION ONLY.
 *
 * This is NOT product art. It is a mechanically derived copy of the
 * generated Tema art (see tools/make_test_pack.py in the multi-art work
 * notes): the hair ramp is swapped for the state glow ramp and the eye
 * stamps have '#' and 'g' exchanged, so a build carrying this pack can
 * prove - pixel for pixel - that the renderer really draws the selected
 * pack and nothing else. Never ship it as an art choice.
 */
#pragma once

#include <stdint.h>

static const uint8_t TEST_BASE[16384] = { 0 };

static const uint8_t TEST_PART[16384] = { 0 };

static const char *const TEST_EYE[] = {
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
#define TEST_EYE_N 15

static const char *const TEST_EYEW[] = {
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
#define TEST_EYEW_N 17

static const char *const TEST_SHUT[] = {
    "",
    "",
    "",
};
#define TEST_SHUT_N 3

static const char *const TEST_HAPPY[] = {
    "",
    "",
    "",
};
#define TEST_HAPPY_N 3

static const char *const TEST_XS[] = {
    "",
    "",
    "",
    "",
    "",
    "",
    "",
};
#define TEST_XS_N 7

static const char *const TEST_SPIRAL_0[] = {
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
    ""
};

static const char *const TEST_SPIRAL_1[] = {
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
    ""
};

static const char *const TEST_SPIRAL_2[] = {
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
    ""
};

static const char *const TEST_SPIRAL_3[] = {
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
    ""
};

#define TEST_SPIRAL_N 15

static const char *const TEST_CHEEK[] = {
    "",
    "",
    "",
    "",
};
#define TEST_CHEEK_N 4

static const char *const TEST_M_SMILE[] = {
    "",
    "",
};
#define TEST_M_SMILE_N 2

static const char *const TEST_M_O[] = {
    "",
    "",
    "",
    "",
};
#define TEST_M_O_N 4

static const char *const TEST_M_HMM[] = {
    "",
    "",
};
#define TEST_M_HMM_N 2

static const char *const TEST_M_GRIN[] = {
    "",
    "",
    "",
};
#define TEST_M_GRIN_N 3

static const char *const TEST_M_FLAT[] = {
    "",
};
#define TEST_M_FLAT_N 1

static const char *const TEST_M_TINY[] = {
    "",
};
#define TEST_M_TINY_N 1

static const muse_pixel_artpack_t MUSE_ART_TEST = {
    .name = "Test: Violet",
    .base = TEST_BASE, .part = TEST_PART,
    .eye = TEST_EYE, .eye_n = TEST_EYE_N, .eyew = TEST_EYEW, .eyew_n = TEST_EYEW_N,
    .shut = TEST_SHUT, .shut_n = TEST_SHUT_N, .happy = TEST_HAPPY, .happy_n = TEST_HAPPY_N,
    .xs = TEST_XS, .xs_n = TEST_XS_N, .cheek = TEST_CHEEK, .cheek_n = TEST_CHEEK_N,
    .spiral = { TEST_SPIRAL_0, TEST_SPIRAL_1, TEST_SPIRAL_2, TEST_SPIRAL_3 },
    .spiral_n = TEST_SPIRAL_N,
    .cheek_w = 7,
    .m_smile = TEST_M_SMILE, .m_smile_n = TEST_M_SMILE_N,
    .m_o = TEST_M_O, .m_o_n = TEST_M_O_N,
    .m_hmm = TEST_M_HMM, .m_hmm_n = TEST_M_HMM_N,
    .m_grin = TEST_M_GRIN, .m_grin_n = TEST_M_GRIN_N,
    .m_flat = TEST_M_FLAT, .m_flat_n = TEST_M_FLAT_N,
    .m_tiny = TEST_M_TINY, .m_tiny_n = TEST_M_TINY_N,
    .eye_x0_l = 10, .eye_x0_r = 7, .eye_top_n = 8, .eye_top_w = 9, .eye_band = 5,
    .happy_dx = 5, .happy_dy = 1, .xs_dx = 3, .xs_dy = 3,
    .spiral_dx = 9, .spiral_dy = 7,
    .shut_dx_l = 8, .shut_dx_r = 7, .shut_dy = 1,
    .m_smile_dx = 2, .m_smile_dy = 1, .m_o_dx = 2, .m_o_dy = 1,
    .m_hmm_dx = 2, .m_hmm_dy = 1, .m_grin_dx = 3, .m_grin_dy = 1,
    .m_flat_dx = 2, .m_flat_dy = 0, .m_tiny_dx = 2, .m_tiny_dy = 0,
};
