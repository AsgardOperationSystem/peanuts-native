#!/usr/bin/env python3
# Seed corpora for the fuzzers, made in code (no game data): make_seeds.py <out_dir> writes <out_dir>/zip/ and <out_dir>/nca/.
import os
import struct
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
out = sys.argv[1]
os.makedirs(out + "/zip", exist_ok=True)
os.makedirs(out + "/nca", exist_ok=True)
subprocess.check_call([sys.executable, here + "/../tests/make_zip_fixture.py", out + "/zip/fixture.zip"], stdout=subprocess.DEVNULL)

def put(name, b):
    open(out + "/nca/" + name, "wb").write(b)

# mode 0: a PFS0 of two entries; mode 1/2 prefix byte picks the wrapped forms
names = b"a.nca\0b.cnmt.nca\0".ljust(0x20, b"\0")
files = [bytes(0x40), bytes(0x30)]
pfs = b"PFS0" + struct.pack("<III", 2, len(names), 0)
pfs += struct.pack("<QQII", 0, len(files[0]), 0, 0) + struct.pack("<QQII", len(files[0]), len(files[1]), 6, 0) + names + b"".join(files)
put("pfs0", b"\x00" + pfs)
# mode 1: a bare NCA header, NCA3 magic at 0x200 (the harness encrypts it)
hdr = bytearray(0xC00); hdr[0x200:0x204] = b"NCA3"
put("nca3", b"\x01" + bytes(hdr))
# mode 2: an NCZ with one raw range
ncz = bytearray(0x4000) + b"NCZSECTN" + struct.pack("<Q", 1) + struct.pack("<QQQ", 0x4000, 0x100, 1) + bytes(0x28) + bytes(0x100)
put("ncz", b"\x02" + bytes(ncz))
