"""Inputs of the default PortKit gates (lifted from melee-a  gates.py / dispatch-profile.py).

views(): assets compares two hardlinked trees: the Build output, and the same relative files from the frozen base
(plus the action name-id tables). Nothing is copied.
dispatch(): runtime/dispatch-harness.lua + dispatch-profile.json for `assets --hks-dispatch-profile`: the least
cases that cover the generated tail (routes per hand and art, frame entry, event wrappers, ERR one-shot, speed,
non-target weapons untouched). The shared native-boundary mocks live in harness-base.lua.
"""
from __future__ import annotations

import os
import re
from pathlib import Path

from core import P, hard_link, load, save, sha

HERE = Path(__file__).resolve().parent
NAME_TABLES = ['action/variablenameid.txt', 'action/eventnameid.txt', 'action/statenameid.txt']
# files the gates read even when the batch does not change them: the views are plain directories without a package
# chain, so a missing one reads as absent (melee-a/-b atk-dummy lost every body dummy without c0000.chrbnd,
# effect-bank saw native-reused FXRs in no bank without the resident sfx banks)
# sound banks and menu atlases too: a batch that imports no audio or icon (Friede scythe native icon, every
# sound already resident) had none of them in the views, and tae/fxr-sound-bank, knowledge-icon, item-icon-atlas FAILed
RESIDENT = NAME_TABLES + ['chr/c0000.chrbnd.dcx', 'chr/c0000.anibnd.dcx', 'sfx/sfxbnd_commoneffects.ffxbnd.dcx',
                          'sfx/sfxbnd_commoneffects_dlc01.ffxbnd.dcx', 'sfx/sfxbnd_c0000.ffxbnd.dcx',
                          'sd/cs_main.bnk', 'sd/cs_smain.bnk'] + \
    [f'menu/{n}_{q}.{ext}' for q in ('h', 'l') for n, exts in (('00_solo', ('tpfbhd', 'tpfbdt')), ('01_common', ('sblytbnd.dcx', 'tpf.dcx')))
     for ext in exts]


def link(src, dst):
    if dst.exists():
        if sha(dst) == sha(src):
            return
        dst.unlink()
    dst.parent.mkdir(parents=True, exist_ok=True)
    hard_link(src, dst)


def views(b, out):
    cand, base = b.work / 'assets-candidate-view', b.work / 'assets-base-view'
    for p in out.rglob('*'):
        if not p.is_file() or p.name.startswith('.') or p.suffix == '.dll':
            continue
        rel = p.relative_to(out).as_posix()
        link(p, cand / rel)
        src = b.effective(rel)
        if src:
            link(src, base / rel)
    for rel in RESIDENT:
        src = b.effective(rel)
        if src:
            for view in (cand, base):
                if not (view / rel).exists():
                    link(src, view / rel)
    return cand, base


def earlier_chain(b, spec):
    """Captured functions bind the last declaration (runtime.py), which may be an earlier tail's wrapper calling its
    file-local `local <Alias> = <Name>` (N01: NRN01OriginalExecEvent). The audit loads only the captured sources, so
    the harness defines each such alias as the declaration of <Name> that preceded the alias line, recursively."""
    import sys
    sys.path[:0] = [str(P / 'tools/HksSemanticAdapter')]
    import SourceFunctionPatch as sf
    base = b.effective('action/script/c0000.hks').read_text('utf-8-sig')
    decl = [d for d in sf.parse(base)[1] if d['parentFunctionId'] is None]
    # captures are `local <Alias> = <Name>` or, since runtime.py saves top-level locals, a global `<Alias> = <Name>`
    # (melee catalyst in the base: without it the chain stopped at NRMeleeCatalystOriginalExecEvent, which the
    # boundary mocks turned into a no-op, and every event-entry case of the next batch fired nothing)
    aliases = {m[1]: (m[2], m.start()) for m in re.finditer(r'(?m)^(?:local\s+)?(\w+)\s*=\s*([A-Za-z_]\w*)\s*$', base)}
    # helpers whose value a wrapper passes on (`Original(Helper(event), ...)`) are loaded as their effective
    # declaration, not mocked: special grip's ExecEventAllBody(NRSpecialGripBothLeftEvent(event)) on the base
    # otherwise fired 0 and broke the next batch's event-entry-5 / source-idle cases
    effective = {d['name']: d for d in decl}
    done = set(spec['requiredFunctions'])
    out, todo = [], [s for s in spec['requiredFunctions'].values()]
    while todo:
        src = todo.pop()
        # only the first argument of a call to a captured original: the value the wrapper hands on (other helpers,
        # e.g. NRCurvedMotionIndex reading NRFC_WSP, stay boundary mocks)
        passed = {inner for outer, inner in re.findall(r'\b(\w+)\s*\(\s*([A-Za-z_]\w*)\s*\(', src) if outer in aliases}
        for helper in sorted(passed & set(effective) - set(aliases) - done):
            done.add(helper)
            d = effective[helper]
            body = base[d['start']:d['end']]
            out.append(body)
            todo.append(body)
        for alias in sorted(set(re.findall(r'\b(\w+)\s*\(', src)) & set(aliases) - done):
            done.add(alias)
            name, at = aliases[alias]
            prior = [d for d in decl if d['name'] == name and d['end'] <= at]
            if not prior:
                continue
            body = base[prior[-1]['start']:prior[-1]['end']]
            body = re.sub(r'^function\s+' + re.escape(name) + r'\s*\(', f'function {alias}(', body, count=1)
            out.append(body)
            todo.append(body)
    return '\n'.join(out) + '\n' if out else ''


