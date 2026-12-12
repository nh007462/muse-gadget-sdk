/* muse_pixel_artpacks.h - the art packs compiled into this build.
 *
 * Round 30: Kotone's tables regenerated from Hayashi's clean editor
 * base; Built-in removed from the registry (Hayashi's decision - it
 * remains only as the pack-less build's fallback face).
 *
 * Round 34: Saki pack added (Hayashi's slot-5 Space state).
 *
 * Round 38: all packs rebuilt from the latest Space state + Hayashi's
 * Downloads/gadget bases (13-row brows); Mao, China, Liliya, Rinami,
 * Seika and Hiro packs added. Packs, in artpack.list order: Tema,
 * TemaOnStage1, Kotone, Saki, Mao, China, Liliya, Rinami, Seika, Hiro.
 *
 * Round 39: all 15 packs rebuilt from fresh Space pulls + Downloads/
 * gadget bases; Ume, Sena, Misuzu, Kanae and Tsubame packs added.
 * Packs, in artpack.list order: Tema, TemaOnStage1, Kotone, Saki, Mao,
 * China, Liliya, Rinami, Seika, Hiro, Ume, Sena, Misuzu, Kanae, Tsubame.
 */
#pragma once

#include "muse_pixel_art_tema.h"
#include "muse_pixel_art_onstage1.h"
#include "muse_pixel_art_kotone.h"
#include "muse_pixel_art_saki.h"
#include "muse_pixel_art_mao.h"
#include "muse_pixel_art_china.h"
#include "muse_pixel_art_liliya.h"
#include "muse_pixel_art_rinami.h"
#include "muse_pixel_art_seika.h"
#include "muse_pixel_art_hiro.h"
#include "muse_pixel_art_ume.h"
#include "muse_pixel_art_sena.h"
#include "muse_pixel_art_misuzu.h"
#include "muse_pixel_art_kanae.h"
#include "muse_pixel_art_tsubame.h"

static const muse_pixel_artpack_t *const MUSE_ARTPACKS[] = {
    &MUSE_ART_TEMA,
    &MUSE_ART_ONSTAGE1,
    &MUSE_ART_KOTONE,
    &MUSE_ART_SAKI,
    &MUSE_ART_MAO,
    &MUSE_ART_CHINA,
    &MUSE_ART_LILIYA,
    &MUSE_ART_RINAMI,
    &MUSE_ART_SEIKA,
    &MUSE_ART_HIRO,
    &MUSE_ART_UME,
    &MUSE_ART_SENA,
    &MUSE_ART_MISUZU,
    &MUSE_ART_KANAE,
    &MUSE_ART_TSUBAME,
};
#define MUSE_ARTPACKS_COUNT ((int)(sizeof(MUSE_ARTPACKS) / sizeof(MUSE_ARTPACKS[0])))
