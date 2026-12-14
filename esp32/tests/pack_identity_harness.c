/*
 * Copyright (c) Meta Platforms, Inc. and affiliates.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
/* Pack blobs, pixel identity (tests/test_pixel_pack_blobs.py). Built twice
 * around the real renderer (avatar/muse_pixel.c):
 *   direct: the packs compiled in from avatar/muse_pixel_artpacks.h, as
 *           before CONFIG_MUSE_PIXEL_PACK_BLOBS;
 *   blobs:  -DMUSE_PIXEL_PACK_BLOBS, every pack decoded from packs.bin
 *           (PACKS_BIN) by avatar/muse_pixel_packs.c, the firmware's decoder.
 * Both print one hash per rendered frame over every pack x a sweep of every
 * mode and reaction (blink, gaze, speech mouths, happy, dizzy spiral phases,
 * sleepy, weak, singing, working, tilt); the test compares the outputs.
 * The blobs build also compares each decoded descriptor with the compiled
 * one: every scalar and every table, byte for byte ("tables ok"). */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "muse_pixel.h"
#include "muse_pixel_artpack.h"

#ifdef MUSE_PIXEL_PACK_BLOBS
#define MUSE_PACK_META_SIZES 1
#include "muse_pixel_packs.h"
#include "muse_pixel_packs_meta.h"
#include "muse_pixel_artpacks.h"   /* the originals, to compare against */

static uint8_t *s_bin;
static size_t s_bin_len;
static long s_allocs;

uint8_t *muse_pack_blob_read(const muse_pack_meta_t *m)
{
    if ((size_t)m->blob_off + m->blob_len > s_bin_len) return NULL;
    uint8_t *b = malloc(m->blob_len);
    memcpy(b, s_bin + m->blob_off, m->blob_len);
    s_allocs++;
    return b;
}
void *muse_pack_alloc(size_t n)
{
    s_allocs++;
    return malloc(n);
}
void muse_pack_free(void *p)
{
    if (p) s_allocs--;
    free(p);
}
void muse_pack_lock(void) {}
void muse_pack_unlock(void) {}
int64_t muse_pack_now_us(void) { return 0; }
void muse_pack_report(const char *name, bool ok, unsigned blob_len, unsigned block_len, int64_t r, int64_t d)
{
    (void)r; (void)d;
    fprintf(stderr, "load %s %s blob %u block %u\n", name, ok ? "ok" : "FAILED", blob_len, block_len);
}

static int compare_tables(void)
{
    int bad = 0;
    for (int i = 0; i < MUSE_PACK_META_COUNT; i++) {
        const muse_pack_meta_t *m = &MUSE_PACK_META[i];
        const muse_pixel_artpack_t *orig = MUSE_ARTPACKS[i];
        uint8_t *blob = muse_pack_blob_read(m);
        if (!blob || muse_pack_crc32(blob, m->blob_len) != m->blob_crc) {
            printf("pack %d: blob missing or CRC mismatch\n", i);
            return 1;
        }
        muse_pixel_artpack_t *pk = muse_pack_decode(m, blob, m->blob_len, muse_pack_alloc);
        muse_pack_free(blob);
        if (!pk) {
            printf("pack %d: decode failed\n", i);
            return 1;
        }
        muse_pixel_artpack_t a = *orig, b = *pk;
        for (int k = 0; k < m->nbinds; k++) {
            const void *po, *pd;
            memcpy(&po, (const uint8_t *)orig + m->binds[k].off, sizeof(po));
            memcpy(&pd, (const uint8_t *)pk + m->binds[k].off, sizeof(pd));
            uint32_t n = MUSE_PACK_TSIZES[i][m->binds[k].table];
            if (!po || !pd || memcmp(po, pd, n)) {
                printf("pack %s: table at offset %u differs\n", orig->name, m->binds[k].off);
                bad++;
            }
            memset((uint8_t *)&a + m->binds[k].off, 0, sizeof(void *));
            memset((uint8_t *)&b + m->binds[k].off, 0, sizeof(void *));
        }
        /* name: same text (the generated descriptor's own literal) */
        if (strcmp(a.name, b.name)) bad++;
        a.name = b.name = NULL;
        if (memcmp(&a, &b, sizeof(a))) {
            printf("pack %s: descriptor scalars differ\n", orig->name);
            bad++;
        }
        muse_pack_free(pk);
    }
    return bad;
}
#endif

static uint32_t frame_hash(void)
{
    uint32_t h = 2166136261u;
    for (int y = 0; y < MUSE_PX_H; y++) {
        for (int x = 0; x < MUSE_PX_W; x++) {
            uint16_t c = muse_pixel_cell_rgb565(x, y);
            h = (h ^ (c & 0xFF)) * 16777619u;
            h = (h ^ (c >> 8)) * 16777619u;
        }
    }
    return h;
}

