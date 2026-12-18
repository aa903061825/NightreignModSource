import hashlib, json, sys
from pathlib import Path
W = Path(__file__).resolve().parent.parent
H = W / 'hefty'
POOL = 16400000
SFX = 'sfx/sfxbnd_commoneffects_dlc01.ffxbnd.dcx'
load = lambda p: json.loads(Path(p).read_text('utf-8-sig'))
sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest()

changes=[]
def change(oid, kind, path, spec, purpose):
    changes.append(dict(id=oid,kind=kind,path=path,spec=spec,purpose=purpose))

# ---- parameters
rows = load(H / 'rows.json') + load(H / 'drop-rows.json') + load(H / 'shop-rows.json')
change('parameters', 'PARAM_ROWS', 'regulation.bin', dict(rows=rows), 'Hefty pot goods, virtual weapons, bullet/attack/status chains L1-L3, drops, rare merchant rows')
# ---- text and icons
for x in load(H / 'assets/text-ops.json'):
    change(x['id'], x['kind'], x['path'], x['spec'], 'Goods text and item icons')
def member(oid, path, name, mid, payload, flags=2, extra=None, reserved=True, label='private resource'):
    spec = dict(memberId=mid, memberName=name, memberFlags=flags, requireExactId=True, beforeSha256=None, acceptedSha256=sha(payload), payload=str(payload))
    spec.update(extra or {})
    change(oid, 'BINDER_MEMBER', path, spec, 'Private member ' + name.replace('\\', '/').split('/')[-1])


for x in load(H / 'assets/knowledge/knowledge-members.json'):
    q = x['quality']
    hdr, dat = f'menu/00_solo_{q}.tpfbhd', f'menu/00_solo_{q}.tpfbdt'
    for part, path in (('header', hdr), ('data', dat)):
        member(f'knowledge-{q}-{x["iconId"]}-{part}', path, x['name'], POOL // 100 + x['iconId'], x['payload'], 2,
               dict(bxfPair=dict(outputPart=part, header=hdr, data=dat), requireExactId=False, preserveMemberOrder=True), reserved=False)

# ---- NR-format copies of every ER-format FXR the pots reach, with their type-2001 children (hefty/fxrconv.py)
m = POOL // 1000
for ix, x in enumerate(load(H / 'fxr/work/fxr/converted.json')):
    new = x['targetId']
    fxname = f'f{new:09d}.fxr'
    resname = fxname.replace('.fxr', '.ffxreslist')
    full = x['member']['FullName'].replace(x['member']['Name'], fxname)
    rfull = x['resourceMember']['FullName'].replace(x['resourceMember']['Name'], resname)
    member('fxr-' + str(new), SFX, full, m + ix, x['converted'], x['member']['Flags'], label=f'fxr {x["id"]}')
    member('reslist-' + str(new), SFX, rfull, 400000 + m + ix, x['resConverted'], x['resourceMember']['Flags'], label=f'reslist {x["id"]}')
# mist-only cuts of NR's small-pot burst FXRs on the hefty cloud bullets (hefty/mist.py); members after fxrconv's
for x in load(H / 'fxr/mist/built.json'):
    new, ix = x['targetId'], x['targetId'] - POOL - 10000
    fxname, resname = f'f{new:09d}.fxr', f'f{new:09d}.ffxreslist'
    member('fxr-' + str(new), SFX, x['member']['FullName'].replace(x['member']['Name'], fxname), m + ix, x['out'], x['member']['Flags'],
           label=f'mist {x["sourceId"]}')
    member('reslist-' + str(new), SFX, x['resourceMember']['FullName'].replace(x['resourceMember']['Name'], resname), 400000 + m + ix,
           x['resOut'], x['resourceMember']['Flags'], label=f'mist reslist {x["sourceId"]}')
# the pot models those FXRs show, rebuilt on NR effect layouts under private numbers (hefty/fxrconv.py); ffxbnd member
# IDs are typed by range (flver 2xxxxx)
for ix, x in enumerate(load(H / 'fxr/private-models.json')):
    member('model-' + x['target'], SFX, x['member']['FullName'].replace(x['member']['Name'], x['target']), 200000 + m + ix,
           x['payload'], x['member']['Flags'], label='model ' + x['target'])
# ---- sounds the FXRs name but NR's banks lack (hefty/audio.py, weaponport audio closure)
audio = load(H / 'audio/batch.json')
if audio['objects']:
    change('audio', 'WWISE_OBJECTS', 'sd/cs_main.bnk', audio, 'Original ER Play/Stop closure with private playback and external streaming media')
for x in load(H / 'audio/files.json'):
    i = int(Path(x['path']).stem)
    change('private-' + str(i), 'PRIVATE_FILE', x['relative'],
           dict(privateOwner=True, beforeSha256=None, acceptedSha256=x['sha256'], payload=x['path']), 'Streamed WEM')

(H / 'effects.json').write_text(json.dumps(changes,ensure_ascii=False,indent=2),encoding='utf-8')
