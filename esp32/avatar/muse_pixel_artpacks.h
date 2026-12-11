/* muse_pixel_artpacks.h - the art packs compiled into this build.
 *
 * Round 29: Kotone pack added (built from Hayashi's slot-8 Space
 * state). Three packs, in artpack.list order after Built-in:
 * Tema, TemaOnStage1, Kotone.
 */
#pragma once

#include "muse_pixel_art_tema.h"
#include "muse_pixel_art_onstage1.h"
#include "muse_pixel_art_kotone.h"

static const muse_pixel_artpack_t *const MUSE_ARTPACKS[] = {
    &MUSE_ART_TEMA,
    &MUSE_ART_ONSTAGE1,
    &MUSE_ART_KOTONE,
};
#define MUSE_ARTPACKS_COUNT ((int)(sizeof(MUSE_ARTPACKS) / sizeof(MUSE_ARTPACKS[0])))
