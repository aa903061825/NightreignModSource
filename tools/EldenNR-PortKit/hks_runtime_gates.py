"""Read-only, narrowly scoped producer and shared-callback regression contracts.

Executes selected source functions only in the existing isolated Lua runtime.
Engine inputs are simulated; this is not a gameplay/animation acceptance gate.
"""
from collections import defaultdict, deque
from pathlib import Path
from functools import lru_cache
import json
import re
import hks_allocation as h


@lru_cache(maxsize=4)
def functions(source):
    tokens, decls, ends = h.parse(source)
    result = {}
    for d in decls:
        if d.get('parentFunctionId') is not None:
            continue
        name = d['name']
        j = d['endIndex'] + 1
        # decompiler names only (vanilla: 377 x f0_local0); a tail's private-global capture `Alias = Name` right after
        # Name's definition is a capture, not a rename
        if (re.fullmatch(r'f\d+_local\d+', name) and j + 2 < len(tokens) and tokens[j].kind == 'ident'
                and tokens[j+1].value == '=' and tokens[j+2].value == name):
            name = tokens[j].value
        body = source[d['start']:d['end']]
        if name != d['name']:
            # Native decompilation reuses f0_local0 then publishes a named alias.
            header_end = body.index('(')
            body = 'function ' + name + body[header_end:]
        # Lua permits later top-level overrides; inherited files use this for
        # AttackCommonFunction. The last definition is the effective callback.
        result[name] = body
    return result


def semantic_tokens(source):
    return tuple((t.kind, t.value) for t in h.hks.lex_hks(source))


def changed_functions(source, base):
    current, previous = functions(source), functions(base) if base else {}
    return {n for n in current.keys() | previous.keys()
            if semantic_tokens(current.get(n, '')) != semantic_tokens(previous.get(n, ''))}


@lru_cache(maxsize=4)
def call_graph(source):
    graph = defaultdict(set)
    bodies=dict(functions(source))
    tokens,decls,_=h.parse(source)
    assignments=h.hks.source_assignments(tokens,decls)
    for assignment in assignments:
        i=assignment['tokenIndex'];a=assignment['rhsStartIndex'];b=assignment['rhsEndIndex'];alias=assignment['target']
        # Lua captures a function object at this exact statement. The final
        # definition map alone loses the original body after a tail override.
        # `local Alias = Callback`, or a private global `Alias = Callback` at statement start that no function
        # declaration reuses (tails capture into globals since Lua 5.1 caps main-chunk locals at 200).
        if (assignment['scope']!='top-level' or assignment['blockDepth']!=0
                or assignment['lhsTargetCount']!=1 or b-a!=1
                or tokens[a].kind!='ident' or i<1
                or not alias.isidentifier()):continue
        if not (i>=2 and tokens[i-2].value=='local') and (
                (i>=2 and tokens[i-2].value in ('.',':',',')) or any(d['name']==alias for d in decls)):continue
        if sum(x['target']==alias for x in assignments)!=1:continue
        target=tokens[a].value
        prior=[d for d in decls if d.get('parentFunctionId') is None and d['name']==target and d['end']<assignment['sourceStart']]
        if not prior:continue
        declaration=max(prior,key=lambda d:d['end'])
        if any(x['target']==target and declaration['end']<x['sourceStart']<assignment['sourceStart'] for x in assignments):continue
        body=source[declaration['start']:declaration['end']]
        bodies[alias]='function '+alias+body[body.index('('):]
    for name, body in bodies.items():
        tokens, decls, ends = h.parse(body)
        for c in h.calls(tokens, decls, ends):
            if not any(d.get('parentFunctionId') is not None and
                       d['bodyStartIndex'] <= c['index'] < d['endIndex'] for d in decls):
                graph[name].add(c['name'])
    return graph


def reachable(graph, roots):
    seen, queue = set(), deque(roots)
    while queue:
        name = queue.popleft()
        if name in seen:
            continue
        seen.add(name)
        queue.extend(graph.get(name, ()) - seen if isinstance(graph.get(name), set) else graph.get(name, ()))
    return seen


def lua(value):
    if value is None: return 'nil'
    if value is True: return 'true'
    if value is False: return 'false'
    if isinstance(value, (int, float)): return json.dumps(value, allow_nan=False)
    if isinstance(value, str): return json.dumps(value, ensure_ascii=False)
    if isinstance(value, list): return '{' + ','.join(lua(x) for x in value) + '}'
    if isinstance(value, dict): return '{' + ','.join('[' + lua(k) + ']=' + lua(v) for k, v in value.items()) + '}'
    raise ValueError('Nonliteral Lua input')


