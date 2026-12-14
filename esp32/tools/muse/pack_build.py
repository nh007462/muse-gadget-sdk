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
"""Avatar art packs as compressed blobs read from flash (CONFIG_MUSE_PIXEL_PACK_BLOBS).

    pack_build.py <avatar/muse_pixel_artpacks.h> <out-dir> [--report]

The input is exactly what the pack pipeline already writes: the registry
(avatar/muse_pixel_artpacks.h, its #includes and MUSE_ARTPACKS[] order) and
one generated muse_pixel_art_<name>.h per pack. Nothing upstream of these
files changes. Writes, into <out-dir>:

  packs.bin               the blobs, flashed to the `packs` data partition
  muse_pixel_packs_meta.h each pack's descriptor (its initializer copied
                          verbatim, table pointers NULL), the table bindings,
                          and where its blob sits in packs.bin (+ CRC-32)

Each pack's tables are restructured, then RLE-compressed:
  - every distinct table is stored once (the base/part map shared by .base
    and .part included);
  - a table is stored by its drawn region only: the bounding box of what
    differs from its background (0x0000 / 0xF81F transparent / 0), on the
    table's own grid (128x128 canvases, eye/mouth/brow/prop rectangles);
  - an expression variant may instead be stored as a delta (XOR) against an
    earlier table of the same shape (open eye, neutral brow, tiny mouth...),
    whichever is smaller; then the delta's own bounding box;
  - the region's elements are RLE-coded (literal runs and repeat runs).
The firmware decodes the active pack once, at switch, into one PSRAM block
(avatar/muse_pixel_packs.c); the descriptor's pointers are bound into it, so
the renderer reads exactly the arrays it read before.
"""
from __future__ import annotations

import os
import re
import struct
import sys
import zlib

GRID = 128
BLOB_MAGIC = b"MPKB"
FILE_MAGIC = b"MPKS"
VERSION = 1
NONE = 0xFFFF

# ---------------------------------------------------------------- parsing

ARRAY = re.compile(r"static const (uint8_t|uint16_t) (\w+)\[(\d+)\] = \{(.*?)\};", re.S)
DESC = re.compile(r"static const muse_pixel_artpack_t (\w+) = \{(.*?)\n\};", re.S)


def split_top(text: str) -> list[str]:
    """Split an initializer body on top-level commas (braces and strings respected)."""
    items, depth, cur, quote = [], 0, [], False
    for i, ch in enumerate(text):
        if quote:
            cur.append(ch)
            if ch == '"' and text[i - 1] != "\\":
                quote = False
            continue
        if ch == '"':
            quote = True
        elif ch in "{(":
            depth += 1
        elif ch in "})":
            depth -= 1
        elif ch == "," and depth == 0:
            items.append("".join(cur).strip())
            cur = []
            continue
        cur.append(ch)
    if "".join(cur).strip():
        items.append("".join(cur).strip())
    return [i for i in items if i]


def strip_comments(s: str) -> str:
    return re.sub(r"/\*.*?\*/", " ", re.sub(r"//[^\n]*", " ", s), flags=re.S)


def parse_pack(path: str):
    src = open(path, encoding="utf-8").read()
    arrays = {}
    for m in ARRAY.finditer(src):
        es = 1 if m.group(1) == "uint8_t" else 2
        vals = [int(v, 0) for v in re.findall(r"0[xX][0-9a-fA-F]+|\d+", strip_comments(m.group(4)))]
        if len(vals) != int(m.group(3)):
            sys.exit(f"{path}: {m.group(2)} has {len(vals)} values, declared {m.group(3)}")
        arrays[m.group(2)] = (es, vals)
    descs = DESC.findall(src)
    if len(descs) != 1:
        sys.exit(f"{path}: expected one muse_pixel_artpack_t, found {len(descs)}")
    sym, body = descs[0]
    fields = []   # (field, value text)
    for item in split_top(strip_comments(body)):
        m = re.match(r"\.(\w+)\s*=\s*(.*)$", item, re.S)
        if not m:
            sys.exit(f"{path}: cannot parse initializer item {item!r}")
        fields.append((m.group(1), " ".join(m.group(2).split())))
    return sym, fields, arrays


