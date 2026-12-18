"""Scoped runtime structure checks using only typed Wwise references.

Parent registration is ownership-sensitive: missing edges are reported, never
invented. Ordering alone can be repaired without changing any object body.
"""
import heapq


def body(node):
    return next(iter(node['body'].items()))


def base_params(value):
    # Explicit schema paths, including music containers; no integer scanning.
    for key in ('node_base_params', 'music_node_params', 'music_trans_node_params'):
        if key in value:
            return value[key] if key == 'node_base_params' else base_params(value[key])
    return {}


def modulator_references(value):
    """Only typed RTPC modulator references; ordinary game parameters are not HIRC IDs."""
    result = set()
    if isinstance(value, dict):
        if value.get('rtpc_type') == 'Modulator':
            result.add(int(value['id']))
        for child in value.values():
            result.update(modulator_references(child))
    elif isinstance(value, list):
        for child in value:
            result.update(modulator_references(child))
    return result


def node_children(value):
    """Actual typed child list, including the nested music node schema."""
    for key in ('music_trans_node_params', 'music_node_params'):
        if key in value:
            return node_children(value[key])
    return value.get('children')


def music_tree_nodes(tree, path=()):
    path = path + (tree['key'],)
    yield path, tree
    for child in tree['children']:
        yield from music_tree_nodes(child, path)


def music_switch_added_children(before, after):
    """Prove an additive decision branch without selecting old music siblings."""
    import copy
    from semantic_compose import identity
    if body(before)[0] != 'MusicSwitchContainer' or body(after)[0] != 'MusicSwitchContainer':
        return None
    old, new = node_children(body(before)[1]), node_children(body(after)[1])
    if not isinstance(old, dict) or not isinstance(new, dict):
        return None
    a, b = old['items'], new['items']
    if (old['count'] != len(a) or new['count'] != len(b)
        or len(a) != len(set(a)) or len(b) != len(set(b))
        or [i for i in b if i in set(a)] != a or set(a) - set(b)):
        return None
    added = set(b) - set(a)
    if not added:
        return None
    def core(node):
        node = copy.deepcopy(node); node.pop('size', None)
        value = body(node)[1]
        node_children(value)['items'] = []; node_children(value)['count'] = 0
        value.pop('tree'); value.pop('tree_size')
        return identity(node)
    if core(before) != core(after):
        return None
    trees = []
    for n in (before, after):
        v = body(n)[1]; entries = list(music_tree_nodes(v['tree']))
        if len({p for p, _ in entries}) != len(entries) or v['tree_size'] != 12 * len(entries):
            return None
        if any(t['child_count'] != len(t['children']) for _, t in entries):
            return None
        trees.append(dict(entries))
    x, y = trees
    def tree_core(t):
        return {k:v for k,v in t.items() if k not in ('children', 'child_count', 'first_child_index')}
    if set(x) - set(y) or any(tree_core(t) != tree_core(y[p]) for p,t in x.items()):
        return None
    new_entries = [t for p,t in y.items() if p not in x]
    if {t['node_id'] for t in new_entries if t['node_id']} != added:
        return None
    if any(t['node_id'] and t['children'] for t in new_entries):
        return None
    return added


def links(node):
    kind, value = body(node)
    refs = list(modulator_references(value))
    if kind == 'Event':
        refs.extend(value.get('actions', []))
    elif kind == 'Action':
        params = value.get('params', {})
        direct = isinstance(params, dict) and set(params) <= {'Play', 'StopE', 'StopEO'}
        nested_event = params == 'PlayEvent' and value.get('action_type') == 0x2103
        if not value.get('is_bus') and (direct or nested_event):
            refs.append(value.get('external_id', 0))
    else:
        refs.extend((node_children(value) or {}).get('items', []))
        if kind == 'MusicSwitchContainer':
            refs.extend(t['node_id'] for _,t in music_tree_nodes(value['tree']) if t['node_id'])
        elif kind == 'MusicRandomSequenceContainer':
            refs.extend(t['segment_id'] for t in value['playlist_items'] if t['segment_id'])
        playlist = value.get('playlist')
        if playlist is not None:
            if kind == 'MusicTrack' and isinstance(playlist, list):
                # MusicTrack source_id is media, not a HIRC object reference.
                refs.extend(p.get('event_id', 0) for p in playlist)
            elif isinstance(playlist, dict):
                refs.extend(p['play_id'] for p in playlist.get('items', []))
            else:
                raise ValueError(f'Unsupported typed playlist structure: {kind}')
    if kind == 'SwitchContainer':
        refs.extend(i for group in value.get('switch_groups', []) for i in group.get('nodes', []))
        refs.extend(param.get('node_id', 0) for param in value.get('switch_params', []))
    return {int(i) for i in refs if i}


