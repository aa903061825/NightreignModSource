"""Source-bound ActorMixer child append union, using the maintained Wwise codec.

Only the declared parent child list and its encoded size may change. Inputs,
other nodes, media, metadata and existing child order are preserved. This
prepares one standard WWISE_HIRC_WEM payload; it does not install an audio bank
or waive final whole-bank/child closure verification.
"""
from __future__ import annotations
import copy
import json
from pathlib import Path
import shutil
import subprocess
from semantic_compose import file_hash,identity
from build_support import save
from wwise_node_delta import index_nodes,parent_core
from wwise_state_groups import decode,bank_lib


def require(condition,message):
    if not condition:raise ValueError('ACTOR_MIXER_UNION_'+message)


def children(node):
    require(set(node.get('body',{}))=={'ActorMixer'},'REQUIRES_ACTOR_MIXER')
    value=node['body']['ActorMixer']['children']
    require(set(value)=={'count','items'} and value['count']==len(value['items']),'INVALID_CHILD_LIST')
    require(all(isinstance(x,int) and 0<x<2**32 for x in value['items']) and len(set(value['items']))==len(value['items']),'INVALID_CHILD_IDENTITIES')
    return value['items']


def merge_parent(before,accepted,current,expected_additions):
    b,a,t=map(children,(before,accepted,current))
    require(parent_core(before)==parent_core(accepted)==parent_core(current),'NON_CHILD_CORE_CHANGED')
    require(a[:len(b)]==b and t[:len(b)]==b,'ORIGINAL_CHILD_ORDER_CHANGED')
    require(a[len(b):]==expected_additions and bool(expected_additions),'ACCEPTED_APPEND_SCOPE_CHANGED')
    require(accepted['size']-before['size']==4*(len(a)-len(b)) and current['size']-before['size']==4*(len(t)-len(b)),'ENCODED_SIZE_NOT_CHILD_ONLY')
    merged=copy.deepcopy(current)
    new=t+[x for x in expected_additions if x not in t]
    merged['body']['ActorMixer']['children']={'count':len(new),'items':new}
    merged['size']=current['size']+4*(len(new)-len(t))
    require(parent_core(merged)==parent_core(before),'MERGED_CORE_CHANGED')
    return merged


