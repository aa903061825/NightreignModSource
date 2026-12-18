"""Shared batch configuration and input helpers."""
from __future__ import annotations

import hashlib
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

P = Path(__file__).resolve().parents[3]
PORTKIT = P / 'tools/EldenNR-PortKit'
CACHE = PORTKIT / 'cache/weaponport'
ERR = Path(os.environ.get('WEAPONPORT_SOURCE_ROOT') or P / 'inputs/err')
ER = Path(os.environ.get('ER_GAME') or P / 'inputs/er')
BINDER = P / 'tools/BinderMergeTool/bin/Release/net8.0/BinderMergeTool.exe'
GRAPH = P / 'tools/HavokGraphMergeTool/bin/Release/net8.0/HavokGraphMergeTool.exe'
INSPECT = P / 'tools/InspectParamRows/bin/Release/net8.0/InspectParamRows.exe'
FMG_INVENTORY = P / 'tools/FmgRowInventory/bin/Release/net8.0/FmgRowInventory.exe'
TAE_MERGE = P / 'tools/TaeMergeTool/bin/Release/net8.0/TaeMergeTool.exe'
PARAMDEX = P / 'tools/WitchyBND-3.0.1.0/Assets/Paramdex'
# TAE events whose first int is an FXR file ID: 96 SpawnOneShotFFX, 118 SpawnFFX_Blade (swing light)
FX_EVENTS = (96, 118)

os.environ['PYTHONIOENCODING'] = 'utf-8'
if str(PORTKIT) not in sys.path:
    sys.path.insert(0, str(PORTKIT))


def load(path):
    return json.loads(Path(path).read_text('utf-8-sig'))


def save(path, data):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, ensure_ascii=False, indent=1), encoding='utf-8')
    return path


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def hard_link(src, dst):
    """os.link, but copy when NTFS refuses because the file already has 1024 names (shared models)."""
    try:
        os.link(src, dst)
    except OSError as error:
        if getattr(error, 'winerror', None) != 1142:
            raise
        shutil.copy2(src, dst)


def link(src, dst):
    """Hard-link an unchanged input; never copy large game files (unless NTFS refuses another link)."""
    dst = Path(dst)
    dst.parent.mkdir(parents=True, exist_ok=True)
    # an earlier run's link to another input is replaced (a spliced clip kept the plain NR clip, )
    if dst.exists() and not os.path.samefile(src, dst):
        dst.unlink()
    if not dst.exists():
        hard_link(src, dst)
    return dst


class Batch:
    def __init__(self, work):
        self.work = Path(work).resolve()
        self.cfg = load(self.work / 'batch.json')
        self.task = self.cfg.get('taskId') or self.work.name
        frozen = self.work / 'source-base.json'
        if not frozen.exists():
            raise SystemExit('先运行 init：缺少 source-base.json（冻结基底）')
        self.base = Path(load(frozen)['currentCandidate']['path'])
        self.layers = self._layers()
        self.weapons = self.cfg['weapons']
        self.prefix = self.cfg['prefix']

    # -- frozen base -------------------------------------------------------------------------------------------
    def _layers(self):
        roots = self.cfg.get('layers')
        if roots is None:
            roots = [self.base / 'overlay' if (self.base / 'overlay').is_dir() else self.base]
        result = [(self.work / x).resolve() for x in roots]
        if not result or any(not x.is_dir() for x in result):
            raise ValueError('layers must list existing overlay directories from lowest to highest priority')
        return result

    def effective(self, rel):
        return next((r / rel for r in reversed(self.layers) if (r / rel).is_file()), None)

    # -- running tools -----------------------------------------------------------------------------------------
    def run(self, args, label, check=True):
        if str(args[0]) == 'py':
            args = [sys.executable] + [x for x in args[1:] if x != '-3']
        log = self.work / 'logs' / (label + '.log')
        log.parent.mkdir(parents=True, exist_ok=True)
        # streamed to the file, not a pipe: a failure can emit large JSON documents as an
        # ANSI-wrapped error record (3.7 GB, melee-a ), which held in memory starved the machine's commit charge
        env = dict(os.environ, NO_COLOR='1', TERM='dumb')
        with open(log, 'wb') as out:
            r = subprocess.run([str(x) for x in args], cwd=P, stdout=out, stderr=subprocess.STDOUT, env=env)
        size = log.stat().st_size
        with open(log, 'rb') as f:
            head = f.read(1 << 20) if size > 64 << 20 else b''
            f.seek(max(0, size - (1 << 20)))
            end = f.read()
        if head:
            log.write_bytes(head + f'\n... {size} bytes cut ...\n'.encode() + end)
        tail = end.decode('utf-8', 'replace')[-600:]
        print(f'[{label}] exit {r.returncode}' + ('' if not r.returncode else '\n' + tail), flush=True)
        if check and r.returncode:
            raise RuntimeError(f'{label} 失败，日志 {log}')
        return r

    def portkit(self, *args, label):
        return self.run(['py', '-3', '-X', 'utf8', PORTKIT / 'portkit.py', *args], label)

    def query(self, label, game, regulation, table, ids='*'):
        """label: err|er|nr. Source dumps are cached project-wide by regulation hash; NR dumps per batch."""
        if label == 'nr':
            # an ID-list query has its own file: one under the full table's name hid every other row
            dest = self.work / 'query' / (f'nr-{table}.json' if ids == '*' else f'nr-{table}-{ids_key(ids)}.json')
        else:
            dest = CACHE / 'query' / f'{label}-{file_key(regulation)}-{table}-{ids_key(ids)}.json'
        if not dest.exists():
            dest.parent.mkdir(parents=True, exist_ok=True)
            self.run([INSPECT, game, regulation, PARAMDEX / game.upper() / 'Defs', table, ids, dest], f'query/{label}-{table}')
        return dest

    def table_rows(self, label, table, ids='*'):
        """Every row in file order; ItemTableParam and other selector tables repeat row IDs."""
        game, reg = {'err': ('er', ERR / 'regulation.bin'), 'er': ('er', ER / 'regulation.bin'),
                     'nr': ('nr', self.effective('regulation.bin'))}[label]
        return list(rows(self.query(label, game, reg, table, ids)))

    def table(self, label, table, ids='*'):
        return {r['id']: r for r in self.table_rows(label, table, ids)}


def rows(path):
    import ijson
    with Path(path).open('rb') as f:
        for r in ijson.items(f, 'rows.item'):
            yield dict(id=r['id'], name=r.get('name'),
                       cells={c['internalName']: float(c['value']) if type(c['value']).__name__ == 'Decimal' else c['value']
                              for c in r['cells']})


def file_key(path):
    st = Path(path).stat()
    return hashlib.sha256(f'{Path(path).resolve()}|{st.st_size}|{st.st_mtime_ns}'.encode()).hexdigest()[:12]


def ids_key(ids):
    return 'all' if ids == '*' else hashlib.sha256(str(ids).encode()).hexdigest()[:10]
