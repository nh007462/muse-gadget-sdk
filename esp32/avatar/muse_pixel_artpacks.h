/* muse_pixel_artpacks.h - the art packs compiled into this build.
 *
 * Round 24 harness copy: mirrors the SDK aggregator with the
 * TemaOnStage1 integration (SPEC section 20). Two packs, in
 * artpack.list order after Built-in: Tema, TemaOnStage1.
 */
#pragma once

#include "muse_pixel_art_tema.h"
#include "muse_pixel_art_onstage1.h"

static const muse_pixel_artpack_t *const MUSE_ARTPACKS[] = {
    &MUSE_ART_TEMA,
    &MUSE_ART_ONSTAGE1,
};
#define MUSE_ARTPACKS_COUNT ((int)(sizeof(MUSE_ARTPACKS) / sizeof(MUSE_ARTPACKS[0])))
