"""Prepare exact WWISE_OBJECTS imports for selected music decision branches.

The source and target can have different State argument positions. Existing
target arguments, branches, child order, transition rules and unrelated nodes
are preserved. Output is a payload plan for ComponentReplay, not installation.
"""
from __future__ import annotations
import argparse,collections,copy,json,pathlib,subprocess,sys

TOOL=pathlib.Path(__file__).resolve().parent
sys.path.insert(0,str(TOOL.parent/'EldenNR-ComponentReplay'))
from semantic_compose import file_hash,identity,relative
from build_support import save
from wwise_state_groups import decode,bank_lib
from wwise_node_delta import index_nodes
from wwise_runtime_graph import body,base_params,node_children,music_tree_nodes,closure,inspect_graph,order_nodes,music_switch_added_children
from text_audio_batch import audio_batch

def require(ok,message):
    if not ok:raise ValueError('MUSIC_BRANCH_IMPORT_'+message)

def validate_tree(node):
    kind,value=body(node)
    require(kind=='MusicSwitchContainer','ROOT_TYPE')
    arguments=[a['group_id'] for a in value['arguments']]
    require(len(arguments)==len(set(arguments))==value['tree_depth'],'ARGUMENT_IDENTITIES')
    require(len(value['group_types'])==len(arguments) and set(value['group_types'])=={'State'},'STATE_ARGUMENTS_REQUIRED')
    seen={}
    for path,entry in music_tree_nodes(value['tree']):
        require(path not in seen,'DUPLICATE_TREE_PATH')
        require(entry['child_count']==len(entry['children']),'TREE_COUNT')
        require(len({c['key'] for c in entry['children']})==len(entry['children']),'DUPLICATE_CHILD_KEY')
        require(len(path)<=len(arguments)+1,'TREE_DEPTH')
        require(not entry['children'] or entry['node_id']==0,'NONTERMINAL_PLAYBACK_NODE')
        require(not entry['node_id'] or len(path)==len(arguments)+1,'INCOMPLETE_PLAYBACK_PATH')
        seen[path]=entry
    require(value['tree_size']==12*len(seen),'TREE_SIZE')
    children=node_children(value)
    require(children['count']==len(children['items'])==len(set(children['items'])),'ROOT_CHILDREN')
    return arguments,seen

def unregistered_leaves(node):
    value=body(node)[1];registered=set(node_children(value)['items'])
    return {entry['node_id'] for _,entry in music_tree_nodes(value['tree']) if entry['node_id']}-registered

def tree_core(entry):
    return {k:v for k,v in entry.items() if k not in {'first_child_index','child_count','children'}}

def root_core(node):
    value=copy.deepcopy(node);value.pop('size',None)
    kind,params=body(value);params.pop('tree');params.pop('tree_size')
    child=node_children(params);child['items']=[];child['count']=0
    return identity(value)

def normalize_positions(tree):
    pending=collections.deque([tree]);next_index=1
    while pending:
        entry=pending.popleft();children=entry['children']
        entry['child_count']=len(children)
        entry['first_child_index']=next_index if children else 0
        next_index+=len(children);pending.extend(children)
    require(next_index<65536,'TREE_INDEX_OVERFLOW')
    return next_index

