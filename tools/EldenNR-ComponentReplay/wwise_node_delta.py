"""Typed, source-guarded Wwise node/media delta, using the existing bank codec.

No integer scanning, whole bank donor overwrite, or media overwrite on a missing
before value. The output is checked by decoding it and comparing every node,
media file and unmodified metadata section against the assembled document.
"""
import copy
import hashlib
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess
import sys
import uuid
from semantic_compose import component_path, file_hash, identity, read_json
from wwise_runtime_graph import inspect_graph, order_nodes

def node_id(node):
    value=node['id']
    if 'Hash' in value:return int(value['Hash'])
    if 'String' in value:
        result=2166136261
        for b in value['String'].lower().encode('utf-8'):result=((result*16777619)&0xffffffff)^b
        return result
    raise ValueError('Unsupported typed HIRC identity')

def hirc(doc):return next(s['body']['HIRC'] for s in doc['sections'] if 'HIRC' in s['body'])
def index_nodes(doc):
    nodes=hirc(doc)['objects'];index={node_id(n):n for n in nodes}
    if len(nodes)!=len(index):raise ValueError('Duplicate HIRC object identity')
    return index
def parent_core(node):
    value=copy.deepcopy(node);value.pop('size',None)
    body=next(iter(value['body'].values()));body.pop('children',None)
    return identity(value)

def equivalent_sound_media(current,accepted,original_folder,root,spec):
    if not spec.get('allowEquivalentSoundMedia') or current is None:return None
    if set(current.get('body',{}))!={'Sound'} or set(accepted.get('body',{}))!={'Sound'}:return None
    try:
        actual=current['body']['Sound']['bank_source_data']['media_information']['source_id']
        wanted=accepted['body']['Sound']['bank_source_data']['media_information']['source_id']
    except KeyError:return None
    if not isinstance(actual,int) or not isinstance(wanted,int) or actual==wanted:return None
    comparison=copy.deepcopy(accepted)
    comparison['body']['Sound']['bank_source_data']['media_information']['source_id']=actual
    if identity(current)!=identity(comparison):return None
    target_media=original_folder/(str(actual)+'.wem')
    source_media=component_path(root,spec.get('mediaRoot','payload/audio/wem')+'/'+str(wanted)+'.wem')
    if not target_media.is_file() or not source_media.is_file():return None
    source_hash=file_hash(source_media)
    if file_hash(target_media)!=source_hash:return None
    return {'resolution':'IDENTICAL_WEM_BYTES_WITH_DISTINCT_MEDIA_ID','acceptedMediaId':wanted,'preservedTargetMediaId':actual,'wemSha256':source_hash,'soundNonMediaFields':'EXACT'}

def equivalent_stop_actions(current,accepted,current_index,accepted_index,spec):
    if not spec.get('allowEquivalentStopActions') or current is None or set(current.get('body',{}))!={'Event'} or set(accepted.get('body',{}))!={'Event'}:return None
    old=current['body']['Event']['actions'];new=accepted['body']['Event']['actions']
    if not old or len(old)!=len(new):return None
    for actual,wanted in zip(old,new):
        a=copy.deepcopy(current_index.get(actual));b=copy.deepcopy(accepted_index.get(wanted))
        if not a or not b or set(a.get('body',{}))!={'Action'} or set(b.get('body',{}))!={'Action'}:return None
        if set(b['body']['Action']['params']) not in ({'StopE'},{'StopEO'}):return None
        a.pop('id');b.pop('id')
        if a!=b:return None
    comparison=copy.deepcopy(accepted);comparison['body']['Event']['actions']=old
    if comparison!=current:return None
    return {'resolution':'IDENTICAL_COMPLETE_STOP_ACTIONS_WITH_DISTINCT_IDS','preservedActionIds':old,'acceptedActionIds':new}
def media(folder):return {p.name:file_hash(p) for p in folder.glob('*.wem')}
def metadata(doc):
    result=copy.deepcopy([s for s in doc['sections'] if not any(k in s['body'] for k in ('HIRC','DIDX','DATA'))])
    for section in result:
        if 'BKHD' in section['body']:
            body=section['body']['BKHD'];padding=body.get('padding')
            # bnk2json aligns the fixed 20-byte BKHD with zero bytes. Only this
            # proved storage normalization is ignored; all five header fields,
            # nonzero padding and every other metadata section remain guarded.
            if isinstance(padding,list) and not any(padding) and section.get('size')==20+len(padding):
                body.pop('padding');section.pop('size')
    return result

