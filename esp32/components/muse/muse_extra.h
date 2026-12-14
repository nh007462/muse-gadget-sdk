/*
 * Feature package (2026-11-25): notes / mp3 player / clock+weather /
 * pomodoro / slideshow / short video tiles woven into the tileview around
 * the stock tiles (screen order: notes, latest reply, mp3, face, clock,
 * pomodoro, slideshow, video, settings), plus the serial console ingest
 * protocol and the SNTP time base that the pixel avatar's night pose
 * reads. Everything here is manual: no tile ever activates itself, and
 * the slideshow never starts on idle.
 */
#pragma once

#include <stdbool.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Create the notes tile at `col` (the first tile of the tileview).
 * Called once from the UI build, in LVGL context. */
void muse_extra_build_notes(lv_obj_t *tileview, int col);

/* Create the mp3 player tile at `col`, immediately left of the face.
 * Called once from the UI build, in LVGL context. */
void muse_extra_build_mp3(lv_obj_t *tileview, int col);

/* Create the clock / pomodoro / slideshow / video tiles at columns
 * first_col..first_col+3 and start the background worker (SNTP, weather,
 * ingest, notes). Called once from the UI build, after the face tile,
 * in LVGL context. */
void muse_extra_build(lv_obj_t *tileview, int first_col);

/* Per-frame hook from the UI tick (LVGL context). */
void muse_extra_tick(void);

/* The tileview's active tile changed (LVGL context). */
void muse_extra_tile_changed(lv_obj_t *active);

/* The page-dot index (== tileview column) when `tile` is one of the
 * feature tiles (notes, mp3, clock, pomodoro, slideshow, video), else -1. */
int muse_extra_tile_index(lv_obj_t *tile);

/* Serial console lines (slideshow.*, video.*, extra.*). Returns true when
 * the line was consumed. */
bool muse_extra_console(const char *line);

/* Local time once SNTP has synced; false until then. */
bool muse_extra_local_time(int *hour, int *minute);

/* 1.0 in the active pack's night window, else 0 (0 until the time is
 * known). Default window 23:00-06:00 local; Saki's pack keeps her own
 * hours, 20:00-04:00 (R37). */
float muse_extra_sleepy(void);
/* Audit M-01: a realtime voice call holds the arena; the slideshow and video
 * frames give way (on), and come back when it is over (off). Voice task. */
void muse_extra_call_hold(bool on);
/* True once no slideshow/video frame holds the arena any more. */
bool muse_extra_call_held_ready(void);

#ifdef __cplusplus
}
#endif