def closure(index, selected):
    found = set()
    pending = list(map(int, selected))
    # Descendants are executable payload. Ancestors contribute inheritance but
    # their unrelated siblings do not become selected payload.
    while pending:
        i = pending.pop()
        if i in found or i not in index:
            continue
        found.add(i)
        pending.extend(links(index[i]) - found)
    inherited = set()
    for i in list(found):
        parent = base_params(body(index[i])[1]).get('direct_parent_id', 0)
        while parent and parent in index and parent not in inherited:
            inherited.add(parent)
            parent = base_params(body(index[parent])[1]).get('direct_parent_id', 0)
    return found, inherited


def playback_targets(index, event_id):
    """Concrete Play targets; a PlayEvent may also call a stop-only Event."""
    targets, visited, pending = set(), set(), [int(event_id)]
    while pending:
        current = pending.pop()
        if current in visited or current not in index or body(index[current])[0] != 'Event':
            continue
        visited.add(current)
        for action_id in body(index[current])[1].get('actions', []):
            if action_id not in index or body(index[action_id])[0] != 'Action':
                continue
            action = body(index[action_id])[1]
            if action.get('is_bus'):
                continue
            params = action.get('params', {})
            if isinstance(params, dict) and set(params) == {'Play'}:
                targets.add(action.get('external_id', 0))
            elif params == 'PlayEvent' and action.get('action_type') == 0x2103:
                pending.append(action.get('external_id', 0))
    targets.discard(0)
    return targets


def select_parent_edge_deltas(before, after, selected):
    """Pure additive parent registrations select new children, not old siblings.

    A parent reached by an actual playback path is still traversed by closure.
    Core changes, removals, reordered old children, or malformed counts retain
    full validation. No missing reference is accepted or suppressed here.
    """
    from wwise_node_delta import parent_core
    selected=set(selected);proof=[]
    for i in list(selected):
        if i not in before or i not in after:continue
        music_added = music_switch_added_children(before[i], after[i])
        if music_added is not None:
            selected.discard(i); selected.update(music_added)
            proof.append({'parentId':i,'addedChildren':sorted(music_added),'scope':'EXACT_ADDITIVE_MUSIC_DECISION_BRANCH'})
            continue
        old=body(before[i])[1].get('children');new=body(after[i])[1].get('children')
        if not isinstance(old,dict) or not isinstance(new,dict):continue
        a=old.get('items',[]);b=new.get('items',[])
        if (old.get('count')!=len(a) or new.get('count')!=len(b)
            or len(a)!=len(set(a)) or len(b)!=len(set(b))):continue
        added=set(b)-set(a)
        if not added or [x for x in b if x in set(a)]!=a or set(a)-set(b):continue
        if parent_core(before[i])!=parent_core(after[i]):continue
        selected.discard(i);selected.update(added)
        proof.append({'parentId':i,'addedChildren':sorted(added),'coreSha256':parent_core(after[i])})
    return selected,proof


