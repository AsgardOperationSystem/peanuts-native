"""The layout with the patch area before the module base (an image and bss past 112 MB: Metroid Dread, whose main has about 1.8 GB of bss), through the real Android rewriter.
Synthetic only; the bss is a header field, so the input is small. The same input with a small bss must keep the patch area after the image."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_exclusive_window import WORDS  # noqa: E402   # the window's exits below (WINDOW + 24 and + 28) are offsets into WORDS: change that table and they move
from test_nso import make_nso  # noqa: E402
from test_nso_match import image, RET  # noqa: E402

TOOLS = Path(__file__).resolve().parents[1]
PLAIN, WINDOW = 0x100, 0x200   # ldr x0, [x18, #8] ; ret   and   the exclusive window of test_exclusive_window.py
FRONT = 0x2000000   # the gap patch_nso.py's FRONT leaves before the base: a layout constant the loader must agree with, so it is pinned here
IMAGE = 0x4800      # text, ro and data: not a multiple of 16K, so the padded FILE_IMAGE_LEN is not just the length
NEAR_LIMIT = 0x7000000   # patch_nso.py: the front layout when the patch area would start beyond this (112 MB) when appended after the image
md = Cs(CS_ARCH_ARM64, CS_MODE_ARM); md.detail = True


def sg(v):   # capstone gives addresses below the base modulo 2**64
    return v - (1 << 64) if v >= 1 << 63 else v


def up(v, to): return (v + to - 1) & ~(to - 1)


class Layout:
    cache = {}

    @classmethod
    def of(cls, bss):
        if bss not in cls.cache: cls.cache[bss] = cls(bss)
        return cls.cache[bss]

    def __init__(self, bss):
        raw = image({PLAIN: [0xf9400640, RET], WINDOW: WORDS})   # ldr x0, [x18, #8]
        data = bytes(raw[0x3000:]) + bytes(IMAGE - 0x4000)
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / 'main'; src.write_bytes(make_nso((raw[:0x1000], raw[0x1000:0x3000], data), bss=bss))
            env = {k: v for k, v in os.environ.items() if not k.startswith('DM_')} | {'DM_GAME': '010015100B514000', 'DM_REWRITE_J': '1'}   # the rewriter reads other DM_ switches
            run = subprocess.run([sys.executable, str(TOOLS / 'patch_nso.py'), str(src), tmp, 'main', '--target', 'android'], env=env, capture_output=True, text=True)
            if run.returncode: raise RuntimeError(f'the rewriter failed ({run.returncode}) with bss {bss:#x}: {run.stdout}{run.stderr}')
            self.out = (Path(tmp) / 'main.patched.bin').read_bytes()
            lines = [line.split('\t') for line in (Path(tmp) / 'main.fixups.tsv').read_text().splitlines()]
        self.bss = bss
        self.fix = {line[0]: line[1] for line in lines if len(line) == 2}
        self.patch_off = int(self.fix['# PATCH_OFF'], 0)
        self.key = int(self.fix['# KEY_PAGE_OFF'], 0)
        self.file_len = int(self.fix['# FILE_IMAGE_LEN'], 0) if '# FILE_IMAGE_LEN' in self.fix else self.patch_off   # where the patch area starts in the file

    def ins(self, at, count=1):
        """The instructions at a module address (negative: in the patch area before the base)"""
        pos = self.file_len + at - self.patch_off if self.patch_off <= at < 0 else at
        out = list(md.disasm(self.out[pos:pos + 4 * count], at))   # fewer when the file ends first
        if not out: raise RuntimeError(f'nothing decodes at {at:#x}')
        return out

    def stub(self, at):
        entry = self.ins(at)[0]
        if entry.mnemonic != 'b': raise RuntimeError(f'{at:#x} is {entry.mnemonic}, not a branch')
        return entry, self.ins(sg(entry.operands[0].imm), 12)


class PatchFront(unittest.TestCase):
    def test_a_small_bss_keeps_the_patch_area_after_the_image(self):
        lay = Layout.of(0x5000)
        self.assertEqual(lay.patch_off, up(IMAGE + 0x5000 + 0x4000, 0x10000))   # after the image, bss and key page, 64K aligned
        self.assertEqual(lay.key, up(IMAGE + 0x5000, 0x4000))
        self.assertNotIn('# IMAGE_SIZE', lay.fix)
        self.assertNotIn('# FILE_IMAGE_LEN', lay.fix)
        entry, stub = lay.stub(PLAIN)
        self.assertGreater(entry.operands[0].imm, PLAIN)   # forward into the area after the image
        self.assertGreaterEqual(entry.operands[0].imm, lay.patch_off)

    def test_a_big_bss_puts_the_patch_area_before_the_base(self):
        lay = Layout.of(0x8000000)
        self.assertEqual(lay.patch_off, -FRONT)
        self.assertEqual(lay.key, up(IMAGE + lay.bss, 0x4000))   # the key page stays after the bss
        self.assertEqual(int(lay.fix['# IMAGE_SIZE'], 0), lay.key + 0x4000)   # the whole image: text, ro, data, bss and the key page
        self.assertEqual(lay.file_len, up(IMAGE, 0x4000))        # the file holds only text, ro and data, padded to 16K
        self.assertEqual(lay.file_len, 0x8000)
        self.assertLess(len(lay.out) - lay.file_len, FRONT)      # the patch area fills no more than the gap, whose last 16K is the key page's reach
        self.assertGreater(len(lay.out), lay.file_len)
        self.assertLess(len(lay.out), lay.key)                   # bss is not in the file

    def test_the_layout_switches_at_112_megabytes(self):
        # the largest bss that keeps the appended patch area (after bss, 16K key page, 64K alignment) at NEAR_LIMIT, and one byte more
        last = NEAR_LIMIT - 0x4000 - IMAGE
        below, above = Layout.of(last), Layout.of(last + 1)
        self.assertGreater(below.patch_off, 0)
        self.assertNotIn('# FILE_IMAGE_LEN', below.fix)
        self.assertEqual(above.patch_off, -FRONT)
        self.assertIn('# FILE_IMAGE_LEN', above.fix)

    def test_sites_branch_backwards_into_the_front_area_and_return_to_site_plus_4(self):
        lay = Layout.of(0x8000000)
        entry, stub = lay.stub(PLAIN)
        target = sg(entry.operands[0].imm)
        self.assertLess(target, 0)                            # a negative address: before the base
        self.assertGreaterEqual(target, lay.patch_off)
        self.assertLess(target - PLAIN, 0)                    # a backward branch
        self.assertEqual(lay.ins(PLAIN)[0].bytes, entry.bytes)
        ldr = [i for i in stub if i.mnemonic == 'ldr' and i.op_str.endswith('#8]')]
        self.assertEqual(len(ldr), 1)
        self.assertNotRegex(' '.join(i.op_str for i in stub), r'\b[xw]18\b')
        back = next(i for i in stub if i.mnemonic == 'b')
        self.assertEqual(sg(back.operands[0].imm), PLAIN + 4)
        adrp = next(i for i in stub if i.mnemonic == 'adrp')   # the key page is reached from a negative pc
        self.assertEqual(sg(adrp.operands[1].imm), lay.key)
        self.assertLess(sg(adrp.address), 0)

    def test_the_exclusive_window_exits_return_into_the_text_from_the_front_area(self):
        lay = Layout.of(0x8000000)
        entry, _ = lay.stub(WINDOW)
        self.assertLess(sg(entry.operands[0].imm), 0)
        ins = lay.ins(sg(entry.operands[0].imm), 40)
        self.assertTrue(all(sg(i.address) < 0 for i in ins))
        self.assertTrue(any(i.mnemonic == 'ldaxrb' for i in ins))
        self.assertLessEqual({WINDOW + 24, WINDOW + 28}, {sg(i.operands[0].imm) for i in ins if i.mnemonic == 'b'})   # both exits of the window, past the stub's own branches


if __name__ == '__main__': unittest.main()