def execute(source, names, harness):
    import SourceDispatchAudit as dispatch
    selected = functions(source)
    if not names or len(names) != len(set(names)) or any(n not in selected for n in names):
        raise ValueError('Missing/repeated selected callback')
    result, identity = dispatch.execute_lua51('\n'.join(selected[n] for n in names) + '\n' + harness)
    cases = []
    for line in result.splitlines():
        fields = line.split('\t')
        if len(fields) != 3:
            raise ValueError('Invalid isolated callback result')
        cases.append(dict(caseId=fields[0], actual=fields[1], expected=fields[2],
                          status='PASS' if fields[1] == fields[2] else 'FAIL'))
    if not cases or len({x['caseId'] for x in cases}) != len(cases):
        raise ValueError('Empty/repeated callback cases')
    return dict(status='FAIL' if any(c['status'] == 'FAIL' for c in cases) else 'PASS',
                caseCount=len(cases), cases=cases, runtime=identity,
                engineApisSimulated=True, gameplayVerified=False)


def native_constants():
    # These enum values are verified against the maintained native input, not
    # weapon PARAM wepType. A modified/missing enum is never guessed.
    path = Path(__file__).resolve().parents[1] / 'HKS/common_define.hks'
    tokens = h.hks.lex_hks(path.read_text(encoding='utf-8-sig'))
    wanted = {'HAND_LEFT', 'HAND_RIGHT', 'HAND_LEFT_BOTH', 'HAND_RIGHT_BOTH', 'WEAPON_CATEGORY_CURVEDSWORD'}
    values = {}
    for i, t in enumerate(tokens[:-2]):
        if t.value in wanted and tokens[i+1].value == '=' and tokens[i+2].kind == 'number':
            if t.value in values: raise ValueError('Ambiguous native enum: ' + t.value)
            values[t.value] = int(tokens[i+2].value)
    if set(values) != wanted: raise ValueError('Native runtime enum incomplete')
    return values


def avionette_profile(state_owners):
    """Accepted 32069/32070 producer; IDs follow the actual PARAM owners.

    Weapon-agnostic since every ported ERR moveset gates its jump attack hits on these states, so cases
    alternate a sp725 curved sword with an unrelated weapon. The plunge bonus is one height scale for every
    weapon (local-player tiers 12537022-27 after the role check, not this contract): 32069 is held for the whole jump
    attack (JumpAttackForm 1..3, or JumpAttack_Land on the landing frames) at any fall height, and 32070 is retired
    (it doubled damage on its own), so every frame removes it. "ineligible" = JumpAttackForm outside 1..3 while
    effects are still present. Cases run as a peer copy (frame cache NRFC_ROLE 0) so the producer returns before the
    local-player tier block, which needs engine queries this harness does not simulate.
    """
    const = native_constants()
    low, high = state_owners[32069], state_owners[32070]
    right, left = const['HAND_RIGHT'], const['HAND_LEFT']
    both, left_both = const['HAND_RIGHT_BOTH'], const['HAND_LEFT_BOTH']
    category = const['WEAPON_CATEGORY_CURVEDSWORD']
    cases = []
    for height in (100, 300):
        for style in [right, left, both, left_both]:
            hand = left if style == left_both else right
            weapon = {'category': category, 'special': 725} if style in (right, both) else {'category': 0, 'special': 0}
            for mode in ['apply', 'refresh', 'clear', 'ineligible']:
                initial = [high] if mode == 'apply' else [low, high]
                form, land = {'apply': (1, 0), 'refresh': (0, 1), 'clear': (0, 0), 'ineligible': (4, 0)}[mode]
                grant = mode in ('apply', 'refresh')
                cases.append(dict(id=f'{height}/{style}/{mode}', function='NRCurvedPlungingUpdate', args=[0],
                    globals={'c_Style': style, 'NRFC_ROLE': 0}, variables={'JumpAttackForm': form, 'JumpAttack_Land': land},
                    equipment={str(hand): dict(weapon)}, fallHeight=height, initialEffects=initial,
                    expectedEffects=[low] if grant else [], expectedAdded=[low] if grant else [],
                    expectedCleared=[high] if grant else [low, high],
                    coverage={'32069': mode, '32070': 'clear' if grant else 'ineligible'}))
    modes = ['apply', 'refresh', 'clear', 'ineligible']
    return dict(schema='EldenNR.AttackStateLifecycle.v1', functions=['NRCurvedPlungingUpdate'],
                entryPoints=['GetConstVariable'], constants=const,
                states=[{'stateInfo': 32069, 'effectId': low, 'modes': modes},
                        {'stateInfo': 32070, 'effectId': high, 'modes': ['clear', 'ineligible']}], cases=cases)


