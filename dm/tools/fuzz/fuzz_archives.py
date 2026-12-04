#!/usr/bin/env python3
"""Fuzz the archive readers of dm/gfx/tools that take a file: mvgl.Archive (Media.Vision's MDB1, the 32-bit and the
64-bit layout), ttdat.files (TT Games' DAT index), unityfs.bundle_files (a UnityFS bundle: block info, stored or LZ4, and its data blocks) and shader_split's kpka_entries /
kpka_blocks (Capcom's KPKA PAK, with and without a block table). The input is written to a file when the reader takes a path; check picks the reader by the magic (none: ttdat).
Seeds: one small archive of each kind with one file (an MDB1 of each layout, a DAT from test_split_ttdat.py, a UnityFS bundle stored and LZ4-compressed, a plain and a
blocked KPKA).
Clean rejection: ValueError (the readers' own) and red() (SystemExit with a '[RED] ' message). Any other exception is a finding, and so is an oversized allocation or a hang.
shortcut: cpk.files is left out until a @UTF table with a huge row count (cpk.utf builds one dict per row, up to 2^32) and a CPK header that names a huge length are refused, add it then.
shortcut: the other path readers (kt_gz, eabig, ycd, hvp, drp, vbf, d3cpk, smash_arc, cra) are not driven yet, add them here as their seeds are written. Usage: see fuzzlib.py"""
import struct
import sys

import fuzzlib
import lz4.block

ss = fuzzlib.import_shader_split()
import mvgl, ttdat, unityfs   # noqa: E401,E402 (dm/gfx/tools is on the path through fuzzlib)
sys.path.insert(0, str(fuzzlib.REPO))
from dm.tools.tests.test_split_ttdat import archive as dat   # noqa: E402

HARNESS = 'archives'
fuzzlib.guard(mvgl, ttdat, unityfs, ss)


def mdb1(wide):
    """One file 'dir\\a.txt': tree entries root + leaf, one name entry each, one data entry; 32-bit layout (+0x14 tables) or 64-bit (+0x20)"""
    if wide:
        tree = struct.pack('<IIII', 0, 0xffffffff, 1, 0) + struct.pack('<IIII', 0, 0, 0, 0); names = bytes(0x80) + b'txt ' + b'dir\\a'.ljust(0x7c, b'\0')
        de = struct.pack('<QII', 0, 5, 5); start = 0x20 + len(tree) + len(names) + len(de)
        return b'MDB1' + struct.pack('<IIIQQ', 2, 2, 1, start, start + 5) + tree + names + de + b'hello'
    tree = struct.pack('<HHHH', 0, 0xffff, 1, 0) + struct.pack('<HHHH', 0, 0, 0, 0); names = bytes(0x40) + b'txt ' + b'dir\\a'.ljust(0x3c, b'\0')
    de = struct.pack('<III', 0, 5, 5); start = 0x14 + len(tree) + len(names) + len(de)
    return b'MDB1' + struct.pack('<HHIII', 2, 2, 1, start, start + 5) + tree + names + de + b'hello'


def unity(kind):
    """UnityFS format 6: header, the block info (a GUID, one block, one node 'a.bin'), the block; kind 0 stored, 2 LZ4"""
    body = b'hello'; z = (lambda b: b) if kind == 0 else (lambda b: lz4.block.compress(b, store_size=False))
    info = bytes(16) + struct.pack('>iIIHi', 1, len(body), len(z(body)), kind, 1) + struct.pack('>qqI', 0, len(body), 4) + b'a.bin\0'
    return b'UnityFS\0' + struct.pack('>I', 6) + b'5.x.x\0' + b'2019.4.1f1\0' + struct.pack('>qIII', 0, len(z(info)), len(info), kind) + z(info) + z(body)


def kpka(blocks):
    ent = struct.pack('<QqqqqQ', 1, 16 + 0x30 + (8 + 8 if blocks else 0), 5, 5, 0, 0)
    return b'KPKA' + struct.pack('<BBHII', 4, 0, 0x20 if blocks else 0, 1, 0) + ent + (struct.pack('<IIQ', 0x80000, 1, 5 << 42 | 0x60) if blocks else b'') + b'hello'


def seeds():
    return {'mdb1': mdb1(False), 'mdb1-wide': mdb1(True), 'dat': dat([('f/a.bin', b'hello', 5, False)]), 'unity': unity(0), 'unity-lz4': unity(2),
            'kpka': kpka(False), 'kpka-blocks': kpka(True)}


_file = fuzzlib.InputFile('input.bin')
_SEEDS = set(seeds().values())   # a seed a reader refuses is a finding: the harness would stop exercising that reader


def check(data):
    try:
        if data[:8] == b'UnityFS\0': unityfs.bundle_files(data); return
        p = _file.write(data)
        if data[:4] == b'MDB1': mvgl.Archive(p).f.close()
        elif data[:4] == b'KPKA': ss.kpka_blocks.cache_clear(); ss.kpka_entries(p); ss.kpka_blocks(p)
        else: ttdat.files(p)
    except ValueError:
        if data in _SEEDS: raise
    except SystemExit as e:
        if data in _SEEDS or not str(e).startswith('[RED] '): raise   # red(): the declared rejection


if __name__ == '__main__':
    sys.exit(fuzzlib.main(HARNESS, check, seeds))