def inspect_graph(index, selected, consumers=()):
    selected = set(map(int, selected))
    declared={int(c['playEventId']) for c in consumers}
    for consumer in consumers:
        selected.add(int(consumer['playEventId']))
        if consumer.get('stopEventId') is not None:selected.add(int(consumer['stopEventId']))
    active, ancestors = closure(index, selected)
    errors = []
    dependencies = set()
    def error(i, reason, **extra):
        errors.append(dict(nodeId=i, reason=reason, **extra))
    for i in sorted(selected - index.keys()):
        error(i, 'MISSING_SELECTED_AUDIO_NODE')
    for i in sorted(active | ancestors):
        kind, value = body(index[i])
        for ref in modulator_references(value):
            if ref not in index:
                error(i, 'MISSING_RTPC_MODULATOR', referenceId=ref)
            else:
                dependencies.add((ref, i))
        for prop in base_params(value).get('node_initial_params',{}).get('prop_initial_values',[]):
            attenuation=prop.get('AttenuationID')
            if attenuation in index:dependencies.add((attenuation,i))
        parent = base_params(value).get('direct_parent_id', 0)
        if parent:
            if parent not in index:
                error(i, 'MISSING_AUDIO_PARENT', parentId=parent)
            else:
                children = node_children(body(index[parent])[1])
                if children is not None and i not in children.get('items', []):
                    error(i, 'AUDIO_PARENT_CHILD_REGISTRATION_MISSING', parentId=parent)
                dependencies.add((i, parent))
        if i not in active:
            continue
        for ref in sorted(links(index[i])):
            if ref not in index:
                error(i, 'MISSING_TYPED_AUDIO_REFERENCE', referenceId=ref)
            else:
                dependencies.add((ref, i))
        children = node_children(value)
        if children is not None:
            ids = children.get('items', [])
            if children.get('count') != len(ids) or len(ids) != len(set(ids)):
                error(i, 'INVALID_AUDIO_CHILD_COUNT_OR_DUPLICATE')
            for child in ids:
                if child in index:
                    claimed = base_params(body(index[child])[1]).get('direct_parent_id')
                    if claimed is not None and claimed != i:
                        error(i, 'AUDIO_CHILD_PARENT_MISMATCH', childId=child, claimedParentId=claimed)
        if kind == 'SwitchContainer':
            groups=value.get('switch_groups', []);params=value.get('switch_params', [])
            child_ids=set(value.get('children', {}).get('items', []))
            if value.get('switch_group_count')!=len(groups) or value.get('switch_param_count')!=len(params):
                error(i,'INVALID_TYPED_SWITCH_COUNT')
            if any(group.get('node_count')!=len(group.get('nodes', [])) or not set(group.get('nodes', []))<=child_ids for group in groups):
                error(i,'INVALID_TYPED_SWITCH_ASSOCIATION')
            if {param.get('node_id') for param in params}!=child_ids:
                error(i,'INVALID_TYPED_SWITCH_CHILD_PARAMETERS')
        if kind == 'Event' and value.get('action_count') != len(value.get('actions', [])):

            error(i, 'INVALID_AUDIO_ACTION_COUNT')
        if kind in ('MusicSwitchContainer','MusicRandomSequenceContainer'):
            trans = value['music_trans_node_params']
            for rule in trans['transition_rules']:
                refs = rule['source_ids'] + rule['destination_ids'] + [rule['transition_object']['segment_id']]
                for ref in refs:
                    if ref > 0 and ref not in index:
                        error(i, 'MISSING_TYPED_MUSIC_TRANSITION_REFERENCE', referenceId=ref)
    # Lifecycle is consumer-specific. Require exactly the declared stop Event
    # and a Stop action on the Play subtree/ancestor, never any same-name sound.
    inferred=[]
    for i in sorted(selected-declared):
        if i not in index or body(index[i])[0]!='Event':continue
        actions=body(index[i])[1].get('actions',[])
        if any(a in index and body(index[a])[0]=='Action' and 'Play' in body(index[a])[1].get('params',{}) for a in actions):
            inferred.append({'playEventId':i})
    for consumer in list(consumers)+inferred:
        play = int(consumer['playEventId'])
        stop = consumer.get('stopEventId')
        if play not in index or body(index[play])[0] != 'Event':
            error(play, 'MISSING_CONSUMER_PLAY_EVENT'); continue
        played, inherited = closure(index, [play])
        loops = []
        for i in played:
            kind, value = body(index[i])
            props = {k:v for p in base_params(value).get('node_initial_params', {}).get('prop_initial_values', []) for k,v in p.items()}
            if kind == 'Sound' and props.get('Loop') == 0:
                loops.append(i)
        if not consumer.get('requiresStop', False) and not loops and stop is None:
            continue
        if stop is None or int(stop) not in index or body(index[int(stop)])[0] != 'Event':
            reason='MISSING_LOOP_LIFECYCLE_CONTRACT' if consumer in inferred else 'MISSING_CONSUMER_STOP_EVENT'
            error(play, reason, stopEventId=stop, infiniteLoopSoundNodes=sorted(loops)); continue
        actions = body(index[int(stop)])[1].get('actions', [])
        stop_targets=set()
        for action in actions:
            if action not in index or body(index[action])[0] != 'Action':
                continue
            value = body(index[action])[1]
            target=value.get('external_id')
            if set(value.get('params', {})) in ({'StopE'}, {'StopEO'}) and not value.get('is_bus') and target in played | inherited and base_params(body(index[target])[1]):
                stop_targets.add(target)
        play_targets=playback_targets(index, play)
        required=set(loops) or play_targets
        uncovered=[]
        for target in required:
            chain=set()
            while target and target in index and target not in chain:
                chain.add(target);target=base_params(body(index[target])[1]).get('direct_parent_id',0)
            if not chain & stop_targets:uncovered.append(next(iter(chain),0))
        if not required or uncovered:
            error(play, 'CONSUMER_STOP_DOES_NOT_TARGET_PLAYBACK', stopEventId=int(stop))
    return {'errors': errors, 'dependencies': dependencies, 'checkedNodes': len(active | ancestors),
            'consumerCount': len(consumers), 'lifecycleScope': 'DECLARED_CONSUMERS_AND_SELECTED_LOOPING_PLAY_EVENTS'}