LUA_GLOBALS = {'assert', 'error', 'ipairs', 'next', 'pairs', 'pcall', 'print', 'rawget', 'rawset', 'select', 'setmetatable',
               'getmetatable', 'tonumber', 'tostring', 'type', 'unpack', 'xpcall', 'function', 'if', 'and', 'or', 'not',
               'return', 'elseif', 'while', 'until', 'in', 'local', 'then', 'do', 'end'}


def boundary_mocks(sources, defined_text):
    """No-op mocks for global calls that nothing in the audit defines (other components' helpers reached through the
    chain, e.g. NRN01RefreshRoutes); harness-base.lua holds the hand-written ones with meaningful returns."""
    defined = set(re.findall(r'(?m)^\s*(?:local\s+)?function\s+([A-Za-z_]\w*)\s*\(', defined_text))
    defined |= set(re.findall(r'(?m)^\s*(?:local\s+)?([A-Za-z_]\w*)\s*=', defined_text))
    called = set()
    for s in sources:
        called |= set(re.findall(r'(?<![.:\w])([A-Za-z_]\w*)\s*\(', s))
    missing = sorted(called - defined - LUA_GLOBALS)
    return ''.join(f'function {n}(...) return 0 end\n' for n in missing)


def dispatch(b):
    R = b.work / 'runtime'
    D = load(b.work / 'design.json')
    spec = load(R / 'hks-spec.json')
    roles = load(b.work / 'variables.json')['roles']
    X = b.prefix
    lua = lambda xs: '{' + ','.join(str(x) for x in xs) + '}'
    h = (HERE / 'harness-base.lua').read_text('utf-8')
    chain = earlier_chain(b, spec)
    define = (P / 'tools/HKS/common_define.hks').read_text('utf-8-sig', 'replace')
    loaded = [chain, *spec['requiredFunctions'].values(), *(u['source'] for u in spec['units'])]
    h += chain + boundary_mocks(loaded, '\n'.join([h, define, *loaded]))
    h += 'SwordArtsCategory=SwordArtsCategory or {};SwordArtPutOppositeWeapon=SwordArtPutOppositeWeapon or {}\n'
    routed = [d for d in D if not d.get('noPrivateTae')]
    h += f"local groups={lua(d['group'] for d in routed)};local arts={lua(d['artType'] for d in routed)};local slots={lua(d['slot'] for d in routed)}\n"
    # an NR art (plan.py nrArt) has no owner: the skill route stays 0 and NR's own nodes play it (runtime.py)
    h += f"local artSlots={lua(0 if d.get('nrArt') else d['slot'] for d in routed)}\n"
    h += f"local halfBlend={lua(1 if 'IsHalfBlendArts' in (d.get('sourceArtSemantics') or {}).get('lists', []) else 0 for d in routed)}\n"
    for d in D:  # renumbered arts carry ERR's table entries of the source type (runtime.py)
        if d['artType'] != d.get('sourceArtType', d['artType']):
            for table in sorted((d.get('sourceArtSemantics') or {}).get('tables', {})):
                h += f"{X}RefreshRoutes();check('art-table-{d['slot']}-{table}',{table}[{d['artType']}]~=nil,true)\n"
    art_idx = next((i for i, d in enumerate(routed, 1) if not d.get('nrArt')), 1)
    h += f'''
for i,g in ipairs(groups) do
 weapons[1]=g;weapons[0]=-1;c_Style=1;c_SwordArtsHand=1;c_SwordArtsID=arts[i];effects={{}};stateAttack=0
 {X}RefreshRoutes()
 check('right-'..i,variables.{roles['right']},slots[i])
 check('both-'..i,variables.{roles['both']},slots[i])
 check('art-'..i,variables.{roles['skill']},artSlots[i])
 if artSlots[i]~=0 then check('own-half-blend-'..i,IsHalfBlendArts(arts[i]),halfBlend[i]) end
 weapons[0]=g;weapons[1]=-1;c_Style=2;c_SwordArtsHand=0
 {X}RefreshRoutes();check('left-'..i,variables.{roles['left']},slots[i])
end
weapons[1]=groups[{art_idx}];weapons[0]=-1;c_Style=1;c_SwordArtsHand=1;c_SwordArtsID=arts[{art_idx}];effects={{}}
NRCurvedRouteUpdate();check('frame-entry',variables.{roles['right']},slots[{art_idx}])
local callbacks={{ExecEvent,ExecEventSync,ExecEventNoReset,ExecEventSyncNoReset,ExecEventAllBody}}
local expected={{'fire:W_AttackRightLight1','sync:W_AttackRightLight1','fire:W_AttackRightLight1','sync:W_AttackRightLight1','fire:W_AttackRightLight1'}}
for i,callback in ipairs(callbacks) do calls={{}};callback('W_AttackRightLight1',7,'extra');check('event-entry-'..i,table.concat(calls,','),expected[i]) end
commonResult=1;artsCalls=0;SwordArtsOneShot_onUpdate();check('source-one-shot-entry',artsCalls,1)
commonResult=0;endValue=1;calls={{}};transitionCalls=0;SwordArtsOneShot_onUpdate();check('source-cleanup',transitionCalls,1)
check('source-idle',string.find(table.concat(calls,','),'W_Idle',1,true)~=nil,true)
'''
    cats = [d['group'] for d in D for w in b.cfg['weapons'] if w['source'] == d['source'] and w.get('catalyst')]
    if cats:
        # runtime.py melee catalysts: guard + R1 casts the second-slot spell through NR's own ExecMagic
        h += f'''ActionRequest='request';IsOnMount='mount';GetMagicAnimType='animtype';IsMagicUseable='useable';DecideMagicUse='decide'
ACTION_ARM_R1=0;ACTION_ARM_L1=2;ACTION_ARM_MAGIC_R=21;ACTION_ARM_MAGIC_L=22;ACTION_ARM_MAGIC_R_HEAVY=35;ACTION_ARM_MAGIC_L_HEAVY=36
ATTACK_REQUEST_INVALID=-1;ALLBODY=0;UPPER=1;MAGIC_RIGHT_FIRST_SLOT=0;MAGIC_RIGHT_SECOND_SLOT=1;MAGIC_LEFT_FIRST_SLOT=10;MAGIC_LEFT_SECOND_SLOT=11
MAGIC_SLOT_FIRST=0;MAGIC_SLOT_SECOND=1;NRFC_WSP={{}};NRFC_WCAT={{}};c_HasActionRequest=TRUE
requests={{}};durations={{}};mounted=0;guardEnabled=1;sameDual=0;forwarded=0
local harnessEnv,harnessGuard,harnessDual,harnessSemantic=env,IsEnableGuard,EldenNRSameTypeDualControl,NRColossalSemanticSpecial
function env(key,id,...)
 if key=='request' then return requests[id] and 1 or 0
 elseif key=='duration' and id~=nil and durations[id] then return durations[id]
 elseif key=='mount' then return mounted elseif key=='stamina' then return 100 end
 return harnessEnv(key,id,...)
end
local probeEnv=env
function IsEnableGuard() return guardEnabled end
function EldenNRSameTypeDualControl() return sameDual end
function NRColossalSemanticSpecial(x) return x end
local variantRefresh=EldenNRVariantRefreshRoutes
function EldenNRVariantRefreshRoutes() forwarded=forwarded+1;error('forwarded',0) end
local function guardR1(g,style)
 effects={{}};calls={{}};variables={{}};requests={{[ACTION_ARM_R1]=true}};durations={{[ACTION_ARM_L1]=100}}
 mounted=0;guardEnabled=1;sameDual=0;c_Style=style
 if style==HAND_LEFT_BOTH then weapons[0]=g;weapons[1]=-1 else weapons[1]=g;weapons[0]=-1 end
end
local function decided() return table.concat(calls,',') end
ACTION_ARM_R2=1
local heldStates={{{{name='loop',fn=MagicLoopRight_Upper_onUpdate}},{{name='fire',fn=MagicFireRight_Upper_onUpdate}},
 {{name='fire2',fn=MagicFireRight2_Upper_onUpdate}},{{name='fire3',fn=MagicFireRight3_Upper_onUpdate}}}}
local function heldProbe(state)
 local common,blend,seen=MagicCommonFunction,GetHalfBlendInfo,nil
 function GetHalfBlendInfo() return ALLBODY,0 end
 function MagicCommonFunction() seen=env(ActionDuration,ACTION_ARM_R2);return TRUE end
 local ok,err=pcall(state.fn)
 MagicCommonFunction,GetHalfBlendInfo=common,blend
 if not ok then return 'error:'..tostring(err) end
 return seen
end
for i,g in ipairs({lua(sorted(set(cats)))}) do
 guardR1(g,HAND_RIGHT);check('guard-cast-'..i,{X}GuardCast(),1)
 check('guard-cast-no-light-'..i,GetAttackRequest(1,UPPER),-1)
 pcall(ExecMagic,0,UPPER,0)
 check('guard-cast-slot-'..i,string.find(decided(),'decide:1',1,true)~=nil and variables.IndexMagicSlot==1,true)
 check('guard-cast-env-restored-'..i,env==probeEnv,true)
 check('catalyst-after-cast-'..i,IsWeaponCatalyst(g),0)
 guardR1(g,HAND_RIGHT_BOTH);check('guard-cast-both-'..i,{X}GuardCast(),1)
 guardR1(g,HAND_LEFT_BOTH);check('guard-cast-left-both-'..i,{X}GuardCast(),1);pcall(ExecMagic,0,UPPER,0)
 check('guard-cast-left-slot-'..i,string.find(decided(),'decide:11',1,true)~=nil,true)
 guardR1(g,HAND_RIGHT);effects={{[8995000]=true}};check('guard-cast-suppressed-'..i,ExecMagic(0,UPPER,0),0)
 check('guard-cast-suppressed-none-'..i,string.find(decided(),'decide:',1,true)==nil,true)
 guardR1(g,HAND_RIGHT);durations={{}};check('no-guard-'..i,{X}GuardCast(),0)
 forwarded=0;check('no-guard-light-forwarded-'..i,select(2,pcall(GetAttackRequest,1,UPPER)),'forwarded')
 guardR1(g,HAND_RIGHT);sameDual=1;check('dual-'..i,{X}GuardCast(),0)
 guardR1(g,HAND_RIGHT);guardEnabled=0;check('guard-off-'..i,{X}GuardCast(),0)
 guardR1(g,HAND_RIGHT);mounted=1;check('mounted-'..i,{X}GuardCast(),0)
 guardR1(g,HAND_RIGHT);requests={{[ACTION_ARM_MAGIC_R_HEAVY]=true}};variables={{AddFookShotBlend=1}}
 check('r2-no-cast-'..i,ExecMagic(0,UPPER,0),0);check('r2-melee-'..i,IsWeaponCatalyst(g),0)
 for _,state in ipairs(heldStates) do
  for _,style in ipairs({{HAND_RIGHT,HAND_LEFT_BOTH}}) do
   guardR1(g,style);variables={{IndexMagicSlot=MAGIC_SLOT_SECOND}};durations={{[ACTION_ARM_R1]=100}}
   check('held-r1-'..state.name..'-'..style..'-'..i,heldProbe(state),100)
   check('held-env-restored-'..state.name..'-'..style..'-'..i,env==probeEnv,true)
   durations={{}};check('held-released-'..state.name..'-'..style..'-'..i,heldProbe(state),0)
  end
  guardR1(g,HAND_RIGHT);variables={{IndexMagicSlot=MAGIC_SLOT_FIRST}};durations={{[ACTION_ARM_R1]=100}}
  check('held-first-slot-'..state.name..'-'..i,heldProbe(state),0)
 end
end
for _,state in ipairs(heldStates) do
 guardR1(38,HAND_RIGHT);variables={{IndexMagicSlot=MAGIC_SLOT_SECOND}};durations={{[ACTION_ARM_R1]=100,[ACTION_ARM_R2]=7}}
 check('held-non-target-'..state.name,heldProbe(state),7)
end
guardR1(38,HAND_RIGHT);check('guard-cast-non-target',{X}GuardCast(),0)
effects={{}};check('catalyst-non-target',IsWeaponCatalyst(38),0)
EldenNRVariantRefreshRoutes=variantRefresh;requests={{}};durations={{}};calls={{}};variables={{}}
env=harnessEnv;IsEnableGuard=harnessGuard;EldenNRSameTypeDualControl=harnessDual;NRColossalSemanticSpecial=harnessSemantic
'''
    # runtime.py artChain: held L2 in the window repeats the art through the other state; closed window, R2, no FP
    # or another art leave it to the native updater
    for k, (d, c) in enumerate(((d, w['artChain']) for d in routed for w in b.cfg['weapons']
                                if w['source'] == d['source'] and w.get('artChain')), 1):
        i = routed.index(d) + 1
        h += f"""weapons[1]=groups[{i}];weapons[0]=-1;c_Style=1;c_SwordArtsHand=1;c_SwordArtsID=arts[{i}];effects={{[{c['window']}]=true}};duration=300;staminaValue=50;pointsValue=1;requestValue=0;calls={{}}
check('chain-{k}-fire',{X}ArtChain('W_SwordArtsOneShotComboEnd_2'),1)
check('chain-{k}-event',string.find(table.concat(calls,','),'W_SwordArtsOneShotComboEnd_2',1,true)~=nil,true)
calls={{}};commonResult=1;SwordArtsOneShotComboEnd_2_onUpdate();check('chain-{k}-back',string.find(table.concat(calls,','),'W_SwordArtsOneShot',1,true)~=nil,true)
requestValue=1;check('chain-{k}-r2',{X}ArtChain('W_SwordArtsOneShotComboEnd_2'),0);requestValue=0
pointsValue=0;check('chain-{k}-no-fp',{X}ArtChain('W_SwordArtsOneShotComboEnd_2'),0);pointsValue=1
duration=0;check('chain-{k}-released',{X}ArtChain('W_SwordArtsOneShotComboEnd_2'),0);duration=300
effects={{}};check('chain-{k}-closed',{X}ArtChain('W_SwordArtsOneShotComboEnd_2'),0)
c_SwordArtsID=331;effects={{[{c['window']}]=true}};check('chain-{k}-other-art',{X}ArtChain('W_SwordArtsOneShotComboEnd_2'),0)
duration=0;staminaValue=0;pointsValue=0;effects={{}};calls={{}}
"""
    speed = b.cfg.get('speed')
    if speed:
        im = load(b.work / 'idmap.json')['params']['SpEffectParam']
        first = re.search(r'\{sp:(\d+)\}', speed['lua']).group(1)
        value = re.search(r'\bspeed\s*=\s*([0-9.]+)', speed['lua']).group(1)
        var = speed.get('variable', 'NRCurvedSpiritSpeed')
        k = next(i for i, d in enumerate(D, 1) if d['source'] in speed['weapons'])
        h += f'''weapons[1]=groups[{k}];weapons[0]=-1;c_Style=1;c_SwordArtsHand=1;c_SwordArtsID=arts[{k}];endValue=0;commonResult=1;stateAttack=1
effects={{[{im[first]}]=true}};{X}RefreshRoutes();check('speed-active',variables.{var},{value})
effects={{}};{X}RefreshRoutes();check('speed-clear',variables.{var},1)
'''
    other = next(n for n in sorted(load(b.work / 'source/debug-consumers.json')['Selected'], key=lambda v: v['Name'])
                 if n['Name'] not in roles.values())['Name']
    h += f'''weapons[1]=38;weapons[0]=-1;c_SwordArtsID=331;c_SwordArtsHand=1;c_Style=1;variables.{other}=4
{X}RefreshRoutes();check('non-target-route',variables.{roles['right']},0)
check('non-target-art',variables.{roles['skill']},0)
check('other-variable',variables.{other},4)
check('native-half-blend',IsHalfBlendArts(331),1)
return table.concat(results,'\\n')
'''
    (R / 'dispatch-harness.lua').write_text(h, encoding='utf-8')
    base_hks = b.effective('action/script/c0000.hks')
    define = P / 'tools/HKS/common_define.hks'
    profile = dict(schema='EldenNR.HksSourceDispatchAudit.v1', functions=[u['name'] for u in spec['units'] if u['kind'] == 'function'],
                   harness='dispatch-harness.lua', harnessSha256=sha(R / 'dispatch-harness.lua'), luaRuntime='LUPA_LUA51_V1',
                   capturedTail=dict(base=dict(path=str(base_hks), sha256=sha(base_hks)), spec=dict(path=str(R / 'hks-spec.json'), sha256=sha(R / 'hks-spec.json'))),
                   authorities=[dict(path=str(define), sha256=sha(define))],
                   nativeBoundaryMocks=sorted(set(re.findall(r'(?m)^function ([A-Za-z0-9_]+)\(', h))), literalTables=[])
    save(R / 'dispatch-profile.json', profile)
    return R / 'dispatch-profile.json'
