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
/* muse_pixel_packs.h - art packs stored as compressed blobs in flash
 * (CONFIG_MUSE_PIXEL_PACK_BLOBS; tools/muse/pack_build.py writes the blobs
 * and the generated muse_pixel_packs_meta.h).
 *
 * Only the active pack is resident: muse_pack_decode() turns its blob into
 * ONE allocation holding a copy of its descriptor followed by its tables,
 * and binds the descriptor's table pointers into it. The renderer then
 * reads exactly the arrays it read when the packs were compiled in. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "muse_pixel_artpack.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t off;     /* offsetof(muse_pixel_artpack_t, <pointer field>) */
    uint16_t table;   /* the blob's table index */
} muse_pack_bind_t;

typedef struct {
    const muse_pixel_artpack_t *desc;   /* scalars as generated, table pointers NULL */
    const muse_pack_bind_t *binds;
    uint16_t nbinds;
    uint16_t ntables;
    uint32_t blob_off;      /* in the packs partition (packs.bin) */
    uint32_t blob_len;
    uint32_t blob_crc;      /* CRC-32 (zlib's) of the blob: a stale partition is refused */
    uint32_t tables_bytes;  /* decoded tables, each 4-byte aligned */
} muse_pack_meta_t;

/* CRC-32 as zlib.crc32. */
uint32_t muse_pack_crc32(const uint8_t *p, size_t n);

/* Decodes one pack blob (already CRC-checked by the caller) into a single
 * block from alloc(): descriptor copy first, tables after. Returns the
 * descriptor (free the block with the matching free), or NULL on a bad
 * blob or a failed allocation. */
muse_pixel_artpack_t *muse_pack_decode(const muse_pack_meta_t *m, const uint8_t *blob, size_t len,
                                       void *(*alloc)(size_t));

/* Platform side (muse_pixel_packs_flash.c on the device; a host harness
 * supplies its own): read blob bytes, allocate the decoded block, and a
 * leaf lock the renderer holds for each frame and a switch holds for the
 * pointer swap. */
uint8_t *muse_pack_blob_read(const muse_pack_meta_t *m);   /* caller frees with muse_pack_free */
void *muse_pack_alloc(size_t n);
void muse_pack_free(void *p);
void muse_pack_lock(void);
void muse_pack_unlock(void);
int64_t muse_pack_now_us(void);
/* A switch's outcome, for the log: blob bytes read, decoded block bytes,
 * and the read and decode times. */
void muse_pack_report(const char *name, bool ok, unsigned blob_len, unsigned block_len, int64_t read_us,
                      int64_t decode_us);

#ifdef __cplusplus
}
#endif
