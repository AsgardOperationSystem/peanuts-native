#!/usr/bin/env python3
# Host test of scripts/pack_android.py's check of an ooz split for a version the profile has no tables for (ASGARD_OOZ_DERIVED=1, ooz_derived_checked): the
# repository profile's map is the reference; most of the split's keys and most of the reference's must match, and a split of main's shaders only is refused.
# dm/gfx/tools/ooz_split.begin lets the ooz worker decode for a profile without a map only under ASGARD_OOZ_DERIVED=1.
#   pn-env/bin/python asgard/test_ooz_derived.py
import os, pathlib, sys, tempfile
REPO = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / 'scripts')); sys.path.insert(0, str(REPO / 'dm/games')); sys.path.insert(0, str(REPO / 'dm/gfx/tools'))
import pack_android as pa, ooz_split

def table(path, keys):
    path.write_text('# a map\n' + ''.join(f'{k}.bin\t0\t0\t{k}\t/src\n' for k in keys))

with tempfile.TemporaryDirectory() as d:
    d = pathlib.Path(d); ref, tmp = d / 'ref.tsv', d / 'split'; tmp.mkdir()
    table(ref, [f'r{i}' for i in range(100)])
    def check(keys):
        table(tmp / 'shader_map.tsv', keys)
        try: pa.ooz_derived_checked('unoodle', ref, tmp); return True
        except pa.Error: return False
    assert check([f'r{i}' for i in range(90)] + [f'n{i}' for i in range(5)]), 'most keys shared: taken'
    assert not check([f'r{i}' for i in range(10)]), 'a split of a few shaders (main only): refused'
    assert not check([f'r{i}' for i in range(60)] + [f'n{i}' for i in range(80)]), 'most of the split unknown: refused'
    assert not check([]), 'an empty split: refused'
    # the switch: only with ASGARD_OOZ_DERIVED=1 does the worker decode for a profile without a map
    os.environ['DM_OODLE_OOZ'] = '/bin/true'
    os.environ.pop('ASGARD_OOZ_DERIVED', None)
    assert not ooz_split.begin(str(d / 'none.tsv'), []) and os.environ.get('DM_SPLIT_DECODER_OFF') == '1'
    os.environ['ASGARD_OOZ_DERIVED'] = '1'
    assert ooz_split.begin(str(d / 'none.tsv'), []) and os.environ.get('DM_SPLIT_DECODER') == 'ooz'
    ooz_split.end()
    # pack_android takes the repository profile's map only for a derived profile, under the switch
    class G: id = '0100F43008C44000'; dir = d
    assert pa.ooz_derived_ref(G) == REPO / 'dm/games/0100F43008C44000/shader_map.tsv'
    G.dir = REPO / 'dm/games/0100F43008C44000'
    assert pa.ooz_derived_ref(G) is None, 'the repository profile itself: its own check'
    os.environ.pop('ASGARD_OOZ_DERIVED'); G.dir = d
    assert pa.ooz_derived_ref(G) is None, 'without the switch: none'
print('ok')
