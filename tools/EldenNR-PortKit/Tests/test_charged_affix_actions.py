"""Exercise the real TAE gate with an explicit candidate/profile fixture."""
import argparse
import copy
import json
import pathlib
import subprocess


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--candidate', required=True)
    p.add_argument('--profile', required=True)
    p.add_argument('--out', required=True)
    a = p.parse_args()
    tool = pathlib.Path(__file__).resolve().parents[1] / 'charged_affix_actions.ps1'
    profile = json.loads(pathlib.Path(a.profile).read_text(encoding='utf-8-sig'))
    profile['checks'] = profile['checks'][:1]
    out = pathlib.Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    cases = []

    def run(name, data, expected):
        src, report = out / (name + '.json'), out / (name + '-report.json')
        src.write_text(json.dumps(data), encoding='utf-8')
        r = subprocess.run(['pwsh', '-NoProfile', '-File', str(tool),
                            '-CandidateRoot', str(pathlib.Path(a.candidate).resolve()),
                            '-ProfilePath', str(src.resolve()), '-ReportPath', str(report.resolve())],
                           capture_output=True, text=True)
        result = json.loads(report.read_text(encoding='utf-8-sig'))
        assert result['status'] == expected, (name, r.stdout, r.stderr, result)
        assert (r.returncode == 0) == (expected == 'PASS'), name
        cases.append({'case': name, 'status': 'PASS', 'gateStatus': result['status']})

    run('valid', profile, 'PASS')
    wrong = copy.deepcopy(profile)
    wrong['checks'][0]['events'][0]['startBits'] += 1
    run('wrong-timing', wrong, 'FAIL')
    missing = copy.deepcopy(profile)
    missing['checks'][0]['events'].pop()
    run('wrong-multiplicity', missing, 'FAIL')
    duplicate = copy.deepcopy(profile)
    duplicate['checks'].append(copy.deepcopy(duplicate['checks'][0]))
    run('duplicate-action', duplicate, 'FAIL')
    bad = copy.deepcopy(profile)
    bad['checks'][0]['events'][0]['parametersHex'] = '00'
    run('malformed-payload', bad, 'FAIL')
    empty = copy.deepcopy(profile)
    empty['checks'][0]['events'] = []
    run('empty-contract', empty, 'FAIL')
    (out / 'result.json').write_text(json.dumps({'status': 'PASS', 'cases': cases}, indent=2), encoding='utf-8')
    print(f'PASS|charged-affix-tests|cases={len(cases)}')


if __name__ == '__main__':
    main()
