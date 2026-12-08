/* muse_pixel_artpacks.h - the art packs compiled into this build.
 *
 * The aggregator: it includes the pack headers and lists their
 * descriptors in MUSE_ARTPACKS[], in picker order. The renderer
 * (muse_pixel.c) includes this file when it sits next to it and then
 * prefers the list over the legacy single-pack form; with neither file
 * present the renderer is the Built-in avatar alone.
 *
 * This build carries two packs: the generated Tema art (the legacy
 * header, described here as MUSE_ART_LEGACY, "TemaOld") and the
 * faithful full-body Tema pack (muse_pixel_art_tema.h, "Tema").
 * The verification-only test pack was removed at the producer's
 * order (round 12, SPEC section 15), as was the superseded
 * main-line full-body pack.
 */
#pragma once

#include "muse_pixel_art.h"
#include "muse_pixel_art_tema.h"

/* The generated header's set as a pack. The name is the header's
 * ART_PACK_NAME when it carries one, else "TemaOld" (renamed from "Tema"
 * so the new faithful full-body pack can take "Tema"). Geometry comes from
 * the header's ART_* constants on geometry headers, else the authored
 * 128-grid literals. (The renderer keeps the same descriptor as
 * s_legacy_pack for builds without this aggregator.) */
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
static const muse_pixel_artpack_t MUSE_ART_LEGACY = {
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

static const muse_pixel_artpack_t *const MUSE_ARTPACKS[] = {
    &MUSE_ART_LEGACY,
    &MUSE_ART_TEMA,
};
#define MUSE_ARTPACKS_COUNT ((int)(sizeof(MUSE_ARTPACKS) / sizeof(MUSE_ARTPACKS[0])))
