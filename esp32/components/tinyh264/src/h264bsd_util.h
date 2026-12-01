/*
 * Copyright (C) 2009 The Android Open Source Project
 * Modified for use by h264bsd standalone library
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/*------------------------------------------------------------------------------

    Table of contents

    1. Include headers
    2. Module defines
    3. Data types
    4. Function prototypes

------------------------------------------------------------------------------*/

#ifndef H264SWDEC_UTIL_H
#define H264SWDEC_UTIL_H

/*------------------------------------------------------------------------------
    1. Include headers
------------------------------------------------------------------------------*/

#include <stdint.h>
#include "basetype.h"
#include "h264bsd_cfg.h"
#include "h264bsd_stream.h"
#include "h264bsd_image.h"

#ifdef _ASSERT_USED
#include <assert.h>
#endif

#if defined(_RANGE_CHECK) || defined(_DEBUG_PRINT) || defined(_ERROR_PRINT)
#include <stdio.h>
#endif

/*------------------------------------------------------------------------------
    2. Module defines
------------------------------------------------------------------------------*/

#define HANTRO_OK   0
#define HANTRO_NOK  1

#define HANTRO_TRUE     (1)
#define HANTRO_FALSE    (0)

#ifndef NULL
#define NULL 0
#endif

#define MEMORY_ALLOCATION_ERROR 0xFFFF
#define PARAM_SET_ERROR 0xFFF0

/* value to be returned by GetBits if stream buffer is empty */
#define END_OF_STREAM 0xFFFFFFFFU

#define EMPTY_RESIDUAL_INDICATOR 0xFFFFFF

/* macro to mark a residual block empty, i.e. contain zero coefficients */
#define MARK_RESIDUAL_EMPTY(residual) ((residual)[0] = EMPTY_RESIDUAL_INDICATOR)
/* macro to check if residual block is empty */
#define IS_RESIDUAL_EMPTY(residual) ((residual)[0] == EMPTY_RESIDUAL_INDICATOR)

/* macro for assertion, used only if compiler flag _ASSERT_USED is defined */
#ifdef _ASSERT_USED
#define ASSERT(expr) assert(expr)
#else
#define ASSERT(expr)
#endif

/* macro for range checking an value, used only if compiler flag _RANGE_CHECK
 * is defined */
#ifdef _RANGE_CHECK
#define RANGE_CHECK(value, minBound, maxBound) \
{ \
    if ((value) < (minBound) || (value) > (maxBound)) \
        fprintf(stderr, "Warning: Value exceeds given limit(s)!\n"); \
}
#else
#define RANGE_CHECK(value, minBound, maxBound)
#endif

/* macro for range checking an array, used only if compiler flag _RANGE_CHECK
 * is defined */
#ifdef _RANGE_CHECK
#define RANGE_CHECK_ARRAY(array, minBound, maxBound, length) \
{ \
    i32 i; \
    for (i = 0; i < (length); i++) \
        if ((array)[i] < (minBound) || (array)[i] > (maxBound)) \
            fprintf(stderr,"Warning: Value [%d] exceeds given limit(s)!\n",i); \
}
#else
#define RANGE_CHECK_ARRAY(array, minBound, maxBound, length)
#endif

/* macro for debug printing, used only if compiler flag _DEBUG_PRINT is
 * defined */
#ifdef _DEBUG_PRINT
#define DEBUG(args) printf args
#else
#define DEBUG(args)
#endif

/* macro for error printing, used only if compiler flag _ERROR_PRINT is
 * defined */
#ifdef _ERROR_PRINT
#define EPRINT(msg) fprintf(stderr,"ERROR: %s\n",msg)
#else
#define EPRINT(msg)
#endif

/* macro to get smaller of two values */
#define MIN(a, b) (((a) < (b)) ? (a) : (b))

/* macro to get greater of two values */
#define MAX(a, b) (((a) > (b)) ? (a) : (b))

/* macro to get absolute value */
#define ABS(a) (((a) < 0) ? -(a) : (a))

/* macro to clip a value z, so that x <= z =< y */
#define CLIP3(x,y,z) (((z) < (x)) ? (x) : (((z) > (y)) ? (y) : (z)))

/* macro to clip a value z, so that 0 <= z =< 255 */
#define CLIP1(z) (((z) < 0) ? 0 : (((z) > 255) ? 255 : (z)))

