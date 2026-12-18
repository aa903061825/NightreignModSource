#!/usr/bin/env python3
"""Hash-locked private playback graphs below an explicitly selected native root.

Uses Yonder's typed HIRC references, never integer scanning. `plan` is read-only;
`build` accepts an explicit, externally reserved map for every new runtime ID.
The output is an unpacked staging bank. Final delivery uses semantic owner deltas.
"""
from __future__ import annotations
import argparse,copy,hashlib,json,pathlib,sys,shutil
T=pathlib.Path(__file__).resolve().parent
sys.path.insert(0,str(T/'vendor/yonder-1.5.2'))
sys.path.insert(0,str(T.parent/'EldenNR-ComponentReplay'))
from yonder import Soundbank,calc_hash
from yonder.types import Action,Event,Sound
from yonder.transfer import copy_wems
from wwise_node_delta import index_nodes
from wwise_runtime_graph import body,closure

def read(p):return json.loads(pathlib.Path(p).read_text(encoding='utf-8-sig'))
def digest(p):return hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest()
def canonical(n):return json.dumps(n.to_dict()['body'],sort_keys=True,separators=(',',':'))
def save(p,d):pathlib.Path(p).parent.mkdir(parents=True,exist_ok=True);pathlib.Path(p).write_text(json.dumps(d,ensure_ascii=False,indent=2),encoding='utf-8')
def run(mode,c,report):
 source_dir=pathlib.Path(c['sourceBankDir']);target_dir=pathlib.Path(c['targetBankDir']);native_dir=pathlib.Path(c['nativeRootBankDir'])
 for key,p in [('sourceSha256',source_dir/'soundbank.json'),('targetSha256',target_dir/'soundbank.json'),('nativeSha256',native_dir/'soundbank.json')]:
  if digest(p)!=c[key]:raise ValueError('Changed hash-locked input: '+str(p))
 source=Soundbank.load(source_dir);si=index_nodes(read(source_dir/'soundbank.json'));ti=index_nodes(read(target_dir/'soundbank.json'));ni=index_nodes(read(native_dir/'soundbank.json'))
 external={}
 for proof in c.get('externalReferenceBanks',[]):
  path=pathlib.Path(proof['path'])
  if digest(path)!=proof['sha256']:raise ValueError('Changed external reference proof: '+str(path))
  for key,node in index_nodes(read(path)).items():
   if key in external and body(external[key])!=body(node):raise ValueError('Conflicting external reference '+str(key))
   external[key]=node
 allowed_external={int(i) for i in c.get('allowedExternalReferenceIds',[])}
 for key in allowed_external:
  if key not in si or key not in external or body(si[key])!=body(external[key]):raise ValueError('Unproven external reference identity '+str(key))
 native_id=int(c['nativeRootId']);native_raw=ni[native_id];native_kind,native_body=body(native_raw)
 if native_kind!='ActorMixer' or native_body['node_base_params']['direct_parent_id']!=0:raise ValueError('Native root must be an actual top-level ActorMixer')
 event_map={};event_names={};event_roots=[]
 for m in c['mappings']:
  roles=m.get('eventRoles',['Play','Stop'])
  if roles not in [['Play','Stop'],['Play']]:raise ValueError('eventRoles must be Play/Stop or explicit Play-only')
  for role in roles:
   src=f"{role}_{m['sourceWwiseId']}";dst=f"{role}_{m['targetWwiseId']}";s=source.get(src)
   if not isinstance(s,Event) or not s.actions:raise ValueError('Missing source event '+src)
   new=calc_hash(dst)
   if new in ti:raise ValueError('Private event already exists: '+dst)
   if s.id in event_map and event_map[s.id]!=new:raise ValueError('One source Event maps to multiple targets')
   event_map[s.id]=new;event_names[s.id]=dst;event_roots.append(s.id)
 active,_=closure(si,event_roots)
 pending=list(active);deps=set();outside=[]
 while pending:
  i=pending.pop();n=source.get(i)
  for refpath,ref in n.get_references():
   if not ref or ref in active or ref in deps:continue
   if refpath.endswith('direct_parent_id') or refpath.endswith('override_bus_id'):continue
   if ref in si:
    kind=body(si[ref])[0]
    if kind in ['ActorMixer','Bus','AuxiliaryBus']:
     if kind in ['Bus','AuxiliaryBus'] and ref in allowed_external:
      outside.append({'node':i,'path':refpath,'reference':ref,'proof':'hash_locked_exact_native_external_bus'})
      continue
     raise ValueError(f'Undeclared external playback ancestor {i}:{refpath}->{ref}')
    deps.add(ref);pending.append(ref)
   else:outside.append({'node':i,'path':refpath,'reference':ref})
 selected=active|deps
 for i in active:
  if isinstance(source.get(i),Action):
   action=source.get(i).to_dict()['body']['Action']
   params=action.get('params',{})
   direct=isinstance(params,dict) and set(params)<={'Play','StopE','StopEO'}
   nested=params=='PlayEvent' and action.get('action_type')==0x2103
   if action.get('is_bus') or not (direct or nested):raise ValueError(f'Unsupported source action {i}')
   if nested and (action['external_id'] not in si or body(si[action['external_id']])[0]!='Event'):raise ValueError(f'PlayEvent action {i} does not target a source Event')
 old_nodes=sorted(selected-set(event_map));wems=sorted({source.get(i).source_id for i in selected if isinstance(source.get(i),Sound)})
 collisions=[]
 for wem in wems:
  p=source_dir/f'{wem}.wem';q=target_dir/f'{wem}.wem'
  if not p.is_file():raise ValueError('Source media is not embedded/available: '+str(p))
  if q.is_file() and digest(p)!=digest(q):collisions.append(wem)
 plan={'schema':'EldenNR.WwisePrivateNativeRoot.v1','mode':mode,'nativeRootId':native_id,'nativeRootBodySha256':hashlib.sha256(json.dumps(native_raw['body'],sort_keys=True).encode()).hexdigest(),'sourceNodes':old_nodes,'sourceEvents':event_map,'eventNames':event_names,'requiredAllocatedNodeCount':len(old_nodes)+1,'wems':wems,'requiredAllocatedMediaCount':len(wems),'mediaCollisions':collisions,'preservedExternalReferences':outside,'mappings':c['mappings'],'gameplayVerified':False}
 if mode=='plan':save(report,plan);print('PLAN nodes='+str(len(old_nodes)+1)+' events='+str(len(event_map))+' wems='+str(len(wems)));return
 media_map={int(k):int(v) for k,v in c['mediaIdMap'].items()}
 if set(media_map)!=set(wems) or len(set(media_map.values()))!=len(wems):raise ValueError('Reserved media map must exactly cover source media with unique IDs')
 for new in media_map.values():
  if (target_dir/f'{new}.wem').exists():raise ValueError('Private media ID already exists: '+str(new))
 explicit={int(k):int(v) for k,v in c['nodeIdMap'].items()};root_id=int(c['newRootId'])
 if set(explicit)!=set(old_nodes):raise ValueError('Reserved node map does not exactly cover plan')
 remap={**explicit,**event_map};newids=set(remap.values())|{root_id}
 # An absent target Event may retain its exact source name/ID while its
 # playable graph is private. All newly allocated graph IDs remain fresh.
 source_conflicts={i for i in newids & set(si) if event_map.get(i)!=i}
 if len(newids)!=len(remap)+1 or newids & set(ti) or source_conflicts:raise ValueError('Runtime ID collision or duplicate map')
 for path in c.get('collisionBankJsons',[]):
  if newids&set(index_nodes(read(path))):raise ValueError('Cross-bank runtime ID collision: '+path)
 delta_dir=pathlib.Path(c['deltaOutputDirectory']) if c.get('deltaOutputDirectory') else None
 target_header=copy.deepcopy(next(x for x in read(target_dir/'soundbank.json')['sections'] if 'BKHD' in x['body']))
 if delta_dir:
  if delta_dir.exists():raise ValueError('Delta output must be new')
  from types import SimpleNamespace
  target=SimpleNamespace(bank_id=target_header['body']['BKHD']['bank_id'])
  before={}
 else:
  target=Soundbank.load(target_dir);before={n.id:canonical(n) for n in target.hirc.objects}
 clones=[];roots=[];adaptations=[]
 for i in sorted(selected):
  src=source.get(i);n=copy.deepcopy(src);n.id=remap[i]
  for refpath,ref in src.get_references():
   if ref in remap:n.set_value(refpath,remap[ref],strict=False)
  # Nested Events are private typed HIRC IDs, not new game-facing names.
  if isinstance(n,Event) and i in event_names:n.name=event_names[i]
  if hasattr(n,'node_base_params'):
   bp=n.node_base_params
   old_parent=src.node_base_params.direct_parent_id
   if old_parent in selected:
    bp.direct_parent_id=remap[old_parent]
   else:
    bp.direct_parent_id=root_id;roots.append(n.id)
   adaptations.append({'node':i,'field':'direct_parent_id','before':old_parent,'after':bp.direct_parent_id})
   if bp.override_bus_id:
    adaptations.append({'node':i,'field':'override_bus_id','before':bp.override_bus_id,'after':0});bp.override_bus_id=0
  if isinstance(n,Action) and hasattr(n.params,'bank_id'):n.params.bank_id=target.bank_id
  if isinstance(n,Sound):n.bank_source_data.media_information.source_id=media_map[src.source_id]
  # Check all typed internal references were remapped; scalar/timing fields are untouched.
  for refpath,ref in src.get_references():
   if ref in remap and n.get_value(refpath)!=remap[ref]:raise ValueError(f'Reference remap failed: {i}:{refpath}')
  clones.append(n)
 actor_cls=next(type(n) for n in source.hirc.objects if n.type_name=='ActorMixer')
 root=actor_cls.from_dict(native_raw);root.id=root_id;root.children.items=sorted(set(roots));root.children.count=len(root.children.items)
 if not roots:raise ValueError('No source playback roots to attach')
 expected={n.id:canonical(n) for n in [root,*clones]}
 if delta_dir:
  # Typed objects only: never reserialize thousands of unselected source nodes.
  save(delta_dir/'soundbank.json',{'sections':[target_header,{'magic':[72,73,82,67],'size':0,'body':{'HIRC':{'object_count':len(expected),'objects':[n.to_dict() for n in [root,*clones]]}}}]})
  write_dir=delta_dir
 else:
  target.add_nodes(root,*clones)
  if any(canonical(target.get(i))!=v for i,v in before.items()):raise ValueError('Unselected target node changed before write')
  target.save(backup=False);write_dir=target_dir
 for old,new in media_map.items():shutil.copyfile(source_dir/f'{old}.wem',write_dir/f'{new}.wem')
 reread=index_nodes(read(write_dir/'soundbank.json'))
 combined={**ti,**reread}
 for node in [root,*clones]:
  if hasattr(node,'node_base_params'):
   parent=node.node_base_params.direct_parent_id
   if parent:
    if parent not in combined:raise ValueError('Missing new parent '+str(parent))
    children=body(combined[parent])[1].get('children',{}).get('items',[])
    if node.id not in children:raise ValueError('Parent/child mismatch '+str(node.id))
 if delta_dir and digest(target_dir/'soundbank.json')!=c['targetSha256']:raise ValueError('Original target changed during delta construction')
 for i,sem in expected.items():
  actual=json.dumps(reread[i]['body'],sort_keys=True,separators=(',',':'))
  if actual!=sem:raise ValueError('Staging readback differs: '+str(i))
 for i,sem in before.items():
  if json.dumps(reread[i]['body'],sort_keys=True,separators=(',',':'))!=sem:raise ValueError('Unselected readback drift: '+str(i))
 if digest(source_dir/'soundbank.json')!=c['sourceSha256'] or digest(native_dir/'soundbank.json')!=c['nativeSha256']:raise ValueError('Protected input changed')
 plan.update(status='PASS',nodeIdMap=remap,newRootId=root_id,newIds=sorted(newids),nativePlayerRootCopiedFieldExactExceptIdAndChildren=True,unselectedNodesUnchanged=True,mediaIdMap=media_map,sourceMediaExact=[{'sourceId':i,'id':media_map[i],'sha256':digest(write_dir/f'{media_map[i]}.wem'),'sourceSha256':digest(source_dir/f'{i}.wem')} for i in wems],declaredAdaptations=adaptations,targetBankId=target.bank_id,sourceBankId=source.bank_id,output=str(write_dir),deltaOnly=bool(delta_dir),internalParentReferencesVerified=True)
 save(report,plan);print('PASS private HIRC='+str(len(newids))+' WEM='+str(len(wems))+' targetBank='+str(target.bank_id))
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('mode',choices=['plan','build']);p.add_argument('config');p.add_argument('report');a=p.parse_args();run(a.mode,read(a.config),a.report)