def check_lifecycle(source, required, profile):
    if profile.get('schema') != 'EldenNR.AttackStateLifecycle.v1':
        raise ValueError('Unknown attack-state lifecycle contract')
    bindings = {x['stateInfo']: x['effectId'] for x in profile['states']}
    if any(bindings.get(s) != effect for s, effect in required.items()):
        raise ValueError('Conditional state contract does not bind actual target owners')
    graph = call_graph(source)
    roots = profile['entryPoints']
    if not roots or any(n not in ('Update', 'GetConstVariable') for n in roots):
        raise ValueError('Lifecycle needs actual frame callback roots (Update/GetConstVariable)')
    live = reachable(graph, roots)
    cases = profile['cases']; coverage = defaultdict(set)
    for c in cases:
        if c['function'] not in live or c['function'] not in profile['functions']:
            raise ValueError('Conditional producer is disconnected from frame callback: ' + c['function'])
        for s, mode in c.get('coverage', {}).items():
            s = int(s)
            if s not in bindings or mode not in ('apply', 'refresh', 'clear', 'ineligible'):
                raise ValueError('Invalid lifecycle coverage')
            effect = bindings[s]
            if mode in ('apply', 'refresh'):
                if effect not in c['expectedEffects'] or effect not in c['expectedAdded']:
                    raise ValueError('Apply/refresh must observe an actual AddSpEffect call')
                if mode == 'apply' and effect in c['initialEffects']:
                    raise ValueError('Apply starts with effect absent')
                if mode == 'refresh' and effect not in c['initialEffects']:
                    raise ValueError('Refresh starts with effect present')
            elif effect in c['expectedEffects'] or effect not in c['initialEffects'] or effect not in c['expectedCleared']:
                raise ValueError('Clear/ineligible must observe removal of an existing effect')
            coverage[s].add(mode)
    # A retired state (32070 since ) only has to be removed; a live one needs the whole lifecycle.
    want = {x['stateInfo']: set(x.get('modes', ('apply', 'refresh', 'clear', 'ineligible'))) for x in profile['states']}
    if any(not {'clear', 'ineligible'} <= want[s] or coverage[s] != want[s] for s in required):
        raise ValueError('Missing apply/refresh/clear/ineligible state cases')
    harness = r'''
TRUE=1; FALSE=0
GetEquipWeaponCategory='category';GetEquipWeaponSpecialCategoryNumber='special';GetSpEffectID='effect';GetFallHeight='height'
AddSpEffect='add';ClearSpEffect='clear'
local current;local effects;local added;local cleared
function GetVariable(name) local v=current.variables[name];if v==nil then error('Unspecified variable '..name) end;return v end
function SetVariable(name,value) current.variables[name]=value end
function env(api,arg)
 if api=='effect' then return effects[arg] and TRUE or FALSE end
 if api=='height' then return current.fallHeight end
 if api=='category' or api=='special' then local e=current.equipment[tostring(arg)];return e and e[api] or -1 end
 error('Unspecified engine query '..tostring(api))
end
function act(api,id)
 if api=='add' then effects[id]=true;added[id]=true
 elseif api=='clear' then effects[id]=nil;cleared[id]=true
 else error('Unexpected act '..tostring(api)) end
end
local function set(xs) local s={};for _,v in ipairs(xs)do s[v]=true end;return s end
local function keys(s) local a={};for k,v in pairs(s)do if v then table.insert(a,k) end end;table.sort(a);return table.concat(a,',') end
local out={}
'''
    harness += '\n'.join(f'{k}={lua(v)}' for k, v in profile['constants'].items())
    harness += '\nlocal cases=' + lua(cases) + r'''
for _,c in ipairs(cases)do
 current=c;effects=set(c.initialEffects);added={};cleared={}
 for k,v in pairs(c.globals)do _G[k]=v end
 local ok,err=pcall(_G[c['function']],unpack(c.args))
 local actual=ok and (keys(effects)..'/'..keys(added)..'/'..keys(cleared)) or ('ERROR:'..tostring(err))
 local expected=keys(set(c.expectedEffects))..'/'..keys(set(c.expectedAdded))..'/'..keys(set(c.expectedCleared))
 table.insert(out,c.id..'\t'..actual..'\t'..expected)
end
return table.concat(out,'\n')
'''
    return execute(source, profile['functions'], harness)


def wild_strikes_contract(source):
    # Read the actual caller's enable_turn argument. Never substitute a guess
    # based on the local variable name (the original regression did exactly that).
    harness = r'''
TRUE=1;FALSE=0;LOWER_IDLE=0;ACTION_ARM_L2=3;TURN_TYPE_STANCE=1
LockonSystemUnableToTurnAngle='lock';GetSpEffectID='effect'
function GetHalfBlendInfo()return 0,LOWER_IDLE end
function SetSwordArtsPointInfo()end
function act()end
function env(api,id)if api=='effect' then return FALSE end;error('Unexpected API')end
function SetVariable()end
local captured
function ArtsStanceCommonFunction(r1,r2,l1,l2,b1,b2,blend,turn,a,b,c,enable_turn)captured=enable_turn;return TRUE end
local out={}
for _,art in ipairs({10,721})do
 c_SwordArtsID=art;captured=nil
 local ok,err=pcall(DrawStanceNoSyncLoop_Upper_onUpdate)
 table.insert(out,'nosync-turn/'..art..'\t'..(ok and tostring(captured) or ('ERROR:'..tostring(err)))..'\t0')
end
return table.concat(out,'\n')
'''
    return execute(source, ['DrawStanceNoSyncLoop_Upper_onUpdate'], harness)