def registry(path: str):
    src = strip_comments(open(path, encoding="utf-8").read())
    incs = re.findall(r'#include "(muse_pixel_art_\w+\.h)"', src)
    order = re.findall(r"&(\w+)", src[src.index("MUSE_ARTPACKS[]"):])
    return [os.path.join(os.path.dirname(path), i) for i in incs], order

# ---------------------------------------------------------------- codec


def rle(vals: list[int], es: int) -> bytes:
    """Element RLE: c < 0x80 literal c+1; 0x80..0xFE run (c-0x80+2); 0xFF u16 count + element (long run)."""
    put = (lambda v: bytes([v])) if es == 1 else (lambda v: struct.pack("<H", v))
    out, lit, i, n = bytearray(), [], 0, len(vals)
    min_run = 3 if es == 1 else 2

    def flush():
        while lit:
            chunk = lit[:128]
            del lit[:128]
            out.append(len(chunk) - 1)
            for v in chunk:
                out.extend(put(v))

    while i < n:
        j = i
        while j < n and vals[j] == vals[i] and j - i < 0xFFFF:
            j += 1
        r = j - i
        if r >= min_run:
            flush()
            if r <= 128:
                out.append(0x80 + r - 2)
            else:
                out.append(0xFF)
                out.extend(struct.pack("<H", r))
            out.extend(put(vals[i]))
            i = j
        else:
            lit.extend(vals[i:j])
            i = j
    flush()
    return bytes(out)


def unrle(data: bytes, es: int, count: int) -> list[int]:
    get = (lambda b, p: b[p]) if es == 1 else (lambda b, p: b[p] | b[p + 1] << 8)
    out, p = [], 0
    while len(out) < count:
        c = data[p]
        p += 1
        if c < 0x80:
            for _ in range(c + 1):
                out.append(get(data, p))
                p += es
        else:
            if c == 0xFF:
                r = data[p] | data[p + 1] << 8
                p += 2
            else:
                r = c - 0x80 + 2
            out.extend([get(data, p)] * r)
            p += es
    if len(out) != count or p != len(data):
        raise ValueError("RLE length mismatch")
    return out


def bbox(vals: list[int], w: int, bg: int):
    h = len(vals) // w
    xs = ys = None
    for y in range(h):
        row = vals[y * w:(y + 1) * w]
        for x, v in enumerate(row):
            if v != bg:
                xs = (x, x) if xs is None else (min(xs[0], x), max(xs[1], x))
                ys = (y, y) if ys is None else (ys[0], y)
    if xs is None:
        return 0, 0, 0, 0
    return xs[0], ys[0], xs[1] - xs[0] + 1, ys[1] - ys[0] + 1


def region(vals, w, x0, y0, bw, bh):
    return [vals[(y0 + y) * w + x0 + x] for y in range(bh) for x in range(bw)]


def encode_table(es, vals, w, bg, ref):
    """One table record: kind 0 = background + region, kind 1 = XOR against table `ref` + region."""
    if ref is None:
        plane, kind, refi, fill = vals, 0, NONE, bg
    else:
        refi, rvals = ref
        plane, kind, fill = [a ^ b for a, b in zip(vals, rvals)], 1, 0
    x0, y0, bw, bh = bbox(plane, w, fill)
    payload = rle(region(plane, w, x0, y0, bw, bh), es)
    head = struct.pack("<BBHIHHHHHHI", es, kind, refi, len(vals), w, fill, x0, y0, bw, bh, len(payload))
    return head + payload


def decode_table(rec: bytes, pos: int, tables: list[list[int]]):
    es, kind, refi, n, w, fill, x0, y0, bw, bh, plen = struct.unpack_from("<BBHIHHHHHHI", rec, pos)
    pos += struct.calcsize("<BBHIHHHHHHI")
    reg = unrle(rec[pos:pos + plen], es, bw * bh)
    out = list(tables[refi]) if kind == 1 else [fill] * n
    for y in range(bh):
        for x in range(bw):
            i = (y0 + y) * w + x0 + x
            out[i] = (out[i] ^ reg[y * bw + x]) if kind == 1 else reg[y * bw + x]
    return out, pos + plen


