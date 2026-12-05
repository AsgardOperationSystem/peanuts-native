#!/usr/bin/env python3
# Host test of asgard/add_white_square.py on the repository's Noto Sans subset: U+25A1 is mapped in every Unicode cmap to a glyph of two contours (the outline
# and its hole) inside the em, the other characters keep their glyphs, the font loads again, and a second run changes nothing.
#   pn-env/bin/python asgard/test_add_white_square.py
import pathlib, shutil, subprocess, sys, tempfile
from fontTools.ttLib import TTFont

HERE = pathlib.Path(__file__).resolve().parent
SRC = HERE.parent / 'dm/third_party/fonts/NotoSans-Regular-subset.ttf'
with tempfile.TemporaryDirectory() as d:
    out = pathlib.Path(d) / 'standard.ttf'
    shutil.copyfile(SRC, out)
    run = lambda: subprocess.run([sys.executable, str(HERE / 'add_white_square.py'), str(out)], check=True, capture_output=True, text=True).stdout.strip()
    assert run() == 'added U+25A1'
    before, after = TTFont(SRC), TTFont(out)
    assert 0x25A1 not in before.getBestCmap()
    for t in after['cmap'].tables:
        if t.isUnicode(): assert t.cmap.get(0x25A1) == 'uni25A1', t
    g = after['glyf']['uni25A1']
    assert g.numberOfContours == 2 and 0 <= g.yMin and g.yMax <= after['head'].unitsPerEm and g.xMin > 0, (g.numberOfContours, g.xMin, g.yMin, g.yMax)
    adv, lsb = after['hmtx']['uni25A1']
    assert adv > g.xMax and lsb == g.xMin, (adv, lsb, g.xMax)
    old, new = before.getBestCmap(), after.getBestCmap()
    assert all(new[c] == n for c, n in old.items()) and len(new) == len(old) + 1
    assert run() == 'has U+25A1 already'
print('ok')