/* Muse gadget port: where the decoder's memory comes from. On ESP-IDF boards
 * with PSRAM every block goes to PSRAM (behind the data cache). Through plain
 * malloc the small ones would go to internal RAM (CONFIG_SPIRAM_MALLOC_
 * ALWAYSINTERNAL) and, once main SRAM runs low, to LP RAM, which the heap
 * also hands out (CONFIG_ESP_SYSTEM_ALLOW_RTC_FAST_MEM_AS_HEAP) and which is
 * several times slower: on the ESP32-S31 a 480 px stream with three such
 * blocks in LP RAM took 170 ms a frame instead of 30. Falls back to main
 * SRAM (MALLOC_CAP_DMA, which LP RAM lacks). Elsewhere plain malloc. Blocks
 * are freed with free() either way.
 *
 * PORT4: large blocks — above all the DPB pictures (55,343 B each at
 * 192x192, several allocated at once when a sequence parameter set
 * activates) — are served by the muse component's bigpool arena when
 * it is linked in, not by the general PSRAM heap. On an aged heap the
 * contiguous blocks the DPB needs stop existing, SPS activation fails
 * and decode silently returns errors without ever producing a picture
 * (the PORT3 black-screen bug: the local player recovered only when
 * the chat session's idle disconnect freed ~390 KB of general heap).
 * The arena is one early, unfragmented block with its own free list,
 * so the DPB's blocks are there whenever the arena has room; when it
 * does not (or no arena is linked), the old heap path runs unchanged.
 * Small blocks keep the heap path. Every free goes through
 * h264bsdFreeMem(), which routes a pointer back to whichever allocator
 * owns it (muse_bigpool_release checks ownership), so alloc/free stay
 * paired even when the arena declined a block. The bigpool symbols
 * are weak: tinyh264 must not depend on the muse component (muse
 * PRIV_REQUIRES tinyh264, not the other way round), and builds
 * without the arena keep the old behaviour. */
#if defined(ESP_PLATFORM)
#include "sdkconfig.h"
#endif
#if defined(ESP_PLATFORM) && CONFIG_SPIRAM
#include "esp_heap_caps.h"
#include "esp_log.h"

extern void *muse_bigpool_alloc(size_t n) __attribute__((weak));
extern void muse_bigpool_release(void *p) __attribute__((weak));

/* Blocks at least this large try the arena first. */
#define H264BSD_ARENA_MIN 8192

static inline void *h264bsdMalloc(size_t n)
{
    if (n >= H264BSD_ARENA_MIN && muse_bigpool_alloc) {
        void *p = muse_bigpool_alloc(n);
        if (p) {
            /* Rate-limited proof for the serial log: the first
             * arena-served block in this TU, then every 64th. */
            static uint32_t s_arena_served;
            if ((s_arena_served++ & 63) == 0) {
                ESP_LOGI("h264bsd", "bigpool-served block %u B (hit %u)",
                         (unsigned)n, (unsigned)s_arena_served);
            }
            return p;
        }
    }
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT | MALLOC_CAP_DMA);
}

/* Free a block from h264bsdMalloc/h264bsdMallocHot: arena blocks go
 * back to the arena, heap blocks to the heap (muse_bigpool_release
 * decides by ownership; without an arena linked it is plain free()). */
static inline void h264bsdFreeMem(void *p)
{
    if (!p) {
        return;
    }
    if (muse_bigpool_release) {
        muse_bigpool_release(p);
    } else {
        free(p);
    }
}
/* The two small blocks used for every macroblock (the macroblock layer and
 * the slice group map): main SRAM when it has room, which is a little faster
 * than PSRAM, else PSRAM; never LP RAM. */
static inline void *h264bsdMallocHot(size_t n)
{
    void *p = heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT | MALLOC_CAP_DMA);
    return p ? p : heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}
#else
#define h264bsdMalloc(n) malloc(n)
#define h264bsdMallocHot(n) malloc(n)
static inline void h264bsdFreeMem(void *p)
{
    free(p);
}
#endif

/* macro to allocate memory */
#define ALLOCATE(ptr, count, type) \
{ \
    (ptr) = h264bsdMalloc((count) * sizeof(type)); \
}

/* macro to free allocated memory */
#define FREE(ptr) \
{ \
    h264bsdFreeMem((ptr)); (ptr) = NULL; \
}

#define ALIGN(ptr, bytePos) \
        (ptr + ( ((bytePos - (uintptr_t)ptr) & (bytePos - 1)) / sizeof(*ptr) ))

extern const u32 h264bsdQpC[52];

/*------------------------------------------------------------------------------
    3. Data types
------------------------------------------------------------------------------*/

/*------------------------------------------------------------------------------
    4. Function prototypes
------------------------------------------------------------------------------*/
#ifndef H264DEC_NEON
u32 h264bsdCountLeadingZeros(u32 value, u32 length);
#else
u32 h264bsdCountLeadingZeros(u32 value);
#endif
u32 h264bsdRbspTrailingBits(strmData_t *strmData);

u32 h264bsdMoreRbspData(strmData_t *strmData);

u32 h264bsdNextMbAddress(u32 *pSliceGroupMap, u32 picSizeInMbs, u32 currMbAddr);

void h264bsdSetCurrImageMbPointers(image_t *image, u32 mbNum);

i32 abs(i32 a);
i32 clip(i32 x, i32 y, i32 z);

#endif /* #ifdef H264SWDEC_UTIL_H */

