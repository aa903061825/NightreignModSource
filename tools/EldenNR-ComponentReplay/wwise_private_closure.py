"""Source-bound private playback graphs, rewriting only typed HIRC references."""
import copy
from wwise_node_delta import node_id


def clone_nodes(source_nodes, id_map, external_parents=(), external_targets=(), media_map=None, preserve_event_ids=()):
    id_map={int(k):int(v) for k,v in id_map.items()}
    source={node_id(n):n for n in source_nodes}
    if len(source)!=len(source_nodes) or set(source)!=set(id_map):
        raise ValueError('Private audio map must cover each declared source node exactly once')
    stable=set(map(int,preserve_event_ids))
    if any(i not in source or set(source[i]['body'])!={'Event'} or id_map[i]!=i for i in stable):
        raise ValueError('Only explicitly named Event identities may be preserved')
    if len(set(id_map.values()))!=len(id_map) or any(i<=0 or i>0xffffffff for i in id_map.values()) or (set(id_map)&set(id_map.values()))!=stable:
        raise ValueError('Private audio IDs must be unique new uint32 identities')
    media_map={int(k):int(v) for k,v in (media_map or {}).items()}
    if len(set(media_map.values()))!=len(media_map) or set(media_map)&set(media_map.values()) or any(i<=0 or i>0xffffffff for i in (*media_map,*media_map.values())):
        raise ValueError('Private media IDs must be unique new uint32 identities')
    parents=set(map(int,external_parents));targets=set(map(int,external_targets))
    def rewrite(nodes,mapping,media_mapping):
        result=[]
        used_media=set()
        def edge(id_,allowed=()):
            if id_ in mapping:return mapping[id_]
            if id_ in allowed:return id_
            raise ValueError('Undeclared external playback reference: '+str(id_))
        for original in nodes:
            n=copy.deepcopy(original);kind,body=next(iter(n['body'].items()))
            if kind not in ('Event','Action','Sound','RandomSequenceContainer','LayerContainer','ActorMixer'):
                raise ValueError('Unsupported private playback node type: '+kind)
            n['id']={'Hash':mapping[node_id(n)]}
            if kind=='Event':
                if body['action_count']!=len(body['actions']):raise ValueError('Event action count mismatch')
                body['actions']=[edge(i) for i in body['actions']]
            elif kind=='Action':
                if body['is_bus']!=0 or set(body['params']) not in ({'Play'},{'StopE'},{'StopEO'}):
                    raise ValueError('Only direct Play/Stop actions can be cloned')
                for param in body['params'].values():
                    if param.get('except',{}).get('exceptions'):raise ValueError('Action exception references need explicit support')
                body['external_id']=edge(body['external_id'],targets)
            else:
                base=body['node_base_params'];base['direct_parent_id']=edge(base['direct_parent_id'],parents)
                if kind!='Sound':
                    children=body['children']
                    if children['count']!=len(children['items']):raise ValueError('Playback child count mismatch')
                    children['items']=[edge(i) for i in children['items']]
                if kind=='RandomSequenceContainer':
                    playlist=body['playlist']
                    if playlist['count']!=len(playlist['items']):raise ValueError('Playback playlist count mismatch')
                    for item in playlist['items']:item['play_id']=edge(item['play_id'])
                if kind=='LayerContainer' and (body['layer_count'] or body['layers']):
                    raise ValueError('Layer association references need explicit support')
                if kind=='Sound' and media_mapping:
                    media=body.get('bank_source_data',{}).get('media_information',{})
                    old=media.get('source_id')
                    if old in media_mapping:
                        media['source_id']=media_mapping[old];used_media.add(old)
            result.append(n)
        if used_media!=set(media_mapping):raise ValueError('Private media mapping has no typed Sound consumer')
        return result
    cloned=rewrite(source_nodes,id_map,media_map)
    restored=rewrite(cloned,{v:k for k,v in id_map.items()},{v:k for k,v in media_map.items()})
    for original,restored_node in zip(source_nodes,restored):
        restored_node['id']=original['id']
        if restored_node!=original:raise ValueError('Private graph changed undeclared source semantics')
    return cloned


def verify_clone_plan(source_index,plan,patch_nodes,identity):
    bindings=plan['sourceNodes'];nodes=[]
    for row in bindings:
        node=source_index[int(row['id'])]
        if identity(node)!=row['semanticSha256']:raise ValueError('Private audio source node identity differs')
        nodes.append(node)
    cloned=clone_nodes(nodes,plan['idMap'],plan['externalParents'],plan['externalTargets'],plan.get('mediaMap'),plan.get('preserveEventIds',()))
    actual={int(n['id']):n for n in patch_nodes}
    for node in cloned:
        id_=node_id(node);patch=actual.get(id_)
        if patch is None or patch['mode']!='ADD' or patch['baseSemanticSha256'] is not None or patch['node']!=node:
            raise ValueError('Private audio node patch differs from its source-bound clone plan')
    return cloned
