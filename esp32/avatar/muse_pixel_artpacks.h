/* muse_pixel_artpacks.h - the art packs compiled into this build.
 *
 * The aggregator: it includes the pack headers and lists their
 * descriptors in MUSE_ARTPACKS[], in picker order. The renderer
 * (muse_pixel.c) includes this file when it sits next to it and then
 * prefers the list over the legacy single-pack form; with neither file
 * present the renderer is the Built-in avatar alone.
 *
 * This build carries one pack: the faithful full-body Tema pack
 * (muse_pixel_art_tema.h, "Tema"). The generated pixel-face pack
 * ("TemaOld") was discarded at the producer's order (round 16,
 * SPEC section 19), and Built-in is not a pack: it is the pristine
 * upstream stock avatar (muse_pixel_stock.c).
 */
#pragma once

#include "muse_pixel_art_tema.h"

static const muse_pixel_artpack_t *const MUSE_ARTPACKS[] = {
    &MUSE_ART_TEMA,
};
#define MUSE_ARTPACKS_COUNT ((int)(sizeof(MUSE_ARTPACKS) / sizeof(MUSE_ARTPACKS[0])))
