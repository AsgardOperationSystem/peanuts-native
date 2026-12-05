#!/usr/bin/env python3
# Asgard OS: give the shared-font stand-in (standard.ttf, the repository's Noto Sans subset) U+25A1 WHITE SQUARE, drawn here as an outlined square.
# Nintendo's standard shared font has it, and games draw it for a character no font has. Link's Awakening (main+0x111dfc0, v0) asks every loaded
# font for it at start and uses the answer unchecked: with no font holding it the lookup returns null and the game reads through it (SIGSEGV at
# main+0x111e000, address 0x38), before the title screen. Noto Sans has no U+25A1.
#   add_white_square.py <font.ttf> [<out.ttf>]   (in place without <out.ttf>; a font that has U+25A1 is left as it is)
import sys
from fontTools.ttLib import TTFont
from fontTools.pens.ttGlyphPen import TTGlyphPen

CP, NAME = 0x25A1, 'uni25A1'


def square(pen, x0, y0, x1, y1, hole):   # TrueType: solid contours clockwise, holes counter-clockwise
    pts = [(x0, y0), (x0, y1), (x1, y1), (x1, y0)]
    if hole: pts.reverse()
    pen.moveTo(pts[0])
    for p in pts[1:]: pen.lineTo(p)
    pen.closePath()


def add(src, dst):
    f = TTFont(src)
    if CP in f.getBestCmap(): return False
    em = f['head'].unitsPerEm
    cap = getattr(f['OS/2'], 'sCapHeight', 0) or int(em * 0.714)
    # a square as wide as the cap height, on the baseline, with side bearings of a tenth of an em
    side, stroke, lsb = cap, max(1, em // 14), em // 10
    pen = TTGlyphPen(None)
    square(pen, lsb, 0, lsb + side, side, False)
    square(pen, lsb + stroke, stroke, lsb + side - stroke, side - stroke, True)
    g = pen.glyph()
    order = f.getGlyphOrder() + [NAME]
    f.setGlyphOrder(order)
    f['glyf'].glyphs[NAME] = g
    f['glyf'].glyphOrder = order
    g.recalcBounds(f['glyf'])
    f['hmtx'].metrics[NAME] = (side + 2 * lsb, lsb)
    for t in f['cmap'].tables:
        if t.isUnicode(): t.cmap[CP] = NAME
    f.save(dst)
    return True


if __name__ == '__main__':
    if len(sys.argv) not in (2, 3): sys.exit('usage: add_white_square.py <font.ttf> [<out.ttf>]')
    print('added U+25A1' if add(sys.argv[1], sys.argv[-1]) else 'has U+25A1 already')
