"""Read local UXM archive metadata and cache extracted members."""
from __future__ import annotations

import re
import subprocess
import os
from pathlib import Path

from core import CACHE, ER, P, save

EXTRACT = P / 'tools/SelectiveBhdExtract/bin/Release/net8.0/SelectiveBhdExtract.exe'
NR = Path(os.environ.get('NR_GAME') or P / 'inputs/nr')
GAMES = {
    # game: (root, key dictionary in ArchiveKeys.cs, key-file prefix, archives in lookup order)
    'er': (ER, 'EldenRingKeys', '', ['Data0', 'Data1', 'Data2', 'Data3', 'DLC', 'sd/sd', 'sd/sd_dlc02']),
    'nr': (NR, 'EldenRingNightreignKeys', 'nr-', ['Data0', 'Data1', 'Data2', 'Data3', 'sd/sd']),
}


def key_file(game, archive):
    _, _, prefix, _ = GAMES[game]
    return CACHE / 'keys' / (prefix + archive.replace('/', '-') + '.pem')


def keys(game='er'):
    _, dictionary, _, archives = GAMES[game]
    if all(key_file(game, a).exists() for a in archives):
        return
    missing = [str(key_file(game, a)) for a in archives if not key_file(game, a).is_file()]
    raise FileNotFoundError('Supply local PEM files: ' + ', '.join(missing))


def dictionary():
    path = CACHE / 'keys/EldenRingDictionary.txt'
    if not path.exists():
        raise FileNotFoundError(path)
    archive, index = None, {}
    for line in path.read_text('utf-8', 'replace').splitlines():
        if line.startswith('#'):
            archive = {'data0': 'Data0', 'data1': 'Data1', 'data2': 'Data2', 'data3': 'Data3', 'dlc': 'DLC',
                       'sd': 'sd/sd', 'sd_dlc02': 'sd/sd_dlc02'}.get(line[1:].strip().lower())
        elif line.strip() and archive:
            index.setdefault(line.strip().lower(), []).append(archive)
    return index


def original(game, path):
    """'/chr/c0000_a9x.anibnd.dcx' -> cached extracted file of the vanilla game, None when no archive holds it."""
    root, _, _, archives = GAMES[game]
    path = '/' + path.lstrip('/')
    out_root = CACHE / (game + '-original')
    out = out_root / path.lstrip('/')
    if out.exists():
        return out
    keys(game)
    if game == 'er':
        listed = dictionary().get(path.lower())
        if not listed:
            return None
        # The dictionary is a name list per archive, not a placement map: try the likely archive first.
        first = ['DLC'] if 'dlc' in path.lower() else ['sd/sd_dlc02', 'sd/sd'] if path.lower().startswith('/sd/') else ['Data3']
        # then every other archive: the list can be stale (ER c0000_dlc01.anibnd is listed for data0/DLC but sits
        # elsewhere; melee-b  lost a241 jump attacks to it)
        order = [a for a in first + archives if a in listed] + [a for a in archives if a not in listed]
    else:
        order = [a for a in archives if key_file(game, a).exists()]
    log = out_root / 'logs' / (path.strip('/').replace('/', '_') + '.log')
    log.parent.mkdir(parents=True, exist_ok=True)
    absent = True
    for archive in dict.fromkeys(order):
        r = subprocess.run([str(x) for x in [EXTRACT, root / (archive + '.bhd'), root / (archive + '.bdt'),
                                             key_file(game, archive), out_root, path]],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        with log.open('ab') as f:
            f.write(f'== {archive} exit {r.returncode}\n'.encode() + r.stdout)
        if not r.returncode and out.exists():
            return out
        absent = absent and b'Path hash not found' in r.stdout
    if absent:
        return None  # the ER dictionary lists names that no archive actually holds (e.g. c0000_dlc01)
    raise RuntimeError(f'解包 {game.upper()} 原版 {path} 失败，日志 {log}')


def er_original(path):
    return original('er', path)


def er_chr_binders(prefix='/chr/c0000'):
    """Every vanilla c0000 anim binder the dictionary lists."""
    return sorted(p for p in dictionary() if p.startswith(prefix) and p.endswith('.anibnd.dcx'))


def source_file(rel):
    """ERR's loose file when ERR ships it, else vanilla ER."""
    from core import ERR
    loose = ERR / rel
    return loose if loose.is_file() else original('er', rel)
