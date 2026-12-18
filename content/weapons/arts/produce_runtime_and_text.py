"""Step 4C: Produce runtime Behavior routes (behavior-spec.json), HKS tail (hks-spec.json), and FMG text."""
import collections
import copy
import json
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/EldenNR-PortKit/weaponport"))
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/EldenNR-PortKit"))
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/HksSemanticAdapter"))

import core, portkit as pk, port_gates as pg
from hks_source import readable
import SourceFunctionPatch as sf

WORK = Path(__file__).resolve().parent
R = WORK / 'runtime'
R.mkdir(exist_ok=True)
A = WORK / 'actions'
S = WORK / 'source'

PREFIX = 'NRErrArts11'
SUFFIX = '_ErrArts11'
SHARED_GROUP = 116
DESIGN = core.load(WORK / 'design.json')
EFF = {p.relative_to(WORK/'base').as_posix(): str(p) for p in (WORK/'base').rglob('*') if p.is_file()}
LAYERS = [WORK / 'base']
VARS = core.load(WORK / 'variables.json')
ROUTE_VAR = VARS['roles']['skill']  # AddDamageIndex

ROUTE_TOOL = core.P / 'tools/EldenNR-HavokExactCmsgRouteTool/bin/Release/net8.0/EldenNR-HavokExactCmsgRouteTool.exe'
GRAPH = core.GRAPH

def eff_path(rel):
    return next((p / rel for p in reversed(LAYERS) if (p / rel).is_file()), None)

def physical_binder(group):
    rel = f'chr/c0000_a{group // 100}x.anibnd.dcx'
    return rel if eff_path(rel) else 'chr/c0000_a9x.anibnd.dcx'

# ------------------------------------------------------------------------------
# 1. Behavior CMSG Constant Routes (runtime/behavior-spec.json)
# ------------------------------------------------------------------------------
print("=== 1. BUILDING BEHAVIOR CMSG ROUTES ===")
G = core.load(WORK / 'base-cmsg-full.json')
clip_of = {(int(x['targetGroup']), int(x['targetAction'])): Path(x['path']) for x in core.load(A / 'carriers.json')}

def clip_core(c, ignored=('m_name', 'm_animationName', 'AnimationTableValue')):
    return {k: v for k, v in c['ClipSemantics'].items() if k not in ignored}

def pick_template(n, clips):
    counts = collections.Counter(c['m_name'] for c in n['Children'])
    for c in clips:
        if counts[c['m_name']] == 1:
            return c
    for c in n['Children']:
        if counts[c['m_name']] == 1 and clip_core(c) == clip_core(clips[0]):
            return c
    raise SystemExit('No unique clip template for ' + n['Name'])

# Target CMSG animIds (all OffsetType == 18):
SKILL_AIDS = {
    40000, 40001, 40005, 40006,
    40010, 40015, 40020, 40025,
    40030, 40035, 40040, 40045,
    40080, 40081, 40082, 40083, 40085, 40086, 40087, 40088,
    40280, 40281, 40282, 40283, 40285, 40286, 40287, 40288,
}

unique_names = collections.Counter(n['Name'] for n in G['Nodes'])
node_policies = []

for n in G['Nodes']:
    aid, off = n['m_animId'], n['OffsetType']
    if off != 18 or aid not in SKILL_AIDS:
        continue
    if unique_names[n['Name']] != 1:
        continue
    clips = [c for c in n['Children'] if c.get('m_animationName', '').startswith('a600_')] or \
            [c for c in n['Children'] if c.get('m_animationName')]
    if not clips:
        continue
    tmpl_clip = pick_template(n, clips)


    src_aid_lookup = (aid - 200) if 40280 <= aid <= 40288 else aid
    routes = []
    for art in DESIGN:
        taid = art['actionMap'].get(str(src_aid_lookup))
        if taid is None:
            continue
        f = clip_of[(SHARED_GROUP, int(taid))]
        h = core.sha(f)
        routes.append(dict(
            Selector=art['slot'],
            LogicalAnimation=f'a{SHARED_GROUP:03d}_{int(taid):06d}',
            PhysicalAnimation=f.stem,
            TemplateNode=n['Name'],
            TemplateClip=tmpl_clip['m_name'],
            PhysicalPath='asset:' + h,
            PhysicalSha256=h,
        ))
    if routes:
        needs_remap = any(int(r['LogicalAnimation'].split('_')[1]) != aid for r in routes)
        pol = dict(Name=n['Name'], ExpectedOffsetType=off, ExpectedAnimationId=aid, Routes=routes)
        if needs_remap:
            pol['PermitStageRemap'] = True
        node_policies.append(pol)

