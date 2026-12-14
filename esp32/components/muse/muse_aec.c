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

#include "muse_aec.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "esp_aec.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "sdkconfig.h"

#include "muse_audio.h"

/* Audit M-02: every failed heap allocation, from any task, counted by
 * the heap's failed-allocation hook. An allocation inside esp-sr's AEC
 * create that returns NULL is exactly the partial set the round-51
 * panic came from; a count that moves across the create (and the
 * frames after it) means the start is refused, whatever free-size
 * arithmetic says. A failure in another task in the same window only
 * refuses the start too: the safe direction (half-duplex). */
static volatile uint32_t s_failed_allocs;
static bool s_hook_registered;

static void IRAM_ATTR aec_alloc_failed(size_t size, uint32_t caps, const char *function_name)
{
    (void)size;
    (void)caps;
    (void)function_name;
    s_failed_allocs++;
}

static void muse_aec_install_alloc_hook(void)
{
    if (s_hook_registered) return;
    s_hook_registered = heap_caps_register_failed_alloc_callback(aec_alloc_failed) == ESP_OK;
    if (!s_hook_registered) ESP_LOGE("muse_aec", "failed-allocation hook not registered: AEC take check is size-only");
}

#define AEC_FRAME 512
/* Round 51: a clean start's take measures 145,884-145,896 B; the
 * event-F short take was 130,532 B. Below this, the set is partial.
 * Round 53: the floor moved to 144,500 — and refused a real
 * 144,352 B take by 148 B (r59 call 1: a plausibly-complete set
 * 1.5 KB under the clean takes, outside their ±12 B spread).
 * Round 54: back to the round-51 floor, 140,000 — still 9,468 B
 * above the observed partial, so a partial set cannot pass. */
#define AEC_MIN_TAKE 140000
#define AEC_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define REF_CHUNKS CONFIG_MUSE_VOICE_AEC_REF_DELAY_CHUNKS
#define REF_FRAMES (REF_CHUNKS * MUSE_AUDIO_CHUNK)

_Static_assert(MUSE_AUDIO_RATE == 16000, "AEC expects 16 kHz audio");
_Static_assert(MUSE_AUDIO_CHUNK * 1000 == MUSE_AUDIO_RATE * 20,
               "AEC reference delay is calibrated in 20 ms chunks");
_Static_assert(MUSE_AUDIO_CHUNK <= AEC_FRAME,
               "one call-loop pass must produce at most one AEC frame");

static const char *TAG = "muse_aec";

struct muse_aec {
    aec_handle_t *handle;
    int16_t *mic_frame;
    int16_t *ref_frame;
    int16_t *out_frame;
    int16_t *ref_delay;
    size_t used;
    size_t delay_slot;
};

void muse_aec_stop(muse_aec_t *a)
{
    if (!a) return;
    if (a->handle) aec_destroy(a->handle);
    free(a->mic_frame);
    free(a->ref_frame);
    free(a->out_frame);
    free(a->ref_delay);
    free(a);
}