def table_width(field: str, nums: dict, n: int) -> int:
    f = re.sub(r"\[\d\]$", "", field)
    if f in ("base_rgb565", "base", "part", "hair_mask", "eye_patch_l", "eye_patch_r") and n == GRID * GRID:
        return GRID
    key = {"eye": "eye_pw", "mouth": "mouth_pw", "prop_hand": "prop_hand_w", "prop_mic": "prop_mic_w"}
    w = 0
    if f.startswith("brow_"):
        w = nums.get("brow_lw" if f.endswith("_l") else "brow_rw", 0)
    else:
        for k, v in key.items():
            if f.startswith(k):
                w = nums.get(v, 0)
    return w if w and n % w == 0 else n


def build_pack(path: str):
    sym, fields, arrays = parse_pack(path)
    nums = {}
    for f, v in fields:
        if re.fullmatch(r"-?\d+|0x[0-9a-fA-F]+", v):
            nums[f] = int(v, 0)
    # tables in first-use order, deduplicated by content; bindings field -> table
    order, binds, by_content = [], [], {}
    out_fields = []
    for f, v in fields:
        if v.startswith("{"):
            parts = [p.strip() for p in v.strip("{} ").split(",")]
            if any(p in arrays for p in parts):
                for k, p in enumerate(parts):
                    if p in arrays:
                        binds.append((f"{f}[{k}]", p))
                out_fields.append((f, "{ " + ", ".join("NULL" if p in arrays else p for p in parts) + " }"))
                continue
        if v in arrays:
            binds.append((f, v))
            out_fields.append((f, "NULL"))
            continue
        if re.search(r"\b(" + "|".join(map(re.escape, arrays)) + r")\b", v):
            sys.exit(f"{path}: .{f} uses a table in an expression: {v}")
        out_fields.append((f, v))
    unused = set(arrays) - {a for _, a in binds}
    if unused:
        sys.exit(f"{path}: tables never bound: {sorted(unused)}")
    table_of = {}
    for field, name in binds:
        es, vals = arrays[name]
        key = (es, tuple(vals))
        if key not in by_content:
            by_content[key] = len(order)
            order.append((name, es, vals, table_width(field, nums, len(vals))))
        table_of[field] = by_content[key]
    # encode: per table, the smaller of plain and XOR against an earlier table of the same shape
    recs, decoded = [], []
    stats = {"raw": 0, "bbox": 0}
    for i, (name, es, vals, w) in enumerate(order):
        stats["raw"] += len(vals) * es
        cands = []
        bgs = (0x0000, 0xF81F) if es == 2 else (0,)
        for bg in bgs:
            cands.append(encode_table(es, vals, w, bg, None))
        for j in range(i):
            _, es2, vals2, w2 = order[j]
            if es2 == es and len(vals2) == len(vals) and w2 == w:
                cands.append(encode_table(es, vals, w, 0, (j, vals2)))
        best = min(cands, key=len)
        # restructured, before RLE: the chosen record's header + its region, uncompressed
        _, _, _, _, _, _, _, _, bw, bh, _ = struct.unpack_from("<BBHIHHHHHHI", best, 0)
        stats["bbox"] += struct.calcsize("<BBHIHHHHHHI") + bw * bh * es
        recs.append(best)
        decoded.append(vals)
    blob = BLOB_MAGIC + struct.pack("<HH", len(order), 0) + b"".join(recs)
    # round trip: every table decodes to the original
    pos, back = 8, []
    for i in range(len(order)):
        vals, pos = decode_table(blob, pos, back)
        back.append(vals)
        if vals != order[i][2]:
            sys.exit(f"{path}: table {order[i][0]} does not round-trip")
    tables_bytes = sum((len(v) * es + 3) & ~3 for _, es, v, _ in order)
    return {
        "sym": sym, "fields": out_fields, "binds": [(f, table_of[f]) for f, _ in binds], "blob": blob,
        "tables": len(order), "tables_bytes": tables_bytes, "raw": stats["raw"], "bbox": stats["bbox"],
        "tsizes": [len(v) * es for _, es, v, _ in order],
        "name": dict(out_fields)["name"], "hash": dict(out_fields).get("pack_hash", "0"),
        "orig_bytes": sum(len(v) * es for es, v in arrays.values()),
    }


