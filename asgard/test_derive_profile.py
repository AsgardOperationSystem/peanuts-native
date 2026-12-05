#!/usr/bin/env python3
# Host test of scripts/pack_android.py's derived profile (--derive-profile): for a version the profile was not brought up on, the profile's keys stay, its
# build, package and shader_versions rows become the dump's, its shader tables and patches.py are left out, every tool started afterwards finds it first
# (DM_GAMES_DIR, DM_GAMES_FIRST), and it takes the split's shader tables; a profile that is not derived takes nothing.
#   pn-env/bin/python asgard/test_derive_profile.py
import os, pathlib, sys, tempfile
REPO = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / 'scripts')); sys.path.insert(0, str(REPO / 'dm/games'))
os.environ.pop('DM_GAMES_DIR', None); os.environ.pop('DM_GAMES_FIRST', None)
import pack_android as pa, game

APP = '01008CF01BAAC000'   # Echoes of Wisdom: a profile of 1.1.0 (v196608) only
g = game.load(APP)
ids = {'main': 'a581406bc985865113d18cb19f11d544', 'subsdk0': 'e0d8', 'subsdk1': 'ff01', 'sdk': '3053'}
with tempfile.TemporaryDirectory() as d:
    root, vdir = pathlib.Path(d) / 'profile', pathlib.Path(d) / 'dump'
    assert 'main' in pa.unregistered(g, ids)
    pa.adopt_split_tables(g, pathlib.Path(d) / 'nowhere')   # the repository's profile: nothing taken
    dg = pa.derive_profile(g, root, 0, ids, ['main', 'subsdk0', 'subsdk1', 'sdk'], vdir)
    pdir = root / APP
    assert dg.dir.resolve() == pdir.resolve() and os.environ['DM_GAMES_FIRST'] == '1' and str(root) in os.environ['DM_GAMES_DIR'].split(os.pathsep)
    b = dg.builds()
    assert list(b) == ['v0'] and b['v0']['main'] == ids['main'] and b['v0']['sdk'] == '3053', b
    assert dg.get('package') == 'v0' and dg.words('shader_versions') == ['v0'] and dg.get('name') == g.get('name')
    assert not (pdir / 'shader_map.tsv').exists() and not (pdir / 'patches.py').exists() and (pdir / 'pso_manifest.tsv').is_file()
    assert sum(1 for l in (pdir / 'game.tsv').read_text().splitlines() if l.startswith('build\t')) == 1
    shaders = pathlib.Path(d) / 'android-shaders'; (shaders / 'pkg').mkdir(parents=True)
    (shaders / 'shader_map.tsv').write_text('# the split\nk.bin\t0\t0\tkey\t/src\n')
    pa.adopt_split_tables(dg, shaders / 'pkg')
    assert (pdir / 'shader_map.tsv').read_text() == (shaders / 'shader_map.tsv').read_text() and not (pdir / 'shader_facts.tsv').exists()
    pa.derive_profile(g, root, 0, ids, ['main', 'subsdk0', 'subsdk1', 'sdk'], vdir)   # derived again (the next run): the tables go, the split gives them back
    assert not (pdir / 'shader_map.tsv').exists()
print('ok')
