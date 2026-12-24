#!/usr/bin/env python3
# Generates vtest_be.pcf, vtest_le.pcf, vtest_mix.pcf and vtest_be.pcf.gz from vtest.bdf.
# Run: python3 -I gen_vtest_pcf.py   (in this directory). The outputs are committed;
# the tests read the committed files, this script is only the record of how they were made.
import gzip, struct, sys

def parse_bdf(path):
    props, glyphs, font = [], [], None
    lines = open(path).read().split('\n')
    i = 0
    while i < len(lines):
        t = lines[i].split()
        if t and t[0] == 'FONT':
            font = lines[i].split(' ', 1)[1]
        elif t and t[0] == 'STARTPROPERTIES':
            n = int(t[1])
            for k in range(n):
                i += 1
                name, val = lines[i].split(' ', 1)
                props.append((name, val))
        elif t and t[0] == 'STARTCHAR':
            g = {}
            while lines[i].split()[0] != 'ENDCHAR':
                u = lines[i].split()
                if u[0] == 'ENCODING': g['code'] = int(u[1])
                if u[0] == 'DWIDTH': g['adv'] = int(u[1])
                if u[0] == 'BBX': g['w'], g['h'], g['x'], g['y'] = map(int, u[1:5])
                if u[0] == 'BITMAP':
                    rows = []
                    for r in range(g['h']):
                        i += 1
                        rows.append(int(lines[i].strip(), 16))
                    g['rows'] = rows
                i += 1
            glyphs.append(g)
        i += 1
    return font, props, glyphs

def pad(b, n=4):
    return b + b'\0' * ((-len(b)) % n)

def table_props(fmt, font, props, bo):
    e = '>' if bo == 'be' else '<'
    allp = [('FONT', '"' + font + '"')] + props
    strs = b''
    ents = b''
    for name, val in allp:
        is_str = val.startswith('"')
        noff = len(strs); strs += name.encode() + b'\0'
        if is_str:
            voff = len(strs); strs += val[1:-1].encode() + b'\0'
            ents += struct.pack(e + 'iBi', noff, 1, voff)
        else:
            ents += struct.pack(e + 'iBi', noff, 0, int(val))
    body = struct.pack('<i', fmt) + struct.pack(e + 'i', len(allp)) + ents
    body = pad(body)
    body += struct.pack(e + 'i', len(strs)) + strs
    return pad(body)

def table_metrics(fmt, glyphs, bo, compressed):
    e = '>' if bo == 'be' else '<'
    out = struct.pack('<i', fmt)
    if compressed:
        out += struct.pack(e + 'h', len(glyphs))
        for g in glyphs:
            out += bytes([g['x'] + 0x80, g['x'] + g['w'] + 0x80, g['adv'] + 0x80,
                          g['y'] + g['h'] + 0x80, -g['y'] + 0x80])
    else:
        out += struct.pack(e + 'i', len(glyphs))
        for g in glyphs:
            out += struct.pack(e + '5hH', g['x'], g['x'] + g['w'], g['adv'], g['y'] + g['h'], -g['y'], 0)
    return pad(out)

def glyph_bytes(g, bo, bit_msb, padlog, unitlog):
    padn = 1 << padlog; su = 1 << unitlog
    nbytes = ((g['w'] + 8 * padn - 1) // (8 * padn)) * padn
    out = b''
    for row in g['rows']:
        # row holds the BDF bits: byte aligned, MSB first (left pixel = bit 7 of the first byte)
        pix = [(row >> ((((g['w'] + 7) // 8) * 8) - 1 - j)) & 1 for j in range(g['w'])]
        buf = bytearray(nbytes)
        for u in range(nbytes // su):
            val = 0
            for j in range(su * 8):
                p = u * su * 8 + j
                if p < len(pix) and pix[p]:
                    val |= 1 << (su * 8 - 1 - j if bit_msb else j)
            for b in range(su):
                shift = (su - 1 - b) * 8 if bo == 'be' else b * 8
                buf[u * su + b] = (val >> shift) & 0xFF
        out += bytes(buf)
    return out

def build(path, bo, bit_msb, padlog, unitlog, compressed):
    font, props, glyphs = parse_bdf('vtest.bdf')
    glyphs.sort(key=lambda g: g['code'])
    base = (4 if bo == 'be' else 0) | (8 if bit_msb else 0)
    fmt_bits = base | padlog | (unitlog << 4)
    tabs = []
    tabs.append((1, base, table_props(base, font, props, bo)))
    tabs.append((4, fmt_bits | (0x100 if compressed else 0),
                 table_metrics(fmt_bits | (0x100 if compressed else 0), glyphs, bo, compressed)))
    e = '>' if bo == 'be' else '<'
    bms = [glyph_bytes(g, bo, bit_msb, padlog, unitlog) for g in glyphs]
    offs = []; data = b''
    for b in bms:
        offs.append(len(data)); data += b
    sizes = [len(data)] * 4
    bt = struct.pack('<i', fmt_bits) + struct.pack(e + 'i', len(glyphs))
    bt += b''.join(struct.pack(e + 'i', o) for o in offs)
    bt += b''.join(struct.pack(e + 'i', s) for s in sizes) + data
    tabs.append((8, fmt_bits, pad(bt)))
    first, last = glyphs[0]['code'], glyphs[-1]['code']
    idx = [0xFFFF] * (last - first + 1)
    for k, g in enumerate(glyphs): idx[g['code'] - first] = k
    et = struct.pack('<i', base) + struct.pack(e + '5h', first, last, 0, 0, 63)
    et += b''.join(struct.pack(e + 'H', v) for v in idx)
    tabs.append((32, base, pad(et)))
    hdr = b'\x01fcp' + struct.pack('<i', len(tabs))
    off = len(hdr) + 16 * len(tabs)
    toc = b''; body = b''
    for t, fmt, data in tabs:
        toc += struct.pack('<iiii', t, fmt if t != 4 else (fmt_bits | (0x100 if compressed else 0)), len(data), off + len(body))
        body += data
    open(path, 'wb').write(hdr + toc + body)

build('vtest_be.pcf', 'be', True, 2, 2, True)
build('vtest_le.pcf', 'le', False, 0, 0, False)
build('vtest_mix.pcf', 'be', False, 1, 1, True)
raw = open('vtest_be.pcf', 'rb').read()
open('vtest_be.pcf.gz', 'wb').write(gzip.compress(raw, 9, mtime=0))