print(f"  Planned CMSG routes across {len(node_policies)} nodes, total {sum(len(p['Routes']) for p in node_policies)} route arms")

# Build 2-stage BehaviorRouteRecipe (retypeUnusedVariables -> constant-cmsg-routes)
steps = [
    dict(kind='retypeUnusedVariables', policy=dict(
        Schema='EldenNR.RetypeUnusedVariables.v1',
        ExpectedRegistrySha256=core.sha(pg.NRREG),
        Template='NRCurvedArtRoute',
        Variables=[ROUTE_VAR],
    )),
    dict(kind='constant', policy=dict(
        Schema='EldenNR.CmsgConstantRoutes.v1',
        ExpectedRegistrySha256=core.sha(pg.NRREG),
        ExpectedInputSha256=G['Graph']['Sha256'],
        VariableName=ROUTE_VAR,
        VariableTemplate='NRCurvedArtRoute',
        ManualTemplate='SwordArtsOneShot Selector',
        SelectorCount=len(DESIGN),
        NameSuffix=SUFFIX,
        Nodes=node_policies,
        ReuseExistingVariable=True,
    )),
]

names = []
for n in node_policies:
    names += [n['Name'], n['Name'] + SUFFIX + '_ExactRouteSwitch'] + \
             [n['Name'] + SUFFIX + '_ExactRoute_' + str(rt['Selector']) for rt in n['Routes']]
amb = set(G['DuplicateNames'])
selection = dict(Nodes=sorted(set(names) - amb), NodeGroups=sorted(set(names) & amb),
                 Variables=[ROUTE_VAR], States=[], IncomingNodes=[])
core.save(R / 'selection.json', selection)

assets = {core.sha(f): str(f) for f in (A / 'hkx').glob('*.hkx')}
current = Path(G['Graph']['Path'])
subprocess.run([str(GRAPH), 'inspect-route-contract', str(pg.NRREG), str(current),
                str(R / 'selection.json'), str(R / 'before.json')], check=True)

for idx, stage in enumerate(steps):
    p = copy.deepcopy(stage['policy'])
    p['ExpectedInputSha256'] = core.sha(current)
    for n in p.get('Nodes', []):
        for rt in n['Routes']:
            rt['PhysicalPath'] = assets[rt['PhysicalSha256']]
    pol_p, out_p = R / f'stage-{idx}.json', R / f'stage-{idx}.hkx'
    core.save(pol_p, p)
    out_p.unlink(missing_ok=True)
    if stage['kind'] == 'retypeUnusedVariables':
        subprocess.run([str(GRAPH), 'retype-unused-variables', str(pg.NRREG), str(current),
                        p['Template'], ','.join(p['Variables']), str(out_p)], check=True)
    else:
        subprocess.run([str(GRAPH), 'constant-cmsg-routes', str(pg.NRREG), str(current),
                        str(pol_p), str(out_p), str(R / f'stage-{idx}-report.json')], check=True)
    current = out_p

subprocess.run([str(GRAPH), 'inspect-route-contract', str(pg.NRREG), str(current),
                str(R / 'selection.json'), str(R / 'after.json')], check=True)

core.save(R / 'recipe.json', dict(
    schema='EldenNR.BehaviorRouteRecipe.v1', carriers=[], selection=selection,
    before=core.load(R / 'before.json'), after=core.load(R / 'after.json'), steps=steps,
))
phys_bn = physical_binder(SHARED_GROUP)
core.save(R / 'behavior-spec.json', dict(
    memberId=7000500, payload=str(R / 'recipe.json'),
    externalOwnerPaths=[phys_bn],
    stagePhysicalAssets=[dict(sha256=h, payload=p) for h, p in sorted(assets.items())],
))
print(f"  Behavior route recipe PASS! Physical binder: {phys_bn}")