def audio_node_delta_batch(project,group,target,output,inspect_only):
    project=Path(project);target=Path(target);output=Path(output)
    codec=project/'tools/WwiseEventPort/bin/bnk2json.exe'
    tasks=group['tasks'];input_hash=file_hash(target)
    work=output.parent/('typed-node-delta-'+uuid.uuid4().hex);work.mkdir(parents=True,exist_ok=False)
    def run(args,log):
        r=subprocess.run(args,capture_output=True,text=True,encoding='utf-8',errors='replace')
        (work/log).write_text(r.stdout+r.stderr,encoding='utf-8')
        if r.returncode:raise ValueError(f'Wwise codec failed; see {work/log}')
    def decode(bank,label):
        stage=work/(label+'.bnk');folder=work/label
        if not (folder/'soundbank.json').is_file():
            shutil.copy2(bank,stage);run([str(codec),str(stage)],label+'-decode.log')
        return folder,read_json(folder/'soundbank.json')
    original_folder,original=decode(target,'input');doc=copy.deepcopy(original)
    index=index_nodes(doc);original_index=index_nodes(original);nodes=hirc(doc)['objects'];expected_media=media(original_folder)
    conflicts=[];applied=reused=0;parent_witnesses={};sources=[];normalizations=[];resolutions=[]
    positions={node_id(n):p for p,n in enumerate(nodes)};selected=set();consumers=[]
    for task in tasks:
        root=Path(task['componentRoot']);spec=task['spec'];patch_path=component_path(root,spec['payload']);patch=read_json(patch_path)
        if patch.get('schema')!='EldenNR.WwiseNodeDelta.v1':raise ValueError('Unknown typed Wwise node delta')
        selected.update(int(n['id']) for n in patch['nodePatches'])
        consumers.extend(spec.get('runtimeConsumers', []))
        accepted_index={int(n['id']):n['node'] for n in patch['nodePatches']}
        if patch.get('sourceClones'):
            from wwise_private_closure import verify_clone_plan
            source_bank=component_path(root,spec['cloneSourceBank'])
            if file_hash(source_bank)!=patch['sourceClones']['sourceBankSha256']:raise ValueError('Private audio source bank identity differs')
            source_folder,source_doc=decode(source_bank,'clone-source-'+str(len(sources)))
            accepted_index=index_nodes(source_doc)
            source_media={int(Path(name).stem):digest for name,digest in media(source_folder).items()}
            current_media={int(Path(name).stem):digest for name,digest in expected_media.items()}
            verify_clone_plan(accepted_index,patch['sourceClones'],patch['nodePatches'],identity)
            sources.append({'path':str(source_bank),'sha256':file_hash(source_bank)})
        sources.append({'path':str(patch_path),'sha256':file_hash(patch_path)})
        exact_source=input_hash==patch['baseBankSha256']
        for item in patch['nodePatches']:
            id_=int(item['id']);current=index.get(id_);before=item['baseSemanticSha256'];after=item['acceptedSemanticSha256']
            if identity(item['node'])!=after:raise ValueError(f'Wwise node payload identity differs: {id_}')
            actual=identity(current) if current is not None else None
            if actual==after:reused+=1;continue
            equivalent=equivalent_sound_media(current,item['node'],original_folder,root,spec)
            if equivalent is None:equivalent=equivalent_stop_actions(current,item['node'],index,accepted_index,spec)
            if equivalent is None and spec.get('allowEquivalentEventGraphs') and current is not None and set(current.get('body',{}))=={'Event'}:
                if not patch.get('sourceClones'):raise ValueError('Graph equivalence requires a locked decoded source bank')
                from wwise_graph_equivalence import compare_events
                proof=compare_events(index,accepted_index,current_media,source_media,id_,id_)
                if proof['equal']:equivalent=proof
            if equivalent is not None:
                reused+=1;resolutions.append(dict(equivalent,nodeId=id_,componentId=task['componentId']));continue
            if actual!=before or (current is None and item['mode']!='ADD'):
                conflicts.append({'unit':['HIRC',id_],'reason':'TYPED_AUDIO_NODE_CONFLICT','before':before,'current':actual,'after':after});continue
            accepted=copy.deepcopy(item['node'])
            if current is None:positions[id_]=len(nodes);nodes.append(accepted)
            else:nodes[positions[id_]]=accepted
            index[id_]=accepted;applied+=1
        for edge in patch['edgePatches']:
            id_=int(edge['parentId']);node=index.get(id_)
            if node is None or edge['type'] not in node['body']:
                conflicts.append({'unit':['HIRC',id_],'reason':'MISSING_OR_DIFFERENT_AUDIO_PARENT'});continue
            core=parent_core(node);required=spec.get('parentCoreSha256',{}).get(str(id_));parent_witnesses[str(id_)]=core
            if not exact_source and required is None:
                conflicts.append({'unit':['HIRC',id_],'reason':'TARGET_PARENT_REQUIRES_RECORDED_SOURCE_CORE','current':core});continue
            if required is not None and core!=required:
                conflicts.append({'unit':['HIRC',id_],'reason':'AUDIO_PARENT_CORE_CONFLICT','before':required,'current':core});continue
            body=node['body'][edge['type']];children=body.get('children')
            if not isinstance(children,dict) or not isinstance(children.get('items'),list):raise ValueError('Audio parent has no typed child list')
            old=list(map(int,children['items']));new=list(old)
            for child in map(int,edge['addChildren']):
                selected.add(child)
                if child not in index:conflicts.append({'unit':['HIRC',id_,child],'reason':'AUDIO_EDGE_CHILD_MISSING'})
                if child not in new:new.append(child)
            if exact_source and edge.get('acceptedChildren'):new=list(map(int,edge['acceptedChildren']))
            else:new.sort()
            if new==old:reused+=1
            else:
                children['items']=new;children['count']=len(new)
                # The typed ActorMixer child array stores uint32 IDs. Its HIRC
                # encoded length grows by exactly four bytes per added child.
                if edge['type']!='ActorMixer':raise ValueError('No encoded-length rule for this child-owning node type')
                node['size']+=4*(len(new)-len(old));applied+=1
        if exact_source:
            for item in patch.get('sourceBaseNormalizationNodes',[]):
                id_=int(item['id']);current=index.get(id_);actual=identity(current) if current is not None else None
                if actual==item['acceptedSemanticSha256']:continue
                if actual!=item['baseSemanticSha256']:raise ValueError(f'Original-source normalization mismatch {id_}')
                accepted=copy.deepcopy(item['node']);nodes[positions[id_]]=accepted;index[id_]=accepted;applied+=1;normalizations.append(id_)
                if identity(accepted)!=item['acceptedSemanticSha256']:raise ValueError('Source normalization node payload identity differs')
        for m in patch['media']:
            source=component_path(root,spec.get('mediaRoot','payload/audio/wem')+'/'+m['name']);after=m['acceptedSha256'];before=m['baseSha256'];actual=expected_media.get(m['name'])
            if file_hash(source)!=after:raise ValueError('Media source fingerprint differs')
            sources.append({'path':str(source),'sha256':after})
            if actual==after:reused+=1;continue
            if actual!=before:
                conflicts.append({'unit':['WEM',m['name']],'reason':'AUDIO_MEDIA_CONFLICT','before':before,'current':actual,'after':after});continue
            expected_media[m['name']]=after;applied+=1
        if exact_source and patch.get('acceptedHircOrder'):
            order=list(map(int,patch['acceptedHircOrder']))
            if set(order)!=set(index) or len(order)!=len(index):raise ValueError('Exact-source HIRC order set differs')
            nodes[:]=[index[id_] for id_ in order]
            positions={id_:p for p,id_ in enumerate(order)}
    if conflicts:return {'status':'CONFLICT','conflicts':conflicts,'applied':0,'reused':reused,'writes':0,'parentCoreSha256':parent_witnesses,'resolutions':resolutions}
    baselines=[]
    from wwise_runtime_graph import preserve_accepted_findings
    for task in tasks:
        spec=task['spec']
        if spec.get('acceptedGraphFindings'):
            baseline=component_path(Path(task['componentRoot']),spec['acceptedGraphBank'])
            if file_hash(baseline)!=spec['acceptedGraphBankSha256']:raise ValueError('Accepted graph baseline hash differs')
            _,baseline_doc=decode(baseline,'accepted-graph-baseline-'+str(len(baselines)))
            baselines.append((index_nodes(baseline_doc),spec['acceptedGraphFindings']))
            sources.append({'path':str(baseline),'sha256':file_hash(baseline)})
    graph=inspect_graph(index,selected,consumers)
    for baseline,findings in baselines:preserve_accepted_findings(graph,index,baseline,findings)
    if graph['errors']:return {'status':'CONFLICT','conflicts':graph['errors'],'applied':0,'reused':reused,'writes':0}
    old_order=[node_id(n) for n in nodes]
    new_order=order_nodes(old_order,graph['dependencies'])
    order_changed=old_order!=new_order
    if order_changed:nodes[:]=[index[i] for i in new_order];applied+=1
    if inspect_only:return {'status':'CHECKED','applied':applied,'reused':reused,'writes':0,'parentCoreSha256':parent_witnesses,'resolutions':resolutions}
    if not applied:return {'status':'ALREADY_PRESENT','applied':0,'reused':reused,'writes':0,'parentCoreSha256':parent_witnesses,'resolutions':resolutions}
    for key in ('count','num_objects','object_count'):
        if key in hirc(doc) and isinstance(hirc(doc)[key],int):hirc(doc)[key]=len(nodes)
    assembled=work/'assembled';assembled.mkdir(exist_ok=True)
    for p in original_folder.glob('*.wem'):shutil.copy2(p,assembled/p.name)
    # Non-WEM auxiliary files emitted by the codec are retained as exact inputs.
    for p in original_folder.iterdir():
        if p.is_file() and p.name!='soundbank.json' and p.suffix!='.wem':shutil.copy2(p,assembled/p.name)
    for task in tasks:
        root=Path(task['componentRoot']);spec=task['spec'];patch=read_json(component_path(root,spec['payload']))
        for m in patch['media']:shutil.copy2(component_path(root,spec.get('mediaRoot','payload/audio/wem')+'/'+m['name']),assembled/m['name'])
    (assembled/'soundbank.json').write_text(json.dumps(doc,ensure_ascii=False,separators=(',',':')),encoding='utf-8')
    run([str(codec),str(assembled)],'encode.log');created=assembled.with_suffix('.created.bnk')
    # The codec normalizes one unrelated MusicTrack in some target banks. Use
    # it only to encode changed typed objects, then assemble those object bytes
    # with all untouched HIRC objects and metadata from the actual target.
    library_path=project/'tools/EldenNR-ComponentReplay/adapters/wwise_bank.py'
    module_spec=importlib.util.spec_from_file_location('eldennr_typed_delta_raw_bank',library_path)
    rawlib=importlib.util.module_from_spec(module_spec);sys.modules[module_spec.name]=rawlib;module_spec.loader.exec_module(rawlib)
    original_bank=rawlib.parse_bank(target);encoded_bank=rawlib.parse_bank(created)
    unchanged=[i for i in original_index if i in index and identity(original_index[i])==identity(index[i])]
    for i in unchanged:encoded_bank.hirc[i]=original_bank.hirc[i]
    encoded_bank.chunks=original_bank.chunks
    retained_order=[i for i in original_bank.didx_order if encoded_bank.wem.get(i)==original_bank.wem[i]]
    retained={i:original_bank.wem[i] for i in retained_order}
    order=[node_id(n) for n in nodes]
    didx,data=rawlib.build_didx_and_data(encoded_bank.didx_order,encoded_bank.wem,original_bank.data_payload,retained_order,retained)
    created.write_bytes(rawlib.serialize_bank(encoded_bank,rawlib.build_hirc_payload(order,encoded_bank.hirc),didx,data))
    assembled_raw=rawlib.parse_bank(created)
    if any(assembled_raw.hirc[i].raw!=original_bank.hirc[i].raw for i in unchanged):raise ValueError('Unowned HIRC bytes changed')
    checked_folder,checked=decode(created,'readback')
    actual_index=index_nodes(checked)
    mismatch=[i for i in set(index)|set(actual_index) if i not in index or i not in actual_index or identity(index[i])!=identity(actual_index[i])]
    if mismatch:raise ValueError(f'Serialized typed HIRC differs at {mismatch[:12]}')
    read_graph=inspect_graph(actual_index,selected,consumers)
    for baseline,findings in baselines:preserve_accepted_findings(read_graph,actual_index,baseline,findings)
    actual_order=[node_id(n) for n in hirc(checked)['objects']]
    if read_graph['errors'] or actual_order!=order_nodes(actual_order,read_graph['dependencies']):raise ValueError('Serialized audio runtime graph differs')
    if media(checked_folder)!=expected_media:raise ValueError('Serialized audio media differs from assembled media')
    if identity(metadata(checked))!=identity(metadata(doc)):raise ValueError('Serialized audio metadata differs from assembled metadata')
    output.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(created,output)
    if file_hash(target)!=input_hash:raise ValueError('Audio target changed during assembly')
    return {'status':'APPLIED','applied':applied,'reused':reused,'writes':1,'nodes':len(index),'media':len(expected_media),'unmodifiedHircPreservedByteExact':len(unchanged),'parentCoreSha256':parent_witnesses,'sourceOnlyNormalizations':normalizations,'sourceFingerprints':sources,'resolutions':resolutions,'runtimeGraph':{'checkedNodes':graph['checkedNodes'],'orderRepaired':order_changed,'consumerCount':len(consumers),'lifecycleScope':graph['lifecycleScope']},'readback':'ALL_TYPED_NODES_MEDIA_AND_METADATA_SERIALIZED_EQUAL'}