def preserve_accepted_findings(graph,index,accepted,findings):
    """Keep a hash-locked accepted parent-list omission without inventing an edge."""
    from semantic_compose import identity
    from wwise_node_delta import parent_core
    kept=[]
    for finding in findings:
        if finding.get('reason')!='AUDIO_PARENT_CHILD_REGISTRATION_MISSING':
            raise ValueError('Unsupported accepted audio finding')
        child,parent=finding['nodeId'],finding['parentId']
        if child not in accepted or parent not in accepted or child not in index or parent not in index:
            raise ValueError('Accepted audio finding lacks its exact objects')
        if (base_params(body(accepted[child])[1]).get('direct_parent_id')!=parent
            or child in body(accepted[parent])[1].get('children',{}).get('items',[])):
            raise ValueError('Finding is not present in the accepted source')
        if identity(index[child])!=identity(accepted[child]) or parent_core(index[parent])!=parent_core(accepted[parent]):
            raise ValueError('Accepted audio finding changed its child or parent core')
        if finding in graph['errors']:
            graph['errors'].remove(finding);kept.append(finding)
    graph.setdefault('preservedAcceptedFindings',[]).extend(kept)
    return graph


def order_nodes(order, dependencies):
    """Stable topological order; O((nodes + edges) log nodes), unchanged bodies."""
    positions = {i:p for p,i in enumerate(order)}
    if len(positions) != len(order):
        raise ValueError('Duplicate HIRC order identity')
    edges = {(a,b) for a,b in dependencies if a in positions and b in positions}
    if all(positions[a] < positions[b] for a,b in edges):
        return list(order)
    outgoing = {i:[] for i in order}; counts = dict.fromkeys(order, 0)
    for a,b in edges:
        outgoing[a].append(b); counts[b] += 1
    ready = [positions[i] for i in order if not counts[i]]; heapq.heapify(ready)
    result = []
    while ready:
        i = order[heapq.heappop(ready)]; result.append(i)
        for b in outgoing[i]:
            counts[b] -= 1
            if not counts[b]: heapq.heappush(ready, positions[b])
    if len(result) != len(order):
        raise ValueError('Cyclic typed HIRC runtime dependencies')
    return result
