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

#include <math.h>

#include "muse_motion.h"
#include "muse_motion_core.h"
#include "muse_board.h"
#include "muse_settings.h"
#include "esp_log.h"
#include <stdatomic.h>
#include <stdio.h>

static muse_motion_core_t s_core;
static bool s_requested, s_polled;
static atomic_bool s_active, s_quiet;
static atomic_int s_pose;
static atomic_int s_x, s_y, s_z;
static uint32_t s_last_poll, s_last_sample;
static bool s_was_asleep;
static atomic_uint s_wakes;
static atomic_uint s_detection_ms;

bool muse_motion_active(void) { return atomic_load(&s_active); }
bool muse_motion_quiet(void) { return atomic_load(&s_quiet); }
uint32_t muse_motion_poll_ms(void)
{
    return muse_settings_lift_wake() ? 50 : muse_state_asleep() ? 250 : 100;
}

static void clear_state(void)
{
    muse_motion_reset(&s_core);
    atomic_store(&s_quiet, false);
    atomic_store(&s_pose, MUSE_POSE_UNKNOWN);
    atomic_store(&s_x, 0);
    atomic_store(&s_y, 0);
    atomic_store(&s_z, 0);
}

static void failed(esp_err_t err)
{
    atomic_store(&s_active, false);
    clear_state();
    (void)muse_board->motion_enable(false);
    ESP_LOGW("muse_motion", "motion disabled (%s); toggle gestures off/on to retry", esp_err_to_name(err));
}

static void imu_react_feed(muse_motion_sample_t a, uint32_t now);

bool muse_motion_tick(uint32_t now)
{
    bool asleep = muse_state_asleep();
    if (asleep && !s_was_asleep) {
        /* A movement made before pressing Sleep must not immediately undo
         * that explicit action. Start the next pickup from the current pose. */
        s_core.moving = s_core.settling = false;
        s_core.rising = s_core.rise_pending = s_core.rise_woke = false;
        s_core.woke = false;
        if (s_core.have_reference) s_core.rebase = true;
    }
    s_was_asleep = asleep;
    bool wanted = muse_settings_lift_wake() || muse_settings_face_down_quiet() ||
                  muse_settings_imu_reactions();
    if (wanted != s_requested) {
        s_requested = wanted;
        clear_state();
        s_polled = false;
        if (!muse_board->motion_enable || !muse_board->motion_read) return false;
        esp_err_t err = muse_board->motion_enable(wanted);
        atomic_store(&s_active, wanted && err == ESP_OK);
        s_last_sample = now;
        if (err != ESP_OK) failed(err);
    }
    if (!muse_motion_active()) return false;
    /* Lift wake follows the 21 Hz sensor at 20 Hz; quiet-only keeps its
     * slower cadence. The input wait uses this same interval. */
    uint32_t interval = muse_motion_poll_ms();
    if (s_polled && (uint32_t)(now - s_last_poll) < interval) return false;
    s_polled = true;
    s_last_poll = now;
    muse_motion_sample_t a;
    esp_err_t err = muse_board->motion_read(&a);
    if (err == ESP_ERR_NOT_FINISHED && (uint32_t)(now - s_last_sample) < 1000) return false;
    if (err != ESP_OK) {
        failed(err);
        return false;
    }
    s_last_sample = now;
    atomic_store(&s_x, a.x);
    atomic_store(&s_y, a.y);
    atomic_store(&s_z, a.z);
    bool wake = muse_motion_update(&s_core, a, now);
    atomic_store(&s_pose, s_core.pose);
    imu_react_feed(a, now);
    atomic_store(&s_quiet, muse_settings_face_down_quiet() && s_core.pose == MUSE_POSE_DOWN);
    wake = wake && muse_settings_lift_wake();
    if (wake && asleep) {
        atomic_fetch_add(&s_wakes, 1);
        atomic_store(&s_detection_ms, (uint32_t)(now - s_core.moved_ms));
    }
    return wake;
}

/* ---- Feature package: shake -> dizzy, sustained lean -> tilt ----
 * Fed every accepted sample from muse_motion_tick (10-20 Hz while awake).
 * Deliberately conservative: a shake needs >=3 direction reversals of a
 * >850 mg linear-acceleration swing inside 1.2 s, then a 3 s cooldown, so
 * normal carrying/pickup does not fire it. Tilt reads the gravity Y
 * component (the screen-horizontal axis on this board — see the tilt
 * block below), proportional past a deadzone. Only while the screen is
 * on and the IMU-reactions setting is enabled. */
static float s_gx, s_gy, s_gz;
static bool s_g_init;
static int s_swing_sign, s_swings;
static uint32_t s_first_swing_ms, s_swing_until_ms, s_cooldown_until_ms;
static int s_tilt_side;

/* Tilt tuning (2026-11-25 fix). ty = gy/|g| = sin(lean angle): the
 * deadzone (~10 deg) absorbs the resting Y offset (-133 mg measured),
 * full lean at ~33 deg. Flip TILT_SIGN if the character leans opposite
 * to the device on real hardware. */
