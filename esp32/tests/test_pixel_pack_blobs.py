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

"""Avatar packs as compressed flash blobs (CONFIG_MUSE_PIXEL_PACK_BLOBS) draw
pixel-identically to the packs compiled in: the real renderer, every pack,
a sweep of every mode and reaction, frame hash by frame hash; and every
decoded table and descriptor scalar byte for byte (tests/pack_identity_harness.c)."""

from __future__ import annotations

import os
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
AVATAR = ROOT / "avatar"
CFLAGS = ["-std=gnu11", "-O2", "-g", "-w", "-fno-fast-math", "-ffp-contract=off",
          "-I", str(ROOT / "components" / "muse"), "-I", str(AVATAR)]


class PixelPackBlobs(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.tmp = tempfile.TemporaryDirectory()
        t = Path(cls.tmp.name)
        subprocess.run(["python3", str(ROOT / "tools" / "muse" / "pack_build.py"),
                        str(AVATAR / "muse_pixel_artpacks.h"), str(t)], check=True)
        srcs = [str(ROOT / "tests" / "pack_identity_harness.c"), str(AVATAR / "muse_pixel.c"),
                str(AVATAR / "muse_pixel_stock.c")]
        subprocess.run(["cc", *CFLAGS, *srcs, "-lm", "-o", str(t / "direct")], check=True)
        subprocess.run(["cc", *CFLAGS, "-DMUSE_PIXEL_PACK_BLOBS", "-I", str(t), *srcs,
                        str(AVATAR / "muse_pixel_packs.c"), "-lm", "-o", str(t / "blobs")], check=True)
        cls.direct = subprocess.run([str(t / "direct")], check=True, capture_output=True, text=True).stdout
        env = dict(os.environ, PACKS_BIN=str(t / "packs.bin"))
        cls.blobs = subprocess.run([str(t / "blobs")], check=True, capture_output=True, text=True, env=env).stdout

    @classmethod
    def tearDownClass(cls) -> None:
        cls.tmp.cleanup()

    def frames(self, out: str) -> list[str]:
        return [ln for ln in out.splitlines() if ln[:1].isdigit()]

    def test_tables_and_descriptors_are_identical(self) -> None:
        self.assertIn("tables ok", self.blobs)

    def test_every_frame_is_identical(self) -> None:
        d, b = self.frames(self.direct), self.frames(self.blobs)
        self.assertGreater(len(d), 15 * 1000)
        packs = {ln.split()[1] for ln in d}
        self.assertEqual(len(packs), 15, packs)
        diff = [(x, y) for x, y in zip(d, b) if x != y]
        self.assertEqual(len(d), len(b))
        self.assertEqual(diff[:5], [], f"{len(diff)} frames differ")

    def test_sweep_reaches_many_distinct_pictures(self) -> None:
        # the sweep is not a still picture: expressions, mouths and motion differ
        hashes = {ln.split()[4] for ln in self.frames(self.direct)}
        self.assertGreater(len(hashes), 15 * 100)

    def test_only_the_active_pack_stays_resident(self) -> None:
        self.assertIn("resident blocks 1", self.blobs)


if __name__ == "__main__":
    unittest.main()