def merge_branches(source,target,selected):
    sargs,sp=validate_tree(source);targs,tp=validate_tree(target)
    require(all(i in targs for i in sargs),'TARGET_MISSING_SOURCE_ARGUMENT')
    require([i for i in targs if i in set(sargs)]==sargs,'SOURCE_ARGUMENT_ORDER_CHANGED')
    require(set(selected)<=set(node_children(body(source)[1])['items']),'UNREGISTERED_SELECTED_CHILD')
    require(not set(selected)&set(node_children(body(target)[1])['items']),'TARGET_CHILD_OCCUPIED')
    chosen={i:[p for p,t in sp.items() if t['node_id']==i] for i in selected}
    require(all(len(p)==1 for p in chosen.values()),'SELECTED_CHILD_REQUIRES_ONE_COMPLETE_PATH')
    result=copy.deepcopy(target);rb=body(result)[1];records=[]
    for child_id in selected:
        path=chosen[child_id][0];require(path[0]==rb['tree']['key'],'ROOT_KEY_CHANGED')
        keys=dict(zip(sargs,path[1:]));mapped=(path[0],)+tuple(keys.get(g,0) for g in targs)
        require(mapped not in tp,'TARGET_PATH_OCCUPIED')
        parent=rb['tree']
        for depth,key in enumerate(mapped[1:],1):
            require(parent['node_id']==0,'TARGET_PARENT_IS_PLAYBACK_LEAF')
            found=next((c for c in parent['children'] if c['key']==key),None)
            # Source weights/probabilities are copied only for matching source
            # decision levels. Added target-only State levels use wildcard 0.
            source_depth=1+sum(g in keys for g in targs[:depth])
            source_entry=sp[path[:source_depth]]
            if found is None:
                found={'key':key,'node_id':0,'first_child_index':0,'child_count':0,
                       'weight':source_entry['weight'],'probability':source_entry['probability'],'children':[]}
                parent['children'].append(found)
                parent['children'].sort(key=lambda c:c['key'])
            else:
                require(found['weight']==source_entry['weight'] and found['probability']==source_entry['probability'],'EXISTING_PATH_POLICY_DIFFERS')
            parent=found
        require(not parent['children'] and parent['node_id']==0,'TARGET_LEAF_OCCUPIED')
        parent['node_id']=child_id
        records.append({'childId':child_id,'sourcePath':list(path),'targetPath':list(mapped)})
    c=node_children(rb);c['items']+=list(selected);c['count']=len(c['items'])
    count=normalize_positions(rb['tree']);rb['tree_size']=12*count
    result['size']=target['size']+4*len(selected)+rb['tree_size']-body(target)[1]['tree_size']
    _,rp=validate_tree(result)
    require(root_core(result)==root_core(target),'TARGET_NON_BRANCH_FIELDS_CHANGED')
    # Existing unselected native/source branches can already lack child-list
    # registration. Preserve their exact projection; selected imported children
    # are individually registered and checked through the complete runtime graph.
    require(unregistered_leaves(result)==unregistered_leaves(target),'NEW_UNREGISTERED_LEAF')
    require(all(p in rp and tree_core(t)==tree_core(rp[p]) for p,t in tp.items()),'OLD_TREE_PROJECTION_CHANGED')
    new_leaves={p:t['node_id'] for p,t in rp.items() if t['node_id'] and p not in tp}
    require(new_leaves=={tuple(r['targetPath']):r['childId'] for r in records},'UNSELECTED_NEW_LEAF')
    require(music_switch_added_children(target,result)==set(selected),'NOT_EXACT_ADDITIVE_MUSIC_BRANCH')
    return result,records,len(tp)

