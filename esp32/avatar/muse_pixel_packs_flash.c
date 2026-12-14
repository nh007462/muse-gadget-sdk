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
/* The device side of the pack blobs (CONFIG_MUSE_PIXEL_PACK_BLOBS): the
 * blobs live in the `packs` data partition (subtype 0x50, flashed from
 * packs.bin) and are READ with esp_partition_read at switch time - never
 * mapped: code and rodata run from PSRAM here, which is what keeps the cache
 * on during flash writes, and a mapped region would be read during them
 * (audit O-01). The decoded pack is one PSRAM block. */
#include "muse_pixel_packs.h"

#include <stdbool.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "muse_packs";

#define PACKS_SUBTYPE 0x50
#define READ_CHUNK 1024   /* keeps esp_flash_read's internal bounce buffer small */

static const esp_partition_t *packs_partition(void)
{
    static const esp_partition_t *s_part;
    static bool s_looked;
    if (!s_looked) {
        s_looked = true;
        s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)PACKS_SUBTYPE, "packs");
        if (!s_part) {
            ESP_LOGE(TAG, "no `packs` partition: avatar packs unavailable (flash the full set incl. packs.bin)");
        }
    }
    return s_part;
}

uint8_t *muse_pack_blob_read(const muse_pack_meta_t *m)
{
    const esp_partition_t *part = packs_partition();
    if (!part) return NULL;
    if ((uint64_t)m->blob_off + m->blob_len > part->size) {
        ESP_LOGE(TAG, "pack blob %u+%u outside the packs partition (%u B)", (unsigned)m->blob_off,
                 (unsigned)m->blob_len, (unsigned)part->size);
        return NULL;
    }
    uint8_t *buf = heap_caps_malloc(m->blob_len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) {
        ESP_LOGE(TAG, "no PSRAM for a %u B pack blob", (unsigned)m->blob_len);
        return NULL;
    }
    for (uint32_t at = 0; at < m->blob_len; at += READ_CHUNK) {
        uint32_t n = m->blob_len - at < READ_CHUNK ? m->blob_len - at : READ_CHUNK;
        esp_err_t err = esp_partition_read(part, m->blob_off + at, buf + at, n);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "packs partition read at %u failed: %s", (unsigned)(m->blob_off + at), esp_err_to_name(err));
            heap_caps_free(buf);
            return NULL;
        }
    }
    return buf;
}

void *muse_pack_alloc(size_t n)
{
    return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

void muse_pack_free(void *p)
{
    heap_caps_free(p);
}

static SemaphoreHandle_t s_lock;
static StaticSemaphore_t s_lock_mem;
static portMUX_TYPE s_lock_mux = portMUX_INITIALIZER_UNLOCKED;

/* Recursive: a frame's first cur_pack() may resolve (decode) the default
 * pack while the frame already holds the lock. A leaf lock: nothing else
 * is taken while it is held. */
void muse_pack_lock(void)
{
    if (!s_lock) {
        taskENTER_CRITICAL(&s_lock_mux);
        if (!s_lock) s_lock = xSemaphoreCreateRecursiveMutexStatic(&s_lock_mem);
        taskEXIT_CRITICAL(&s_lock_mux);
    }
    xSemaphoreTakeRecursive(s_lock, portMAX_DELAY);
}

void muse_pack_unlock(void)
{
    xSemaphoreGiveRecursive(s_lock);
}

int64_t muse_pack_now_us(void)
{
    return esp_timer_get_time();
}

void muse_pack_report(const char *name, bool ok, unsigned blob_len, unsigned block_len, int64_t read_us,
                      int64_t decode_us)
{
    if (ok) {
        ESP_LOGI(TAG, "pack %s: read %u B in %.2f ms, decoded to %u B in %.2f ms (switch %.2f ms); psram free %u",
                 name, blob_len, read_us / 1000.0, block_len, decode_us / 1000.0, (read_us + decode_us) / 1000.0,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    } else {
        ESP_LOGE(TAG, "pack %s NOT loaded (blob %u B): the avatar stays as it was", name, blob_len);
    }
}
