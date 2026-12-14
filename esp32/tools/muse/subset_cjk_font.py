#!/usr/bin/env python3
# Copyright (c) Meta Platforms, Inc. and affiliates.
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
"""Subset an lv_font_conv LVGL font (1 bpp, no kerning) to Japanese text.

    subset_cjk_font.py <in.c> <out.c> [--report]

Keeps: CJK symbols and punctuation (U+3000-303F), hiragana and katakana
(U+3040-30FF, small kana, iteration marks and the prolonged sound mark
included), the fullwidth and halfwidth forms Japanese text uses (U+FF01-FF9F,
U+FFE0-FFEE; not the halfwidth Hangul U+FFA0-FFDC), and every character of
JIS X 0208 (levels 1 and 2: all two-byte EUC-JP pairs 0xA1-0xFE x 0xA1-0xFE
decoded with Python's euc_jp codec), plus the NEC/IBM extension kanji of
CP932 (rows 0xED/0xEE and 0xFA-0xFC, in names such as 髙). Drops everything
else the font holds: the Hangul jamo and syllables, and the CJK ideographs
outside that repertoire.

The kept glyphs are copied byte for byte (bitmap and metrics); only glyph ids,
bitmap offsets and the character maps are rebuilt. Long runs of consecutive
characters stay FORMAT0_TINY ranges; the sparse rest (the kanji) goes in
SPARSE_TINY maps, which LVGL and the e-ink UI's reader (muse_eink_fonts.cpp)
both look up by binary search. The maps never overlap.
"""
from __future__ import annotations

import re
import sys

RUN_MIN = 12   # a run this long is cheaper as its own FORMAT0_TINY map (20 B) than as 2 B per glyph


def japanese_repertoire() -> set[int]:
    cps: set[int] = set()
    for hi in range(0xA1, 0xFF):
        for lo in range(0xA1, 0xFF):
            try:
                s = bytes([hi, lo]).decode("euc_jp")
            except UnicodeDecodeError:
                continue
            if len(s) == 1:
                cps.add(ord(s))
    for hi in (0xED, 0xEE, 0xFA, 0xFB, 0xFC):   # CP932's NEC-selected and IBM extensions
        for lo in list(range(0x40, 0x7F)) + list(range(0x80, 0xFD)):
            try:
                s = bytes([hi, lo]).decode("cp932")
            except UnicodeDecodeError:
                continue
            if len(s) == 1 and 0x4E00 <= ord(s) <= 0x9FFF:
                cps.add(ord(s))
    cps.update(range(0x3000, 0x3040))   # CJK symbols and punctuation
    cps.update(range(0x3040, 0x3100))   # hiragana, katakana
    cps.update(range(0xFF01, 0xFFA0))   # fullwidth ASCII, halfwidth CJK punctuation and katakana
    cps.update(range(0xFFE0, 0xFFEF))   # fullwidth signs, halfwidth forms
    return cps


def is_hangul(cp: int) -> bool:
    return 0x1100 <= cp <= 0x11FF or 0x3130 <= cp <= 0x318F or 0xAC00 <= cp <= 0xD7AF or 0xFFA0 <= cp <= 0xFFDC


def block(src: str, name: str) -> str:
    m = re.search(re.escape(name) + r"\[\]\s*=\s*\{", src)
    if not m:
        sys.exit(f"{name} not found")
    end = src.index("\n};", m.end())
    return src[m.end():end]


DSC = re.compile(r"\{\.bitmap_index = (\d+), \.adv_w = (\d+), \.box_w = (\d+), \.box_h = (\d+), "
                 r"\.ofs_x = (-?\d+), \.ofs_y = (-?\d+)\}")
CMAP = re.compile(r"\.range_start = (\d+), \.range_length = (\d+), \.glyph_id_start = (\d+),\s*"
                  r"\.unicode_list = (\w+), \.glyph_id_ofs_list = (\w+), \.list_length = (\d+), \.type = (\w+)")


def parse(src: str):
    """{cp: (bitmap bytes, (adv_w, box_w, box_h, ofs_x, ofs_y))} of a FORMAT0_TINY-only font."""
    if "kern_dsc = NULL" not in src or ".bpp = 1" not in src:
        sys.exit("expects a 1 bpp font without kerning")
    bitmap = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]+)", re.sub(r"/\*.*?\*/", "", block(src, "glyph_bitmap"), flags=re.S)))
    dscs = [tuple(int(v) for v in m.groups()) for m in DSC.finditer(block(src, "glyph_dsc"))]
    glyphs = {}
    for m in CMAP.finditer(block(src, "cmaps")):
        start, length, gid0, ulist, olist, _, kind = m.groups()
        if kind != "LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY" or ulist != "NULL" or olist != "NULL":
            sys.exit(f"unsupported cmap {kind}")
        for i in range(int(length)):
            gid = int(gid0) + i
            b0 = dscs[gid][0]
            b1 = dscs[gid + 1][0] if gid + 1 < len(dscs) else len(bitmap)
            glyphs[int(start) + i] = (bitmap[b0:b1], dscs[gid][1:])
    return glyphs


def cmaps_for(cps: list[int]):
    """Non-overlapping maps over sorted cps, glyph ids 1.. in cp order: (start, length, gid0, sparse list or None)."""
    runs = []
    for cp in cps:
        if runs and cp == runs[-1][-1] + 1:
            runs[-1].append(cp)
        else:
            runs.append([cp])
    out, sparse, gid = [], [], 1

    def flush():
        nonlocal sparse, gid
        if sparse:
            out.append((sparse[0], sparse[-1] - sparse[0] + 1, gid, [c - sparse[0] for c in sparse]))
            gid += len(sparse)
            sparse = []

    for run in runs:
        if len(run) >= RUN_MIN:
            flush()
            out.append((run[0], len(run), gid, None))
            gid += len(run)
        else:
            if sparse and run[0] - sparse[0] > 0xFFFF:
                flush()
            sparse.extend(run)
    flush()
    return out


