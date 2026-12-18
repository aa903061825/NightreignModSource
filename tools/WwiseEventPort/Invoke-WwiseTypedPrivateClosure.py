"""Hash-locked private embedded playback closure using the scoped typed codec.

Accepts only Event/Play/Random/Sound/empty-Layer/ActorMixer contracts. Clones
explicitly selected source ancestry below a byte-preserved equivalent native
root. No source siblings, opaque reference scans, or full bank conversion.
"""
from pathlib import Path
import argparse,copy,hashlib,json,struct,subprocess,sys,uuid
T=Path(__file__).resolve().parent;sys.path.insert(0,str(T.parent/'EldenNR-ComponentReplay'))
from adapters.wwise_bank import parse_bank,parse_hirc,build_hirc_payload,build_didx_and_data,serialize_bank
from wwise_runtime_graph import links,body,base_params,modulator_references,inspect_graph,order_nodes

def sha(p):return hashlib.sha256(Path(p).read_bytes()).hexdigest()
def load(p):return json.loads(Path(p).read_text('utf-8-sig'))
def save(p,v):Path(p).parent.mkdir(parents=True,exist_ok=True);Path(p).write_text(json.dumps(v,indent=2,default=lambda x: sorted(x) if isinstance(x,set) else str(x))+'\n')
def native(p):
 s=str(p);return s[5].upper()+':/'+s[7:] if sys.platform!='win32' and s.startswith('/mnt/') else s

def validate_private_node_map(source,target,mapping,preserved_events):
 stable=set(map(int,preserved_events))
 if any(i not in source.hirc or source.hirc[i].object_type!=4 or mapping.get(i)!=i for i in stable):
  raise ValueError('Only explicitly declared source Event identities may be preserved')
 if len(set(mapping.values()))!=len(mapping) or set(mapping.values())&set(target.hirc) or (set(mapping.values())&set(source.hirc))!=stable:
  raise ValueError('Private HIRC IDs duplicate or occupied')

