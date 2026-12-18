"""Weapon-port pipeline: one batch.json, one command per stage.

    py -3 -X utf8 tools/EldenNR-PortKit/weaponport/wp.py <work> all | from:<stage> | <stage>[,<stage>...]

batch.json:
    {"prefix": "Example", "base": "base", "sourceRoot": "source", "pool": 15600000,
     "weapons": [{"source": 18510000, "name": "花蕾刀", "donor": 18080000, "target": null}, ...]}
`target` defaults to the source ID; set it only when Reserve reports the source ID taken.
Stages run in the order below; `all` skips stages whose marker output already exists.
"""
from __future__ import annotations

import json
import os
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

# Resolve the batch source before any stage imports core. Existing batches retain the ERR default.
if len(sys.argv) > 1:
    _work = Path(sys.argv[1]).resolve()
    _batch_path = _work / 'batch.json'
    if _batch_path.is_file():
        _source_root = json.loads(_batch_path.read_text(encoding='utf-8-sig')).get('sourceRoot')
        if _source_root:
            _source_path = Path(_source_root).expanduser()
            if not _source_path.is_absolute():
                _source_path = _work / _source_path
            os.environ['WEAPONPORT_SOURCE_ROOT'] = str(_source_path.resolve())


from core import Batch  # noqa: E402
import actions  # noqa: E402
import assemble  # noqa: E402
import audio  # noqa: E402
import fxr  # noqa: E402
import init_survey  # noqa: E402
import models  # noqa: E402
import native  # noqa: E402
import params as params_stage  # noqa: E402
import physical as physical_stage  # noqa: E402
import plan as plan_stage  # noqa: E402
import reserve as reserve_stage  # noqa: E402
import runtime  # noqa: E402
import text  # noqa: E402

STAGES = [
    ('init', init_survey.init, 'design-sheet.md'),
    ('survey', init_survey.survey, 'events.json'),
    ('physical', physical_stage.physical, 'actions/conversion-plan.json'),
    ('reserve', reserve_stage.reserve, 'reserve-report.json'),
    ('plan', plan_stage.plan, 'design.json'),
    ('params', params_stage.params, 'param-rows.json'),
    ('fxr', fxr.fxr, 'fxr/converted.json'),
    ('actions', actions.actions, 'actions/headers.json'),
    ('models', models.models, 'models/files.json'),
    ('audio', audio.audio, 'audio/batch.json'),
    ('runtime', runtime.runtime, 'runtime/hks-spec.json'),
    ('text', text.text, 'text-ops.json'),
    ('native', native.native, 'native/plan.json'),
    ('assemble', assemble.assemble, 'prepare-request.json'),
]


def main():
    if len(sys.argv) != 3 or sys.argv[1] in ('-h','--help'):
        print(__doc__, 'Stages:', ', '.join(x[0] for x in STAGES))
        return 0 if sys.argv[1:] in (['--help'], ['-h']) else 2
    work, which = Path(sys.argv[1]), sys.argv[2]
    if not (work / 'source-base.json').exists():
        init_survey.freeze(work.resolve())
    b = Batch(work)
    names = [s[0] for s in STAGES] if which in ('all', 'from') else which.split(',')
    if which.startswith('from:'):
        first = [s[0] for s in STAGES].index(which[5:])
        names = [s[0] for s in STAGES][first:]
    unknown = set(names) - {s[0] for s in STAGES}
    if unknown:
        raise SystemExit(f'Unknown stages: {sorted(unknown)}')
    newest = 0.0
    for name, fn, marker in STAGES:
        if name not in names:
            continue
        m = b.work / marker
        # `all` skips a stage whose marker is newer than every earlier stage's marker (stale ones rerun)
        if which == 'all' and m.exists() and m.stat().st_mtime >= newest:
            newest = m.stat().st_mtime
            print(f'== {name}: 已完成，跳过')
            continue
        t = time.time()
        print(f'== {name}', flush=True)
        fn(b)
        newest = max(newest, m.stat().st_mtime if m.exists() else time.time())
        print(f'== {name} 完成 {time.time() - t:.0f}s', flush=True)


if __name__ == '__main__':
    sys.exit(main())