#define TILT_SIGN 1.0f
#define TILT_DEAD 0.18f
#define TILT_FULL 0.55f

static void imu_react_feed(muse_motion_sample_t a, uint32_t now)
{
    if (!muse_settings_imu_reactions() || muse_state_asleep()) {
        s_swings = 0;
        s_tilt_side = 0;
        if (!muse_settings_imu_reactions()) muse_state_set_tilt(0);
        return;
    }
    if (!s_g_init) {
        s_gx = a.x; s_gy = a.y; s_gz = a.z;
        s_g_init = true;
    }
    s_gx += 0.12f * (a.x - s_gx);
    s_gy += 0.12f * (a.y - s_gy);
    s_gz += 0.12f * (a.z - s_gz);
    float lx = a.x - s_gx, ly = a.y - s_gy, lz = a.z - s_gz;
    float mag = sqrtf(lx * lx + ly * ly + lz * lz);

    /* Shake: dominant-axis swing reversals. */
    if ((int32_t)(now - s_cooldown_until_ms) < 0) {
        s_swings = 0;
    } else if (mag > 850.0f) {
        float ax = fabsf(lx), ay = fabsf(ly), az = fabsf(lz);
        int sign = 0;
        if (ax >= ay && ax >= az) sign = lx > 0 ? 1 : -1;
        else if (ay >= az)        sign = ly > 0 ? 2 : -2;
        else                      sign = lz > 0 ? 3 : -3;
        if (s_swings == 0 || (uint32_t)(now - s_first_swing_ms) > 1200) {
            s_swings = 1;
            s_first_swing_ms = now;
            s_swing_sign = sign;
        } else if (sign == -s_swing_sign) {
            s_swings++;
            s_swing_sign = sign;
            if (s_swings >= 3) {
                ESP_LOGI("muse_motion", "shake detected -> dizzy");
                muse_state_make_dizzy();
                s_swings = 0;
                s_cooldown_until_ms = now + 3000;
            }
        }
        s_swing_until_ms = now + 400;
    } else if (s_swings && (int32_t)(now - s_swing_until_ms) > 0) {
        s_swings = 0;
    }

    /* Tilt: lean left/right. The first version watched gravity X past
     * +/-550 mg, but on this board the QMI8658 X axis is screen-VERTICAL:
     * measured at rest upright, accel = [893,-133,-262] mg, so X already
     * sits at ~+890 and a sideways lean only moves it cos-wise (890 ->
     * 770 at 30 deg) — the old side flag was pinned at +1 by gravity
     * itself and the coefficient never changed. Y is the horizontal
     * axis, so read the lean from Y, normalised by |g|. Proportional
     * past the deadzone and refreshed every sample, so the pose
     * staleness window in muse_state_tilt() never bites mid-lean. */
    float gmag = sqrtf(s_gx * s_gx + s_gy * s_gy + s_gz * s_gz);
    float ty = gmag > 100.0f ? s_gy / gmag : 0.0f;
    float tilt = 0.0f;
    if (ty > TILT_DEAD) tilt = (ty - TILT_DEAD) / (TILT_FULL - TILT_DEAD);
    else if (ty < -TILT_DEAD) tilt = (ty + TILT_DEAD) / (TILT_FULL - TILT_DEAD);
    if (tilt > 1.0f) tilt = 1.0f;
    if (tilt < -1.0f) tilt = -1.0f;
    muse_state_set_tilt(TILT_SIGN * tilt);
    int side = tilt > 0.34f ? 1 : (tilt < -0.34f ? -1 : 0);
    if (side != s_tilt_side) {
        s_tilt_side = side;
        ESP_LOGI("muse_motion", "tilt side=%d gy=%d gmag=%d", side, (int)s_gy, (int)gmag);
    }
}

void muse_motion_status(void)
{
    static const char *const poses[] = { "unknown", "face_up", "face_down", "upright" };
    /* Diagnostic fields are individual snapshots, not a synchronized frame. */
    printf("@motion {\"active\":%s,\"lift_wake\":%s,\"face_down_quiet\":%s,\"quiet\":%s,"
           "\"pose\":\"%s\",\"accel_mg\":[%d,%d,%d],\"gravity_mg\":[%d,%d,%d],\"tilt\":%d,"
           "\"asleep\":%s,\"wakes\":%u,\"detect_ms\":%u}\n",
           muse_motion_active() ? "true" : "false", muse_settings_lift_wake() ? "true" : "false",
           muse_settings_face_down_quiet() ? "true" : "false", muse_motion_quiet() ? "true" : "false",
           poses[atomic_load(&s_pose)], atomic_load(&s_x), atomic_load(&s_y), atomic_load(&s_z),
           (int)s_gx, (int)s_gy, (int)s_gz, (int)(muse_state_tilt() * 100),
           muse_state_asleep() ? "true" : "false", atomic_load(&s_wakes), atomic_load(&s_detection_ms));
    fflush(stdout);
}