def emit(src: str, glyphs: dict, keep: list[int]) -> str:
    head = src[:src.index("static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[]")]
    head = head.replace(" * Bpp: 1\n", " * Bpp: 1\n * Subset: Japanese only (tools/muse/subset_cjk_font.py): JIS X 0208 L1+L2 + CP932\n"
                        " *   extension kanji, kana, CJK punctuation, fullwidth/halfwidth forms; no Hangul\n", 1)
    tail = src[src.index("/*--------------------\n *  ALL CUSTOM DATA"):]
    maps = cmaps_for(keep)
    lines = ["static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {"]
    dsc_lines = ["static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {",
                 "    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0} /* id = 0 reserved */,"]
    ofs = 0
    for cp in keep:
        bits, (adv, bw, bh, ox, oy) = glyphs[cp]
        lines.append(f"    /* U+{cp:04X} \"{chr(cp)}\" */")
        for i in range(0, len(bits), 8):
            lines.append("    " + ", ".join(f"0x{b:x}" for b in bits[i:i + 8]) + ",")
        lines.append("")
        dsc_lines.append(f"    {{.bitmap_index = {ofs}, .adv_w = {adv}, .box_w = {bw}, .box_h = {bh}, .ofs_x = {ox}, .ofs_y = {oy}}},")
        ofs += len(bits)
    lines.append("};")
    dsc_lines[-1] = dsc_lines[-1].rstrip(",")
    dsc_lines.append("};")
    lists, cm = [], []
    for n, (start, length, gid0, sparse) in enumerate(maps):
        if sparse is None:
            cm.append(f"    {{\n        .range_start = {start}, .range_length = {length}, .glyph_id_start = {gid0},\n"
                      f"        .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY\n    }}")
        else:
            body = ",".join(("\n    " if i % 12 == 0 else " ") + f"0x{v:x}" for i, v in enumerate(sparse))
            lists.append(f"static const uint16_t unicode_list_{n}[] = {{{body}\n}};\n")
            cm.append(f"    {{\n        .range_start = {start}, .range_length = {length}, .glyph_id_start = {gid0},\n"
                      f"        .unicode_list = unicode_list_{n}, .glyph_id_ofs_list = NULL, .list_length = {len(sparse)}, .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY\n    }}")
    tail = re.sub(r"\.cmap_num = \d+,", f".cmap_num = {len(maps)},", tail, count=1)
    return (head + "\n".join(lines) + "\n\n\n/*---------------------\n *  GLYPH DESCRIPTION\n *--------------------*/\n\n"
            + "\n".join(dsc_lines) + "\n\n/*---------------------\n *  CHARACTER MAPPING\n *--------------------*/\n\n"
            + "\n".join(lists) + "\n/*Collect the unicode lists and glyph_id offsets*/\nstatic const lv_font_fmt_txt_cmap_t cmaps[] =\n{\n"
            + ",\n".join(cm) + "\n};\n\n\n\n" + tail), ofs, maps


def main() -> None:
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    src = open(sys.argv[1], encoding="utf-8").read()
    glyphs = parse(src)
    rep = japanese_repertoire()
    keep = sorted(cp for cp in glyphs if cp in rep and not is_hangul(cp))
    out, bitmap_bytes, maps = emit(src, glyphs, keep)
    # Self-check: the written font maps every kept character to the same bytes and metrics.
    again = parse_any(out)
    bad = [cp for cp in keep if again.get(cp) != glyphs[cp]]
    if bad or set(again) != set(keep):
        sys.exit(f"subset self-check failed: {len(bad)} glyphs differ")
    open(sys.argv[2], "w", encoding="utf-8").write(out)
    if "--report" in sys.argv:
        missing = sorted(cp for cp in rep if cp not in glyphs and 0x3000 <= cp)
        sparse = sum(1 for m in maps if m[3] is not None)
        print(f"glyphs {len(glyphs)} -> {len(keep)} (hangul dropped {sum(1 for c in glyphs if is_hangul(c))}); "
              f"bitmap {bitmap_bytes} B; cmaps {len(maps)} ({sparse} sparse); "
              f"repertoire chars the source font lacks: {len(missing)} "
              f"(outside its ranges, never in it: {sum(1 for c in rep if c < 0x3000)})")


def parse_any(src: str):
    """parse() for the written font, which also has SPARSE_TINY maps."""
    bitmap = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]+)", re.sub(r"/\*.*?\*/", "", block(src, "glyph_bitmap"), flags=re.S)))
    dscs = [tuple(int(v) for v in m.groups()) for m in DSC.finditer(block(src, "glyph_dsc"))]
    glyphs = {}
    for m in CMAP.finditer(block(src, "cmaps")):
        start, length, gid0, ulist, _, n, kind = m.groups()
        if kind.endswith("FORMAT0_TINY"):
            offsets = list(range(int(length)))
        else:
            offsets = [int(x, 16) for x in re.findall(r"0x([0-9a-f]+)", block(src, ulist))]
            assert len(offsets) == int(n)
        for i, o in enumerate(offsets):
            gid = int(gid0) + i
            b1 = dscs[gid + 1][0] if gid + 1 < len(dscs) else len(bitmap)
            glyphs[int(start) + o] = (bitmap[dscs[gid][0]:b1], dscs[gid][1:])
    return glyphs


if __name__ == "__main__":
    main()