muse_aec_t *muse_aec_start(void)
{
    /* Round 51 pre-flight: never start short (calldiag3 event F: the
     * interrupted reply still held ~36.6 KB and create under-allocated
     * silently). Refusing leaves the caller its half-duplex fallback. */
    size_t free_before = heap_caps_get_free_size(AEC_CAPS);
    if (free_before < MUSE_AEC_MIN_FREE_PS) {
        ESP_LOGW(TAG, "aec start refused: psram free %u < %u",
                 (unsigned)free_before, (unsigned)MUSE_AEC_MIN_FREE_PS);
        return NULL;
    }
    muse_aec_install_alloc_hook();
    uint32_t failed_before = s_failed_allocs;
    muse_aec_t *a = heap_caps_calloc(1, sizeof(*a), AEC_CAPS);
    if (!a) return NULL;
    aec_config_t cfg = {
        .mic_num = 1, .ref_num = 1, .out_num = 1,
        .filter_length = 4, .sample_rate = MUSE_AUDIO_RATE,
        .caps = AEC_CAPS, .mode = AEC_MODE_FD_HIGH_PERF,
        .nlp_level = AEC_NLP_LEVEL_NORMAL,
    };
    a->handle = aec_create_from_config(&cfg);
    /* The 20 ms call loop produces at most one 512-sample AEC frame per pass.
     * If the library changes frame size, fail closed to the half-duplex path. */
    if (!a->handle || aec_get_chunksize(a->handle) != AEC_FRAME) goto fail;
    a->mic_frame = heap_caps_aligned_alloc(16, AEC_FRAME * sizeof(int16_t), AEC_CAPS);
    a->ref_frame = heap_caps_aligned_alloc(16, AEC_FRAME * sizeof(int16_t), AEC_CAPS);
    a->out_frame = heap_caps_aligned_alloc(16, AEC_FRAME * sizeof(int16_t), AEC_CAPS);
    a->ref_delay = heap_caps_calloc(REF_FRAMES, sizeof(int16_t), AEC_CAPS);
    if (!a->mic_frame || !a->ref_frame || !a->out_frame || !a->ref_delay) goto fail;
    /* Round 51: verify the take. esp-sr's create can under-allocate
     * silently under pressure and the first process run then writes
     * through the missing buffer; a short take is a failed start,
     * never "ready". */
    /* Audit M-02, first check: no allocation failed anywhere while the
     * set was being taken (independent of other tasks' traffic). */
    uint32_t failed = s_failed_allocs - failed_before;
    if (failed || !s_hook_registered) {
        ESP_LOGW(TAG, "aec start refused: %u allocation(s) failed during the take%s",
                 (unsigned)failed, s_hook_registered ? "" : " (hook missing)");
        goto fail;
    }
    /* Second check, the round-51 size heuristic, wrap-safe: a concurrent
     * free larger than the take makes free_after > free_before, which the
     * old unsigned subtraction turned into a ~4 GB "take". */
    size_t free_after = heap_caps_get_free_size(AEC_CAPS);
    if (free_after > free_before || free_before - free_after < AEC_MIN_TAKE) {
        ESP_LOGW(TAG, "aec take %d < %u: partial allocation (or concurrent heap traffic), refusing",
                 (int)((long)free_before - (long)free_after), (unsigned)AEC_MIN_TAKE);
        goto fail;
    }
    ESP_LOGI(TAG, "software AEC ready: reference delay %u ms", (unsigned)(REF_CHUNKS * 20));
    return a;
fail:
    ESP_LOGW(TAG, "software AEC unavailable; using half-duplex call audio");
    muse_aec_stop(a);
    return NULL;
}

int16_t *muse_aec_output(muse_aec_t *a)
{
    return a ? a->out_frame : NULL;
}

size_t muse_aec_feed(muse_aec_t *a, const int16_t *mic,
                     const int16_t *played, size_t played_frames)
{
    if (!a || !a->handle || !mic || !played) return 0;
    if (played_frames > MUSE_AUDIO_CHUNK) played_frames = MUSE_AUDIO_CHUNK;
    int16_t *old_ref = a->ref_delay + a->delay_slot * MUSE_AUDIO_CHUNK;
    size_t offset = 0;
    size_t result = 0;
    while (offset < MUSE_AUDIO_CHUNK) {
        size_t take = AEC_FRAME - a->used;
        if (take > MUSE_AUDIO_CHUNK - offset) take = MUSE_AUDIO_CHUNK - offset;
        memcpy(a->mic_frame + a->used, mic + offset, take * sizeof(int16_t));
        memcpy(a->ref_frame + a->used, old_ref + offset, take * sizeof(int16_t));
        a->used += take;
        offset += take;
        if (a->used == AEC_FRAME) {
            aec_process(a->handle, a->mic_frame, a->ref_frame, a->out_frame);
            a->used = 0;
            result = AEC_FRAME;
        }
    }
    memset(old_ref, 0, MUSE_AUDIO_CHUNK * sizeof(int16_t));
    memcpy(old_ref, played, played_frames * sizeof(int16_t));
    a->delay_slot = (a->delay_slot + 1) % REF_CHUNKS;
    return result;
}
