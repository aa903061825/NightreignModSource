"""方案码的永久编号表。

天赋节点、选项、遗物词条、变体、调律各有一个只增不减的编号，存在 plan_ids.json；改版后槽位号／目录序号会变，
编号不变，所以旧的方案码照样能读。删掉的东西编号保留、不再分配。
- 节点按（英雄, 名字, 同名第几个）认；改名时把 tree_remap.py 的 RENAMED 里（英雄, 旧名）→ 新名的编号带过去。
- 选项按名字认（每个节点自己一张表），词条变体按标签认（每条词条自己一张表），调律按（引擎, 文字）认。

写出 plan_ids.generated.h：每个槽位／词条／调律的编号和各自选项／变体的编号，外加三段名字的哈希，
plan_code.h 里用 static_assert 对照 yongye_tree.h／relic_catalog.generated.h，名单变了没重跑这个脚本就编不过。

默认使用同级 Abyss 的 src 目录。可用 --src 和 --ids 指定其他副本。
仅在建立独立的编号体系时使用 --new。
"""
import argparse
import ast
import json
import re
from pathlib import Path


def c_unescape(s):
    out, i = [], 0
    while i < len(s):
        c = s[i]
        if c == '\\' and i + 1 < len(s):
            n = s[i + 1]
            out.append({'n': '\n', 't': '\t', '"': '"', '\\': '\\', "'": "'"}.get(n, n))
            i += 2
        else:
            out.append(c)
            i += 1
    return ''.join(out)


STR = r'"((?:[^"\\]|\\.)*)"'


