"""Same-tier parts member names with different payloads: read-only default assets gate."""
from __future__ import annotations

import argparse
from collections import defaultdict
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

TOOL = Path(__file__).resolve().parent
CHECK = 'parts-member-collision'
VERSION = 1


def normalized(name):
    return name.replace('/', '\\').upper()


def inventory(root):
    if root is None:
        return {}
    root = Path(root).resolve()
    if not root.is_dir():
        raise ValueError(f'Parts input directory does not exist: {root}')
    # Accept either an overlay or its parts directory (also useful for a view audit).
    directory = root / 'parts' if (root / 'parts').is_dir() else root
    return {p.name.lower(): p for p in sorted(directory.iterdir())
            if p.is_file() and p.name.lower().endswith('.partsbnd.dcx')}


def identity(path):
    s = path.stat()
    return [str(path.resolve()), s.st_size, s.st_mtime_ns, s.st_ctime_ns, s.st_dev, s.st_ino]


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def read_members(paths, work):
    pwsh = shutil.which('pwsh') or str(Path(os.environ.get('LOCALAPPDATA', '')) / 'Microsoft/WindowsApps/pwsh.exe')
    request, out = work / 'request.json', work / 'members.json'
    request.write_text(json.dumps({'paths': [str(p) for p in paths]}), encoding='utf-8')
    run = subprocess.run([pwsh, '-NoProfile', '-File', str(TOOL / 'parts_member_index.ps1'),
                          '-RequestFile', str(request), '-Out', str(out)],
                         capture_output=True, text=True, encoding='utf-8', errors='replace')
    if run.returncode or not out.is_file():
        raise RuntimeError(f'Parts member reader failed: {run.stderr[-2000:]}')
    return json.loads(out.read_text(encoding='utf-8-sig'))


def conflicts(index, changed):
    groups = defaultdict(list)
    for filename, entry in sorted(index.items()):
        tier = 'low' if filename.endswith('_l.partsbnd.dcx') else 'main'
        for member in entry['members']:
            groups[tier, member['kind'], normalized(member['name'])].append(
                {'file': filename, 'path': entry['path'], **member})
    items = []
    for (tier, kind, name), members in sorted(groups.items()):
        # Only conflicts involving a changed candidate belong to this gate.
        involved = [a for a in members if a['file'] in changed and any(
            b['file'] != a['file'] and b['sha256'] != a['sha256'] for b in members)]
        if not involved:
            continue
        peers = [m for m in members if any(m['file'] != a['file'] and
                 m['sha256'] != a['sha256'] for a in involved)]
        evidence = []
        for m in involved + peers:
            if m not in evidence:
                evidence.append(m)
        evidence.sort(key=lambda m: (m['file'], m['sha256'], m.get('id', 0)))
        items.append({'level': 'FAIL', 'check': CHECK, 'object': ', '.join(sorted({m['file'] for m in involved})),
                      'tier': tier, 'kind': kind, 'name': name,
                      'message': f'{tier} {kind} 同名成员载荷不同：{name}；' +
                                 ', '.join(f"{m['file']}={m['sha256']}" for m in evidence),
                      'members': evidence})
    return items