def prepare_payload(project,before_bank,accepted_bank,target_bank,parent_id,expected_additions,work):
    project=Path(project).resolve();work=Path(work).resolve()
    require(work.is_relative_to(project/'work') and not work.exists(),'FRESH_TASK_WORK_REQUIRED')
    banks=[Path(x).resolve() for x in (before_bank,accepted_bank,target_bank)]
    pins={str(p):file_hash(p) for p in banks}
    work.mkdir(parents=True)
    docs=[decode(project,p,work/'decode') for p in banks]
    indexes=[index_nodes(doc) for doc in docs]
    require(all(parent_id in rows for rows in indexes),'MISSING_PARENT')
    require(all(x in indexes[1] for x in expected_additions),'ACCEPTED_CHILD_MISSING')
    merged=merge_parent(*(rows[parent_id] for rows in indexes),list(expected_additions))
    target_document=copy.deepcopy(docs[2]);target_nodes=index_nodes(target_document)
    target_nodes[parent_id].clear();target_nodes[parent_id].update(merged)
    codec=project/'tools/WwiseEventPort/bin/eldennr-wwise-scoped.exe'
    require(codec.is_file(),'MAINTAINED_SCOPED_CODEC_MISSING')
    # The installed maintained codec encodes exactly one typed v135 node.
    # Never require a missing full-bank codec or propagate normalization of
    # unrelated music objects through a whole-bank roundtrip.
    typed=work/'merged-parent.json';encoded=work/'merged-parent.node';reread_json=work/'encoded-parent-readback.json'
    save(typed,merged)
    for command,label in [(['encode-node',str(typed),str(encoded)],'encode'),
                          (['decode-node',str(encoded),str(reread_json)],'decode-parent')]:
        result=subprocess.run([str(codec)]+command,capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=300)
        (work/(label+'.log')).write_text(result.stdout+result.stderr,encoding='utf-8')
        require(result.returncode==0,'SCOPED_CODEC_'+label.upper()+'_FAILED')
    require(json.loads(reread_json.read_bytes())==merged,'ENCODED_NODE_TYPED_READBACK_DIFFERS')
    import struct
    lib=bank_lib();original=lib.parse_bank(banks[2]);wanted=encoded.read_bytes()
    original_parent=original.hirc[parent_id].raw
    original.hirc[parent_id]=lib.parse_hirc(struct.pack('<I',1)+wanted)[1][parent_id]
    checked_bank=work/'parent-only-proof.bnk'
    didx,data=lib.build_didx_and_data(original.didx_order,original.wem,original.data_payload,original.didx_order,original.wem)
    checked_bank.write_bytes(lib.serialize_bank(original,lib.build_hirc_payload(original.hirc_order,original.hirc),didx,data))
    reread=lib.parse_bank(checked_bank)
    require(all(reread.hirc[k].raw==v.raw for k,v in original.hirc.items()),'UNOWNED_HIRC_CHANGED')
    require(reread.wem==original.wem and reread.hirc_order==original.hirc_order,'MEDIA_OR_ORDER_CHANGED')
    metadata=lambda bank:[(chunk.tag,chunk.payload) for chunk in bank.chunks if chunk.tag not in (b'HIRC',b'DIDX',b'DATA')]
    require(metadata(reread)==metadata(original),'METADATA_CHANGED')
    checked=index_nodes(decode(project,checked_bank,work/'readback'))
    require(identity(checked[parent_id])==identity(merged),'SERIALIZED_PARENT_DIFFERS')
    require(set(checked)==set(indexes[2]) and all(identity(checked[k])==identity(v) for k,v in indexes[2].items() if k!=parent_id),'OTHER_TYPED_NODE_CHANGED')
    output=work/'actor-mixer-union.hirc';output.write_bytes(wanted)
    require(all(file_hash(p)==h for p,h in pins.items()),'SOURCE_CHANGED')
    proof={'status':'PASS','scope':'EXACT_ACTOR_MIXER_APPEND_WITH_ALL_OTHER_PARENT_FIELDS_AND_TARGET_CHILDREN_PRESERVED',
           'parentId':parent_id,'acceptedAddChildren':list(expected_additions),'sourcePins':pins,
           'parentCoreSha256':parent_core(merged),'beforeRawSha256':lib.sha256(original_parent),
           'afterRawSha256':file_hash(output),'payload':str(output),'codecSha256':file_hash(codec),
           'targetChildCount':len(children(indexes[2][parent_id])),'mergedChildCount':len(children(merged)),
           'unmodifiedTypedNodes':len(checked)-1,'allInputFilesUnchanged':True,
           'finalBankClosureStillRequired':True,'gameplayTested':False}
    save(work/'proof.json',proof)
    return proof


def validate_object_policy(entry):
    """Strict declarative policy for an original accepted WWISE_OBJECTS row."""
    policy=entry.get('actorMixerChildAppendUnion')
    keys={'schemaVersion','sourceBaseBank','sourceBaseBankSha256','expectedAddChildren',
          'targetBeforeSha256','targetAfterSha256','parentCoreSha256'}
    require(isinstance(policy,dict) and set(policy)==keys and type(policy['schemaVersion']) is int and policy['schemaVersion']==1,'INVALID_OBJECT_POLICY')
    require(type(entry.get('id')) is int and 0<entry['id']<2**32,'INVALID_PARENT_ID')
    for value in [entry.get('before'),entry.get('after')]+[policy[k] for k in ('sourceBaseBankSha256','targetBeforeSha256','targetAfterSha256','parentCoreSha256')]:
        require(isinstance(value,str) and len(value)==64 and all(c in '0123456789abcdef' for c in value),'INVALID_SHA256')
    ids=policy['expectedAddChildren']
    require(isinstance(ids,list) and bool(ids) and all(type(i) is int and 0<i<2**32 for i in ids)
            and len(ids)==len(set(ids)) and entry['id'] not in ids,'INVALID_APPEND_IDS')
    require(isinstance(policy['sourceBaseBank'],str) and bool(policy['sourceBaseBank']),'MISSING_SOURCE_BANK')
    require(isinstance(entry.get('payload'),str) and bool(entry['payload']),'MISSING_ACCEPTED_PAYLOAD')
    require('raw' not in entry,'INLINE_RAW_NOT_ALLOWED')
    return policy