def main() -> None:
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    reg, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    files, order = registry(reg)
    packs = {}
    for f in files:
        p = build_pack(f)
        packs[p["sym"]] = p
    missing = [s for s in order if s not in packs]
    if missing:
        sys.exit(f"registry names packs with no header: {missing}")
    seq = [packs[s] for s in order]
    head = FILE_MAGIC + struct.pack("<HH", VERSION, len(seq))
    off = len(head) + 12 * len(seq)
    dirent, blobs = b"", b""
    for p in seq:
        p["off"], p["len"], p["crc"] = off + len(blobs), len(p["blob"]), zlib.crc32(p["blob"])
        dirent += struct.pack("<III", p["off"], p["len"], p["crc"])
        blobs += p["blob"]
    data = head + dirent + blobs
    open(os.path.join(out, "packs.bin.tmp"), "wb").write(data)
    os.replace(os.path.join(out, "packs.bin.tmp"), os.path.join(out, "packs.bin"))
    h = ["/* AUTO-GENERATED by tools/muse/pack_build.py from avatar/muse_pixel_artpacks.h - DO NOT EDIT. */",
         "#pragma once", "#include <stddef.h>", '#include "muse_pixel_artpack.h"', '#include "muse_pixel_packs.h"', ""]
    for p in seq:
        s = p["sym"]
        h.append(f"static const muse_pixel_artpack_t {s}_DESC = {{")
        h.extend(f"    .{f} = {v}," for f, v in p["fields"])
        h.append("};")
        h.append(f"static const muse_pack_bind_t {s}_BINDS[] = {{")
        h.extend(f"    {{ (uint16_t)offsetof(muse_pixel_artpack_t, {f}), {t} }}," for f, t in p["binds"])
        h.append("};")
    # Table byte sizes, for the host pixel-identity harness only.
    h.append("#ifdef MUSE_PACK_META_SIZES")
    for p in seq:
        h.append(f"static const uint32_t {p['sym']}_TSIZES[] = {{ {', '.join(str(s) for s in p['tsizes'])} }};")
    h.append("static const uint32_t *const MUSE_PACK_TSIZES[] = { " + ", ".join(f"{p['sym']}_TSIZES" for p in seq) + " };")
    h.append("#endif")
    h.append("static const muse_pack_meta_t MUSE_PACK_META[] = {")
    for p in seq:
        s = p["sym"]
        h.append(f"    {{ &{s}_DESC, {s}_BINDS, (uint16_t)(sizeof({s}_BINDS) / sizeof({s}_BINDS[0])), {p['tables']}, "
                 f"{p['off']}u, {p['len']}u, 0x{p['crc']:08X}u, {p['tables_bytes']}u }},")
    h.append("};")
    h.append("#define MUSE_PACK_META_COUNT ((int)(sizeof(MUSE_PACK_META) / sizeof(MUSE_PACK_META[0])))")
    h.append(f"#define MUSE_PACKS_BIN_BYTES {len(data)}u")
    h.append(f"#define MUSE_PACKS_BIN_CRC 0x{zlib.crc32(data):08X}u")
    meta = "\n".join(h) + "\n"
    path = os.path.join(out, "muse_pixel_packs_meta.h")
    if not os.path.exists(path) or open(path).read() != meta:   # unchanged: no rebuild of muse_pixel.c
        open(path, "w").write(meta)
    if "--report" in sys.argv:
        print(f"{'pack':<10} {'arrays':>9} {'distinct':>9} {'bbox':>9} {'RLE':>8} {'ratio':>6}")
        tot = [0, 0, 0, 0]
        for p in seq:
            name = p["name"].strip('"')
            print(f"{name:<10} {p['orig_bytes']:>9} {p['raw']:>9} {p['bbox']:>9} {p['len']:>8} {p['orig_bytes'] / p['len']:>5.1f}x")
            for i, k in enumerate(("orig_bytes", "raw", "bbox", "len")):
                tot[i] += p[k]
        print(f"{'TOTAL':<10} {tot[0]:>9} {tot[1]:>9} {tot[2]:>9} {tot[3]:>8} {tot[0] / tot[3]:>5.1f}x")
        print(f"packs.bin {len(data)} B; decoded active pack (tables) max {max(p['tables_bytes'] for p in seq)} B")


if __name__ == "__main__":
    main()