# ------------------------------------------------------------------------------
# 2. HKS Source Tail (runtime/hks-spec.json) — ALL globals, ZERO top-level locals!
# ------------------------------------------------------------------------------
print("\n=== 2. BUILDING HKS SOURCE TAIL ===")
base_hks = Path(EFF['action/script/c0000.hks']).read_text('utf-8-sig')
_, base_decl = sf.parse(base_hks)
base_decl = [d for d in base_decl if d['parentFunctionId'] is None]
X = PREFIX
units, required = [], {}

def unit(kind, name, source):
    units.append(dict(kind=kind, name=name, source=source))

def capture(name):
    ds = [d for d in base_decl if d['name'] == name]
    assert ds, f'Base HKS missing function {name}'
    required[name] = base_hks[ds[-1]['start']:ds[-1]['end']]
    alias = f'{X}Original{name}'
    unit('global', alias, f'{alias} = {name}')
    return alias

# Map targetType -> slot (1..11)
slots_lua = ', '.join(f"[{a['targetType']}] = {a['slot']}" for a in DESIGN)
unit('global', X + 'ArtSlots', f'{X}ArtSlots = {{{slots_lua}}}')
unit('function', X + 'SkillOwner', f'''function {X}SkillOwner()
    return {X}ArtSlots[c_SwordArtsID] or 0
end''')

# Populate SwordArtsCategory & SwordArtPutOppositeWeapon for all 11 types + update route variable
table_inits = []
for a in DESIGN:
    t = a['targetType']
    for tname, val in sorted(a['hksTables'].items()):
        table_inits.append(f'    if {tname}[{t}] == nil then {tname}[{t}] = {{{val}}} end')
table_init_str = '\n'.join(table_inits)

rolling_types = [a['targetType'] for a in DESIGN if 'IsRollingArts' in a['hksLists']]
rolling_cond = ' or '.join(f'c_SwordArtsID == {t}' for t in rolling_types)

unit('function', X + 'RefreshRoutes', f'''function {X}RefreshRoutes()
{table_init_str}
    SetVariable("{ROUTE_VAR}", {X}SkillOwner())
    if {rolling_cond} then
        SetVariable("SwordArtsRollingCategory", 0)
    end
end''')

# Wrap NRCurvedArtGroup so GetSwordArtsRequestNew & DoesAnimExist check a116.tae!
alias = capture('NRCurvedArtGroup')
unit('function', 'NRCurvedArtGroup', f'''function NRCurvedArtGroup(arts_id)
    if {X}ArtSlots[arts_id] ~= nil then return {SHARED_GROUP} end
    return {alias}(arts_id)
end''')


WRAPPED = ['NRCurvedRouteUpdate', 'ExecEvent', 'ExecEvents', 'ExecEventSync', 'ExecEventNoReset', 'ExecEventSyncNoReset', 'ExecEventAllBody', 'ExecEventHalfBlend', 'ExecEventHalfBlendNoReset']
for name in WRAPPED:
    al = capture(name)
    if name == 'NRCurvedRouteUpdate':
        unit('function', name, f'function {name}(...)\n    local result = {al}(...)\n    {X}RefreshRoutes()\n    return result\nend')
    else:
        unit('function', name, f'function {name}(...)\n    {X}RefreshRoutes()\n    return {al}(...)\nend')


