"""Check the Golden Seed PARAM and text outputs against their original inputs."""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path

def load(path: Path):
    return json.loads(path.read_text(encoding='utf-8-sig'))

def sha(path: Path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def save(path: Path, data):
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')

def finalize(args):
    work, content = args.work.resolve(), args.content.resolve()
    ids = load(work/'golden-seed-ids.json')
    reservation = load(work/'reservation-report.json')
    audit = load(work/'param-audit.json')
    texts = load(work/'resources-after.json')
    if reservation['status'] != 'PASS' or not reservation['committed'] or len(reservation['results']) != 8:
        raise ValueError('Formal Goods/six FMG/icon reservation is not complete')
    if audit['auditErrors'] or not audit['containerMetadataIdentical'] or audit['unchangedMemberCount'] != audit['beforeMemberCount']-1:
        raise ValueError('Regulation changed outside the one Goods member')
    changes = audit['paramDifferences']
    if len(changes) != 1 or changes[0]['paramType'] != 'EQUIP_PARAM_GOODS_ST':
        raise ValueError('Only the reserved Goods row may differ')
    rows = changes[0]['rows']
    if len(rows) != 1 or rows[0]['rowId'] != ids['goodsId'] or rows[0]['change'] != 'added':
        raise ValueError('Existing PARAM rows or their fields changed')
    if sha(work/'regulation-before.bin') != audit['beforeSha256'] or sha(work/'regulation.bin') != audit['afterSha256']:
        raise ValueError('The preserved regulation audit inputs changed')
    if texts['status'] != 'PASS' or texts['semanticAudit']['status'] != 'PASS' or not texts['semanticAudit']['existingEntriesUnchanged']:
        raise ValueError('Prior text entries are not preserved')
    for member in texts['members']:
        expected = ids['userName'] if 'GoodsName' in member['memberName'] else ids['userDescription']
        if member['entries'] != [dict(id=ids['goodsId'], text=expected)]:
            raise ValueError('Item text did not survive serialization')
    overlays=[]
    for item in ids['overlayFiles']:
        actual = content/'delta'/item['path']
        output = work/item['path']
        if sha(actual) != item['sha256'] or sha(output) != item['sha256']:
            raise ValueError('Content/Work seed overlay hash changed: '+item['path'])
        overlays.append(dict(physicalPath=item['path'], output=str(output), outputSha256=item['sha256'],
                             contentPath=str(actual)))
    save(work/'seed-audit.json', dict(status='PASS', files=overlays))
    print('GOLDEN_SEED_AUDIT_PASS')

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--content', type=Path, required=True)
    finalize(parser.parse_args())