typedef struct {
    muse_mode_t mode;
    float level, happy, working, dizzy, tilt, sleepy, weak, singing;
    float seconds;
} sweep_t;

int main(void)
{
#ifdef MUSE_PIXEL_PACK_BLOBS
    const char *path = getenv("PACKS_BIN");
    FILE *f = path ? fopen(path, "rb") : NULL;
    if (!f) {
        fprintf(stderr, "PACKS_BIN?\n");
        return 2;
    }
    fseek(f, 0, SEEK_END);
    s_bin_len = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    s_bin = malloc(s_bin_len);
    if (fread(s_bin, 1, s_bin_len, f) != s_bin_len) return 2;
    fclose(f);
    int bad = compare_tables();
    printf("tables %s\n", bad ? "MISMATCH" : "ok");
    if (bad && !getenv("FRAMES_ANYWAY")) return 1;   /* FRAMES_ANYWAY: the frame check on its own */
#endif
    static const sweep_t sweeps[] = {
        { MUSE_MODE_IDLE, 0, 0, 0, 0, 0, 0, 0, 0, 7.0f },          /* blinks, gaze, breathing */
        { MUSE_MODE_LISTENING, 0.5f, 0, 0, 0, 0, 0, 0, 0, 3.0f },
        { MUSE_MODE_THINKING, 0, 0, 0, 0, 0, 0, 0, 0, 3.0f },
        { MUSE_MODE_THINKING, 0, 0, 1, 0, 0, 0, 0, 0, 3.0f },      /* working */
        { MUSE_MODE_SPEAKING, -1, 0, 0, 0, 0, 0, 0, 0, 4.0f },     /* level swept: every mouth */
        { MUSE_MODE_SPEAKING, -1, 0, 0, 0, 0, 0, 0, 1, 3.0f },     /* singing */
        { MUSE_MODE_ERROR, 0, 0, 0, 0, 0, 0, 0, 0, 3.0f },
        { MUSE_MODE_IDLE, 0, 1, 0, 0, 0, 0, 0, 0, 3.0f },          /* happy */
        { MUSE_MODE_IDLE, 0, 0, 0, 1, 0, 0, 0, 0, 3.0f },          /* dizzy: spiral phases */
        { MUSE_MODE_IDLE, 0, 0, 0, 0, 1, 0, 0, 0, 2.0f },          /* tilt */
        { MUSE_MODE_IDLE, 0, 0, 0, 0, -1, 0, 0, 0, 2.0f },
        { MUSE_MODE_IDLE, 0, 0, 0, 0, 0, 1, 0, 0, 5.0f },          /* sleepy */
        { MUSE_MODE_IDLE, 0, 0, 0, 0, 0, 0, 1, 0, 3.0f },          /* weak */
        { MUSE_MODE_LISTENING, 1, 0.5f, 0, 0.5f, 0.3f, 0, 0, 0, 2.0f },
        { MUSE_MODE_OFF, 0, 0, 0, 0, 0, 0, 0, 0, 4.0f },
    };
    int packs = muse_pixel_artpack_count();
    unsigned long frames = 0;
    for (int i = 0; i < packs; i++) {
        if (!muse_pixel_artpack_select(i)) {
            printf("select %d failed\n", i);
            return 1;
        }
        float t = 1.0f;
        for (size_t s = 0; s < sizeof(sweeps) / sizeof(sweeps[0]); s++) {
            const sweep_t *w = &sweeps[s];
            int n = (int)(w->seconds * 30);
            for (int k = 0; k < n; k++, t += 1.0f / 30) {
                muse_pose_t p = {0};
                p.mode = w->mode;
                p.t = t;
                p.mode_t = k / 30.0f;
                p.level = w->level >= 0 ? w->level : (float)((k * 7) % 11) / 10.0f;
                p.happy = w->happy;
                p.working = w->working;
                p.dizzy = w->dizzy;
                p.tilt = w->tilt;
                p.sleepy = w->sleepy;
                p.weak = w->weak;
                p.singing = w->singing;
                muse_pixel_render(&p);
                printf("%d %s %zu %d %08x\n", i, muse_pixel_artpack_active_name(), s, k, frame_hash());
                frames++;
            }
        }
    }
#ifdef MUSE_PIXEL_PACK_BLOBS
    /* switching back and forth leaves one block resident (no leak) */
    for (int r = 0; r < 3; r++) {
        for (int i = 0; i < packs; i++) muse_pixel_artpack_select(i);
    }
    printf("resident blocks %ld\n", s_allocs);
#endif
    fprintf(stderr, "packs %d frames %lu\n", packs, frames);
    return 0;
}
