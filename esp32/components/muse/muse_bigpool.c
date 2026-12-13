#include "muse_bigpool.h"

#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "bigpool";

/* PORT11: the arena is sized for the one borrow that must never fail
 * on a decayed heap -- the 434K display/slideshow frame -- plus header
 * slack. The PORT9-era sizing (1150000) also kept the kept-note and
 * most of the call set inside the arena, but its 1.15 MB permanent
 * reservation starved the rest of the budget: steady free PSRAM fell
 * to ~380 KB and every avatar admission gate (1 MiB reserve) stayed
 * shut. Concurrent sets now split between the arena and the general
 * heap, which is the fallback the borrowers were built with:
 *   kept-note 480K (arena) + slideshow frame 434K (heap)  =  914K
 *   call set ~752K (split)  + video frames/clip ~283K     = 1035K
 * Every ladder step stays >= the 434K frame need (434,344 with the
 * block header), so even a decayed-boot arena can serve a frame. */
#define POOL_BYTES 500000

typedef struct blk {
    size_t size;          /* bytes, header included */
    bool used;
    struct blk *next;     /* address-ordered */
} blk_t;

#define HDR ((sizeof(blk_t) + 15) & ~(size_t)15)
#define MIN_SPLIT (HDR + 32)

static uint8_t *s_pool;
static size_t s_pool_size;
static blk_t *s_head;
static SemaphoreHandle_t s_lock;
static bool s_tried;

bool muse_bigpool_init(void)
{
    if (s_pool) {
        return true;
    }
    if (s_tried) {
        return false;
    }
    s_tried = true;
    if (!s_lock) {
        s_lock = xSemaphoreCreateMutex();
        if (!s_lock) {
            return false;
        }
    }
    static const size_t ladder[] = { POOL_BYTES, 460000, 440000 };
    for (size_t i = 0; i < sizeof(ladder) / sizeof(ladder[0]); i++) {
        s_pool = heap_caps_malloc(ladder[i], MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_pool) {
            s_pool_size = ladder[i];
            break;
        }
    }
    if (!s_pool) {
        ESP_LOGE(TAG, "arena allocation failed: the big buffers stay on the general heap");
        return false;
    }
    s_head = (blk_t *)s_pool;
    s_head->size = s_pool_size;
    s_head->used = false;
    s_head->next = NULL;
    ESP_LOGI(TAG, "arena ready: %u bytes (heap free now %u)",
             (unsigned)s_pool_size,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    return true;
}

void *muse_bigpool_alloc(size_t n)
{
    if (!s_pool && !muse_bigpool_init()) {
        return NULL;
    }
    if (n == 0) {
        n = 16;
    }
    size_t need = HDR + ((n + 15) & ~(size_t)15);
    void *out = NULL;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (blk_t *b = s_head; b; b = b->next) {
        if (b->used || b->size < need) {
            continue;
        }
        if (b->size - need >= MIN_SPLIT) {
            blk_t *rest = (blk_t *)((uint8_t *)b + need);
            rest->size = b->size - need;
            rest->used = false;
            rest->next = b->next;
            b->next = rest;
            b->size = need;
        }
        b->used = true;
        out = (uint8_t *)b + HDR;
        break;
    }
    xSemaphoreGive(s_lock);
    if (!out) {
        ESP_LOGW(TAG, "arena miss: want %u, free %u, largest %u",
                 (unsigned)n, (unsigned)muse_bigpool_free_total(),
                 (unsigned)muse_bigpool_largest());
    } else {
        ESP_LOGI(TAG, "arena alloc: %u -> free %u, largest %u",
                 (unsigned)n, (unsigned)muse_bigpool_free_total(),
                 (unsigned)muse_bigpool_largest());
    }
    return out;
}

bool muse_bigpool_owns(const void *p)
{
    return s_pool && p && (const uint8_t *)p >= s_pool &&
           (const uint8_t *)p < s_pool + s_pool_size;
}

void muse_bigpool_free(void *p)
{
    if (!p || !muse_bigpool_owns(p)) {
        return;
    }
    blk_t *b = (blk_t *)((uint8_t *)p - HDR);
    size_t payload = b->size - HDR;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    b->used = false;
    /* The list is address-ordered: coalesce with the following block,
     * then let a full pass merge any other adjacent free pairs (the
     * freed block may also follow a free one). */
    if (b->next && !b->next->used && (uint8_t *)b + b->size == (uint8_t *)b->next) {
        b->size += b->next->size;
        b->next = b->next->next;
    }
    for (blk_t *c = s_head; c && c->next; ) {
        if (!c->used && !c->next->used && (uint8_t *)c + c->size == (uint8_t *)c->next) {
            c->size += c->next->size;
            c->next = c->next->next;
        } else {
            c = c->next;
        }
    }
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "arena free: %u -> free %u, largest %u",
             (unsigned)payload, (unsigned)muse_bigpool_free_total(),
             (unsigned)muse_bigpool_largest());
}

void muse_bigpool_release(void *p)
{
    if (!p) {
        return;
    }
    if (muse_bigpool_owns(p)) {
        muse_bigpool_free(p);
    } else {
        heap_caps_free(p);
    }
}

size_t muse_bigpool_free_total(void)
{
    if (!s_pool) {
        return 0;
    }
    size_t total = 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (blk_t *b = s_head; b; b = b->next) {
        if (!b->used) {
            total += b->size - HDR;
        }
    }
    xSemaphoreGive(s_lock);
    return total;
}

size_t muse_bigpool_largest(void)
{
    if (!s_pool) {
        return 0;
    }
    size_t best = 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (blk_t *b = s_head; b; b = b->next) {
        if (!b->used && b->size - HDR > best) {
            best = b->size - HDR;
        }
    }
    xSemaphoreGive(s_lock);
    return best;
}

void muse_bigpool_dump(const char *stage)
{
    ESP_LOGI(TAG, "mark %s: psram free %u largest %u; arena free %u largest %u",
             stage ? stage : "?",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT),
             (unsigned)muse_bigpool_free_total(),
             (unsigned)muse_bigpool_largest());
}

size_t muse_bigpool_size(void)
{
    return s_pool_size;
}