def main():
 ap=argparse.ArgumentParser();ap.add_argument('--config',required=True);ap.add_argument('--output',required=True);ap.add_argument('--report',required=True);a=ap.parse_args();c=load(a.config)
 src,dst,out,work=map(Path,[c['source'],c['target'],a.output,c['work']]);codec=Path(c['codec'])
 if out.exists() or Path(a.report).exists():raise ValueError('Output/report must be new')
 if sha(src)!=c['sourceSha256'] or sha(dst)!=c['targetSha256']:raise ValueError('Input preimage changed')
 s,t=parse_bank(src),parse_bank(dst);mp={int(k):int(v) for k,v in c['nodeMap'].items()};mm={int(k):int(v) for k,v in c['mediaMap'].items()};events=set(c['sourceEventIds']);owned=set(c['sourcePrivateAncestorIds']);root=int(c['nativeRootId'])
 validate_private_node_map(s,t,mp,c.get('preserveEventIds',[]))
 if len(set(mm.values()))!=len(mm) or set(mm.values())&(set(s.wem)|set(t.wem)):raise ValueError('Private media IDs duplicate or occupied')
 def bankid(b):
  p=next(x.payload for x in b.chunks if x.tag==b'BKHD')
  if struct.unpack_from('<I',p)[0]!=135:raise ValueError('Only typed v135 is supported')
  return struct.unpack_from('<I',p,4)[0]
 sb,tb=bankid(s),bankid(t);work.mkdir(parents=True,exist_ok=False)
 decoded_cache={}
 def decode(raw,label):
  if label in decoded_cache:
   prior,view=decoded_cache[label]
   if prior!=raw:raise ValueError('Same typed selector has different raw bytes')
   return copy.deepcopy(view)
  p=work/(label+'.node');j=work/(label+'.json');p.write_bytes(raw);q=subprocess.run([str(codec),'decode-node',native(p),native(j)],capture_output=True,text=True)
  if q.returncode:raise ValueError(q.stdout+q.stderr)
  n=load(j)
  if n['size']+5!=len(raw) or n['id'].get('Hash')!=struct.unpack_from('<I',raw,5)[0]:raise ValueError('Typed identity/size mismatch')
  decoded_cache[label]=(raw,copy.deepcopy(n))
  return n
 def encode(n,label):
  p=work/(label+'.input.json');z=work/(label+'.encoded');save(p,n);q=subprocess.run([str(codec),'encode-node',native(p),native(z)],capture_output=True,text=True)
  if q.returncode:raise ValueError(q.stdout+q.stderr)
  rb=decode(z.read_bytes(),label+'-readback');want=copy.deepcopy(n);want['size']=rb['size']
  if rb!=want:raise ValueError('Typed readback changed undeclared fields')
  return z.read_bytes(),rb
 allowed_switches=set(map(int,c.get('allowedSwitchNodeIds',[])));used_switches=set()
 allowed_silence=set(map(int,c.get('allowedSilenceNodeIds',[])));used_silence=set()
 si={};pending=list(events)
 while pending:
  i=pending.pop()
  if i in si:continue
  if i not in s.hirc:raise ValueError('Missing source dependency')
  n=decode(s.hirc[i].raw,'source-'+str(i));si[i]=n;k,v=body(n)
  if k=='SwitchContainer':
   if i not in allowed_switches:raise ValueError('Unlisted typed SwitchContainer')
   children=v['children']['items']
   if v['switch_group_count']!=len(v['switch_groups']) or v['switch_param_count']!=len(v['switch_params']):raise ValueError('Invalid typed switch counts')
   if len({x['switch_id'] for x in v['switch_groups']})!=len(v['switch_groups']):raise ValueError('Duplicate typed switch value')
   if any(x['node_count']!=len(x['nodes']) or not set(x['nodes'])<=set(children) for x in v['switch_groups']):raise ValueError('Switch association outside its exact children')
   if {x['node_id'] for x in v['switch_params']}!=set(children):raise ValueError('Switch child-parameter identity differs')
   used_switches.add(i)
  elif k not in ['Event','Action','Sound','RandomSequenceContainer','LayerContainer']:raise ValueError('Unsupported playback '+k)
  if modulator_references(v):raise ValueError('Modulator closure is not supported')
  if k=='LayerContainer' and (v['layer_count']!=0 or v['layers']):raise ValueError('Nonempty layer associations require explicit adapter')
  if k=='Action':
   params=v.get('params',{})
   direct=isinstance(params,dict) and set(params) in [{'Play'},{'StopE'},{'StopEO'}]
   nested=params=='PlayEvent' and v.get('action_type')==0x2103
   if v.get('is_bus') or not(direct or nested):raise ValueError('Only direct Play/Stop and typed PlayEvent actions are supported')
   if direct and 'Play' in params and params['Play']['bank_id']!=sb:raise ValueError('Play Action source bank differs')
   if direct and 'StopEO' in params and params['StopEO'].get('except',{}).get('count',0)!=0:raise ValueError('Stop exclusions need explicit reference adaptation')
  pending.extend(links(n)-si.keys())
 playback=set(si);ancestors=set();pending=list(si)
 while pending:
  i=pending.pop();p=base_params(body(si[i])[1]).get('direct_parent_id',0)
  if p and p not in si:
   if p not in s.hirc:raise ValueError('Missing source ancestor')
   si[p]=decode(s.hirc[p].raw,'source-'+str(p));ancestors.add(p);pending.append(p)
 if ancestors!=owned|{root} or set(mp)!=playback|owned:raise ValueError('Exact ancestry/playback map differs')
 if root not in t.hirc:raise ValueError('Native root absent')
 tr=decode(t.hirc[root].raw,'target-root');sr=si[root]
 for n in [tr,sr]:
  if body(n)[0]!='ActorMixer' or base_params(body(n)[1]).get('direct_parent_id')!=0:raise ValueError('Expected top-level native ActorMixer')
 def core(n):
  v=copy.deepcopy(n);v.pop('size');body(v)[1].pop('children');return v
 source_core=core(sr);target_core=core(tr)
 root_rules=c.get('allowedNativeRootDifferences',[])
 seen_root_paths=set()
 for rule in root_rules:
  path=rule['path'];key=tuple(path)
  # This is the same explicit 3D mode adaptation used by the native missing-event tool.
  if path!=['body','ActorMixer','node_base_params','positioning_params','three_dimensional_spatialization_mode'] or key in seen_root_paths:raise ValueError('Unsupported or duplicate native root difference')
  x=source_core;y=target_core
  for part in path[:-1]:x=x[part];y=y[part]
  if x[path[-1]]!=rule['source'] or y[path[-1]]!=rule['target'] or rule['source']==rule['target']:raise ValueError('Native root difference preimage mismatch')
  if {rule['source'],rule['target']}!={'PositionAndOrientation','PositionOnly'}:raise ValueError('Unsupported native spatialization pair')
  x[path[-1]]=y[path[-1]];seen_root_paths.add(key)
 if source_core!=target_core:raise ValueError('Native root inheritance is not exactly equivalent')
 if used_switches!=allowed_switches:raise ValueError('Unused typed SwitchContainer declaration')
 # Attenuations are typed executable dependencies even though they are not
 # descendants in the playback tree. Missing external IDs must not pass.
 attenuation_map={int(k):int(v) for k,v in c.get('attenuationMap',{}).items()}
 private_attenuation_map={int(k):int(v) for k,v in c.get('privateAttenuationMap',{}).items()}
 if set(private_attenuation_map)&set(attenuation_map):raise ValueError('Ambiguous attenuation ownership')
 if len(set(private_attenuation_map.values()))!=len(private_attenuation_map) or set(private_attenuation_map.values())&(set(s.hirc)|set(t.hirc)|set(mp.values())):raise ValueError('Private attenuation IDs duplicate or occupied')
 auxiliary={};attenuation_proof=[];used_attenuation_map=set()
 private_auxiliary=set();private_attenuation_proof=[];used_private_attenuation=set()
 for owner,n in si.items():
  for prop in base_params(body(n)[1]).get('node_initial_params',{}).get('prop_initial_values',[]):
   if 'AttenuationID' not in prop:continue
   aid=int(prop['AttenuationID']);tid=private_attenuation_map.get(aid,attenuation_map.get(aid,aid))
   if not aid:continue
   if aid in private_attenuation_map:
    if owner==root:raise ValueError('Native root attenuation cannot be privately changed')
    if aid not in s.hirc:raise ValueError('Missing private source attenuation')
    sn=decode(s.hirc[aid].raw,'attenuation-private-source-'+str(aid))
    if body(sn)[0]!='Attenuation' or modulator_references(body(sn)[1]):raise ValueError('Only standalone typed attenuation curves can be cloned')
    clone=copy.deepcopy(sn);clone['id']={'Hash':tid}
    auxiliary[tid]=clone;private_auxiliary.add(tid);used_private_attenuation.add(aid)
    private_attenuation_proof.append(dict(owner=owner,source=aid,target=tid,typedBodyExact=True))
    continue
   if tid not in t.hirc or aid not in s.hirc:raise ValueError('Unclosed typed Attenuation dependency '+str(aid))
   sn=decode(s.hirc[aid].raw,'attenuation-source-'+str(aid));tn=decode(t.hirc[tid].raw,'attenuation-target-'+str(tid))
   if body(sn)[0]!='Attenuation' or body(tn)[0]!='Attenuation' or sn['body']!=tn['body']:raise ValueError('Attenuation reuse is not typed-equivalent')
   if owner==root and aid!=tid:raise ValueError('Native root attenuation cannot be remapped')
   auxiliary[tid]=tn
   if aid in attenuation_map:used_attenuation_map.add(aid)
   attenuation_proof.append(dict(owner=owner,source=aid,target=tid,typedBodyExact=True))
 if used_attenuation_map!=set(attenuation_map):raise ValueError('Unused attenuation map')
 if used_private_attenuation!=set(private_attenuation_map):raise ValueError('Unused private attenuation map')
 result={root:copy.deepcopy(tr)};media={};media_used=set();edits=[]
 for i,newid in sorted(mp.items()):
  n=copy.deepcopy(si[i]);n['id']={'Hash':newid};k,v=body(n);before=copy.deepcopy(si[i]);allowed=[]
  if k=='Event':v['actions']=[mp[x] for x in v['actions']]
  elif k=='Action':
   v['external_id']=mp[v['external_id']]
   if isinstance(v['params'],dict) and 'Play' in v['params']:v['params']['Play']['bank_id']=tb
  else:
   bp=base_params(v);p=bp.get('direct_parent_id',0)
   if p not in mp and p!=root:raise ValueError('Undeclared parent')
   bp['direct_parent_id']=mp.get(p,p)
   for prop in bp.get('node_initial_params',{}).get('prop_initial_values',[]):
    if 'AttenuationID' in prop:prop['AttenuationID']=private_attenuation_map.get(int(prop['AttenuationID']),attenuation_map.get(int(prop['AttenuationID']),prop['AttenuationID']))
   if 'children' in v:
    old=v['children']['items'];filtered=[x for x in old if x in mp]
    if k!='ActorMixer' and filtered!=old:raise ValueError('Playback child outside exact closure')
    if k=='ActorMixer' and i not in owned:raise ValueError('Undeclared source mixer')
    v['children']={'count':len(filtered),'items':[mp[x] for x in filtered]}
   if 'playlist' in v:
    for item in v['playlist']['items']:item['play_id']=mp[item['play_id']]
   if k=='SwitchContainer':
    for group in v['switch_groups']:group['nodes']=[mp[x] for x in group['nodes']]
    for param in v['switch_params']:param['node_id']=mp[param['node_id']]
   if k=='Sound':
    bs=v['bank_source_data'];info=bs['media_information'];mid=info['source_id']
    if bs['plugin']=='WwiseSilence':
     if i not in allowed_silence or info['in_memory_media_size']!=0:raise ValueError('Unlisted or nonempty procedural silence contract')
     used_silence.add(i);result[newid]=n;edits.append({'source':i,'target':newid,'kind':k,'proceduralPlugin':'WwiseSilence'});continue
    if bs['source_type']!='Embedded' or bs['plugin']!='VORBIS' or mid not in s.wem or info['in_memory_media_size']!=len(s.wem[mid]):raise ValueError('Unsupported embedded media')
    if mid not in mm:raise ValueError('Unreserved media')
    info['source_id']=mm[mid];media[mm[mid]]=s.wem[mid];media_used.add(mid)
  result[newid]=n;edits.append({'source':i,'target':newid,'kind':k})
 if media_used!=set(mm):raise ValueError('Media map must exactly cover selected sounds')
 if used_silence!=allowed_silence:raise ValueError('Unused procedural silence declaration')
 added_roots=[new for old,new in mp.items() if base_params(body(result[new])[1]).get('direct_parent_id')==root]
 rootchildren=body(result[root])[1]['children'];rootchildren['items']+=added_roots;rootchildren['count']=len(rootchildren['items'])
 result.update(auxiliary)
 graph=inspect_graph(result,[mp[i] for i in events],c.get('consumers',[]))
 if graph['errors']:raise ValueError('Invalid private runtime graph: '+str(graph['errors']))
 raws={};checked={}
 for i,n in result.items():
  if i not in auxiliary or i in private_auxiliary:raws[i],checked[i]=encode(n,'output-'+str(i))
 order=order_nodes([private_attenuation_map[i] for i in s.hirc_order if i in private_attenuation_map]+[mp[i] for i in s.hirc_order if i in mp]+t.hirc_order,set(graph['dependencies'])|set(zip(t.hirc_order,t.hirc_order[1:])));pos={i:n for n,i in enumerate(order)}
 if any(pos[x]>=pos[y] for x,y in graph['dependencies']):raise ValueError('Native node order would need changing')
 objects=dict(t.hirc)
 for i,raw in raws.items():objects[i]=parse_hirc(struct.pack('<I',1)+raw)[1][i]
 allmedia={**t.wem,**media};didx,data=build_didx_and_data(sorted(allmedia),allmedia,t.data_payload,t.didx_order,t.wem);blob=serialize_bank(t,build_hirc_payload(order,objects),didx,data);out.parent.mkdir(parents=True,exist_ok=True);tmp=out.with_suffix('.tmp');tmp.write_bytes(blob);rb=parse_bank(tmp)
 if set(rb.hirc)!=set(t.hirc)|set(mp.values())|private_auxiliary or set(rb.wem)!=set(allmedia):raise ValueError('Written identities differ')
 if any(rb.hirc[i].raw!=n.raw for i,n in t.hirc.items() if i!=root):raise ValueError('Unselected target node changed')
 if any(rb.wem[i]!=v for i,v in allmedia.items()):raise ValueError('Media changed')
 if [(x.tag,x.payload) for x in rb.chunks if x.tag not in (b'HIRC',b'DIDX',b'DATA')]!=[(x.tag,x.payload) for x in t.chunks if x.tag not in (b'HIRC',b'DIDX',b'DATA')]:raise ValueError('Unselected metadata changed')
 if [i for i in rb.hirc_order if i in t.hirc]!=t.hirc_order:raise ValueError('Native HIRC order changed')
 if sha(src)!=c['sourceSha256'] or sha(dst)!=c['targetSha256']:raise ValueError('Input mutated')
 tmp.replace(out);save(a.report,dict(status='PASS_TYPED_PRIVATE_CLOSURE',sourceSha256=sha(src),targetSha256=sha(dst),outputSha256=sha(out),nodeMap=mp,mediaMap=mm,addedNodes=len(mp)+len(private_auxiliary),addedMedia=len(mm),nativeRoot=root,addedRootChildren=added_roots,allUnselectedHircByteExact=True,allOldMediaByteExact=True,allMetadataByteExact=True,rootInheritanceExact=not root_rules,retainedNativeRootDifferences=root_rules,typedSwitchNodes=sorted(used_switches),proceduralSilenceNodes=sorted(used_silence),allSelectedTypedRoundtripExact=True,attenuationReuse=attenuation_proof,privateAttenuationClones=private_attenuation_proof,graph=graph,gameplayVerified=False));print('PASS private HIRC',len(mp)+len(private_auxiliary),'media',len(mm))
if __name__=='__main__':main()
