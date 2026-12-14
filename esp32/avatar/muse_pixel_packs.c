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
/* The pack blob decoder (format: tools/muse/pack_build.py). Portable C:
 * the firmware and the host pixel-identity harness run this same file.
 *
 * Blob: "MPKB", u16 table count, u16 0, then per table
 *   u8 es (1|2), u8 kind (0 background+region, 1 XOR against table ref
 *   + region), u16 ref, u32 n, u16 w, u16 fill, u16 x0, u16 y0, u16 bw,
 *   u16 bh, u32 payload bytes, payload = element RLE of the bw x bh region
 *   (c < 0x80: c+1 literal elements; 0x80..0xFE: c-0x80+2 copies of one
 *   element; 0xFF: u16 count, then the element). */
#include "muse_pixel_packs.h"

#include <stdbool.h>
#include <string.h>

#define HEAD 24
#define ALIGN4(n) (((n) + 3u) & ~(size_t)3u)
#define MAX_TABLES 64

uint32_t muse_pack_crc32(const uint8_t *p, size_t n)
{
    static const uint32_t nib[16] = {
        0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
        0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C,
    };
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        c = (c >> 4) ^ nib[c & 15];
        c = (c >> 4) ^ nib[c & 15];
    }
    return ~c;
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint32_t get_el(const uint8_t *p, int es)
{
    return es == 1 ? p[0] : rd16(p);
}

static void put_el(void *t, size_t i, int es, uint32_t v)
{
    if (es == 1) ((uint8_t *)t)[i] = (uint8_t)v;
    else ((uint16_t *)t)[i] = (uint16_t)v;
}

static uint32_t at_el(const void *t, size_t i, int es)
{
    return es == 1 ? ((const uint8_t *)t)[i] : ((const uint16_t *)t)[i];
}

/* Expands the region's RLE into the table; false on a malformed payload. */
static bool unrle_region(const uint8_t *p, size_t plen, int es, bool xor_, void *t, uint32_t w, uint32_t x0,
                         uint32_t y0, uint32_t bw, uint32_t bh)
{
    const uint8_t *end = p + plen;
    uint32_t k = 0, total = bw * bh;
    while (k < total) {
        if (p >= end) return false;
        uint8_t c = *p++;
        uint32_t cnt;
        bool run = c >= 0x80;
        if (!run) {
            cnt = (uint32_t)c + 1;
        } else if (c == 0xFF) {
            if (end - p < 2) return false;
            cnt = rd16(p);
            p += 2;
        } else {
            cnt = (uint32_t)c - 0x80 + 2;
        }
        if (cnt > total - k) return false;
        if (run && end - p < es) return false;
        if (!run && (size_t)(end - p) < (size_t)cnt * (size_t)es) return false;
        uint32_t v = run ? get_el(p, es) : 0;
        for (uint32_t j = 0; j < cnt; j++, k++) {
            if (!run) {
                v = get_el(p, es);
                p += es;
            }
            size_t i = (size_t)(y0 + k / bw) * w + x0 + k % bw;
            put_el(t, i, es, xor_ ? (at_el(t, i, es) ^ v) : v);
        }
        if (run) p += es;
    }
    return p == end;
}

muse_pixel_artpack_t *muse_pack_decode(const muse_pack_meta_t *m, const uint8_t *blob, size_t len,
                                       void *(*alloc)(size_t))
{
    if (len < 8 || memcmp(blob, "MPKB", 4) || rd16(blob + 4) != m->ntables || m->ntables > MAX_TABLES) {
        return NULL;
    }
    size_t head = ALIGN4(sizeof(muse_pixel_artpack_t));
    uint8_t *block = alloc(head + m->tables_bytes);
    if (!block) return NULL;
    muse_pixel_artpack_t *pk = (muse_pixel_artpack_t *)block;
    memcpy(pk, m->desc, sizeof(*pk));
    void *tables[MAX_TABLES];
    size_t sizes[MAX_TABLES];
    size_t at = head, pos = 8;
    for (uint16_t ti = 0; ti < m->ntables; ti++) {
        if (len - pos < HEAD) goto bad;
        const uint8_t *h = blob + pos;
        int es = h[0], kind = h[1];
        uint16_t ref = rd16(h + 2);
        uint32_t n = rd32(h + 4), w = rd16(h + 8), fill = rd16(h + 10), x0 = rd16(h + 12), y0 = rd16(h + 14),
                 bw = rd16(h + 16), bh = rd16(h + 18), plen = rd32(h + 20);
        pos += HEAD;
        size_t bytes = (size_t)n * (size_t)es;
        if ((es != 1 && es != 2) || kind > 1 || !w || n % w || x0 + bw > w || (y0 + bh) * w > n ||
            at + ALIGN4(bytes) > head + m->tables_bytes || plen > len - pos) {
            goto bad;
        }
        void *t = block + at;
        if (kind == 1) {
            if (ref >= ti || sizes[ref] != bytes) goto bad;
            memcpy(t, tables[ref], bytes);
        } else if (es == 1) {
            memset(t, (int)fill, bytes);
        } else {
            for (uint32_t i = 0; i < n; i++) ((uint16_t *)t)[i] = (uint16_t)fill;
        }
        if (!unrle_region(blob + pos, plen, es, kind == 1, t, w, x0, y0, bw, bh)) goto bad;
        tables[ti] = t;
        sizes[ti] = bytes;
        pos += plen;
        at += ALIGN4(bytes);
    }
    if (pos != len) goto bad;
    for (uint16_t i = 0; i < m->nbinds; i++) {
        if (m->binds[i].table >= m->ntables) goto bad;
        const void *t = tables[m->binds[i].table];
        memcpy((uint8_t *)pk + m->binds[i].off, &t, sizeof(t));
    }
    return pk;
bad:
    muse_pack_free(block);
    return NULL;
}
