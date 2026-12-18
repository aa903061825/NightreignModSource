"""Default assets HKS gates, scoped to changed script/graph/name inputs."""
from collections import Counter
from pathlib import Path
import json
import struct
import subprocess
import sys
import hks_allocation as h
import hks_art_scope as art_scope
import hks_runtime_gates as runtime
import hks_contract_inputs as contract_inputs
import port_gates as g

PROFILES = g.PROJECT / 'tools/HksSemanticAdapter/profiles'
DISPATCH_RULES = (
    ('curved-paired-followups-v1.json', {'NRCurvedBothNextEvent', 'AttackBothBackstep_onUpdate',
                                      'AttackBothLight1_onUpdate', 'AttackBothLight3_onUpdate'}),
    ('curved-sprint-entry-v1.json', {'ExecAttack', 'GetAttackRequest', 'NRCurvedRouteUpdate', 'MoveCommonFunction'}),
    ('curved-dash-transition-v1.json', {'Jump_Land_To_Dash_onUpdate', 'Jump_Land_To_Sprint_onUpdate',
                                     'Rolling_To_Dash_onUpdate', 'Rolling_To_Sprint_onUpdate'}),
    ('wild-strikes-no-sync-v1.json', {'DrawStanceNoSyncLoop_Upper_onUpdate', 'DrawStanceRightEnd_Upper_onUpdate',
                                    'ArtsStanceCommonFunction', 'ExecQuickTurn', 'HalfBlendLowerCommonFunctionNoSync'}),
    ('wild-strikes-other-arts-v1.json', {'DrawStanceNoSyncLoop_Upper_onUpdate', 'ArtsStanceCommonFunction'}),
)


def _key(item):
    return json.dumps({k: v for k, v in item.items() if k not in
                      ('line', 'level', 'nativeInherited', 'privateDispatchEvidence')}, sort_keys=True)


def float32_id_items(source, before):
    """HKS numbers are 4-byte floats, so a new integer literal above 2^24 can silently mean its neighbour ID."""
    def literals(text):
        return {int(t.value) for t in h.parse(text)[0] if t.kind == 'number' and t.value.isdigit()} if text else set()
    inexact = {i: int(struct.unpack('f', struct.pack('f', float(i)))[0]) for i in literals(source) - literals(before)
               if i <= 0xFFFFFFFF}
    inexact = {i: v for i, v in sorted(inexact.items()) if i != v}
    return [dict(level='FAIL', check='hks-float32-id', literals={str(i): v for i, v in inexact.items()},
                 message='HKS 数字是 float32，这些新增字面量在运行时会变成右边的值；换成能精确表示的 ID（18.xM 段用偶数）')] if inexact else []


def debug_slot_calls(text):
    """Literal-slot DebugPrint(N)/IncNum(N) calls. Vanilla builds the name ("Debug0" .. N), so a name search misses them."""
    tokens = h.parse(text)[0] if text else []
    return sorted({f'Debug{int(tokens[i + 2].value):02d}' for i in range(len(tokens) - 2)
                   if tokens[i].kind == 'ident' and tokens[i].value in ('DebugPrint', 'IncNum')
                   and tokens[i + 1].value == '(' and tokens[i + 2].kind == 'number' and tokens[i + 2].value.isdigit()})


def debug_slot_items(source, before, graph_changed):
    """Vanilla DebugPrint/IncNum write a vector into DebugNN. 2.6.9 retyped Debug01-10/19/20 to int CMSG routes, so
    such a call errors and aborts the state's onUpdate: no combo, cancel or idle return (beta6, )."""
    slots = debug_slot_calls(source)
    if not slots:
        return []
    new = sorted(set(slots) - set(debug_slot_calls(before)))
    return [dict(level='FAIL' if new or graph_changed else 'WARN', check='hks-debug-slot-write', slots=slots, newSlots=new,
                 message='原版 DebugPrint／IncNum 把 DebugNN 当向量写；这些槽改成整数路由后，调用会报错，所在状态的 '
                         'onUpdate 中断，角色僵住（beta6 第二击僵直）。删掉这些调用，也不要把它们写的槽改型')]


