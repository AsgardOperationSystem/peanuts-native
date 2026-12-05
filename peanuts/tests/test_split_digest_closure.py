"""dm/gfx/tools/shader_split.py's scan reuse digest (digest_sources) must cover every module the split can import: a module outside it could change a
split's result while kept results still count as current. Followed statically, imports inside functions included (peanuts/docs/ARCHITECTURE.md, the
seam the digest guards); the digest may later be narrowed to exactly this closure. Limits: imports by path (sys.path edits, importlib,
exec, __import__ of a name built at run time) are not followed; __import__ with a literal name is."""
import ast
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
FOLDERS = [REPO / 'dm/gfx/tools', REPO / 'dm/tools', REPO / 'dm/games']   # digest_sources(): every .py directly in these (checked below)
# imported by the split but rightly outside the digest, with the reason
EXEMPT = {'dm/peanuts/reuse/split_reuse.py': 'the reuse cache itself: its FORMAT string and its own source (own_sources) are hashed into every key it makes'}


def module_file(name):
    for d in FOLDERS + [REPO / 'dm/peanuts/reuse', REPO / 'peanuts/scripts', REPO / 'scripts']:
        f = d / (name.split('.')[0] + '.py')
        if f.is_file(): return f
    return None


def closure(start):
    seen, todo = set(), [start]
    while todo:
        f = todo.pop()
        if f in seen: continue
        seen.add(f)
        for n in ast.walk(ast.parse(f.read_text(encoding='utf-8', errors='replace'))):
            names = [a.name for a in n.names] if isinstance(n, ast.Import) else [n.module] if isinstance(n, ast.ImportFrom) and n.module and not n.level else []
            if isinstance(n, ast.Call) and getattr(n.func, 'id', None) == '__import__' and n.args and isinstance(n.args[0], ast.Constant) \
                    and isinstance(n.args[0].value, str):
                names.append(n.args[0].value)   # __import__('unityfs') with a literal name
            for m in names:
                g = module_file(m)
                if g: todo.append(g)
    return seen


class SplitDigest(unittest.TestCase):
    def test_folders_match_digest_sources(self):
        # the folder list here must be the one digest_sources() walks, or this test checks the wrong thing
        src = (REPO / 'dm/gfx/tools/shader_split.py').read_text(encoding='utf-8')
        body = src[src.index('def digest_sources():'):]
        body = body[:body.index('\ndef ', 1)]
        self.assertIn("for d in (here, os.path.join(here, '../../tools'), os.path.join(here, '../../games')):", body)

    def test_closure_inside_digest(self):
        start = REPO / 'dm/gfx/tools/shader_split.py'
        if not start.is_file(): self.skipTest('no shader_split.py')
        outside = sorted(str(f.relative_to(REPO)) for f in closure(start) if f.parent not in FOLDERS and str(f.relative_to(REPO)) not in EXEMPT)
        self.assertEqual(outside, [], 'imported by the split but not in digest_sources(): add the folder there or move the module')


if __name__ == '__main__':
    unittest.main()
