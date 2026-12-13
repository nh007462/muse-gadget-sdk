#pragma once

/* muse_bigpool: one bounded, shared PSRAM arena for the gadget's large
 * per-operation working buffers (the kept voice-note copy, the voice-call
 * buffer set, slideshow frames, the local video player's frames/clip).
 *
 * Why: the general PSRAM heap fragments and, on the 2026-11-25 PORT2
 * firmware, its free total also decayed over a session (1,454K shortly
 * after boot down to ~59K at a call attempt), so press-time allocations
 * of 80-480 KB failed even though the features were idle. The arena is
 * allocated once, early, while the heap is still whole, and every client
 * borrows from it per operation and frees deterministically at the end
 * of that operation — no allocate-once-hold-forever working buffers.
 *
 * Every client falls back to the general heap when the arena cannot
 * serve a request, so behaviour without the arena is exactly the old
 * behaviour. muse_bigpool_release() routes a pointer back to whichever
 * allocator owns it, so mixed alloc/free pairs are safe.
 */

#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Allocate the arena if not already done (idempotent). Also called
 * lazily by muse_bigpool_alloc(). Returns true if the arena exists. */
bool muse_bigpool_init(void);

/* 16-byte aligned block of at least n bytes from the arena, or NULL. */
void *muse_bigpool_alloc(size_t n);

/* Free a block obtained from muse_bigpool_alloc(). NULL and foreign
 * pointers are ignored (use muse_bigpool_release for mixed pointers). */
void muse_bigpool_free(void *p);

/* True if p lies inside the arena. */
bool muse_bigpool_owns(const void *p);

/* Free p to the arena if it belongs there, else to the general heap
 * (heap_caps_free). NULL is a no-op. */
void muse_bigpool_release(void *p);

/* R47-TRACE: log PSRAM heap + arena state under a stage label. */
void muse_bigpool_dump(const char *stage);

size_t muse_bigpool_free_total(void);
size_t muse_bigpool_largest(void);
size_t muse_bigpool_size(void);

#ifdef __cplusplus
}
#endif
