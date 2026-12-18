"""Import explicit missing Events using typed per-node codec and maintained bank framing.

No full-bank reserialization, raw integer reference inference, replacement of
existing playback objects, or replacement of existing media is supported.
Ancestor differences must be explicit typed field preimages; target ancestry
is retained and only selected direct-child registrations may be appended.
"""
from pathlib import Path
import argparse,copy,hashlib,json,struct,subprocess,sys,uuid
T=Path(__file__).resolve().parent;sys.path.insert(0,str(T.parent/'EldenNR-ComponentReplay'))
from adapters.wwise_bank import parse_bank,parse_hirc,build_hirc_payload,build_didx_and_data,serialize_bank
from wwise_runtime_graph import links,body,base_params,inspect_graph,order_nodes

def load(p):return json.loads(Path(p).read_text(encoding='utf-8-sig'))
def save(p,d):Path(p).parent.mkdir(parents=True,exist_ok=True);Path(p).write_text(json.dumps(d,ensure_ascii=False,indent=2),encoding='utf8')
def sha(p):return hashlib.sha256(Path(p).read_bytes()).hexdigest()
def native(p):
 s=str(p);return s[5].upper()+':/'+s[7:] if sys.platform!='win32' and s.startswith('/mnt/') else s

def main():
 ap=argparse.ArgumentParser();ap.add_argument('--config',required=True);ap.add_argument('--output',required=True);ap.add_argument('--report',required=True);a=ap.parse_args();c=load(a.config)
 src=Path(c['source']);dst=Path(c['target']);out=Path(a.output);work=Path(c['work']);codec=Path(c['codec'])
 if out.exists() or Path(a.report).exists():raise ValueError('Output/report must be new')
 if sha(src)!=c['sourceSha256'] or sha(dst)!=c['targetSha256']:raise ValueError('Changed hash-locked input')
 s=parse_bank(src);t=parse_bank(dst);events=set(map(int,c['eventIds']));expected=set(map(int,c['expectedPlaybackIds']));parent_ids=set(map(int,c['expectedParentIds']));media_map={int(k):int(v) for k,v in c['mediaMap'].items()}
 if len(set(media_map.values()))!=len(media_map) or set(media_map.values())&set(t.wem):raise ValueError('Private media IDs duplicate or occupied')
 if events&set(t.hirc) or expected&set(t.hirc):raise ValueError('Selected source playback ID already exists in target')
 if any(struct.unpack_from('<I',next(x.payload for x in b.chunks if x.tag==b'BKHD'))[0]!=135 for b in [s,t]):raise ValueError('Only measured Wwise v135 banks are supported')
 # All imported direct Play Actions must keep the same existing cs_main bank identity.
 sb=struct.unpack_from('<I',next(x.payload for x in s.chunks if x.tag==b'BKHD'),4)[0];tb=struct.unpack_from('<I',next(x.payload for x in t.chunks if x.tag==b'BKHD'),4)[0]
 if sb!=tb:raise ValueError('Source/target bank IDs differ; no implicit bank remap')
 work.mkdir(parents=True,exist_ok=True)
 def call(args):
  q=subprocess.run([str(codec),*map(native,args)],capture_output=True,text=True)
  if q.returncode:raise ValueError('Typed codec failure: '+q.stdout+q.stderr)
 def decode(raw,label):
  p=work/(label+'.node');j=work/(label+'.fresh-'+uuid.uuid4().hex+'.json')
  if p.exists() and p.read_bytes()!=raw:raise ValueError('Stale cached raw node')
  if not p.exists():p.write_bytes(raw)
  call(['decode-node',p,j])
  n=load(j)
  if n['size']+5!=len(raw) or n['id'].get('Hash')!=struct.unpack_from('<I',raw,5)[0]:raise ValueError('Typed readback identity mismatch')
  return n
 def encode(n,label):
  p=work/(label+'.input.json');raw=work/(label+'.encoded');save(p,n)
  if raw.exists():raise ValueError('Encoded output already exists')
  call(['encode-node',p,raw]);r=decode(raw.read_bytes(),label+'-readback');want=copy.deepcopy(n);want['size']=r['size']
  if r!=want:raise ValueError('Typed encode/readback changed undeclared fields')
  return raw.read_bytes(),r
 si={};pending=list(events)
 while pending:
  i=pending.pop()
  if i in si:continue
  if i not in s.hirc:raise ValueError('Missing source typed dependency '+str(i))
  n=decode(s.hirc[i].raw,'source-'+str(i));si[i]=n;k,v=body(n)
  if k not in ['Event','Action','Sound','RandomSequenceContainer','LayerContainer']:raise ValueError('Unsupported selected playback kind '+k)
  # Empty layer associations use the ordinary typed child graph, as in the
  # private-closure adapter. Do not infer references inside authored layers.
  if k=='LayerContainer' and (v['layer_count']!=0 or v['layers']):raise ValueError('Nonempty layer associations require explicit adapter')
  if k=='Action':
   pa=v.get('params',{});direct=isinstance(pa,dict) and set(pa)<={'Play','StopE','StopEO'};nested=pa=='PlayEvent' and v.get('action_type')==0x2103
   if v.get('is_bus') or not(direct or nested):raise ValueError('Unsupported action semantics')
   if isinstance(pa,dict) and 'Play' in pa and pa['Play'].get('bank_id')!=tb:raise ValueError('Selected Play Action bank differs from target BKHD')
  pending.extend(links(n)-si.keys())
 if set(si)!=expected:raise ValueError('Exact selected playback closure changed')
 ancestry=set();pending=list(si)
 while pending:
  i=pending.pop();p=base_params(body(si[i])[1]).get('direct_parent_id',0)
  if p and p not in si:
   if p not in s.hirc:raise ValueError('Missing source parent')
   si[p]=decode(s.hirc[p].raw,'source-'+str(p));ancestry.add(p);pending.append(p)
 if ancestry!=parent_ids:raise ValueError('Exact ancestor closure changed')
 target_parents={};parent_changes=[];allowed={(int(x['parentId']),tuple(x['path'])):x for x in c.get('allowedParentDifferences',[])};used=set()
 for i in ancestry:
  if i not in t.hirc:raise ValueError('Target parent is missing')
  sn=si[i];tn=decode(t.hirc[i].raw,'target-'+str(i));target_parents[i]=tn
  if body(sn)[0]!='ActorMixer' or body(tn)[0]!='ActorMixer':raise ValueError('Expected native ActorMixer ancestry')
  x=copy.deepcopy(sn);y=copy.deepcopy(tn);x.pop('size');y.pop('size');body(x)[1].pop('children');body(y)[1].pop('children')
  for key,rule in allowed.items():
   if key[0]!=i:continue
   sx=x;sy=y
   for p in rule['path'][:-1]:sx=sx[p];sy=sy[p]
   p=rule['path'][-1]
   if sx[p]!=rule['source'] or sy[p]!=rule['target']:raise ValueError('Ancestor difference preimage mismatch')
   sx[p]=sy[p];used.add(key)
  if x!=y:raise ValueError('Undeclared inherited native parent difference '+str(i))
 if used!=set(allowed):raise ValueError('Unused parent difference rule')
 result={i:copy.deepcopy(si[i]) for i in expected};result.update(copy.deepcopy(target_parents));raws={i:s.hirc[i].raw for i in expected};media={};required_media=set();silence=[]
 for i in expected:
  k,v=body(result[i])
  if k=='Sound':
   bs=v['bank_source_data'];info=bs['media_information'];mid=info['source_id']
   if bs['plugin']=='WwiseSilence':
    if info['in_memory_media_size']!=0:raise ValueError('Nonempty WwiseSilence media');
    silence.append(i);continue
   if bs['source_type']!='Embedded' or bs['plugin']!='VORBIS':raise ValueError('Unsupported imported media contract')
   if mid not in s.wem or info['in_memory_media_size']!=len(s.wem[mid]):raise ValueError('Source embedded media contract mismatch')
   required_media.add(mid)
   if mid not in media_map:raise ValueError('Unreserved source media')
   info['source_id']=media_map[mid];media[media_map[mid]]=s.wem[mid];raws[i],result[i]=encode(result[i],'media-'+str(i))
   # Byte inverse is a verification of this already typed, selected source_id,
   # never a search used to infer references or choose mutation locations.
   oldword=struct.pack('<I',mid);newword=struct.pack('<I',media_map[mid]);changed=raws[i];original=s.hirc[i].raw
   if changed.count(newword)!=1:raise ValueError('Ambiguous media-ID byte inverse')
   offset=changed.index(newword)
   if original[offset:offset+4]!=oldword or changed[:offset]+oldword+changed[offset+4:]!=original:raise ValueError('Imported Sound changed bytes outside typed media ID')
 if required_media!=set(media_map):raise ValueError('Media map must exactly cover source sounds')
 for i in expected:
  p=base_params(body(result[i])[1]).get('direct_parent_id',0)
  if p in ancestry:
   ch=body(result[p])[1]['children'];original=body(si[p])[1]['children']['items']
   if i not in original:raise ValueError('Source parent did not own imported child')
   if i not in ch['items']:ch['items'].append(i);ch['count']=len(ch['items']);parent_changes.append({'parent':p,'child':i})
 changed_parents={x['parent'] for x in parent_changes}
 for i in changed_parents:raws[i],result[i]=encode(result[i],'parent-'+str(i))
 # The scope index includes only selected playback and ancestry, never unrelated siblings.
 graph=inspect_graph(result,events)
 if graph['errors']:raise ValueError('Invalid selected runtime graph: '+str(graph['errors']))
 # Insert new nodes before all original nodes; the owned subtree precedes native parents.
 ordered=order_nodes([i for i in s.hirc_order if i in expected],{(x,y) for x,y in graph['dependencies'] if x in expected and y in expected});order=ordered+t.hirc_order
 pos={i:n for n,i in enumerate(order)}
 if any(pos[x]>=pos[y] for x,y in graph['dependencies']):raise ValueError('Selected ordering requires moving undeclared native nodes')
 objects=dict(t.hirc)
 for i,raw in raws.items():objects[i]=parse_hirc(struct.pack('<I',1)+raw)[1][i]
 allmedia={**t.wem,**media};morder=sorted(allmedia);didx,data=build_didx_and_data(morder,allmedia,t.data_payload,t.didx_order,t.wem)
 blob=serialize_bank(t,build_hirc_payload(order,objects),didx,data);out.parent.mkdir(parents=True,exist_ok=True);temporary=out.with_suffix(out.suffix+'.tmp');temporary.write_bytes(blob);rb=parse_bank(temporary)
 if set(rb.hirc)!=set(t.hirc)|expected or set(rb.wem)!=set(allmedia):raise ValueError('Written object/media identity mismatch')
 if any(rb.hirc[i].raw!=n.raw for i,n in t.hirc.items() if i not in changed_parents):raise ValueError('Unselected target HIRC changed')
 if any(rb.wem[i]!=b for i,b in allmedia.items()):raise ValueError('Existing or imported media bytes changed')
 if [(x.tag,x.payload) for x in rb.chunks if x.tag not in (b'HIRC',b'DIDX',b'DATA')]!=[(x.tag,x.payload) for x in t.chunks if x.tag not in (b'HIRC',b'DIDX',b'DATA')]:raise ValueError('Native metadata changed')
 if [i for i in rb.hirc_order if i in t.hirc]!=t.hirc_order:raise ValueError('Original HIRC relative order changed')
 if sha(src)!=c['sourceSha256'] or sha(dst)!=c['targetSha256']:raise ValueError('Input mutated')
 temporary.replace(out)
 save(a.report,{'schema':'EldenNR.WwiseScopedMissingEvents.v1','status':'PASS','source':str(src),'sourceSha256':c['sourceSha256'],'target':str(dst),'targetSha256':c['targetSha256'],'output':str(out),'outputSha256':sha(out),'addedNodes':sorted(expected),'parentChildAdditions':parent_changes,'retainedNativeParentDifferences':c.get('allowedParentDifferences',[]),'mediaMap':media_map,'silentPluginNodes':silence,'allUnselectedTargetHircExact':True,'allOriginalMediaBytesExact':True,'allOtherChunksExact':True,'originalHircRelativeOrderExact':True,'sourceSelectedTypedReadback':True,'sourceImportedHircRawExactExceptMediaIds':True,'newNodeCount':len(expected),'newMediaCount':len(media),'gameplayVerified':False})
 print('SCOPED_MISSING_EVENTS_PASS nodes='+str(len(expected))+' media='+str(len(media)))
if __name__=='__main__':main()
