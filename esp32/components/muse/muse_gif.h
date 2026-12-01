#pragma once

/* muse_gif: a small animated-GIF decoder for the slideshow tile
 * (PORT4). Self-contained: GIF87a/89a, global and local colour tables,
 * transparency, interlacing, graphic-control delays and disposal
 * modes 0/1/2. Disposal mode 3 (restore to previous) is treated as
 * mode 1 — it is the only mode that would need a second canvas kept
 * aside, and the slideshow composites onto ONE canvas (see
 * muse_gif.c). The NETSCAPE2.0 loop count is reported for the caller
 * to honour.
 *
 * Memory discipline: the decoder state (LZW tables, ~16 KB) is
 * heap-allocated at open and freed at close; decoded pixels go
 * straight into the caller's canvas — the decoder itself holds no
 * frame buffer. The GIF data buffer is borrowed, not copied, and
 * must outlive the decoder.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct muse_gif muse_gif_t;

/* Open a GIF held in memory. Pre-scans the block stream to count
 * frames and read the NETSCAPE2.0 loop count. NULL when the data is
 * not a GIF or holds no frames. */
muse_gif_t *muse_gif_open(const uint8_t *data, size_t len);
void muse_gif_close(muse_gif_t *g);

int muse_gif_width(const muse_gif_t *g);        /* logical screen px */
int muse_gif_height(const muse_gif_t *g);
int muse_gif_frames(const muse_gif_t *g);       /* image frames total */
int muse_gif_loop_count(const muse_gif_t *g);   /* NETSCAPE: 0 = forever, -1 = none seen */
uint16_t muse_gif_bg_rgb565(const muse_gif_t *g);

/* (Re)start a pass: rewinds the stream and fills the logical screen's
 * rect on the canvas with the background colour. The canvas is
 * cw x ch RGB565 (plain values, the slideshow's convention); the GIF
 * is drawn at offset (ox, oy). The caller clears the canvas outside
 * the logical rect (the slideshow zeroes the whole canvas when it
 * borrows it). */
void muse_gif_reset(muse_gif_t *g, uint16_t *canvas, int cw, int ch, int ox, int oy);

/* Decode the next frame onto the canvas: applies the previous frame's
 * disposal first (mode 2 restores the frame rect to the background
 * colour; mode 3 falls back to leave), then composites the frame's
 * non-transparent pixels in place. Returns the frame's delay in ms
 * (graphic-control delay x 10, tiny values clamped up to 20 ms like
 * browsers do), or -1 when the pass is over (trailer / end of data /
 * undecodable stream). */
int muse_gif_next(muse_gif_t *g, uint16_t *canvas, int cw, int ch, int ox, int oy);

#ifdef __cplusplus
}
#endif