def _speffect_ids(pk, roots):
    """Row ids of the effective SpEffectParam, or None when unreadable (the strict failure then stays)."""
    path = g.effective_file(roots, 'regulation.bin')
    if path is None:
        return None
    try:
        rows = pk.Regulation('nr', str(path)).column('SpEffectParam', [])
    except Exception:
        return None
    return {int(row['id']) for row in rows} if rows else None


def dispatch_functions(source, changed):
    graph = runtime.call_graph(source)
    return {name for name in changed if any(call.startswith('ExecEvent') or call in
            ('AttackCommonFunction', 'ArtsStanceCommonFunction', 'MoveCommonFunction', 'ExecAttack', 'SetVariable')
            for call in graph.get(name, ())) }


def audit(pk, candidate, base, work, dispatch_profile=None):
    work = Path(work); work.mkdir(parents=True, exist_ok=True)
    roots = [Path(candidate)] + ([Path(base)] if base and base != '-' else []) + [pk.default_target_overlay()]
    paths = ['action/script/c0000.hks', 'chr/c0000.behbnd.dcx', 'action/variablenameid.txt']
    current = {p: g.effective_file(roots, p) for p in paths}
    previous = {p: g.effective_file(roots[1:] if base != '-' else [], p) for p in paths}
    changed_inputs = [p for p in paths if current[p] and
                      (previous[p] is None or g.digest(current[p]) != g.digest(previous[p]))]
    reg_path = g.effective_file(roots, 'regulation.bin')
    prior_roots = roots[1:] if base != '-' else []
    prior_reg = g.effective_file(prior_roots, 'regulation.bin')
    reg_changed = reg_path and (prior_reg is None or g.digest(reg_path) != g.digest(prior_reg))
    if not changed_inputs and not reg_changed:
        return dict(status='UNCHANGED', items=[], changedInputs=[], gameplayVerified=False)
    source_path = current[paths[0]]
    if source_path is None:
        if not changed_inputs:
            return dict(status='UNCHANGED', items=[], changedInputs=[], gameplayVerified=False,
                        scope='NO_EFFECTIVE_HKS')
        return dict(status='FAIL', items=[dict(level='FAIL', check='hks-required', message='改变动作资源却没有有效 HKS')])
    source = source_path.read_text(encoding='utf-8-sig')
    before = previous[paths[0]].read_text(encoding='utf-8-sig') if previous[paths[0]] else ''
    art_evidence = None; art_evidence_read = False; newly_available = set()
    if reg_changed or source != before:
        guarded = {x['swordArtType'] for x in h.event_calls(source) if 'swordArtType' in x}
        if guarded:
            art_evidence = art_scope.availability(pk, roots, source); art_evidence_read = True
            prior_art = art_scope.availability(pk, prior_roots, before) if before else None
            if art_evidence is not None and prior_art is not None:
                newly_available = guarded & (set(art_evidence['values'])-set(prior_art['values']))
            elif reg_changed or art_evidence is not None or prior_art is not None:
                newly_available = guarded
        if reg_changed and newly_available:
            changed_inputs.append('regulation.bin')
    if not changed_inputs:
        return dict(status='UNCHANGED', items=[], changedInputs=[], gameplayVerified=False,
                    scope='NO_CHANGED_HKS_INPUT_OR_NEW_SWORD_ART_ROUTE')
    changed = runtime.changed_functions(source, before)
    data = h.analyze(source)
    items = [dict(x, level='FAIL') for x in data['errors']]
    items += h.additional_gates(source_path, previous[paths[0]], current[paths[1]], current[paths[2]],
                               None, (), work / 'current')
    prior_items = []
    if before:
        prior_items += [dict(x, level='FAIL') for x in h.analyze(before)['errors']]
        prior_items += h.additional_gates(previous[paths[0]], previous[paths[0]], previous[paths[1]],
                                         previous[paths[2]], None, (), work / 'base')
    inherited = Counter(_key(x) for x in prior_items if x['level'] == 'FAIL')
    speffect_ids = None
    for x in items:
        key = _key(x)
        owner_unchanged = (x.get('function') not in changed and
                           (x.get('function') != '<top-level>' or source == before))
        art = x.get('swordArtType') if x.get('check') == 'hks-behavior-event' else None
        if x['level'] == 'FAIL' and art is not None and inherited[key]:
            if not art_evidence_read:
                art_evidence = art_scope.availability(pk, roots, source); art_evidence_read = True
            if art_evidence is not None and art not in art_evidence['values']:
                inherited[key] -= 1
                x.update(level='INFO', scope='UNCHANGED_UNAVAILABLE_SWORD_ART', originalLevel='FAIL',
                         message='战技分支与基底相同，且有效 PARAM、语义映射及常量写入不能进入；仅记录残留')
                continue
        effect = x.get('spEffectGuard') if x.get('check') == 'hks-behavior-event' else None
        if x['level'] == 'FAIL' and effect is not None and inherited[key]:
            if speffect_ids is None:
                speffect_ids = _speffect_ids(pk, roots)
            if speffect_ids is not None and effect not in speffect_ids:
                inherited[key] -= 1
                x.update(level='INFO', scope='UNCHANGED_UNAVAILABLE_SPEFFECT', originalLevel='FAIL',
                         message='SpEffect 守卫分支与基底相同，且有效 SpEffectParam 没有该行，无法进入；仅记录残留')
                continue
        if art in newly_available:
            owner_unchanged = False
        if x['level'] == 'FAIL' and owner_unchanged and inherited[key]:
            inherited[key] -= 1
            x.update(level='INFO', scope='INHERITED_UNCHANGED')
    contracts = []; covered = set(); explicit_functions = set(); explicit_literals = set()
    covered_literals = set(); required_literals = set(); dependency_functions = set()
    current_functions = runtime.functions(source)
    prior_functions = runtime.functions(before) if before else {}
    if dispatch_profile:
        explicit_path = pk.proj(dispatch_profile)
        declared = pk.load_json(explicit_path)
        bound = contract_inputs.bindings(declared, explicit_path, current_functions, prior_functions)
        explicit_functions.update(bound['functions'] & current_functions.keys())
        _, explicit_literals = contract_inputs.changed_literals(source, before, declared, bound)
        covered.update(explicit_functions)
        covered_literals.update(explicit_literals)
        # The normal assets wrapper below executes this exact declared profile;
        # declaration alone never adds a passing result here.
        contracts.append(dict(profile=str(dispatch_profile), status='PENDING_EXPLICIT_AUDIT'))
    if changed & {'DrawStanceNoSyncLoop_Upper_onUpdate', 'ArtsStanceCommonFunction'}:
        result = runtime.wild_strikes_contract(source)
        covered.add('DrawStanceNoSyncLoop_Upper_onUpdate')
        contracts.append(dict(name='native-wild-strikes-turn', **result))
        if result['status'] != 'PASS':
            items.append(dict(level='FAIL', check='native-shared-callback',
                message='盲击 10／拉纳 721 的共用架势回调误开下半身急转身；检查真实 enable_turn 参数', cases=result['cases']))
    for filename, triggers in DISPATCH_RULES:
        if 'NRCurvedRouteUpdate' not in current_functions:
            continue
        profile = PROFILES / filename
        definition = json.loads(profile.read_text(encoding='utf-8-sig'))
        bound = contract_inputs.bindings(definition, profile, current_functions, prior_functions)
        affected = changed & (bound['functions'] | bound['stubbedFunctions'] | triggers)
        literal_changes, literal_coverage = contract_inputs.changed_literals(source, before, definition, bound)
        dependency_functions.update(affected)
        required_literals.update(literal_changes)
        if not affected and not literal_changes:
            continue
        inputs = dict(changedFunctions=sorted(affected), changedLiterals=sorted(literal_changes),
                      stubbedFunctions=sorted(affected & bound['stubbedFunctions']))
        if dispatch_profile and affected <= explicit_functions and literal_changes <= explicit_literals:
            contracts.append(dict(profile=str(profile), status='REPLACED_BY_EXPLICIT_CONTRACT',
                                  replacement=str(dispatch_profile), **inputs))
            continue
        if not affected & bound['functions'] and not literal_changes & literal_coverage:
            contracts.append(dict(profile=str(profile), status='CHANGED_INPUTS_NOT_EXERCISED', **inputs))
            continue
        report = work / (profile.stem + '.json')
        if report.exists(): report.unlink()
        process = subprocess.run([sys.executable, '-B', '-X', 'utf8', str(PROFILES.parent/'SourceDispatchAudit.py'),
                                  '--source', str(source_path), '--profile', str(profile), '--report', str(report)],
                                 capture_output=True, text=True, encoding='utf-8')
        result = pk.load_json(report) if report.is_file() else {'status': 'FAIL', 'error': process.stderr[-2000:]}
        covered.update(bound['functions'] & current_functions.keys())
        covered_literals.update(literal_coverage)
        contracts.append(dict(profile=str(profile), report=str(report), status=result['status'],
                              caseCount=result.get('caseCount'), **inputs))
        if process.returncode or result['status'] != 'PASS':
            items.append(dict(level='FAIL', check='hks-default-dispatch',
                              message=f'{filename} failed; see {report}', error=result.get('error')))
    # A definition-only conditional check cannot excuse a changed producer.
    lifecycle_names = {'NRCurvedPlungingUpdate', 'NRCurvedRouteUpdate', 'GetConstVariable'}
    if changed & lifecycle_names and 'NRCurvedPlungingUpdate' in runtime.functions(source):
        reg_path = g.effective_file(roots, 'regulation.bin')
        if reg_path is None: raise ValueError('Conditional producer needs effective regulation')
        reg = pk.Regulation('nr', str(reg_path))
        rows = reg.column('SpEffectParam', ['stateInfo'])
        owners = {}
        for state in (32069, 32070):
            found = [r['id'] for r in rows if r['cells']['stateInfo'] == state]
            if len(found) != 1: raise ValueError('Conditional producer state owner absent/ambiguous: ' + str(state))
            owners[state] = found[0]
        result = runtime.check_lifecycle(source, owners, runtime.avionette_profile(owners))
        contracts.append(dict(name='avionette-condition-lifecycle', **result))
        covered.add('NRCurvedPlungingUpdate')
        if result['status'] != 'PASS':
            items.append(dict(level='FAIL', check='attack-state-lifecycle', message='跳攻状态 producer 生命周期失败', cases=result['cases']))
    needed = dispatch_functions(source, changed) | dependency_functions
    uncovered = sorted(needed - covered)
    uncovered_literals = sorted(required_literals - covered_literals)
    items.extend(float32_id_items(source, before))
    items.extend(debug_slot_items(source, before, paths[1] in changed_inputs))
    if uncovered or uncovered_literals:
        items.append(dict(level='FAIL', check='hks-dispatch-contract-required', functions=uncovered,
                          literalInputs=uncovered_literals,
                          message='改变的派发、辅助函数或路由数据没有真实执行覆盖；需提供 --hks-dispatch-profile，替身不能计作覆盖'))
    return dict(status='FAIL' if any(x['level'] == 'FAIL' for x in items) else 'PASS',
                source=str(source_path), sourceSha256=g.digest(source_path), changedInputs=changed_inputs,
                changedFunctions=sorted(changed), requiredDispatchFunctions=sorted(needed),
                requiredLiteralInputs=sorted(required_literals),
                contracts=contracts, items=items, gameplayVerified=False,
                swordArtAvailability=art_evidence, newlyAvailableSwordArtTypes=sorted(newly_available))