for fn_name, list_key in [('IsRollingArts', 'IsRollingArts'), ('IsShieldArts', 'IsShieldArts'), ('IsAttackSwordArts', 'IsAttackSwordArts')]:
    tids = [a['targetType'] for a in DESIGN if list_key in a['hksLists']]
    if tids:
        al = capture(fn_name)
        if fn_name == 'IsShieldArts' and len(tids) == 1:
            # Bind via global constant so static spAtkcategory taint on base IsShieldArts(weaponswordartid)
            # does not misclassify SwordArtsType 339 as EquipParamWeapon.spAtkcategory; c_SwordArtsID == 339
            # is still directly checked by hks-param-binding in ShieldLeft/ShieldBoth wrappers below.
            cname = f'{X}ShieldArtType'
            unit('global', cname, f'{cname} = {tids[0]}')
            cond = f'arts_id == {cname}'
        else:
            cond = ' or '.join(f'arts_id == {t}' for t in tids)
        unit('function', fn_name, f'''function {fn_name}(arts_id)
    if {cond} then return TRUE end
    return {al}(arts_id)
end''')

hb_types = [a['targetType'] for a in DESIGN if 'IsHalfBlendArts' in a['hksLists']]
al = capture('IsHalfBlendArts')
hb_cond = ' or '.join(f'arts_id == {t}' for t in hb_types)
unit('function', 'IsHalfBlendArts', f'''function IsHalfBlendArts(arts_id)
    if {X}ArtSlots[arts_id] ~= nil then
        if {hb_cond} then return TRUE end
        return FALSE
    end
    return {al}(arts_id)
end''')

# Wrap SwordArtsOneShot_onUpdate with ERR's SwordArtsOneShot_onUpdate (scoped to our 11 art types!)
# None of our 11 skills are hold-loop skills (a116 carries 40010 for 4220 R1 combo, NOT a hold loop!):
# disable DoesAnimExist(..., SWORDARTS_ANIM_ID_RIGHT_LOOP) so IsAnimEnd always returns cleanly to W_Idle!
err_src = (readable() / 'source-readable.hks').read_text('utf-8')
_, err_decl = sf.parse(err_src)
d_os = next(x for x in err_decl if x['parentFunctionId'] is None and x['name'] == 'SwordArtsOneShot_onUpdate')
one = err_src[d_os['start']:d_os['end']].replace('function SwordArtsOneShot_onUpdate()', f'function {X}OneShotSource()', 1)
one = '\n'.join(line for line in one.splitlines() if 'ERRHook_Arts(' not in line)
cat_match = re.findall(r'local (\w+) = c_SwordArtsID \+ 600', one)
assert len(cat_match) == 1
head, tail = one.split(f'local {cat_match[0]} = c_SwordArtsID + 600', 1)
loop_m = re.findall(r'env\(DoesAnimExist, ' + cat_match[0] + r', \w+\)', tail)
assert len(loop_m) == 1
assert loop_m[0] + ' == TRUE' in tail
one = (head + f'local {X}Category = {SHARED_GROUP}'
       + tail.replace(loop_m[0] + ' == TRUE', 'false', 1))

# Rewrite sourceType -> targetType (specifically 280 -> 342 for Blinkbolt dash attacks!) and fold all non-owned type checks!
own_types = {a['targetType'] for a in DESIGN}
remap_types = {a['sourceType']: a['targetType'] for a in DESIGN if a['sourceType'] != a['targetType']}
# Replace `w == 280` (Blinkbolt) -> `c_SwordArtsID == 342` (avoiding later local `w` register taint) and fold other `w == N` / `c_SwordArtsID == N` comparisons
one = re.sub(r'\b(c_SwordArtsID|w)\s*(==|~=)\s*(\d+)\b',
             lambda m: (f'c_SwordArtsID {m[2]} {remap_types[int(m[3])]}' if int(m[3]) in remap_types
                        else (f'c_SwordArtsID {m[2]} {m[3]}' if int(m[3]) in own_types
                              else ('false' if m[2] == '==' else 'true'))), one)
unit('function', X + 'OneShotSource', one)
al = capture('SwordArtsOneShot_onUpdate')
unit('function', 'SwordArtsOneShot_onUpdate', f'''function SwordArtsOneShot_onUpdate()
    {X}RefreshRoutes()
    if {X}SkillOwner() > 0 then return {X}OneShotSource() end
    return {al}()
end''')

