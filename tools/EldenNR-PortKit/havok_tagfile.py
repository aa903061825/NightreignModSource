"""Minimal read-only Havok 2018 tagfile (TAG0) reader.

Uses only the type info embedded in the file (TNA1/TNAM + TBDY/TBOD), never a type registry,
so ER-format files that HKLib rejects (hash mismatch) can still be read. Format follows
HKLib.Serialization.hk2018.Binary (HavokBinarySerializer.cs, FormatHandlers/*).
"""
from __future__ import annotations

import struct

VARUINT = [(7, 1, 0x00), (14, 2, 0x80), (21, 3, 0xC0), (27, 4, 0xE0),
           (35, 5, 0xE8), (40, 6, 0xF8), (59, 8, 0xF0), (64, 9, 0xF9)]

OPT_FORMAT, OPT_SUBTYPE, OPT_VERSION, OPT_SIZEALIGN, OPT_FLAGS, OPT_MEMBERS, OPT_INTERFACES, OPT_ATTRIBUTES = (
    1, 2, 4, 8, 16, 32, 64, 128)
KIND_VOID, KIND_OPAQUE, KIND_BOOL, KIND_STRING, KIND_INT, KIND_FLOAT, KIND_POINTER, KIND_RECORD, KIND_ARRAY = range(9)


def varuint(buf, pos):
    b0 = buf[pos]
    for bits, n, prefix in VARUINT:
        mask = (~((1 << (bits % 8)) - 1)) & 0xFF
        if (b0 & mask) != prefix:
            continue
        if n == 9:
            return int.from_bytes(buf[pos + 1:pos + 9], 'big'), pos + 9
        v = b0 & (~mask & 0xFF)
        for i in range(1, n):
            v = (v << 8) | buf[pos + i]
        return v, pos + n
    raise ValueError(f'bad varuint prefix {b0:#x} at {pos:#x}')


def _children(buf, start, end):
    pos = start
    while pos + 8 <= end:
        size = struct.unpack_from('>I', buf, pos)[0] & 0x3FFFFFFF
        tag = buf[pos + 4:pos + 8].decode('ascii', 'replace')
        if size < 8:
            break
        yield tag, pos + 8, pos + size
        pos += size


def _strings(buf, a, b):
    return [s.decode('ascii', 'replace') for s in buf[a:b].split(b'\0')]


class _Raw:
    def __init__(self, buf):
        self.buf = buf

    def _children(self, start, end):
        return _children(self.buf, start, end)


class HType:
    def __init__(self, index):
        self.index = index
        self.name = 'NULL' if index == 0 else None
        self.params = []
        self.parent = None
        self.optionals = 0
        self.format = None
        self.subtype = None
        self.version = None
        self.size = None
        self.align = None
        self.flags = None
        self.fields = []  # (name, flags, offset, HType)
        self.interfaces = []

    def eff(self, attr):
        t = self
        while t is not None:
            v = getattr(t, attr)
            if v is not None:
                return v
            t = t.parent
        return None

    def kind(self):
        f = self.eff('format')
        return None if f is None else f & 0xF

    def all_fields(self):
        out = self.parent.all_fields() if self.parent else []
        return out + list(self.fields)

    def full_name(self):
        if not self.params:
            return self.name
        ps = []
        for pn, pv in self.params:
            ps.append(f'{pn}={pv.full_name() if isinstance(pv, HType) else pv}')
        return f'{self.name}<{", ".join(ps)}>'

    def is_a(self, name):
        t = self
        while t is not None:
            if t.name == name:
                return True
            t = t.parent
        return False


