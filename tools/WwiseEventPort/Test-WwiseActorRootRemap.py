"""Check actor-root preimage and declaration guards using an actual passing receipt."""
import argparse
import copy
import importlib.util
import json
from pathlib import Path

TOOL = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location('wwise_actor_root_remap', TOOL / 'Remap-WwiseActorRoot.py')
module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module)


def run(config_path, proof_path, work_path):
    config = json.loads(Path(config_path).read_bytes())
    proof = json.loads(Path(proof_path).read_bytes())
    work = Path(work_path).resolve()
    if work.exists():
        raise ValueError('Guard work must be fresh')
    if not (proof['status'] == 'PASS' and proof['inputSha256'] == config['inputSha256']
            and proof['reserveRequestIdentity'] and module.file_hash(proof['output']) == proof['outputSha256']):
        raise ValueError('Matching positive actual-input receipt required')
    cases = [
        ('stale-input', {'inputSha256': '0' * 64}, 'INPUT_PIN_CHANGED'),
        ('stale-reserve-receipt', {'allocationReportSha256': '0' * 64}, 'RESERVE_RECEIPT_PIN_CHANGED'),
        ('duplicated-consumer', {'consumerIds': config['consumerIds'] * 2}, 'CONSUMER_IDENTITIES'),
        ('incomplete-declared-consumers', {'consumerIds': config['consumerIds'] + [163272408]}, 'RESERVE_CONSUMERS'),
        ('unknown-config-field', {'undeclared': True}, 'CONFIG_FIELDS'),
    ]
    if config.get('parentId'):
        cases.append(('undeclared-nested-parent', {'parentId': 0}, 'RESERVE_PARENT_CHILD'))
    if config.get('nodeKind') == 'Attenuation':
        cases.append(('attenuation-with-parent', {'parentId': 1}, 'NODE_KIND_OR_PARENT'))
    work.mkdir(parents=True)
    results = []
    for name, change, expected in cases:
        altered = copy.deepcopy(config); altered.update(change); altered['work'] = str(work / name)
        try:
            module.run(altered)
        except ValueError as error:
            if str(error) != 'ACTOR_ROOT_REMAP_' + expected:
                raise
            results.append({'case': name, 'status': 'REJECTED', 'reason': expected})
        else:
            raise ValueError('Guard accepted ' + name)
    module.save(work / 'verification.json', {'status': 'PASS', 'positiveProof': str(Path(proof_path).resolve()),
                                          'sourceAndOutputPinsUnchanged': True, 'guards': results})
    print(json.dumps({'status': 'PASS', 'guards': len(results)}))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-config', required=True)
    parser.add_argument('--positive-report', required=True)
    parser.add_argument('--work', required=True)
    args = parser.parse_args()
    run(args.source_config, args.positive_report, args.work)