# Wrap SwordArtsHalfOneShot_Upper_onUpdate (for 4040 四面火花香, type 340)
d_hb = [x for x in base_decl if x['name'] == 'SwordArtsHalfOneShot_Upper_onUpdate'][0]
hb_fn = base_hks[d_hb['start']:d_hb['end']].replace('function SwordArtsHalfOneShot_Upper_onUpdate()', f'function {X}HalfOneShotSource()', 1)
assert 'local arts_category = c_SwordArtsID + 600' in hb_fn, 'Missing arts_category in HalfOneShot base body'
assert 'env(DoesAnimExist, arts_category, loop_animID) == TRUE' in hb_fn
hb_fn = hb_fn.replace('local arts_category = c_SwordArtsID + 600', f'local {X}HalfCat = {SHARED_GROUP}', 1)
hb_fn = hb_fn.replace('env(DoesAnimExist, arts_category, loop_animID) == TRUE', 'false', 1)
hb_fn = re.sub(r'\bc_SwordArtsID\s*(==|~=)\s*(\d+)\b',
               lambda m: m[0] if int(m[2]) in own_types else ('false' if m[1] == '==' else 'true'), hb_fn)
unit('function', X + 'HalfOneShotSource', hb_fn)
al = capture('SwordArtsHalfOneShot_Upper_onUpdate')
unit('function', 'SwordArtsHalfOneShot_Upper_onUpdate', f'''function SwordArtsHalfOneShot_Upper_onUpdate()
    {X}RefreshRoutes()
    if c_SwordArtsID == 340 then return {X}HalfOneShotSource() end
    return {al}()
end''')

# Wrap SwordArtsOneShotShieldLeft_onUpdate & SwordArtsOneShotShieldBoth_onUpdate (for 1164 龙雷, type 339)
for fn_nm, suf in [('SwordArtsOneShotShieldLeft_onUpdate', 'ShieldLeftSource'),
                   ('SwordArtsOneShotShieldBoth_onUpdate', 'ShieldBothSource')]:
    d_sh = [x for x in base_decl if x['name'] == fn_nm][0]
    sh_fn = base_hks[d_sh['start']:d_sh['end']].replace(f'function {fn_nm}()', f'function {X}{suf}()', 1)
    assert 'local arts_category = c_SwordArtsID + 600' in sh_fn, f'Missing arts_category in {fn_nm}'
    assert 'env(DoesAnimExist, arts_category, loop_animID) == TRUE' in sh_fn
    sh_fn = sh_fn.replace('local arts_category = c_SwordArtsID + 600', f'local {X}ShCat = {SHARED_GROUP}', 1)
    sh_fn = sh_fn.replace('env(DoesAnimExist, arts_category, loop_animID) == TRUE', 'false', 1)
    sh_fn = re.sub(r'\bc_SwordArtsID\s*(==|~=)\s*(\d+)\b',
                   lambda m: m[0] if int(m[2]) in own_types else ('false' if m[1] == '==' else 'true'), sh_fn)
    unit('function', X + suf, sh_fn)
    al = capture(fn_nm)
    unit('function', fn_nm, f'''function {fn_nm}()
    {X}RefreshRoutes()
    if c_SwordArtsID == 339 then return {X}{suf}() end
    return {al}()
end''')


unit('function', X + 'RollingSource', f'''function {X}RollingSource()
    SetThrowAtkInvalid()
    SetEnableAimMode()
    local r1 = "W_AttackRightLightStep"
    local b1 = "W_AttackBothLightStep"
    local r2 = "W_AttackRightHeavy1Start"
    local b2 = "W_AttackBothHeavy1Start"
    if GetVariable("SwordArtsRollingDirection") ~= 0 then
        r1 = "W_AttackRightBackstep"
        b1 = "W_AttackBothBackstep"
    end
    if env(GetSpEffectID, 100050) == TRUE then
        r2 = "W_SwordArtsOneShotComboEnd"
        b2 = "W_SwordArtsOneShotComboEnd"
        if env(ActionRequest, ACTION_ARM_R2) == TRUE then
            SetVariable("SwordArtsOneShotComboCategory", 0)
            SetSwordArtsPointInfo(ACTION_ARM_R2, TRUE, "W_SwordArtsOneShotComboEnd")
        end
    elseif env(GetSpEffectID, 100051) == TRUE then
        r2 = "W_SwordArtsOneShotComboEnd_2"
        b2 = "W_SwordArtsOneShotComboEnd_2"
        if env(ActionRequest, ACTION_ARM_R2) == TRUE then
            SetVariable("SwordArtsOneShotComboCategory", 0)
            SetSwordArtsPointInfo(ACTION_ARM_R2, TRUE, "W_SwordArtsOneShotComboEnd_2")
        end
    end
    if EvasionCommonFunction(FALL_TYPE_DEFAULT, r1, r2, "W_AttackLeftLight1", "W_AttackLeftHeavy1", b1, b2, QUICKTYPE_ROLLING) == TRUE then
        return
    end
    if env(IsAnimEnd, 0) == TRUE then
        SetArtsGeneratorTransitionIndex()
        ExecEventAllBody("W_Idle")
        return
    end
end''')

