"""The stub of each common x18 patch kind, through the real Android rewriter on a synthetic text (no game files).
Plain, conditional, pc-relative, stack, call, sp_align and ctr: what is checked is how each stub is built (the scratch registers, the thread slot it reads, where it returns).
The exact shape of a stub is deliberate: the stubs run in every guest thread and a stray instruction would change the stack or a register the guest owns."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest

from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM

sys.path.insert(0, str(Path(__file__).resolve().parent))
from test_nso import make_nso  # noqa: E402
from test_nso_match import image, RET  # noqa: E402

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
from nso_asm import ADDI, LDRX, STP_PRE  # noqa: E402

NOP = 0xd503201f
# (name, the site word, how it decodes); one function each, 0x100 bytes apart from 0x100, the word followed by nop and ret
SITES = (
    ('plain', LDRX(0, 18, 1), 'ldr x0, [x18, #8]'),
    ('plain_sp', STP_PRE(18, 19, 31, -16), 'stp x18, x19, [sp, #-0x10]!'),
    ('cbz', 0xb4000052, 'cbz x18, #0x308'),
    ('cbnz', 0xb5000052, 'cbnz x18, #0x408'),
    ('tbz', 0x36180052, 'tbz w18, #3, #0x508'),
    ('tbnz', 0x37180052, 'tbnz w18, #3, #0x608'),
    ('tbz35', 0xb6180052, 'tbz x18, #0x23, #0x708'),   # bit 35: b5 (bit 31 of the word) is set and picks the x register
    ('adr', 0x10000212, 'adr x18, #0x840'),
    ('adrp', 0xb0000012, 'adrp x18, #0x1000'),
    ('sp', ADDI(31, 18, 0), 'mov sp, x18'),
    ('blr', 0xd63f0240, 'blr x18'),
    ('sp_align', 0xcb2363ff, 'sub sp, sp, x3'),
    ('ctr', 0xd53b0025, 'mrs x5, ctr_el0'),
    ('cbnz_back', 0xb5ffffd2, 'cbnz x18, #0xdf8'),    # backward branches: the target is two nops before the site, in the same function (LEAD)
    ('tbnz_back', 0x371fffd2, 'tbnz w18, #3, #0xef8'),
)
LEAD = {'cbnz_back': 2, 'tbnz_back': 2}   # nops before the site
START = {name: 0x100 + 0x100 * i for i, (name, _, _) in enumerate(SITES)}
md = Cs(CS_ARCH_ARM64, CS_MODE_ARM); md.detail = True


def decode(data, at, count=1):
    out = list(md.disasm(bytes(data[at:at + 4 * count]), at))
    assert len(out) == count, hex(at)
    return out


def words():
    return image({START[n] - 4 * LEAD.get(n, 0): [NOP] * LEAD.get(n, 0) + [w, NOP, RET] for n, w, _ in SITES})


class PatchSites(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        raw = words()
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / 'main'; src.write_bytes(make_nso((raw[:0x1000], raw[0x1000:0x3000], raw[0x3000:])))
            env = {k: v for k, v in os.environ.items() if not k.startswith('DM_')} | {'DM_GAME': '010015100B514000', 'DM_REWRITE_J': '1'}   # the rewriter reads other DM_ switches
            run = subprocess.run([sys.executable, str(TOOLS / 'patch_nso.py'), str(src), tmp, 'main', '--target', 'android'], env=env, capture_output=True, text=True)
            if run.returncode: raise RuntimeError(f'the rewriter failed ({run.returncode}): {run.stdout}{run.stderr}')
            cls.out = (Path(tmp) / 'main.patched.bin').read_bytes()
            fixups = [line.split('\t') for line in (Path(tmp) / 'main.fixups.tsv').read_text().splitlines()]
        cls.fix = {line[0]: line[1] for line in fixups if len(line) == 2}
        cls.key_page = int(cls.fix['# KEY_PAGE_OFF'], 0)
        cls.patch_off = int(cls.fix['# PATCH_OFF'], 0)

    def stub(self, name, ends=1):
        """The stub the site branches into, up to its ends-th b or br"""
        entry = decode(self.out, START[name])[0]
        self.assertEqual(entry.mnemonic, 'b', name)
        start = entry.operands[0].imm
        self.assertGreaterEqual(start, self.patch_off, name)   # into the patch area, not back into the text
        ins, n = [], 0
        while n < ends:
            ins += decode(self.out, start + 4 * len(ins))
            n += ins[-1].mnemonic in ('b', 'br')
            self.assertLess(len(ins), 64, name)
        self.assertNotRegex(' '.join(i.op_str for i in ins), r'\b[xw]18\b', name)   # x18 is the host's: no word of a stub names it
        self.assertFalse(any(i.reg_name(r) in ('x18', 'w18') for i in ins for r in i.regs_read + i.regs_write), name)
        return ins

    def slot_load(self, ins, name, tmp, key, idx=0):
        """mrs xT, tpidr_el0; ldr xT, [xT, #0x10]; adrp xK, <key page>; ldr xK, [xK, #idx*8]; add xT, xT, xK: xT is this thread's slot number idx. Found by its mrs; returns the index after it"""
        at = next(n for n, i in enumerate(ins) if i.mnemonic == 'mrs')
        ins = ins[at:]
        t, k = f'x{tmp}', f'x{key}'
        self.assertEqual([(i.mnemonic, i.op_str) for i in ins[:2]], [('mrs', f'{t}, tpidr_el0'), ('ldr', f'{t}, [{t}, #0x10]')], name)
        self.assertEqual((ins[2].mnemonic, ins[2].op_str.split(',')[0], ins[2].operands[1].imm), ('adrp', k, self.key_page), name)
        load = ins[3].operands[1].mem
        self.assertEqual((ins[3].mnemonic, ins[3].op_str.split(',')[0], load.base, load.disp), ('ldr', k, ins[2].operands[0].reg, 8 * idx), name)
        self.assertEqual((ins[4].mnemonic, ins[4].op_str), ('add', f'{t}, {t}, {k}'), name)
        return at + 5

    def scratch(self, ins, name, used):
        """The stub's first word saves two scratch registers (stp xS, xT, [sp, ...]): below x16, not x18, not one the instruction itself names"""
        s, t = (int(r) for r in re.match(r'x(\d+), x(\d+),', ins[0].op_str).groups())
        self.assertTrue(all(0 <= r < 16 for r in (s, t)) and s != t and not {s, t} & used, (name, s, t))
        return s, t

    def returns_to(self, ins, name, at):
        self.assertEqual((ins.mnemonic, ins.operands[0].imm), ('b', START[name] + at), name)

    def test_the_table_decodes_as_named(self):   # the words above are the instructions they claim to be
        raw = words()
        for name, _, text in SITES:
            i = decode(raw, START[name])[0]
            self.assertEqual(f'{i.mnemonic} {i.op_str}', text, name)

    def test_plain_saves_scratch_loads_slot_runs_instruction_and_writes_back(self):
        ins = self.stub('plain')
        s, t = self.scratch(ins, 'plain', {0})
        self.assertEqual(ins[0].op_str, f'x{s}, x{t}, [sp, #-0x10]')
        at = self.slot_load(ins, 'plain', t, s)
        got = [(i.mnemonic, i.op_str) for i in ins[at:]]
        self.assertEqual(got, [('ldr', f'x{s}, [x{t}]'),            # the guest's x18 into the scratch register
                               ('ldr', f'x0, [x{s}, #8]'),           # the original instruction, x18 replaced
                               ('str', f'x{s}, [x{t}]'),             # always written back
                               ('ldp', f'x{s}, x{t}, [sp, #-0x10]'), ('b', f'#{hex(START["plain"] + 4)}')])

    def test_plain_that_writes_sp_saves_deep_in_the_reserved_area(self):
        # the push moves sp down 16 before the scratch registers are restored, so the save sits 112 below the old sp and is 96 below the new one
        ins = self.stub('plain_sp')
        s, t = self.scratch(ins, 'plain_sp', {19})
        self.assertEqual(ins[0].op_str, f'x{s}, x{t}, [sp, #-0x70]')
        at = self.slot_load(ins, 'plain_sp', t, s)
        got = [(i.mnemonic, i.op_str) for i in ins[at:]]
        self.assertEqual(got, [('ldr', f'x{s}, [x{t}]'), ('stp', f'x{s}, x19, [sp, #-0x10]!'), ('str', f'x{s}, [x{t}]'),
                               ('ldp', f'x{s}, x{t}, [sp, #-0x60]'), ('b', f'#{hex(START["plain_sp"] + 4)}')])

    def test_conditional_taken_reaches_the_original_target_and_fall_through_site_plus_4(self):
        for name, mnemonic, reg, bit in (('cbz', 'cbz', 'x', None), ('cbnz', 'cbnz', 'x', None), ('tbz', 'tbz', 'w', 3), ('tbnz', 'tbnz', 'w', 3), ('tbz35', 'tbz', 'x', 35), ('cbnz_back', 'cbnz', 'x', None), ('tbnz_back', 'tbnz', 'w', 3)):
            ins = self.stub(name, 2)
            s, t = self.scratch(ins, name, set())
            self.assertEqual(ins[0].op_str, f'x{s}, x{t}, [sp, #-0x10]')
            at = self.slot_load(ins, name, t, s)
            self.assertEqual((ins[at].mnemonic, ins[at].op_str), ('ldr', f'x{s}, [x{t}]'), name)
            branch = ins[at + 1]
            self.assertEqual((branch.mnemonic, branch.op_str.split(',')[0]), (mnemonic, f'{reg}{s}'), name)   # same test, same width, on the scratch register
            if bit is not None: self.assertEqual(branch.operands[1].imm, bit, name)
            rest = ins[at + 2:]
            self.assertEqual([i.mnemonic for i in rest], ['ldp', 'b', 'ldp', 'b'], name)
            self.assertEqual(branch.operands[-1].imm, rest[2].address, name)                  # taken: the block after the fall-through
            self.returns_to(rest[1], name, 4)                                                 # not taken: the next instruction
            self.returns_to(rest[3], name, -8 if name.endswith('_back') else 8)                 # taken: the original target, ahead or behind the site
            self.assertEqual((rest[0].op_str, rest[2].op_str), (f'x{s}, x{t}, [sp, #-0x10]',) * 2, name)

    def test_adr_and_adrp_materialize_the_target_into_the_slot_without_reading_it(self):
        for name, target, low in (('adr', START['adr'] + 0x40, True), ('adrp', (START['adrp'] & ~0xfff) + 0x1000, False)):
            ins = self.stub(name)
            s, t = self.scratch(ins, name, set())
            at = self.slot_load(ins, name, t, s)
            got = [(i.mnemonic, i.op_str) for i in ins[at + 1:]]
            self.assertEqual((ins[at].mnemonic, ins[at].op_str.split(',')[0], ins[at].operands[1].imm), ('adrp', f'x{s}', target & ~0xfff), name)
            if low: self.assertEqual(got[0], ('add', f'x{s}, x{s}, #{hex(target & 0xfff)}'), name)
            else: self.assertFalse(any(m == 'add' for m, _ in got), name)   # a page address has no low bits to add
            self.assertEqual(got[-3:], [('str', f'x{s}, [x{t}]'), ('ldp', f'x{s}, x{t}, [sp, #-0x10]'), ('b', f'#{hex(START[name] + 4)}')], name)
            self.assertEqual(len(got), 4 if low else 3, name)
            self.assertFalse(any(i.mnemonic == 'ldr' and i.op_str == f'x{s}, [x{t}]' for i in ins), name)   # the old value is never read

    def test_mov_sp_from_x18_does_not_write_the_slot(self):
        ins = self.stub('sp')
        s, t = self.scratch(ins, 'sp', set())
        self.assertEqual(ins[0].op_str, f'x{s}, x{t}, [sp, #-0x10]')
        at = self.slot_load(ins, 'sp', t, s)
        self.assertEqual([(i.mnemonic, i.op_str) for i in ins[at:]],
                         [('ldr', f'x{s}, [x{t}]'), ('mov', f'x{t}, sp'), ('mov', f'sp, x{s}'), ('ldp', f'x{s}, x{t}, [x{t}, #-0x10]'), ('b', f'#{hex(START["sp"] + 4)}')])

    def test_blr_calls_the_guest_x18_with_the_original_return_address(self):
        ins = self.stub('blr')   # x16 and x17 are the scratch registers the calling convention gives a call: nothing is saved
        at = self.slot_load(ins, 'blr', 16, 17)
        self.assertEqual((ins[at].mnemonic, ins[at].op_str), ('ldr', 'x16, [x16]'))
        ret = START['blr'] + 4
        self.assertEqual((ins[at + 1].mnemonic, ins[at + 1].op_str.split(',')[0], ins[at + 1].operands[1].imm), ('adrp', 'x30', ret & ~0xfff))
        self.assertEqual((ins[at + 2].mnemonic, ins[at + 2].op_str), ('add', f'x30, x30, #{hex(ret & 0xfff)}'))
        self.assertEqual([(i.mnemonic, i.op_str) for i in ins[at + 3:]], [('br', 'x16')])   # a jump, not a call: x30 already holds the original return address

    def test_sp_align_rounds_the_size_up_then_runs_the_original(self):
        # the add and the mask must agree (+15 and ~15, 64-bit): any other pair leaves sp misaligned or the size short
        ins = self.stub('sp_align')
        self.assertEqual([(i.mnemonic, i.op_str) for i in ins],
                         [('add', 'x3, x3, #0xf'), ('and', 'x3, x3, #0xfffffffffffffff0'), ('sub', 'sp, sp, x3'), ('b', f'#{hex(START["sp_align"] + 4)}')])

    def test_ctr_read_is_a_constant_in_place(self):
        i = decode(self.out, START['ctr'])[0]
        self.assertEqual((i.mnemonic, i.op_str), ('mov', 'x5, #0x40000'))   # movz x5, #4, lsl #16: DminLine 4, no stub


if __name__ == '__main__': unittest.main()
