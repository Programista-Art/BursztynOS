#!/usr/bin/env python3
"""Natywna geometryczna tarcza 128 px, PNG RGBA bez bibliotek zewnętrznych."""
import struct
import zlib
from pathlib import Path

def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))

rows = bytearray()
for y in range(128):
    rows.append(0)
    for x in range(128):
        half = 43 if y < 72 else max(0, 43 - (y - 72))
        inside = 18 <= y <= 114 and abs(x - 64) < half
        edge = inside and (abs(x - 64) >= half - 4 or y < 22)
        rows.extend((112, 67, 16, 255) if edge else (235, 169, 57, 255) if inside else (0, 0, 0, 0))
Path('ikonki/app_tarcza.png').write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB',128,128,8,6,0,0,0)) + chunk(b'IDAT',zlib.compress(rows)) + chunk(b'IEND',b''))
