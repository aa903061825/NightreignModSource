"""Separate native wall detachment from passive/action cancellation in two HKS owners."""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
from lupa.lua51 import LuaRuntime

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('wylder_existing_hks', HERE/'Build-Hks.py')
existing = importlib.util.module_from_spec(spec)
spec.loader.exec_module(existing)
OWNERS = ('FookShotMove_onUpdate', 'AirFookShotMove_onUpdate')

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--source', required=True, type=Path)
    ap.add_argument('--output-directory', required=True, type=Path)
    ap.add_argument('--parser', required=True, type=Path)
    a = ap.parse_args()
    assert not a.output_directory.exists(), 'Use a fresh isolated output directory'
    a.output_directory.mkdir(parents=True)
    parser = existing.load_parser(a.parser)
    text = a.source.read_bytes().decode('utf-8-sig')
    before = {name: existing.only(parser, text, name) for name in OWNERS}
    tokens = parser.lex_hks(text)
    for name, expected in (('IsFookshotBreak', 411), ('GetSpEffectID', 1116)):
        values = [tokens[i+2].value for i,t in enumerate(tokens[:-2]) if t.value == name and tokens[i+1].value == '=']
        assert values == [str(expected)], ('native query binding changed', name, values)
    functions = []
    for name, code in before.items():
        # Only the native break branch changes; preserve exact body bytes and
        # all weapon/followup changes already present in the selected base.
        anchor = 'if env(GetSpEffectID, 700530) == TRUE and env(IsFookshotBreak) == TRUE then'
        assert code.count(anchor) == 1
        start = code.index(anchor)
        command = code.index('if nr_wall_pull then env(9905) end', start)
        event = code.index('ExecEventAllBody("W_FookShotMoveBreak")', start)
        assert command < event
        after = code[:command]+code[command:].replace('if nr_wall_pull then env(9905) end', 'if nr_wall_pull then env(9905, 700530) end', 1)
        assert after.count('if nr_wall_pull then env(9905) end') == 1
        after = after.replace('if nr_wall_pull then env(9905) end', 'if nr_wall_pull then env(9905, 0) end', 1)
        functions.append({'name': name, 'before': code, 'after': after})
    lua = LuaRuntime(unpack_returned_tuples=True)
    lua.execute('''
      TRUE=1 FALSE=0; IsAnimEnd=12 GetSpEffectID=13 IsFookshotBreak=14 IsTruelyLanding=16
      HAND_RIGHT=0 HAND_RIGHT_BOTH=1 HAND_LEFT_BOTH=2 c_Style=0
      function env(q,a)
        if q==9904 then return wall end
        if q==9905 then
          if a==700530 then releases=releases+1 else assert(a==0);cancels=cancels+1 end
          wall=0;return 0
        end
        if q==GetSpEffectID and a==700530 then return breakFlag end
        if q==IsFookshotBreak then return breakFlag end
        if q==IsAnimEnd then return 1 end
        return 0
      end
      function GetVariable(...) return 0 end
      function SetVariable(...) end
      function GetEquipType(...) return 0 end
      function act(...) end
      function WylderFiaCanFollowup(...) return 0 end
      function SetSkillGeneratorTransitionIndex(...) end
      function ExecEventAllBody(e) event=e end
      function AttackCommonFunction(...) return passive end
      FookShotCommonFunction=AttackCommonFunction
    ''')
    checks = []
    for row in functions:
        lua.execute(row['after'])
        for wall, passive, brk in ((1,0,1), (1,1,0), (1,0,0), (0,0,1), (0,0,0)):
            lua.execute(f'wall={wall}; passive={passive}; breakFlag={brk}; event=""; cancels=0; releases=0; {row["name"]}()')
            g = lua.globals()
            assert g.releases == (1 if wall and brk else 0)
            assert g.cancels == (1 if wall and passive and not brk else 0)
            assert g.event == ('W_FookShotMoveBreak' if brk else ('W_Idle' if not wall else ''))
            checks.append({'owner': row['name'], 'wall': wall, 'passive': passive, 'nativeBreak': brk})
    output = a.output_directory/'c0000.hks'
    result = existing.write_functions(parser, functions, a.source, output)
    reopened = output.read_bytes().decode('utf-8-sig')
    for row in functions:
        assert existing.only(parser, reopened, row['name']) == row['after']
    def masked(value):
        for d in sorted((d for d in existing.declarations(parser,value) if d['name'] in OWNERS),key=lambda d:d['start'],reverse=True):
            value=value[:d['start']]+'-- OWNED '+d['name']+value[d['end']:]
        return value
    assert masked(text) == masked(reopened)
    digest = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
    report = {'status': 'PASS', 'source': str(a.source.resolve()), 'sourceSha256': digest(a.source),
              'outputSha256': digest(output), 'owners': list(OWNERS), 'unownedBytesPreserved': True,
              'lua51Checks': checks, 'semanticAdapter': result, 'gameplayAccepted': False}
    (a.output_directory/'hks-build.json').write_text(json.dumps(report, ensure_ascii=False, indent=2)+'\n',encoding='utf-8')
    (a.output_directory/'hks-functions.json').write_text(json.dumps(functions, ensure_ascii=False, indent=2)+'\n',encoding='utf-8')
    print('NATIVE_DETACH_HKS_PASS', len(checks), digest(output))

if __name__ == '__main__':
    main()
