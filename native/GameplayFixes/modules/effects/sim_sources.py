"""Read-only check of GF BuildSourceMaps on an NR regulation. No PARAMDEF conversion.

py -3 -I sim_sources.py <regulation.bin> <SoulsFormats.dll>
"""
from collections import Counter
from hashlib import sha256
from itertools import groupby
import os
from pathlib import Path
import re
from struct import unpack_from
import subprocess
import sys

NAMES = ('none', 'passive', 'spell', 'art', 'skill', 'ult')
NONE, PASSIVE, SPELL, ART, SKILL, ULT = range(len(NAMES))
TAGS = {111: ART, 112: ART, 122: SKILL, 123: ULT}
MAGIC_CAT = (0x1e, 0x20, 0x27, 0x2b, 0x49, 0x61, 0x64, 0x65, 0x66, 0x67)
MAGIC_REF = (0x68, 0x6c, 0x70, 0x78, 0x7c, 0x80, 0x84, 0x88, 0x8c, 0x90)
THROW_ANIMS = {1, 2, 3, 7, 17, 22, 42, 57, 58, 59, 64}
ABILITY, MOVE = 1, 2


def id_bands(name='kMoveEmitters'):
    # Single source: the tables in EffectThrottle.cpp.
    text = (Path(__file__).resolve().parent / 'EffectThrottle.cpp').read_text(encoding='utf-8')
    body = text.split(f'constexpr IdBand {name}[]={{')[1].split('};')[0]
    return [(int(a), int(b)) for a, b in re.findall(r'\{(\d+),(\d+)\}', body)]


TABLES = ('Bullet', 'AtkParam_Pc', 'BehaviorParam_PC', 'Magic', 'SpEffectParam', 'EquipParamGoods')


def read_tables(path, dll):
    # Use the existing InspectParamRows reader, keeping physical fields (notably goods) at EXE offsets.
    code = r"""
$ErrorActionPreference = 'Stop'
$env:Path=(Split-Path $env:GF_DLL)+';'+$env:Path
[void][Reflection.Assembly]::LoadFrom($env:GF_DLL)
$b=[SoulsFormats.Cryptography.RegulationDecryptor]::DecryptERNRRegulation($env:GF_REG)
$stream=[Console]::OpenStandardOutput()
foreach ($name in $env:GF_TABLES.Split(',')) {
    $f = $b.Files.Where({[IO.Path]::GetFileName($_.Name) -eq "$name.param"})
    if ($f.Count -ne 1) { throw "Missing or duplicate table $name" }
    $data=$f[0].Bytes
    $stream.Write([BitConverter]::GetBytes($data.Length),0,4)
    $stream.Write($data,0,$data.Length)
}
"""
    env = dict(os.environ, GF_REG=str(path), GF_DLL=str(dll), GF_TABLES=','.join(TABLES))
    data = subprocess.check_output(['pwsh', '-NoProfile', '-NonInteractive', '-Command', code], env=env)
    start = 0
    for name in TABLES:
        size = unpack_from('<I', data, start)[0]
        start += 4
        buf = memoryview(data)[start:start + size]
        start += size
        if buf[0x2d] != 0x85 or not (buf[0x2e] & 2):
            raise ValueError(f'{name}: expected long-offset NR PARAM')
        n = unpack_from('<H', buf, 10)[0]
        rows = {}
        for i in range(n):
            row_id, offset = unpack_from('<i4xQ', buf, 0x40 + i * 24)
            if row_id in rows:
                raise ValueError(f'{name}: duplicate ID {row_id}, cannot infer runtime lookup')
            rows[row_id] = buf[offset:]
        yield rows


def i32(row, off):
    return unpack_from('<i', row, off)[0]


def goods_refs(r):
    slots = []
    extra = r[0x4a] & 2 or r[0x6c] & 0x20
    if r[0x3f] == 1:
        slots.append((0x04, 0xb8, 0xc0))
        if extra:
            slots.append((0x4c, 0xbc, 0xc4))
    if r[0x41] == 1:
        slots.append((0xac, 0xc8, 0xd0))
        if extra:
            slots.append((0xb0, 0xcc, 0xd4))
    for refs in slots:
        for off in refs[:3 if r[0xa3] else 1]:
            ref = i32(r, off)
            if ref > 0:
                for v in range({1: 3, 2: 5}.get(r[0x45], 1)):
                    yield ref + v


def summary(name, mapping):
    print(name, len(mapping), dict(Counter(NAMES[s] for s in mapping.values())))


def ranges(ids):
    for _, group in groupby(enumerate(sorted(ids)), lambda pair: pair[1] - pair[0]):
        run = [n for i, n in group]
        yield str(run[0]) if len(run) == 1 else f'{run[0]}-{run[-1]}'