def fnv(parts):
    h = 0xcbf29ce484222325
    for p in parts:
        for b in p.encode('utf-8') + b'\0':
            h ^= b
            h = (h * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return h


def read_tree(src):
    text = (src / 'yongye_tree.h').read_bytes().decode('utf-8').replace('\r\n', '\n')
    total = int(re.search(r'kSlotTotal = (\d+)', text).group(1))
    hero_from = [int(x) for x in re.search(r'kHeroFrom\[kHeroCount \+ 1\] = \{([^}]*)\}', text).group(1).split(',')]
    # option arrays
    opts = {}
    for m in re.finditer(r'inline constexpr Option (kOpt\d+)\[\] = \{(.*?)\}\};', text, re.S):
        names = [c_unescape(x.group(1)) for x in re.finditer(r'^\s*\{' + STR, m.group(2) + '}', re.M)]
        opts[m.group(1)] = names
    body = text[text.index('inline constexpr Choice kChoices[] = {'):]
    body = body[:body.index('};')]
    choices = []
    for m in re.finditer(r'\{Pick::(\w+), (\d+), (\w+)\}', body):
        arr = m.group(3)
        names = [] if arr == 'nullptr' else opts[arr]
        assert arr == 'nullptr' or len(names) == int(m.group(2)), (arr, len(names), m.group(2))
        choices.append(names)
    body = text[text.index('inline constexpr Def kDefs[kSlotTotal] = {'):]
    body = body[:body.index('}};') + 2]
    rows = re.findall(r'^\s*\{' + STR + r', ' + STR + r', ' + STR + r', ' + STR + r', (\d+), (\d+), ([\w| ]+), ' + STR + r', (-?\d+)\}', body, re.M)
    assert len(rows) == total, (len(rows), total)
    slots = []
    for i, r in enumerate(rows):
        hero = max(k for k in range(len(hero_from) - 1) if hero_from[k] <= i)
        ch = int(r[8])
        slots.append(dict(hero=hero, name=c_unescape(r[0]), opts=choices[ch] if ch > 0 else []))
    model = (src / 'yongye_model.h').read_text(encoding='utf-8')
    version = int(re.search(r'kTreeVersion = (\d+);', model).group(1))
    return slots, version


def read_catalog(src):
    text = (src / 'relic_catalog.generated.h').read_bytes().decode('utf-8').replace('\r\n', '\n')
    labels_src = re.search(r'kVarLabel\[\] = \{(.*?)\};', text, re.S).group(1)
    labels = [None if x.group(0) == 'nullptr' else c_unescape(x.group(1)) for x in re.finditer(STR + r'|nullptr', labels_src)]
    n_lines = int(re.search(r'kLines = (\d+);', text).group(1))
    body = text[text.index('inline constexpr Line kLine[kLines] = {'):]
    body = body[:body.index('\n};')]
    lines = []
    for m in re.finditer(r'^\s*\{' + STR + ',' + STR + r',(\d+),(\d+),(\d+),(\d+),(\d+),(\d+),Kind::\w+,(-?\d+),' + STR + r',(?:' + STR + r'|nullptr),(\d+),', body, re.M):
        fid, nvar, var_off = c_unescape(m.group(1)), int(m.group(7)), int(m.group(12))
        lines.append(dict(fid=fid, vars=[labels[var_off + v] for v in range(nvar)]))
    assert len(lines) == n_lines, (len(lines), n_lines)
    n_tunes = int(re.search(r'kTunes = (\d+);', text).group(1))
    body = text[text.index('inline constexpr Tune kTune[kTunes] = {'):]
    body = body[:body.index('\n};')]
    tunes = [dict(engine=int(m.group(1)), text=c_unescape(m.group(2))) for m in re.finditer(r'^\s*\{(\d+),' + STR, body, re.M)]
    assert len(tunes) == n_tunes, (len(tunes), n_tunes)
    return lines, tunes


def renamed(remap):
    """(hero, old name) -> new name, from every RENAMED-style dict literal in tree_remap.py (old names keep their ids)."""
    if not remap or not remap.exists():
        return {}
    tree = ast.parse(remap.read_text(encoding='utf-8'))
    consts = {}
    out = {}
    for node in tree.body:
        if isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name):
            name = node.targets[0].id
            if name in ('UT',):
                consts[name] = ast.literal_eval(node.value)
    for node in tree.body:
        if not (isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name)):
            continue
        if 'RENAMED' not in node.targets[0].id and not node.targets[0].id.startswith('_UT'):
            continue
        if not isinstance(node.value, ast.Dict):
            continue
        for k, v in zip(node.value.keys, node.value.values):
            if k is None or not isinstance(k, ast.Tuple):
                continue
            h = k.elts[0]
            hero = consts.get(h.id) if isinstance(h, ast.Name) else ast.literal_eval(h)
            try:
                cur, old = ast.literal_eval(k.elts[1]), ast.literal_eval(v)
            except ValueError:
                continue
            if hero is not None:
                # the dicts map the name in the current tree -> the name the older tree used; the old name's id moves over
                out[(hero, cur)] = old
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--src', default=Path(__file__).resolve().parents[1] / 'Abyss/src')
    ap.add_argument('--ids', default=str(Path(__file__).resolve().parent / 'plan_ids.json'))
    ap.add_argument('--new', action='store_true')
    ap.add_argument('--remap')
    ap.add_argument('--var-alias', action='append', default=[], metavar='FID|OLD|NEW',
                    help='a variant label that left the catalog: old codes carrying it read as NEW (kept in the registry)')
    a = ap.parse_args()
    src, ids_path = Path(a.src), Path(a.ids)
    if not ids_path.exists() and not a.new: raise SystemExit(f'{ids_path}: 编号总表不存在（新建会重排所有编号，旧方案码全部失效）；确实要新建加 --new')
    slots, tree_version = read_tree(src)
    lines, tunes = read_catalog(src)
    reg = json.loads(ids_path.read_text(encoding='utf-8')) if ids_path.exists() else {}
    reg.setdefault('format', 1)
    nodes = reg.setdefault('nodes', {})      # "hero|name|nth" -> {"id": n, "opts": [names]}
    lreg = reg.setdefault('lines', {})       # fid -> {"id": n, "vars": [labels]}
    treg = reg.setdefault('tunes', {})       # "engine|text" -> id
    nxt = reg.setdefault('next', {'node': 1, 'line': 1, 'tune': 1})   # 0 is never used (keeps "none" free)
    log = []

    # nodes: (hero, name, nth); a renamed node takes over its old key's entry
    ren = renamed(Path(a.remap)) if a.remap else {}
    seen = {}
    node_keys = []
    for s in slots:
        k = (s['hero'], s['name'])
        seen[k] = seen.get(k, 0) + 1
        node_keys.append(f"{s['hero']}|{s['name']}|{seen[k]}")
    current = set(node_keys)
    for key, s in zip(node_keys, slots):
        if key in nodes:
            continue
        hero, name, nth = key.split('|')
        moved = None
        for (h, cur), old in ren.items():
            if h == int(hero) and cur == name:
                ok = f'{hero}|{old}|{nth}'
                if ok in nodes and ok not in current:
                    moved = ok
        if moved:
            nodes[key] = nodes[moved]
            nodes[moved] = dict(nodes[moved], movedTo=key)
            log.append(f'node renamed {moved} -> {key} (id {nodes[key]["id"]})')
        else:
            nodes[key] = {'id': nxt['node'], 'opts': []}
            nxt['node'] += 1
            log.append(f'node new {key} id {nodes[key]["id"]}')
    for key, s in zip(node_keys, slots):
        e = nodes[key]
        for o in s['opts']:
            if o not in e['opts']:
                e['opts'].append(o)
                log.append(f'option new {key} {o} -> {len(e["opts"]) - 1}')
    for l in lines:
        e = lreg.get(l['fid'])
        if e is None:
            e = lreg[l['fid']] = {'id': nxt['line'], 'vars': []}
            nxt['line'] += 1
            log.append(f'line new {l["fid"]} id {e["id"]}')
        for v in l['vars']:
            if v not in e['vars']:
                e['vars'].append(v)
    for spec in a.var_alias:
        fid, old, new = spec.split('|')
        e = lreg.get(fid)
        if e is None or old not in e['vars'] or new not in e['vars']: raise SystemExit(f'--var-alias {spec}: 词条或变体不在总表里')
        if e.setdefault('alias', {}).get(old) != new:
            e['alias'][old] = new
            log.append(f'variant alias {fid} {old} -> {new}')
    for t in tunes:
        key = f"{t['engine']}|{t['text']}"
        if key not in treg:
            treg[key] = nxt['tune']
            nxt['tune'] += 1
            log.append(f'tune new {key} id {treg[key]}')
    ids_path.parent.mkdir(parents=True, exist_ok=True)
    ids_path.write_text(json.dumps(reg, ensure_ascii=False, indent=1), encoding='utf-8')

    # header
    node_ids = [nodes[k]['id'] for k in node_keys]
    assert len(set(node_ids)) == len(node_ids), 'two slots share a node id'
    opt_ids, opt_from = [], []
    for key, s in zip(node_keys, slots):
        opt_from.append(len(opt_ids))
        opt_ids += [nodes[key]['opts'].index(o) for o in s['opts']]
    opt_from.append(len(opt_ids))
    line_ids = [lreg[l['fid']]['id'] for l in lines]
    var_ids, var_from = [], []
    for l in lines:
        var_from.append(len(var_ids))
        var_ids += [lreg[l['fid']]['vars'].index(v) for v in l['vars']]
    var_from.append(len(var_ids))
    # a retired variant's id -> the current variant that took it over (only while the old label is gone and the new one is there)
    aliases = [(li, lreg[l['fid']]['vars'].index(old), l['vars'].index(new))
               for li, l in enumerate(lines) for old, new in lreg[l['fid']].get('alias', {}).items()
               if old not in l['vars'] and new in l['vars']]
    tune_ids = [treg[f"{t['engine']}|{t['text']}"] for t in tunes]
    h_tree = fnv([s['name'] for s in slots] + [o for s in slots for o in s['opts']])
    h_line = fnv([x for l in lines for x in [l['fid']] + [v or '' for v in l['vars']]])
    h_tune = fnv([f"{t['engine']}{t['text']}" for t in tunes])

    def arr(xs, per=24):
        return ',\n    '.join(', '.join(str(x) for x in xs[i:i + per]) for i in range(0, len(xs), per)) or '0'

    out = f'''// Generated by PlanData/gen_plan_ids.py from its plan_ids.json - do not edit.
// 方案码的永久编号：每个槽位／词条／调律的编号（只增不减），选项／变体在各自表里的位置。
// Rerun the script whenever yongye_tree.h or relic_catalog.generated.h changes (plan_code.h checks the hashes).
#pragma once
#include <cstdint>
namespace plan_ids {{
inline constexpr int kTreeVersion = {tree_version};
inline constexpr int kSlots = {len(slots)}, kLines = {len(lines)}, kTunes = {len(tunes)};
inline constexpr uint64_t kTreeHash = 0x{h_tree:016X}ull, kLineHash = 0x{h_line:016X}ull, kTuneHash = 0x{h_tune:016X}ull;
inline constexpr uint16_t kNodeMax = {nxt['node'] - 1}, kLineMax = {nxt['line'] - 1}, kTuneMax = {nxt['tune'] - 1};
inline constexpr uint16_t kNode[kSlots] = {{
    {arr(node_ids)}}};
inline constexpr uint16_t kOptFrom[kSlots + 1] = {{
    {arr(opt_from)}}};
inline constexpr uint8_t kOpt[{max(len(opt_ids), 1)}] = {{
    {arr(opt_ids, 32)}}};
inline constexpr uint16_t kLine[kLines] = {{
    {arr(line_ids)}}};
inline constexpr uint16_t kVarFrom[kLines + 1] = {{
    {arr(var_from)}}};
inline constexpr uint8_t kVar[{max(len(var_ids), 1)}] = {{
    {arr(var_ids, 32)}}};
inline constexpr uint16_t kTune[kTunes] = {{
    {arr(tune_ids)}}};
struct VarAlias {{ uint16_t line; uint8_t id, var; }};   // an old code's variant id that left the catalog -> the variant now reading it
inline constexpr int kVarAliases = {len(aliases)};
inline constexpr VarAlias kVarAlias[{max(len(aliases), 1)}] = {{
    {', '.join('{%d, %d, %d}' % x for x in aliases) or '{0, 0, 0}'}}};
}}  // namespace plan_ids
'''
    (src / 'plan_ids.generated.h').write_text(out, encoding='utf-8', newline='\n')
    print(f'tree {tree_version}: {len(slots)} slots ({nxt["node"] - 1} ids), {len(lines)} lines ({nxt["line"] - 1}), {len(tunes)} tunes ({nxt["tune"] - 1})')
    for l in log[:12]:
        print(' ', l)
    if len(log) > 12:
        print(f'  ... {len(log) - 12} more')


if __name__ == '__main__':
    main()
