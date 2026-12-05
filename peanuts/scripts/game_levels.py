#!/usr/bin/env python3
"""How deep each game reaches into shared code (peanuts/docs/ARCHITECTURE.md). Prints a summary; --tsv prints one row per game.

Levels (the deepest one a game hits):
  L0  data only: identity, memory, build data, enhancements
  L1  a core-gap key (docs_patches.py ledger: now 'game', goal 'host') or a DM_* option row
  L2  code in the profile (dm/games/<id>/patches.py)
  L3  named in shared decision code (peanuts/scripts/check_game_ids.py)
The numbers only move one way as the modular work lands; CI prints them on every pull request (non-blocking).
"""
import argparse
import sys
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'peanuts/scripts'))
sys.path.insert(0, str(ROOT / 'dm/tools'))
import check_game_ids  # noqa: E402


def core_gap_keys():
    import docs_patches
    return sorted(k for k, _, b in docs_patches.SWITCH_BINDING if b.get('goal') == 'host' and b.get('now') == 'game')


# BINDING purposes of profile code (dm/games/<id>/patches.py): a repair works around a core problem (memory layout, a thread race, the runtime) and
# becomes rewriter or host work; frame rate and power are enhancements (peanuts/docs/ARCHITECTURE.md "Profile code")
REPAIR_PURPOSES = {'address space', 'race', 'runtime'}


def patch_rows(path):
    """(repair rows, enhancement rows) of a patches.py's BINDING ledger, read without running the file"""
    import ast
    rep = enh = 0
    for n in ast.parse(path.read_text(encoding='utf-8', errors='replace')).body:
        if isinstance(n, ast.Assign) and any(getattr(t, 'id', '') == 'BINDING' for t in n.targets):
            try: rows = ast.literal_eval(n.value)
            except ValueError: continue
            for e in rows:
                if e.get('purpose') in REPAIR_PURPOSES: rep += 1
                else: enh += 1
    return rep, enh


def profile(root, tid):
    keys, options = set(), []
    for l in (root / 'dm/games' / tid / 'game.tsv').read_text(encoding='utf-8', errors='replace').splitlines():
        if not l.strip() or l.startswith('#'): continue
        p = l.split('\t')
        keys.add(p[0])
        if p[0] == 'option' and len(p) > 1 and p[1].startswith('DM_'): options.append(p[1])
    return keys, options


def levels(root=ROOT):
    gap = set(core_gap_keys())
    named = {}
    for p, _, ident, kind, _ in check_game_ids.findings(root):
        tid = ident if kind == 'title' else kind.split()[-1]
        named.setdefault(tid.upper(), set()).add(p)
    release = {l.strip() for l in (root / 'peanuts/release-titles.txt').read_text(encoding='utf-8').splitlines()
               if len(l.strip()) == 16 and not l.startswith('#')}
    rows = []
    for d in sorted((root / 'dm/games').glob('*/game.tsv')):
        tid = d.parent.name.upper()
        keys, options = profile(root, d.parent.name)
        gaps = sorted(keys & gap)
        lvl = 3 if tid in named else 2 if (d.parent / 'patches.py').is_file() else 1 if gaps or options else 0
        rep, enh = patch_rows(d.parent / 'patches.py') if (d.parent / 'patches.py').is_file() else (0, 0)
        rows.append({'tid': tid, 'release': tid in release, 'level': lvl, 'core_gap': gaps, 'options': options,
                     'patches': (d.parent / 'patches.py').is_file(), 'repair_rows': rep, 'enhance_rows': enh, 'named_in': sorted(named.get(tid, ()))})
    return rows


def main(argv):
    ap = argparse.ArgumentParser(prog='game_levels.py', description=__doc__.split('\n')[0])
    ap.add_argument('--tsv', action='store_true', help='one row per game')
    a = ap.parse_args(argv[1:])
    rows = levels()
    if a.tsv:
        print('title_id\trelease\tlevel\tcore_gap_keys\toptions\tpatches_py\trepair_rows\tnamed_in')
        for r in rows:
            print('\t'.join([r['tid'], 'yes' if r['release'] else '', f"L{r['level']}", ','.join(r['core_gap']), ','.join(r['options']),
                             'yes' if r['patches'] else '', str(r['repair_rows']), ','.join(r['named_in'])]))
        return 0
    for label, sel in (('release list', [r for r in rows if r['release']]), ('all profiles', rows)):
        c = Counter(r['level'] for r in sel)
        print(f'{label}: {len(sel)} games, L0 {c[0]}, L1 {c[1]}, L2 {c[2]}, L3 {c[3]}')
    used = Counter(k for r in rows for k in r['core_gap'])
    print(f'core-gap keys in use: {len(used)} ({", ".join(f"{k} {n}" for k, n in used.most_common())})')
    print(f'game IDs in shared code: {sum(1 for r in rows if r["named_in"])} games')
    print(f'profile code: {sum(r["repair_rows"] for r in rows)} repair rows in {sum(1 for r in rows if r["repair_rows"])} games, '
          f'{sum(r["enhance_rows"] for r in rows)} enhancement rows (repairs are to become rewriter or host work)')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
