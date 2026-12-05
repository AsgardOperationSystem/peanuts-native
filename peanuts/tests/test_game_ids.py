"""peanuts/scripts/check_game_ids.py and game_levels.py on this tree: the scanner's rules, and every game gets exactly one level (peanuts/docs/ARCHITECTURE.md)."""
import subprocess
import sys
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / 'peanuts/scripts'))
import check_game_ids  # noqa: E402


class GameIds(unittest.TestCase):
    def test_tree_scan_runs(self):
        # the tree-wide --new check is a non-blocking CI step for one release (ARCHITECTURE.md, "Guardrails"); here only that it runs
        r = subprocess.run([sys.executable, str(REPO / 'peanuts/scripts/check_game_ids.py'), '--new'], cwd=REPO, capture_output=True, text=True)
        self.assertIn(r.returncode, (0, 1), r.stderr)

    def test_comment_and_system_ids_are_not_findings(self):
        lines = [(1, '# 0100ABCD00010000 a comment'), (2, 'x = "0100000000000802"'), (3, 'y = "0100ABCD00010000"'),
                 (4, 'z = 1  # 0100ABCD00030000 trailing comment'), (5, 'w = "01000000000000AB0"')]
        got = [(n, i) for _, n, i, _, _ in check_game_ids.ids_in('dm/tools/x.py', lines, {})]
        self.assertEqual(got, [(3, '0100ABCD00010000')])

    def test_tokenizer_cases(self):
        def hits(path, *lines): return [n for _, n, _, _, _ in check_game_ids.ids_in(path, list(enumerate(lines, 1)), {})]
        self.assertEqual(hits('x.c', '#define X 0x0100ABCD00010000ULL'), [1])   # a preprocessor line is code
        self.assertEqual(hits('x.c', '*p = 0x0100ABCD00010000;'), [1])
        self.assertEqual(hits('x.c', 'f("//"); g("0100ABCD00010000");'), [1])   # // inside a string is not a comment
        self.assertEqual(hits('x.c', 'int x; /* 0100ABCD00010000 */'), [])
        self.assertEqual(hits('x.c', '/* start', ' 0100ABCD00010000', 'end */ a("0100ABCD00020000");'), [3])
        self.assertEqual(hits('x.py', 'x = "a # b 0100ABCD00010000"'), [1])
        self.assertEqual(hits('x.py', '"""doc', '0100ABCD00010000', '"""', 'z = "0100ABCD00030000"'), [4])
        self.assertEqual(hits('CMakeLists.txt', '# 0100ABCD00010000'), [])
        self.assertEqual(hits('x.py', 'b = "0123456789abcdef"'), [])   # a hash that is no profile's build
        self.assertEqual([i for _, _, i, _, _ in check_game_ids.ids_in('x.py', [(1, 'b = "0123456789abcdef"')],
                                                                         {'0123456789abcdef0123456789abcdef': '0100ABCD00010000'})], ['0123456789abcdef'])

    def test_allowlist_loads(self):
        keep = check_game_ids.load_allowlist(REPO)
        self.assertTrue(keep)
        self.assertTrue(all(len(k) == 2 for k in keep))

    def test_shared_paths(self):
        self.assertTrue(check_game_ids.is_shared('dm/host/hle_fs.c'))
        self.assertTrue(check_game_ids.is_shared('android/app/src/main/java/dev/peanuts/X.java'))
        for p in ('dm/host/tests/t_x.c', 'dm/tools/docs_patches.py', 'dm/games/0100ABCD00010000/patches.py', 'dm/third_party/zstd/zstd.c', 'dm/gfx/nvn/nvn_mtl.m',
                  'docs/reference/rendering.md', 'peanuts/tests/test_x.py'):
            self.assertFalse(check_game_ids.is_shared(p), p)


class GameLevels(unittest.TestCase):
    def test_patch_rows_counts_repairs(self):
        import tempfile, game_levels
        with tempfile.TemporaryDirectory() as d:
            f = Path(d, 'patches.py')
            f.write_text("BINDING = [{'purpose': 'frame rate'}, {'purpose': 'race'}, {'purpose': 'address space'}]\nCUTS = {}\n")
            self.assertEqual(game_levels.patch_rows(f), (2, 1))


    def test_every_profile_has_one_level(self):
        import game_levels
        rows = game_levels.levels(REPO)
        self.assertEqual(len(rows), len(list((REPO / 'dm/games').glob('*/game.tsv'))))
        for r in rows:
            self.assertIn(r['level'], (0, 1, 2, 3))
            if r['named_in']: self.assertEqual(r['level'], 3, r)
            elif r['patches']: self.assertEqual(r['level'], 2, r)
            elif r['core_gap'] or r['options']: self.assertEqual(r['level'], 1, r)


if __name__ == '__main__':
    unittest.main()