def prepare_object_union(project,root,entry,current_raw,work,lib):
    """Replay a source-bound parent append inside the maintained audio batch.

    The executable recipe keeps the accepted component's original payload and
    original before/after hashes. Generated bytes exist only inside this call;
    no task Work binary is promoted to an external recipe source.
    """
    import struct,tempfile
    from semantic_compose import component_path
    policy=validate_object_policy(entry)
    project,root,work=map(lambda p:Path(p).resolve(),(project,root,work))
    require(work.is_relative_to(project/'work'),'TASK_WORK_REQUIRED')
    source=component_path(root,policy['sourceBaseBank']).resolve()
    accepted_path=component_path(root,entry['payload']).resolve()
    require(source.is_relative_to(project) and not source.is_relative_to(project/'work'),'SOURCE_BANK_MUST_NOT_BE_WORK_PAYLOAD')
    require(accepted_path.is_relative_to(project/'inputs/components'),'ACCEPTED_PAYLOAD_MUST_BE_FORMAL_COMPONENT')
    require(source.is_file() and file_hash(source)==policy['sourceBaseBankSha256'],'SOURCE_BANK_CHANGED')
    require(accepted_path.is_file() and file_hash(accepted_path)==entry['after'],'ACCEPTED_PAYLOAD_CHANGED')
    require(current_raw is not None and lib.sha256(current_raw) in (policy['targetBeforeSha256'],policy['targetAfterSha256']),'TARGET_PARENT_CHANGED')
    source_bank=lib.parse_bank(source)
    require(entry['id'] in source_bank.hirc,'SOURCE_PARENT_MISSING')
    before_raw=source_bank.hirc[entry['id']].raw
    require(lib.sha256(before_raw)==entry['before'],'SOURCE_PARENT_PREIMAGE_CHANGED')
    accepted_raw=accepted_path.read_bytes()
    codec=project/'tools/WwiseEventPort/bin/eldennr-wwise-scoped.exe'
    require(codec.is_file(),'MAINTAINED_SCOPED_CODEC_MISSING')
    work.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='actor-mixer-union-',dir=work) as folder:
        folder=Path(folder);decoded=[]
        for label,raw in (('source',before_raw),('accepted',accepted_raw),('target',current_raw)):
            source_node=folder/(label+'.hirc');document=folder/(label+'.json');source_node.write_bytes(raw)
            result=subprocess.run([str(codec),'decode-node',str(source_node),str(document)],capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=300)
            require(result.returncode==0 and document.is_file(),'SCOPED_NODE_DECODE_FAILED')
            node=json.loads(document.read_bytes())
            require(node.get('id')=={'Hash':entry['id']} and node.get('body_type')==7,'NOT_EXPECTED_ACTOR_MIXER')
            decoded.append(node)
        merged=merge_parent(*decoded,policy['expectedAddChildren'])
        require(parent_core(merged)==policy['parentCoreSha256'],'EXPECTED_PARENT_CORE_CHANGED')
        document=folder/'merged.json';encoded=folder/'merged.hirc';reread=folder/'readback.json';save(document,merged)
        result=subprocess.run([str(codec),'encode-node',str(document),str(encoded)],capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=300)
        require(result.returncode==0 and encoded.is_file(),'SCOPED_NODE_ENCODE_FAILED')
        result=subprocess.run([str(codec),'decode-node',str(encoded),str(reread)],capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=300)
        require(result.returncode==0 and reread.is_file() and json.loads(reread.read_bytes())==merged,'SCOPED_NODE_ROUNDTRIP_CHANGED')
        raw=encoded.read_bytes()
    require(lib.sha256(raw)==policy['targetAfterSha256'],'EXPECTED_TARGET_UNION_CHANGED')
    parsed=lib.parse_hirc(struct.pack('<I',1)+raw)[1]
    require(set(parsed)=={entry['id']} and parsed[entry['id']].raw==raw,'ENCODED_PARENT_ID_CHANGED')
    require(file_hash(source)==policy['sourceBaseBankSha256'] and file_hash(accepted_path)==entry['after'],'INPUT_CHANGED_DURING_UNION')
    executable=dict(entry,before=policy['targetBeforeSha256'],after=policy['targetAfterSha256'],raw=raw)
    proof={'parentId':entry['id'],'sourceBaseBankSha256':policy['sourceBaseBankSha256'],
           'acceptedParentSha256':entry['after'],'targetBeforeSha256':lib.sha256(current_raw),
           'targetAfterSha256':lib.sha256(raw),'acceptedAddChildren':policy['expectedAddChildren'],
           'preservedTargetChildCount':len(children(decoded[2])),'resultChildCount':len(children(merged)),
           'sourceBoundDeclarativeUnion':True,'codecSha256':file_hash(codec)}
    return executable,proof