for fn_nm in ('SwordArtsRolling_onUpdate', 'SwordArtsRolling_SelfTrans_onUpdate'):
    al = capture(fn_nm)
    unit('function', fn_nm, f'''function {fn_nm}()
    {X}RefreshRoutes()
    if c_SwordArtsID == 273 then return {X}RollingSource() end
    return {al}()
end''')

anchor = base_decl[-1]
core.save(R / 'hks-spec.json', dict(
    privatePrefix=X,
    anchorFunction=dict(name=anchor['name'], occurrence=sum(x['name'] == anchor['name'] for x in base_decl) - 1,
                        source=base_hks[anchor['start']:anchor['end']]),
    requiredFunctions=required,
    requiredFunctionBinding='LAST_TOP_LEVEL',
    appendAfterExistingTail=True,
    units=units,
))
print(f"  HKS tail built: {len(units)} units, {len(required)} captured functions (ZERO new top-level locals!)")

# ------------------------------------------------------------------------------
# 3. Chinese FMG Text (text-ops.json, text-definitions.json, text-reservations.json)
# ------------------------------------------------------------------------------
print("\n=== 3. BUILDING CHINESE FMG TEXT ===")
FMG_PATH = 'msg/zhocn/item_dlc01.msgbnd.dcx'
base_item = core.load(S / 'base-item.json')
desired = {
    'ArtsName':    {a['targetArt']: a['name'] for a in DESIGN},
    'ArtsInfo':    {a['targetArt']: a['info'] for a in DESIGN},
    'ArtsCaption': {a['targetArt']: a['caption'] for a in DESIGN},
}

text_ops, text_defs = [], []
for m in base_item['Members']:
    cat = m['MemberName'].replace('_dlc01', '').replace('_dlc02', '').replace('.fmg', '')
    if cat not in desired:
        continue
    before = {r['RowId']: r for r in m.get('Rows', []) if r.get('Occurrence', 0) == 0}
    rows = []
    for i, txt in sorted(desired[cat].items()):
        old = before.get(i)
        rows.append(dict(id=i, occurrence=0, beforeExists=old is not None,
                         before=old['Text'] if old else None, afterExists=True,
                         after=txt, allowNullPlaceholder=old is None or old['Text'] is None))
        rec = dict(type='FMGEntry', id=i, physicalPath=FMG_PATH, memberId=m['MemberId'],
                   definitionOwner=f'FMGEntry:{FMG_PATH}:{m["MemberId"]}:{i}',
                   semanticName=(txt or cat)[:60],
                   consumers=[f'{PREFIX} Chinese art text'], remappable=False)
        text_defs.append(rec)
    if rows:
        text_ops.append(dict(id='text-' + m['MemberName'], kind='FMG_ROWS', path=FMG_PATH,
                             spec=dict(preserveMemberOrder=True, memberId=m['MemberId'],
                                       memberName=m['FullName'], rows=rows)))

core.save(WORK / 'text-ops.json', text_ops)
core.save(WORK / 'text-definitions.json', text_defs)

print(f"  FMG text built: {len(text_ops)} FMG batches, {len(text_defs)} entries")
print("\nSTEP 4C COMPLETE!")
