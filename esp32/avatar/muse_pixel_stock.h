/* muse_pixel_stock.h - the pristine upstream stock pixel avatar.
 *
 * Round 16 (SPEC 19.3): when no art pack is selected (Built-in),
 * muse_pixel.c delegates rendering to this renderer - upstream
 * fba3bfc's muse_pixel.c at its native 64x64 grid - and maps its
 * 128x128 grid onto the stock cells (x>>1, y>>1). See
 * muse_pixel_stock.c. The pose struct is the build's own: its
 * first fields (mode, t, mode_t, level, happy, working) match the
 * upstream layout the stock renderer reads.
 */
#pragma once

#include <stdint.h>

#include "muse_pixel.h"

void muse_pixel_stock_render(const muse_pose_t *pose);
/* Palette-resolved RGB565 of a stock-grid cell (0..63), undimmed. */
uint16_t muse_pixel_stock_cell_rgb565(int x, int y);
void muse_pixel_stock_set_background(uint32_t rgb);
