#!/usr/bin/env python3
"""The local spiral-dizzy line's build configuration (build-spiral).

build-spiral keeps its own sdkconfig (it predates the board.sh overlays and
carries the line's own choices: realtime voice, software AEC, CJK font, the
pixel avatar packs, ...). SDKCONFIG_DEFAULTS never reaches options a build
directory already holds, so overlay edits alone do not change it. This tool
makes the line's settings explicit and checkable:

  spiral_config.py apply <sdkconfig> <overlay>...   force each overlay line
  spiral_config.py check <sdkconfig.json>            print the resolved flags
                                                     and fail if one differs

`apply` runs before `idf.py -B build-spiral build`, which then re-resolves
the dependencies; `check` runs after it on build-spiral/config/sdkconfig.json,
so dropping a setting (a lost overlay, a regenerated build directory) fails
the build script instead of shipping silently (audit M-03).
"""
import json
import re
import sys

# The resolved flags the shipped image must have (audit M-03 / M-04 / O-03 /
# O-05 / O-06, and the line's own features). Value None = must be absent/off.
EXPECT = {
    'MUSE_STACKS_IN_PSRAM': True,
    'MUSE_BOOTGUARD': True,
    'ESP_TASK_WDT_EN': True,
    'ESP_TASK_WDT_INIT': True,
    'MUSE_STATIC_BUFFERS_IN_PSRAM': True,
    # Deliberately OFF on this line (BLE audio is unused here and changes
    # behaviour); the -gadget overlay's other settings were taken, not this.
    'MUSE_GADGET_BLE_AUDIO': False,
    'MUSE_VOICE_SOFTWARE_AEC': True,
    'MUSE_REALTIME_VOICE': True,
    'MUSE_CJK_FONT': True,
    'SPIRAM_XIP_FROM_PSRAM': True,
    'SPIRAM_MALLOC_RESERVE_INTERNAL': 0,   # the 64 KB floor is HOMEHUB_DMA_RESERVE_KB (main.c); upstream forbids both (M-04)
    'MBEDTLS_SSL_OUT_CONTENT_LEN': 4096,
    'ESPTOOLPY_FLASHSIZE': '32MB',   # verified: IDF asserts at boot on a chip smaller than the header (O-05)
    'PM_PROFILING': False,
    'MUSE_MP3_SELFTEST': False,
    'LV_FONT_MONTSERRAT_48': True,   # used: muse_type.c builtin time font (O-07)
    # O-04: one draw unit. With LV_OS_NONE (this line) the option is not
    # offered (depends on !LV_OS_NONE) and LVGL's own default is 1, so the
    # resolved value is null; 1 is accepted for a line that turns an OS on.
    'LV_DRAW_SW_DRAW_UNIT_CNT': (None, 1),
    # O-01 pack half: packs as blobs in the packs partition (2026-12-14)
    'MUSE_PIXEL_PACK_BLOBS': True,
    'PARTITION_TABLE_CUSTOM_FILENAME': 'partitions_muse_spiral.csv',
}

LINE = re.compile(r'^(CONFIG_[A-Za-z0-9_]+)=(.*)$')
UNSET = re.compile(r'^# (CONFIG_[A-Za-z0-9_]+) is not set$')


def parse_overlay(path):
    out = {}
    for raw in open(path, encoding='utf-8'):
        raw = raw.strip()
        m = LINE.match(raw)
        if m:
            out[m.group(1)] = m.group(2)
            continue
        m = UNSET.match(raw)
        if m:
            out[m.group(1)] = None
    return out


def apply(sdkconfig, overlays):
    want = {}
    for o in overlays:
        want.update(parse_overlay(o))
    lines = open(sdkconfig, encoding='utf-8').read().split('\n')
    seen = set()
    for i, raw in enumerate(lines):
        m = LINE.match(raw) or UNSET.match(raw)
        if not m or m.group(1) not in want:
            continue
        k = m.group(1)
        v = want[k]
        if v is None or v == 'n':
            lines[i] = '# %s is not set' % k
        else:
            lines[i] = '%s=%s' % (k, v)
        seen.add(k)
    for k, v in want.items():
        if k not in seen:
            lines.append('# %s is not set' % k if v in (None, 'n') else '%s=%s' % (k, v))
    open(sdkconfig, 'w', encoding='utf-8').write('\n'.join(lines))
    print('spiral_config: applied %d settings to %s' % (len(want), sdkconfig))


def check(sdkconfig_json):
    cfg = json.load(open(sdkconfig_json, encoding='utf-8'))
    bad = 0
    for k, v in EXPECT.items():
        got = cfg.get(k)
        if v is False:
            ok = not got
        elif isinstance(v, tuple):
            ok = got in v
        else:
            ok = got == v
        print('%-34s %-10s %s' % (k, json.dumps(got), 'ok' if ok else 'MISMATCH (want %s)' % json.dumps(v)))
        bad += not ok
    if bad:
        print('spiral_config: %d resolved flag(s) differ from the line\'s intent' % bad)
        return 1
    print('spiral_config: resolved flags as intended')
    return 0


if __name__ == '__main__':
    if len(sys.argv) >= 4 and sys.argv[1] == 'apply':
        apply(sys.argv[2], sys.argv[3:])
    elif len(sys.argv) == 3 and sys.argv[1] == 'check':
        sys.exit(check(sys.argv[2]))
    else:
        print(__doc__)
        sys.exit(2)
