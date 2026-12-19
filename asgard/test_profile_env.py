"""asgard/profile_env.py: the profile's launch rows, serialized as build.gradle does, and the frame plan GameActivity picks (python3 asgard/test_profile_env.py)."""
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import profile_env as pe

REPO = HERE.parent
M1, M2 = 'd4b150b29a931cd381e2a30318fc299f', '708bcaca873ea32bd82e00e83a1e26be'
T = '\t'


def pack(main):
    return f'build{T}main={main}{T}sdk=357efc198e728cb5d55265aff304f03c\n'


class ProfileEnv(unittest.TestCase):
    def test_p5r_profile(self):
        """Persona 5 Royal's own profile: 1.0.2 gets its reviewed plan, 1.0.0 its frame-limit row with the cap, never Game owned"""
        g = (REPO / 'dm/games/01005CA01580E000/game.tsv').read_text(encoding='utf-8')
        new = dict(pe.env(g, pack(M1)))
        self.assertTrue(new['DM_FPSLOCKER_PLAN'].startswith(M1 + ',c0x0,-,'))
        self.assertEqual(new['DM_FPSLOCKER_INTERVAL'], '1')
        self.assertNotIn('DM_FPSLOCKER_OWNED', new)
        old = dict(pe.env(g, pack(M2)))
        self.assertEqual(old['DM_FPS_LOCK_ROWS'], f'{M2},vsyncs_i32,0x2327b60/0x10/0x60/0x8/0xf14,1,0,Persona 5 Royal present interval')
        self.assertNotIn('DM_FPSLOCKER_OWNED', old)
        self.assertNotIn('DM_FPSLOCKER_PLAN', old)   # a plan the loader cannot apply to this main is not passed (GameActivity hasFpsPlan)
        self.assertNotIn('DM_FPS_TARGET', old)      # Asgard's cap (peanuts.sh) drives the row

    def test_owned_without_plan_or_row(self):
        g = f'fpslocker_plan{T}{M1}{T}c0x0{T}-{T}0000221e\n'
        e = dict(pe.env(g, pack(M2)))
        self.assertEqual((e['DM_FPSLOCKER_OWNED'], e['DM_FPS_TARGET'], e['DM_PRESENT_INTERVAL']), ('1', '0', 'game'))

    def test_no_plan_nothing_owned(self):
        e = dict(pe.env(f'name{T}x\n', pack(M2)))
        self.assertEqual(e, {})

    def test_rows_serialized(self):
        g = ''.join([
            f'ue_malloc{T}{M1}{T}UE5{T}0x10{T}0x20{T}0x30{T}0x40\n',
            f'fpslocker{T}{M1}{T}target_f32{T}0x100/0x8{T}1{T}0\n',
            f'fps_memory{T}{M1}{T}zero_i32{T}@0x200{T}2{T}0\n',
            f'drs_floor{T}{M1}{T}@0x300{T}0x3f000000{T}@0x10=0x00000001{T}floor\n',
            f'thermal_cap{T}0\n', f'fps_step_elapsed\t1\n'])
        e = dict(pe.env(g, pack(M1)))
        self.assertEqual(e['DM_UE_MALLOC'], f'{M1},UE5,0x10,0x20,0x30,0x40')
        self.assertEqual(e['DM_FPSLOCKER'], f'{M1},target_f32,0x100/0x8,1,0;{M1},zero_i32,@0x200,2,0')
        self.assertEqual(e['DM_FPSLOCKER_INTERVAL'], '1')
        self.assertEqual(e['DM_DRS_FLOOR_ROWS'], f'{M1},@0x300,0x3f000000,@0x10=0x00000001,floor')
        self.assertEqual((e['DM_THERMAL_CAP'], e['DM_FPS_ELAPSED_STEP']), ('1', '1'))   # present rows switch on, whatever they hold

    def test_malformed_row_left_out(self):
        g = f'fps_lock{T}{M1}{T}bogus{T}@0x4{T}1{T}0{T}x\nfps_lock{T}{M1}{T}fps_i32{T}@0x4afc868{T}1{T}0{T}Unity targetFrameRate\n'
        e = dict(pe.env(g, pack(M1)))
        self.assertEqual(e['DM_FPS_LOCK_ROWS'], f'{M1},fps_i32,@0x4afc868,1,0,Unity targetFrameRate')

    def test_cli(self):
        with tempfile.TemporaryDirectory() as d:
            (Path(d) / 'game.tsv').write_text(f'thermal_cap{T}1\n'); (Path(d) / 'pack.tsv').write_text(pack(M1))
            r = subprocess.run([sys.executable, str(HERE / 'profile_env.py'), d], capture_output=True, text=True)
            self.assertEqual((r.returncode, r.stdout), (0, 'DM_THERMAL_CAP=1\n'))
            r = subprocess.run([sys.executable, str(HERE / 'profile_env.py'), str(Path(d) / 'none')], capture_output=True, text=True)
            self.assertEqual((r.returncode, r.stdout), (0, ''))


if __name__ == '__main__':
    unittest.main()
