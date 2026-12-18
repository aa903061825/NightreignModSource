"""Actual-input regression for the pinned 7aaa derived extension profile."""
import argparse, copy, json
from pathlib import Path
import extend_affinity as adapter

def run(source, prior, plan, work, report):
    work.mkdir(parents=True, exist_ok=False)
    raw = source.read_bytes()
    evidence = adapter.read(prior)
    changes = adapter.read(plan)
    outcomes = []
    def case(name, mutate, expected):
        folder = work / name
        folder.mkdir()
        data, old, delta = bytearray(raw), copy.deepcopy(evidence), copy.deepcopy(changes)
        mutate(data, old, delta)
        src, prev, change = folder/'source.dll', folder/'prior.json', folder/'plan.json'
        src.write_bytes(data)
        prev.write_text(json.dumps(old), encoding='utf-8')
        change.write_text(json.dumps(delta), encoding='utf-8')
        output = folder/'output.dll'
        try:
            result = adapter.build(src, None, None, change, output, folder/'build.json', prev)
        except (ValueError, KeyError) as error:
            assert expected == 'REJECT', (name, str(error))
            assert not output.exists(), name
            outcomes.append({'case': name, 'status': 'REJECTED', 'reason': str(error)})
        else:
            assert expected == 'PASS', name
            outcomes.append({'case': name, 'status': 'PASS', 'sha256': result['outputSha256']})
    case('valid-profile', lambda b,e,p: None, 'PASS')
    case('unsupported-image', lambda b,e,p: b.__setitem__(-1, b[-1]^1), 'REJECT')
    case('stale-evidence-digest', lambda b,e,p: e.__setitem__('outputSha256', '0'*64), 'REJECT')
    case('wrong-live-table', lambda b,e,p: e['newTables']['carrier'].__setitem__('rva', 0x46010), 'REJECT')
    case('invented-table-data', lambda b,e,p: e['carrierRules'][0].__setitem__('table', -100), 'REJECT')
    case('invalid-prior-field', lambda b,e,p: e['changes'][0].__setitem__('offset', e['changes'][0]['offset']+1), 'REJECT')
    case('invented-prior-preimage', lambda b,e,p: e['changes'][0].__setitem__('before', e['changes'][0]['before']+1), 'REJECT')
    case('stale-plan-source', lambda b,e,p: p.__setitem__('sourceSha256', '0'*64), 'REJECT')
    case('stale-update', lambda b,e,p: p['updates'][0]['before'].__setitem__('table', -100), 'REJECT')
    case('occupied-addition', lambda b,e,p: p['additions'][0].__setitem__('id', e['carrierRules'][0]['id']), 'REJECT')
    case('foreign-root', lambda b,e,p: p['additions'][0].__setitem__('weapon', -100), 'REJECT')
    case('changed-existing-profile', lambda b,e,p: p['updates'][0]['after'].__setitem__('profile', 13), 'REJECT')
    case('injected-special-route', lambda b,e,p: p['updates'][0]['after'].__setitem__('special', True), 'REJECT')
    case('stale-exclusion', lambda b,e,p: p['exclusions'][0].__setitem__('before', 1), 'REJECT')
    for name, output, proof in [('missing-prior', work/'missing.dll', None), ('in-place', source, prior), ('existing-output', work/'valid-profile/output.dll', prior)]:
        try:
            adapter.build(source,None,None,plan,output,work/(name+'.json'),proof)
        except ValueError as error:
            outcomes.append({'case': name, 'status': 'REJECTED', 'reason': str(error)})
        else:
            raise AssertionError(name)
    assert source.read_bytes() == raw
    result = {'status':'PASS','sourceSha256':adapter.sha(raw),'cases':outcomes,'gameplayAccepted':False}
    report.write_text(json.dumps(result, indent=2)+'\n', encoding='utf-8')
    print(json.dumps({'status':'PASS','cases':len(outcomes)}))

if __name__ == '__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for key in ['source','prior','plan','work','report']: p.add_argument('--'+key,type=Path,required=True)
    a=p.parse_args();run(a.source,a.prior,a.plan,a.work,a.report)