class Tagfile:
    def __init__(self, data: bytes, compendium: bytes | None = None):
        self.buf = data
        self.compendium = compendium
        self.sections = {}
        self.types: list[HType] = []
        self.items = []  # (HType, kind, absOffset, count)
        self.data_start = None
        self._parse()

    # ---- section walking
    def _children(self, start, end):
        return _children(self.buf, start, end)

    def _parse(self):
        buf = self.buf
        top = list(self._children(0, len(buf)))
        if not top or top[0][0] != 'TAG0':
            raise ValueError(f'not a TAG0 file: {top[:1]}')
        _, s, e = top[0]
        secs = {t: (a, b) for t, a, b in self._children(s, e)}
        self.sections = secs
        self.data_start = secs['DATA'][0]
        if 'TYPE' in secs:
            self._types_from(self, secs['TYPE'])
        elif 'TCRF' in secs:
            if self.compendium is None:
                raise ValueError('TCRF: compendium reference, pass the .compendium bytes')
            ref = struct.unpack_from('<Q', buf, secs['TCRF'][0])[0]
            comp = _Raw(self.compendium)
            ctop = list(comp._children(0, len(comp.buf)))
            if not ctop or ctop[0][0] != 'TCM0':
                raise ValueError('compendium is not TCM0')
            csecs = {t: (a, b) for t, a, b in comp._children(ctop[0][1], ctop[0][2])}
            ids = [struct.unpack_from('<Q', comp.buf, p)[0] for p in range(csecs['TCID'][0], csecs['TCID'][1], 8)]
            if ref not in ids:
                raise ValueError(f'compendium id {ref:#x} not in TCID {[hex(i) for i in ids]}')
            self._types_from(comp, csecs['TYPE'])
        else:
            raise ValueError(f'no TYPE/TCRF section: {list(secs)}')
        isecs = {t: (a, b) for t, a, b in self._children(*secs['INDX'])}
        a, b = isecs['ITEM']
        for pos in range(a, b, 12):
            tf, off, cnt = struct.unpack_from('<IiI', buf, pos)
            ti = tf & 0xFFFFFF
            self.items.append((self.types[ti] if ti < len(self.types) else None, tf >> 28, self.data_start + off, cnt))

    def _types_from(self, src, type_range):
        tsecs = {t: (a, b) for t, a, b in src._children(*type_range)}
        self.type_sections = list(tsecs)
        tstr = _strings(src.buf, *(tsecs.get('TSTR') or tsecs['TST1']))
        fstr = _strings(src.buf, *(tsecs.get('FSTR') or tsecs['FST1']))
        self._tna1(src.buf, tstr, *(tsecs.get('TNA1') or tsecs['TNAM']))
        self._tbdy(src.buf, fstr, *(tsecs.get('TBDY') or tsecs['TBOD']))

    def _tna1(self, buf, tstr, a, b):
        n, pos = varuint(buf, a)
        self.types = [HType(i) for i in range(n)]
        for i in range(1, n):
            ni, pos = varuint(buf, pos)
            t = self.types[i]
            t.name = tstr[ni]
            pc, pos = varuint(buf, pos)
            for _ in range(pc):
                pni, pos = varuint(buf, pos)
                pv, pos = varuint(buf, pos)
                pname = tstr[pni]
                if pname[0] == 't':
                    t.params.append((pname[1:], self.types[pv]))
                else:
                    t.params.append((pname[1:], pv))

    def _tbdy(self, buf, fstr, a, b):
        pos = a
        while pos < b:
            ti, pos = varuint(buf, pos)
            if ti == 0:
                break
            t = self.types[ti]
            pi, pos = varuint(buf, pos)
            if pi > 0:
                t.parent = self.types[pi]
            opt, pos = varuint(buf, pos)
            t.optionals = opt
            if opt & OPT_FORMAT:
                t.format, pos = varuint(buf, pos)
            if opt & OPT_SUBTYPE:
                si, pos = varuint(buf, pos)
                t.subtype = self.types[si]
            if opt & OPT_VERSION:
                t.version, pos = varuint(buf, pos)
            if opt & OPT_SIZEALIGN:
                t.size, pos = varuint(buf, pos)
                t.align, pos = varuint(buf, pos)
            if opt & OPT_FLAGS:
                t.flags, pos = varuint(buf, pos)
            if opt & OPT_MEMBERS:
                nm, pos = varuint(buf, pos)
                for _ in range(nm & 0xFFFF):
                    fni, pos = varuint(buf, pos)
                    ff, pos = varuint(buf, pos)
                    fo, pos = varuint(buf, pos)
                    ft, pos = varuint(buf, pos)
                    t.fields.append((fstr[fni], ff, fo, self.types[ft]))
            if opt & OPT_INTERFACES:
                ni, pos = varuint(buf, pos)
                for _ in range(ni):
                    it, pos = varuint(buf, pos)
                    io, pos = varuint(buf, pos)
                    t.interfaces.append((self.types[it], io))
            if opt & OPT_ATTRIBUTES:
                raise NotImplementedError(f'attributes on type {t.name}')

    # ---- values
    def item(self, index):
        return self.items[index]

    def read(self, t: HType, pos: int, depth=0, follow=True):
        buf = self.buf
        k = t.kind()
        fmt = t.eff('format') or 0
        size = t.eff('size')
        if k == KIND_BOOL:
            return bool(int.from_bytes(buf[pos:pos + (size or 1)], 'little'))
        if k == KIND_STRING:
            if fmt & 0x10:
                n = fmt >> 16
                return buf[pos:pos + n].split(b'\0')[0].decode('latin-1')
            p = self._index(pos, size)
            if p == 0:
                return None
            it, kind, off, cnt = self.items[p]
            return buf[off:off + cnt].split(b'\0')[0].decode('latin-1')
        if k == KIND_INT:
            nbytes = (fmt >> 10) // 8
            signed = bool(fmt & 0x200)
            big = bool(fmt & 0x100)
            return int.from_bytes(buf[pos:pos + nbytes], 'big' if big else 'little', signed=signed)
        if k == KIND_FLOAT:
            if size == 8:
                return struct.unpack_from('<d', buf, pos)[0]
            if size == 2:
                return struct.unpack_from('<e', buf, pos)[0]
            return struct.unpack_from('<f', buf, pos)[0]
        if k == KIND_POINTER:
            return ('ptr', self._index(pos, size))
        if k == KIND_RECORD:
            if depth > 6:
                return '<deep>'
            out = {}
            for fname, fflags, foff, ftype in t.all_fields():
                try:
                    out[fname] = self.read(ftype, pos + foff, depth + 1, follow)
                except Exception as ex:  # keep going, report the field
                    out[fname] = f'<err {ex}>'
            return out
        if k == KIND_ARRAY:
            name = t.name
            tt = t
            while tt is not None and tt.name not in ('hkArray', 'T[N]', 'hkRelArray'):
                tt = tt.parent
            name = tt.name if tt else name
            sub = t.eff('subtype')
            if name == 'T[N]' or (tt is None and fmt >> 8):
                n = fmt >> 8
                es = sub.eff('size') if sub else 0
                return [self.read(sub, pos + i * es, depth + 1, follow) for i in range(n)]
            if name == 'hkArray':
                p = self._index(pos, size)
                if p == 0:
                    return []
                it, kind, off, cnt = self.items[p]
                es = it.eff('size')
                if depth > 6:
                    return f'<array {cnt} x {it.name}>'
                return [self.read(it, off + i * es, depth + 1, follow) for i in range(cnt)]
            return f'<{name}>'
        return f'<kind {k} {t.name}>'

    def _index(self, pos, size):
        # 64-bit layout: 8-byte item index (hkArray: index + 8 bytes sizeAndFlags);
        # compact layout (no TPTR section): 4-byte item index, array length = item count.
        if size is not None and size <= 4:
            return struct.unpack_from('<I', self.buf, pos)[0]
        return struct.unpack_from('<Q', self.buf, pos)[0]

    def obj(self, index):
        t, kind, off, cnt = self.items[index]
        return t, self.read(t, off)

    def find_items(self, type_name, subclass=False):
        for i, (t, kind, off, cnt) in enumerate(self.items):
            if t is None:
                continue
            if (t.is_a(type_name) if subclass else t.name == type_name):
                yield i
