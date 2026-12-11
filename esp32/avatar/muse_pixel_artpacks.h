/* muse_pixel_artpacks.h - the art packs compiled into this build.
 *
 * Round 30: Kotone's tables regenerated from Hayashi's clean editor
 * base; Built-in removed from the registry (Hayashi's decision - it
 * remains only as the pack-less build's fallback face). The packs,
 * in artpack.list order: Tema, TemaOnStage1, Kotone.
 *
 * Round 34: Saki pack added (Hayashi's slot-5 Space state).
 * Packs, in artpack.list order: Tema, TemaOnStage1, Kotone, Saki.
 */
#pragma once

#include "muse_pixel_art_tema.h"
#include "muse_pixel_art_onstage1.h"
#include "muse_pixel_art_kotone.h"
#include "muse_pixel_art_saki.h"

static const muse_pixel_artpack_t *const MUSE_ARTPACKS[] = {
    &MUSE_ART_TEMA,
    &MUSE_ART_ONSTAGE1,
    &MUSE_ART_KOTONE,
    &MUSE_ART_SAKI,
};
#define MUSE_ARTPACKS_COUNT ((int)(sizeof(MUSE_ARTPACKS) / sizeof(MUSE_ARTPACKS[0])))
