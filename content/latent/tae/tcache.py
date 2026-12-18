import json, os
from pathlib import Path
T = Path(os.environ.get('RL_TCACHE_DIR', Path(__file__).resolve().parents[1] / 'tae'))
def load():

    d = json.load(open(T / 'all-tae.json', encoding='utf-8'))
    out = {'src': d['source'], 'docs': {}}
    for doc in d['documents']:
        anims = {}
        for a in doc['animations']:
            mh = a['miniHeader']
            anims[a['id']] = {'type': mh['type'], 'imp': mh.get('importFromAnimID'), 'hkx': mh.get('importHKXSourceAnimID'),
                              'ev': [(e['type'], round(e['start'], 4), round(e['end'], 4), e['rawHex']) for e in a.get('events', [])]}
        out['docs'][doc['member']] = anims

    return out