def stale_base_additions(accepted,current,before_hash,encoded_hash):
    """The recorded preimage is the component's own parent minus a child tail; its `before` hash proves which tail."""
    a,t=children(accepted),children(current);shared=0
    while shared<min(len(a),len(t)) and a[shared]==t[shared]:shared+=1
    for keep in range(shared,-1,-1):
        before=copy.deepcopy(accepted)
        before['body']['ActorMixer']['children']={'count':keep,'items':a[:keep]}
        before['size']=accepted['size']-4*(len(a)-keep)
        if encoded_hash(before)==before_hash:return before,a[keep:]
    return None


def stale_parent_union(project,root,entry,current_raw,work,lib):
    """A peer appended children to the same ActorMixer after this component's base.

    No policy or source bank is needed: the preimage is rebuilt from the accepted
    parent and proven by the recorded `before`, then merge_parent's checks apply.
    Returns None for anything else, which stays an ordinary audio object conflict.
    """
    import struct,tempfile
    from semantic_compose import component_path
    accepted_raw=entry['raw'] if 'raw' in entry else component_path(Path(root),entry['payload']).read_bytes()
    if lib.sha256(accepted_raw)!=entry['after']:raise ValueError('Audio payload identity mismatch')
    if accepted_raw[:1]!=b'\x07' or current_raw[:1]!=b'\x07':return None
    codec=Path(project).resolve()/'tools/WwiseEventPort/bin/eldennr-wwise-scoped.exe'
    work=Path(work).resolve();work.mkdir(parents=True,exist_ok=True)
    def run(*command):
        result=subprocess.run([str(codec),*map(str,command)],capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=300)
        require(result.returncode==0,'SCOPED_NODE_CODEC_FAILED')
    with tempfile.TemporaryDirectory(prefix='actor-mixer-union-',dir=work) as folder:
        folder=Path(folder);stems=iter(range(1<<30))  # the codec does not overwrite its output
        def decoded(raw):
            stem=str(next(stems));source,document=folder/(stem+'.hirc'),folder/(stem+'.json')
            source.write_bytes(raw);run('decode-node',source,document)
            return json.loads(document.read_bytes())
        def encoded(node):
            stem=str(next(stems));document,target=folder/(stem+'.json'),folder/(stem+'.hirc')
            save(document,node);run('encode-node',document,target)
            return target.read_bytes()
        try:
            accepted,current=decoded(accepted_raw),decoded(current_raw)
            require(accepted.get('id')==current.get('id')=={'Hash':entry['id']},'NOT_EXPECTED_ACTOR_MIXER')
            found=stale_base_additions(accepted,current,entry['before'],lambda node:lib.sha256(encoded(node)))
            if found is None:return None
            merged=merge_parent(found[0],accepted,current,found[1])
            raw=encoded(merged)
            require(decoded(raw)==merged,'SCOPED_NODE_ROUNDTRIP_CHANGED')
        except ValueError:
            return None
    parsed=lib.parse_hirc(struct.pack('<I',1)+raw)[1]
    if set(parsed)!={entry['id']} or parsed[entry['id']].raw!=raw:raise ValueError('ACTOR_MIXER_UNION_ENCODED_PARENT_ID_CHANGED')
    executable=dict(entry,before=lib.sha256(current_raw),after=lib.sha256(raw),raw=raw)
    proof={'parentId':entry['id'],'policy':'STALE_BASE_CHILD_APPEND_THREE_WAY','componentBeforeSha256':entry['before'],
           'acceptedParentSha256':entry['after'],'targetBeforeSha256':lib.sha256(current_raw),'targetAfterSha256':lib.sha256(raw),
           'acceptedAddChildren':found[1],'preservedTargetChildCount':len(children(current)),'resultChildCount':len(children(merged)),
           'codecSha256':file_hash(codec)}
    return executable,proof
