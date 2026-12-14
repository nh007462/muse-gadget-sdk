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

"""The CJK caption font is Japanese only (tools/muse/subset_cjk_font.py) and
still covers Japanese text: JIS X 0208 L1+L2, kana, punctuation, the avatar
names and typical captions; no Hangul; maps LVGL can look up."""

from __future__ import annotations

import importlib.util
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FONT = ROOT / "components" / "muse" / "fonts" / "muse_font_cjk_16.c"

spec = importlib.util.spec_from_file_location("subset_cjk_font", ROOT / "tools" / "muse" / "subset_cjk_font.py")
subset = importlib.util.module_from_spec(spec)
spec.loader.exec_module(subset)

NAMES = ("月村手毬・花海咲季・藤田ことね・有村麻央・倉本千奈・葛城リーリヤ・姫崎莉波・紫雲清夏・篠澤広・"
         "花海佑芽・十王星南・秦谷美鈴・氷渡香名江・雨夜燕・賀陽燐羽")
LINES = ("お疲れ様です、プロデューサー。私が来たよ。",
         "背脂とんこつラーメン、カツカレー、厚切りとんかつ",
         "ごきげんよう、先生！　千奈ですわ！")
UI = "接続中・充電・設定・音声・通話・電池"


class CjkFontSubset(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.src = FONT.read_text(encoding="utf-8")
        cls.glyphs = subset.parse_any(cls.src)

    def test_samples_have_every_glyph(self) -> None:
        text = NAMES + "".join(LINES) + UI
        missing = sorted({c for c in text if ord(c) not in self.glyphs})
        self.assertEqual(missing, [], "missing glyphs: " + "".join(missing))

    def test_japanese_repertoire_is_whole(self) -> None:
        # Everything of the repertoire in the generated ranges (U+3000 up):
        # the JIS X 0208 kanji, kana, punctuation, fullwidth forms.
        rep = {cp for cp in subset.japanese_repertoire() if cp >= 0x3000}
        missing = sorted(rep - set(self.glyphs))
        self.assertEqual(missing, [], f"{len(missing)} missing, e.g. {''.join(map(chr, missing[:20]))}")
        jis = sum(1 for cp in self.glyphs if 0x4E00 <= cp <= 0x9FFF)
        self.assertGreaterEqual(jis, 6355)   # JIS X 0208 levels 1 + 2

    def test_no_hangul_and_nothing_outside_the_repertoire(self) -> None:
        rep = subset.japanese_repertoire()
        self.assertFalse([cp for cp in self.glyphs if subset.is_hangul(cp)])
        self.assertFalse([cp for cp in self.glyphs if cp not in rep])

    def test_maps_are_sorted_and_disjoint(self) -> None:
        # LVGL returns the first map whose range holds the letter, and the
        # e-ink reader binary-searches the ranges: they must not overlap.
        maps = [(int(m.group(1)), int(m.group(2))) for m in subset.CMAP.finditer(subset.block(self.src, "cmaps"))]
        self.assertEqual(maps, sorted(maps))
        for (a, la), (b, _) in zip(maps, maps[1:]):
            self.assertLessEqual(a + la, b)
        self.assertRegex(self.src, r"\.cmap_num = %d," % len(maps))

    def test_eink_reader_knows_sparse_maps(self) -> None:
        eink = (ROOT / "components" / "muse" / "eink" / "muse_eink_fonts.cpp").read_text()
        self.assertIn("LV_FONT_FMT_TXT_CMAP_SPARSE_TINY", eink)

    def test_generator_subsets(self) -> None:
        gen = (ROOT / "tools" / "muse" / "gen_cjk_font.sh").read_text()
        self.assertRegex(gen, r"subset_cjk_font\.py\" \"\$TMP/full\.c\" \"\$OUT\"")


if __name__ == "__main__":
    unittest.main()