def audit(candidate, base=None, view=None, cache=None, *, reader=read_members):
    """candidate > base > view, by external filename. No hidden operational fallback."""
    cache = Path(cache) if cache else TOOL / 'cache/parts-members'
    stats = {'cacheHits': 0, 'parsedFiles': 0, 'effectiveFiles': 0, 'changedFiles': 0}
    items = []
    try:
        candidate_files = inventory(candidate)
        base_files = inventory(base) if base and str(base) != '-' else {}
        view_files = inventory(view) if view else {}
        effective = {**view_files, **base_files, **candidate_files}
        stats['effectiveFiles'] = len(effective)
        cache.mkdir(parents=True, exist_ok=True)
        # Reader/library updates invalidate decoded indexes, not just file timestamps.
        library = TOOL.parent / 'BinderMergeTool/bin/Release/net8.0'
        parser = [VERSION] + [digest(p) for p in (TOOL / 'parts_member_index.ps1',
                  library / 'SoulsFormats.dll', library / 'oo2core_9_win64.dll')]
        loaded = {}

        def load(path):
            key = str(path.resolve())
            if key not in loaded:
                stamp = identity(path)
                target = cache / (hashlib.sha256(key.encode()).hexdigest() + '.json')
                try:
                    data = json.loads(target.read_text(encoding='utf-8'))
                    if data['identity'] != stamp or data['parser'] != parser:
                        data = {}
                except (OSError, ValueError, KeyError, TypeError):
                    data = {}
                loaded[key] = (stamp, target, data)
            return loaded[key]

        def file_sha(path):
            _, _, data = load(path)
            if 'fileSha256' not in data:
                data['fileSha256'] = digest(path)
            return data['fileSha256']

        changed = set()
        for name, path in candidate_files.items():
            previous = base_files.get(name)
            if previous is None or (identity(previous)[1] != identity(path)[1] or
                                    file_sha(previous) != file_sha(path)):
                changed.add(name)
        stats['changedFiles'] = len(changed)
        if not changed:
            return {'status': 'PASS', 'items': [], **stats}

        index, pending = {}, []
        for name, path in sorted(effective.items()):
            _, _, data = load(path)
            if isinstance(data.get('members'), list):
                stats['cacheHits'] += 1
                index[name] = {'path': str(path), 'members': data['members']}
            else:
                pending.append(path)
        if pending:
            with tempfile.TemporaryDirectory(prefix='read-', dir=cache) as td:
                records = reader(pending, Path(td))
            by_path = {str(Path(row['path']).resolve()): row for row in records}
            for path in pending:
                row = by_path.get(str(path.resolve()), {'error': 'Reader returned no entry'})
                if 'error' in row:
                    items.append({'level': 'FAIL', 'check': CHECK, 'object': str(path),
                                  'message': 'Cannot index effective parts file: ' + row['error']})
                    continue
                stamp, _, data = load(path)
                if identity(path) != stamp:
                    raise RuntimeError(f'Parts file changed while being indexed: {path}')
                data['members'] = row['members']
                index[path.name.lower()] = {'path': str(path), 'members': row['members']}
                stats['parsedFiles'] += 1
        # Persist only successful identities; failed reads are retried next time.
        for stamp, target, data in loaded.values():
            if identity(Path(stamp[0])) != stamp:
                raise RuntimeError(f'Parts file changed during audit: {stamp[0]}')
            if data:
                data.update(identity=stamp, parser=parser)
                with tempfile.NamedTemporaryFile(mode='w', encoding='utf-8', dir=cache,
                                                 suffix='.tmp', delete=False) as stream:
                    json.dump(data, stream, ensure_ascii=False)
                    temp = Path(stream.name)
                temp.replace(target)
        items.extend(conflicts(index, changed))
    except Exception as error:
        items.append({'level': 'FAIL', 'check': CHECK, 'object': 'parts', 'message': str(error)})
    return {'status': 'FAIL' if items else 'PASS', 'items': items, **stats}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--candidate', required=True, help='overlay or parts directory')
    p.add_argument('--base', default='-', help='explicit base; - audits all candidate files')
    p.add_argument('--parts-view', help='additional effective peers below candidate/base')
    p.add_argument('--cache', help='persistent index directory (default: PortKit/cache/parts-members)')
    p.add_argument('--out', required=True)
    a = p.parse_args()
    result = audit(a.candidate, a.base, a.parts_view, a.cache)
    out = Path(a.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding='utf-8')
    print(f"{result['status']}|{CHECK}|conflicts={len(result['items'])}|parsed={result['parsedFiles']}|cacheHits={result['cacheHits']}")
    return int(result['status'] == 'FAIL')


if __name__ == '__main__':
    raise SystemExit(main())