def check(path, dll):
    print(path, sha256(path.read_bytes()).hexdigest())
    bullet, atk, beh, magic, sp, goods = read_tables(path, dll)
    print(dict(zip(TABLES, map(len, (bullet, atk, beh, magic, sp, goods)))))
    own, graph, behaviors = {}, {}, {}

    def chain(root):
        todo = [root]
        for bid in todo:
            yield bid
            for offset in (0x68, 0xac):
                child = i32(bullet[bid], offset)
                if child > 0 and child in bullet and len(todo) < 64 and child not in todo:
                    todo.append(child)

    def mark(root, source):
        for bid in chain(root):
            graph[bid] = max(source, graph.get(bid, NONE))

    ability_rows = id_bands('kAbilityRows')
    for bid, r in bullet.items():
        if any(lo <= bid <= hi for lo, hi in ability_rows):
            own[bid] = graph[bid] = PASSIVE
            continue
        a = i32(r, 0)
        if a > 0 and a in atk:
            tag = max(TAGS.get(atk[a][off], NONE) for off in (0x4e, 0x4f, 0x1c8, 0x1c9, 0x1ca))
            if tag:
                own[bid] = tag
                mark(bid, tag)
    for n, r in beh.items():
        ref = i32(r, 0x0c)
        if r[9] == 1 and ref > 0 and ref in own:
            behaviors[n] = own[ref]
    bands, users, emitters = id_bands(), {}, {}
    for sid, r in sp.items():
        n = i32(r, 0x98)
        if n > 0 and n in beh:
            users[n] = users.get(n, 0) | (MOVE if any(a <= sid <= b for a, b in bands) else ABILITY)
            emitters.setdefault(n, []).append(sid)
        if n > 0 and n in beh and n not in behaviors:
            behaviors[n] = PASSIVE
            root = i32(beh[n], 0x0c)
            if beh[n][9] == 1 and root > 0 and root in bullet:
                mark(root, PASSIVE)
    for r in magic.values():
        for cat, off in zip(MAGIC_CAT, MAGIC_REF):
            ref = i32(r, off)
            if r[cat] == 1 and ref > 0:
                for v in range(5 if r[0x2e] else 1):
                    root = ref + v
                    if root in bullet:
                        mark(root, own.get(root, SPELL))
    # Ability shots are potential/other whatever their tag; so are the tagged rows only they reach.
    before, moved, row_users = dict(own), {n: behaviors[n] for n, u in users.items() if u == ABILITY and behaviors[n] != PASSIVE}, {}
    for n in moved:
        behaviors[n] = PASSIVE
    for r in magic.values():
        for cat, off in zip(MAGIC_CAT, MAGIC_REF):
            ref = i32(r, off)
            if r[cat] == 1 and ref > 0:
                for root in (ref + v for v in range(5 if r[0x2e] else 1)):
                    if root in bullet:
                        for bid in chain(root):
                            row_users[bid] = row_users.get(bid, 0) | MOVE
    for n, r in beh.items():
        ref = i32(r, 0x0c)
        if r[9] == 1 and ref in bullet:
            for bid in chain(ref):
                row_users[bid] = row_users.get(bid, 0) | (ABILITY if users.get(n) == ABILITY else MOVE)
    freed = [bid for bid in own if own[bid] != PASSIVE and row_users.get(bid) == ABILITY]
    for bid in freed:
        own[bid] = graph[bid] = PASSIVE
    print('tagged abilities', len(moved), 'ability rows', len(freed) + sum(s == PASSIVE for s in before.values()))
    for title, pick in (('-> passive', ABILITY), ('keeps its tag', MOVE)):
        ids = sorted(s for n, u in users.items() if (u == ABILITY) == (pick == ABILITY)
                     and (n in moved or behaviors[n] != PASSIVE) for s in emitters[n])
        print('tagged emitters', title, len(ids), ', '.join(ranges(ids)))
    shared = sorted(b for n in moved for b in chain(i32(beh[n], 0x0c)) if b in before and own[b] != PASSIVE)
    print('ability rows shared with a move (teammates without ids keep the tag)', ', '.join(ranges(set(shared))))
    summary('own', own)
    summary('behavior', behaviors)
    summary('legacy graph', graph)

    # Runtime checks the request's goods ID after row tags and behavior/magic IDs.
    # The following bullet chains measure coverage/sharing only; no ID means no item lookup.
    refs = [r for r in goods.values() if r[0x3f] == 1 or r[0x41] == 1]
    throws = [r for r in refs if r[0x42] in THROW_ANIMS]
    roots = {b for r in throws for b in goods_refs(r) if b in bullet}
    items = {b for root in roots for b in chain(root)}
    print('throw goods IDs', len(throws), '/', len(refs), 'special refs', sum(r[0x41] == 1 for r in refs))
    print('item coverage', len(items), 'roots', len(roots), 'children', len(items - roots))
    print('overlap (bullet, graph, own)', [(b, NAMES[graph[b]], NAMES[own.get(b, NONE)])
                                          for b in sorted(items & graph.keys())])
    other_goods = {b for r in refs if r[0x42] not in THROW_ANIMS
                   for root in goods_refs(r) if root in bullet for b in chain(root)}
    print('non-throw goods overlap', sorted(items & other_goods))
    ordinary = set()
    for n, r in beh.items():
        root = i32(r, 0x0c)
        if n not in behaviors and r[9] == 1 and root > 0 and root in bullet:
            overlap = items.intersection(chain(root))
            if overlap:
                ordinary.update(overlap)
                print('ordinary behavior', n, 'root', root, 'overlap', ', '.join(ranges(overlap)))

    # The card uses separate root rows, but some of the same child rows.
    table = Path(__file__).resolve().parents[1] / 'homing/CraftsmanTable.h'
    body = table.read_text(encoding='utf-8').split('constexpr Row kRows[]={')[1].split('};')[0]
    card = {int(x) for x in re.findall(r'\{(\d+),\d+\}', body)}
    chain_rows = {b for root in card if root in bullet for b in chain(root)}
    shared = (chain_rows - card) & items
    print('craftsman roots', len(card & bullet.keys()), 'of', len(card), 'graph', len(chain_rows),
          'roots in item graph', len(card & items), 'shared children', len(shared))
    exclusive = items - graph.keys() - ordinary - other_goods - chain_rows
    print('exclusive coverage', len(exclusive), 'roots', len(roots & exclusive), 'children', len(exclusive - roots),
          'ambiguous roots', sorted(roots - exclusive))
    print('shared IDs', ', '.join(ranges(shared)))


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    reader = Path(sys.argv[2])
    check(Path(sys.argv[1]).resolve(), reader.resolve())
