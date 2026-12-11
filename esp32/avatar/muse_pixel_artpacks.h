/* muse_pixel_artpacks.h - the art packs compiled into this build.
 *
 * Round 30: Kotone's tables regenerated from Hayashi's clean editor
 * base; Built-in removed from the registry (Hayashi's decision - it
 * remains only as the pack-less build's fallback face). The packs,
 * in artpack.list order: Tema, TemaOnStage1, Kotone.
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