def run(config):
    require(set(config)=={'schemaVersion','project','physicalPath','input','inputSha256','source','sourceSha256','rootId','children','work'},'UNKNOWN_CONFIG_FIELDS')
    require(config['schemaVersion']==1,'SCHEMA')
    project=pathlib.Path(config['project']).resolve();work=pathlib.Path(config['work']).resolve()
    require(work.is_relative_to(project/'work') and not work.exists(),'FRESH_TASK_WORK_REQUIRED')
    source=pathlib.Path(config['source']).resolve();target=pathlib.Path(config['input']).resolve();root_id=config['rootId'];children=config['children'];physical=relative(config['physicalPath'])
    require(physical.startswith('sd/') and physical.endswith('.bnk'),'PHYSICAL_BANK_PATH')
    require(type(root_id)is int and type(children)is list and bool(children) and len(children)==len(set(children)),'INVALID_SELECTORS')
    require(all(type(i)is int and 0<i<2**32 and i!=root_id for i in children),'INVALID_CHILD_ID')
    require(file_hash(source)==config['sourceSha256'] and file_hash(target)==config['inputSha256'],'SOURCE_PIN_DIFFERS')
    work.mkdir(parents=True)
    indexes=[index_nodes(decode(project,p,work/'decode')) for p in (source,target)]
    require(all(root_id in i for i in indexes),'MISSING_ROOT')
    si,ti=indexes;merged,branches,old_tree_count=merge_branches(si[root_id],ti[root_id],children)
    active,ancestors=closure(si,children)
    require(root_id in ancestors and all(base_params(body(si[i])[1]).get('direct_parent_id',0) in active|{root_id} for i in active),'SELECTED_CLOSURE_PARENT')
    require(not active&set(ti),'SELECTED_CLOSURE_ID_OCCUPIED')
    require(all(body(si[i])[0] in {'MusicSwitchContainer','MusicRandomSequenceContainer','MusicSegment','MusicTrack'} for i in active),'SELECTED_CLOSURE_TYPE')
    require(not any(body(si[i])[0]=='MusicTrack' and any(s['source_type']!='Streaming' for s in body(si[i])[1]['sources']) for i in active),'STREAMING_MUSIC_ONLY')
    nodes=dict(ti);nodes.update({i:si[i] for i in active});nodes[root_id]=merged
    graph=inspect_graph(nodes,active)
    require(not graph['errors'],'SELECTED_GRAPH_'+str(graph['errors']))
    payload=work/'payload';payload.mkdir()
    codec=project/'tools/WwiseEventPort/bin/eldennr-wwise-scoped.exe'
    document=payload/'merged-root.json';encoded=payload/'merged-root.hirc';reread=payload/'merged-root-readback.json';save(document,merged)
    for command,label in [(['encode-node',str(document),str(encoded)],'encode-root'),(['decode-node',str(encoded),str(reread)],'decode-root')]:
        r=subprocess.run([str(codec)]+command,capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=300)
        (work/(label+'.log')).write_text(r.stdout+r.stderr,encoding='utf-8')
        require(r.returncode==0,'SCOPED_CODEC_'+label)
    require(json.loads(reread.read_bytes())==merged,'ROOT_TYPED_READBACK_CHANGED')
    lib=bank_lib();sr=lib.parse_bank(source);tr=lib.parse_bank(target)
    objects=[]
    for i in sorted(active):
        p=payload/(str(i)+'.hirc');p.write_bytes(sr.hirc[i].raw)
        objects.append({'id':i,'before':None,'after':file_hash(p),'payload':'payload/'+p.name})
    objects.append({'id':root_id,'before':lib.sha256(tr.hirc[root_id].raw),'after':file_hash(encoded),'payload':'payload/'+encoded.name})
    raw_hash={r['id']:r['after'] for r in objects}
    edges=[{'dependencyId':a,'consumerId':b,'dependencyType':nodes[a]['body_type'],'consumerType':nodes[b]['body_type'],'dependencySha256':raw_hash[a],'consumerSha256':raw_hash[b]} for a,b in sorted(graph['dependencies']) if a in raw_hash and b in raw_hash]
    batch={'kind':'WWISE_OBJECTS','physicalPath':physical,'spec':{'objects':objects,'wems':[],'metadata':[],'layout':{'orderBefore':edges}}}
    save(work/'batch.json',batch)
    group={'physicalPath':physical,'tasks':[dict(batch,componentRoot=str(work),componentId='music-branch-engineering-check',operationRefs=['music-branches'])]}
    proof_bank=work/'branch-import-readback.bnk'
    receipt=audio_batch(project,group,target,proof_bank,False)
    require(receipt['status']=='APPLIED','PUBLIC_WRITER_DID_NOT_APPLY')
    checked=lib.parse_bank(proof_bank);checked_nodes=index_nodes(decode(project,proof_bank,work/'readback'))
    require(set(checked_nodes)==set(nodes) and all(identity(checked_nodes[i])==identity(n) for i,n in nodes.items()),'WHOLE_BANK_TYPED_READBACK')
    require(all(checked.hirc[i].raw==n.raw for i,n in tr.hirc.items() if i!=root_id),'UNOWNED_HIRC_CHANGED')
    require(checked.wem==tr.wem,'TARGET_MEDIA_CHANGED')
    metadata=lambda b:[(c.tag,c.payload) for c in b.chunks if c.tag not in (b'HIRC',b'DIDX',b'DATA')]
    require(metadata(checked)==metadata(tr),'TARGET_METADATA_CHANGED')
    read_graph=inspect_graph(checked_nodes,active)
    require(not read_graph['errors'] and checked.hirc_order==order_nodes(checked.hirc_order,read_graph['dependencies']),'WHOLE_BANK_RUNTIME_GRAPH')
    require(file_hash(source)==config['sourceSha256'] and file_hash(target)==config['inputSha256'],'INPUT_CHANGED_DURING_IMPORT')
    proof={'status':'PASS','sourceSha256':config['sourceSha256'],'targetSha256':config['inputSha256'],'outputSha256':file_hash(proof_bank),'rootId':root_id,'branches':branches,'importedNodes':sorted(active),'preservedTargetArguments':body(ti[root_id])[1]['arguments'],'preservedOldTreeNodes':old_tree_count,'preservedOldHircObjectsByteExact':len(tr.hirc)-1,'preservedAllTargetMediaAndMetadata':True,'preservedTargetRootNonBranchFields':True,'preservedUnselectedUnregisteredLeaves':sorted(unregistered_leaves(ti[root_id])),'codecSha256':file_hash(codec),'publicWriterReceipt':receipt,'batch':str(work/'batch.json'),'gameplayVerified':False}
    save(work/'proof.json',proof)
    return proof

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--config',required=True);a=p.parse_args()
    report=run(json.loads(pathlib.Path(a.config).read_bytes()))
    print(json.dumps({k:report[k] for k in ('status','rootId','importedNodes','preservedOldTreeNodes','preservedOldHircObjectsByteExact','batch')},ensure_ascii=True))
