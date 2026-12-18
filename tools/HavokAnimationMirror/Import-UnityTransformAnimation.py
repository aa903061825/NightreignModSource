"""Sample exact exported Unity Transform storage and retarget explicit bone pairs.

The source is a hash-pinned VFX_ACTOR_INDEX / VFX_STORE export. No Avatar muscle,
runtime displacement, material control, or gameplay event is inferred. World
rotation deltas are applied to the target's reference frames; target segment
translations/scales stay owned by the actual target skeleton.
"""
import argparse,base64,bisect,gzip,hashlib,json,math,pathlib,subprocess,xml.etree.ElementTree as ET
import numpy as np

def sha(p):return hashlib.sha256(pathlib.Path(p).read_bytes()).hexdigest()
def read(p):return json.loads(pathlib.Path(p).read_text(encoding='utf-8-sig'))
def pin(p):
 path=pathlib.Path(p['path']).resolve()
 if sha(path)!=p['sha256']:raise ValueError('Stale input '+str(path))
 return path
def unpack(p):
 text=pathlib.Path(p).read_text(encoding='utf-8-sig');v,_=json.JSONDecoder().raw_decode(text[text.index('=')+1:].lstrip())
 return json.loads(gzip.decompress(base64.b64decode(v))) if isinstance(v,str) else v
def save(p,v):
 p=pathlib.Path(p);p.parent.mkdir(parents=True,exist_ok=True);p.write_text(json.dumps(v,ensure_ascii=False,indent=2),encoding='utf8')
def qm(a,b):
 a=np.asarray(a);b=np.asarray(b);v=np.cross(a[..., :3],b[..., :3])+a[...,3,None]*b[...,:3]+b[...,3,None]*a[...,:3];w=a[...,3]*b[...,3]-np.sum(a[...,:3]*b[...,:3],axis=-1)
 return np.concatenate((v,w[...,None]),axis=-1)
def qi(q):return np.asarray(q)*[-1,-1,-1,1]
def unit(q):
 q=np.asarray(q,dtype=float);n=np.linalg.norm(q,axis=-1,keepdims=True)
 if not np.isfinite(q).all() or (n<1e-12).any():raise ValueError('Invalid quaternion')
 return q/n
def rotate(q,v):return qm(qm(q,np.concatenate((v,np.zeros((*v.shape[:-1],1))),axis=-1)),qi(q))[...,:3]
def matrix(q):
 q=unit(q);x,y,z,w=[q[...,i] for i in range(4)]
 return np.stack((1-2*y*y-2*z*z,2*x*y-2*z*w,2*x*z+2*y*w,2*x*y+2*z*w,1-2*x*x-2*z*z,2*y*z-2*x*w,2*x*z-2*y*w,2*y*z+2*x*w,1-2*x*x-2*y*y),axis=-1).reshape((*q.shape[:-1],3,3))
def quaternion(m):
 out=[]
 for a in np.asarray(m).reshape((-1,3,3)):
  trace=np.trace(a)
  if trace>0:
   s=math.sqrt(trace+1)*2;q=[(a[2,1]-a[1,2])/s,(a[0,2]-a[2,0])/s,(a[1,0]-a[0,1])/s,.25*s]
  else:
   i=int(np.argmax(np.diag(a)));j=(i+1)%3;k=(i+2)%3;s=math.sqrt(max(0,1+a[i,i]-a[j,j]-a[k,k]))*2;q=[0.,0.,0.,0.];q[i]=.25*s;q[j]=(a[j,i]+a[i,j])/s;q[k]=(a[k,i]+a[i,k])/s;q[3]=(a[k,j]-a[j,k])/s
  out.append(q)
 return unit(np.array(out).reshape((*np.asarray(m).shape[:-2],4)))
def fk(local,parents):
 world=np.zeros_like(local);done=set()
 def one(i):
  if i in done:return
  p=parents[i]
  if p<0:world[:,i]=local[:,i]
  else:
   one(p);world[:,i,:3]=world[:,p,:3]+rotate(world[:,p,3:7],local[:,i,:3]*world[:,p,7:]);world[:,i,3:7]=unit(qm(world[:,p,3:7],local[:,i,3:7]));world[:,i,7:]=world[:,p,7:]*local[:,i,7:]
  done.add(i)
 for i in range(len(parents)):one(i)
 return world
def scalar(c,index,times):
 if index<len(c['streamed']):
  z=c['streamed'][index];keys=z['keys'];out=[];kt=[k[0] for k in keys]
  for t in times:
   i=bisect.bisect_right(kt,t)-1
   if i<0:out.append(z['initial']);continue
   k=keys[i];dt=t-k[0];out.append(((k[1]*dt+k[2])*dt+k[3])*dt+k[4])
  return np.array(out)
 i=index-len(c['streamed']);d=c['dense']
 if i<d['count']:
  frame=np.clip((times-d['begin'])*d['rate'],0,d['frames']-1);lo=np.floor(frame).astype(int);hi=np.minimum(lo+1,d['frames']-1);u=frame-lo
  return c['_dense'][lo,i]*(1-u)+c['_dense'][hi,i]*u
 return np.repeat(c['constant'][i-d['count']],len(times))
def sample_nodes(nodes,motions,clips,times,respect_loop=False):
 rest=np.array([n['position']+n['rotation']+n['scale'] for n in nodes],dtype=float);rest[:,3:7]=unit(rest[:,3:7]);local=np.repeat(rest[None],len(times),axis=0)
 for mo in motions:
  if mo.get('weight',1)!=1 or mo.get('blending_mode',0)!=0 or mo.get('speed',1)!=1:raise ValueError('Only explicit full-weight normal layers at speed1 are supported')
  c=clips[mo['clip_key']];t=c['start']+(np.mod(times,c['duration']) if respect_loop and mo.get('loop') and c['duration'] else np.clip(times,0,c['duration']));seen=set()
  for b in mo['tracks']:
   key=(b['node'],b['attribute'])
   if key in seen:raise ValueError('Duplicate bound Transform '+str(key))
   seen.add(key);v=np.stack([scalar(c,b['scalar']+i,t) for i in range(b['dimension'])],axis=1);i=b['node'];a=b['attribute']
   if not np.isfinite(v).all():raise ValueError('Nonfinite source Transform')
   if a==1 and v.shape[1]==3:local[:,i,:3]=v
   elif a==2 and v.shape[1]==4:local[:,i,3:7]=unit(v)
   elif a==3 and v.shape[1]==3:local[:,i,7:]=v
   elif a==4 and v.shape[1]==3:
    h=np.radians(v)/2;q=[]
    for j in range(3):z=np.zeros((len(v),4));z[:,j]=np.sin(h[:,j]);z[:,3]=np.cos(h[:,j]);q.append(z)
    # Native compiled generic Transform Euler is XYZ: Rz*Ry*Rx.
    local[:,i,3:7]=unit(qm(qm(q[2],q[1]),q[0]))
   else:raise ValueError('Unsupported source Transform attribute/dimension')
 if (local[:,:,7:]<=0).any():raise ValueError('Nonpositive source Transform scale')
 parents=[n['parent'] for n in nodes];return rest,local,fk(local,parents)
def shortest_slerp(a,b,u):
 # Three Quaternion.slerp's shortest-arc and small-angle branches. This is
 # selected preview pose composition, not an inferred Unity transition.
 a=np.asarray(a,dtype=float);b=np.asarray(b,dtype=float);original_b=b.copy();u=np.asarray(u,dtype=float)[...,None]
 dot=np.sum(a*b,axis=-1,keepdims=True);b=np.where(dot<0,-b,b);dot=np.abs(dot)
 small=1-dot*dot<=np.finfo(float).eps;theta=np.arctan2(np.sqrt(np.maximum(0,1-dot*dot)),dot)
 den=np.where(small,1,np.sin(theta));result=np.sin((1-u)*theta)/den*a+np.sin(u*theta)/den*b
 result=np.where(small,unit((1-u)*a+u*b),result)
 return np.where(u==0,a,np.where(u==1,original_b,np.where(dot>=1,a,result)))
def target_skeleton(path):
 root=ET.parse(path).getroot();types={t.get('id'):t.find('name').get('value') for t in root.findall('type')};rows=[o.find('record') for o in root.findall('object') if types[o.get('typeid')]=='hkaSkeleton']
 if len(rows)!=1:raise ValueError('Expected exactly one target skeleton')
 s=rows[0];f=lambda n:s.find(f"field[@name='{n}']")[0];names=[b.find("field[@name='name']")[0].get('value') for b in f('bones')];parents=[int(p.get('value')) for p in f('parentIndices')];rest=[]
 for b in f('referencePose'):
  vec=lambda n:[float(x.get('dec')) for x in b.find(f"field[@name='{n}']")[0]]
  rest.append(vec('translation')[:3]+vec('rotation')+vec('scale')[:3])
 if len(set(names))!=len(names) or len(parents)!=len(names):raise ValueError('Ambiguous target skeleton')
 rest=np.array(rest);rest[:,3:7]=unit(rest[:,3:7]);return names,parents,rest
def retarget(nodes,sourceRest,sourceWorld,names,parents,rest,r):
 pairs=r['mapping'];sourceNames=[n['name'] for n in nodes];B=np.array(r['basis'],dtype=float).reshape(3,3)
 if not np.allclose(B@B.T,np.eye(3),atol=1e-8) or abs(abs(np.linalg.det(B))-1)>1e-8:raise ValueError('Basis must be orthogonal')
 if not pairs or len(set(pairs.values()))!=len(pairs):raise ValueError('Empty/duplicate target mapping')
 ids={}
 for a,b in pairs.items():
  if sourceNames.count(a)!=1 or names.count(b)!=1:raise ValueError('Ambiguous explicit bone pair '+a+' -> '+b)
  ids[names.index(b)]=sourceNames.index(a)
 srcRef=fk(sourceRest[None],[n['parent'] for n in nodes])[0];targetRef=fk(rest[None],parents)[0];frames=len(sourceWorld);out=np.repeat(rest[None],frames,axis=0);world=np.zeros_like(out)
 rotations={ti:quaternion(B@matrix(sourceWorld[:,si,3:7])@matrix(srcRef[si,3:7]).T@B.T@matrix(targetRef[ti,3:7])) for ti,si in ids.items()}
 # NR upper and lower body branch separately below RootPos. A source Hips
 # translation must move that shared root when the caller selects RootPos;
 # applying it only to Pelvis would separate the torso from the legs.
 hip=names.index(r['translationTarget']);srcHip=sourceNames.index(r['translationSource']);scale=float(r['translationScale'])
 if not math.isfinite(scale) or scale<=0:raise ValueError('Positive translation scale required')
 pelvis=targetRef[hip,:3]+(sourceWorld[:,srcHip,:3]-srcRef[srcHip,:3])@B.T*scale
 for i,p in enumerate(parents):
  if p>=i:raise ValueError('Target skeleton parent order unsupported')
  if i in rotations:out[:,i,3:7]=unit(qm(qi(world[:,p,3:7]),rotations[i])) if p>=0 else rotations[i]
  if i==hip:out[:,i,:3]=rotate(qi(world[:,p,3:7]),pelvis-world[:,p,:3])/world[:,p,7:] if p>=0 else pelvis
  if p<0:world[:,i]=out[:,i]
  else:world[:,i,:3]=world[:,p,:3]+rotate(world[:,p,3:7],out[:,i,:3]*world[:,p,7:]);world[:,i,3:7]=unit(qm(world[:,p,3:7],out[:,i,3:7]));world[:,i,7:]=world[:,p,7:]*out[:,i,7:]
 # Preserve source clip timing and target limb lengths. No target IK is guessed.
 error=max(float(np.max(np.abs(matrix(world[:,i,3:7])-matrix(q)))) for i,q in rotations.items())
 return out,world,dict(mappedBones=len(ids),mappedWorldRotationMaxMatrixError=error,translationSource=r['translationSource'],translationTarget=r['translationTarget'],targetSegmentTranslationsPreservedExceptDeclaredRoot=bool(np.array_equal(out[:,[i for i in range(len(names)) if i!=hip],:3],np.repeat(rest[None,[i for i in range(len(names)) if i!=hip],:3],frames,axis=0))),sourceBonePairs=pairs)
def main():
 p=argparse.ArgumentParser();p.add_argument('--request',required=True);a=p.parse_args();r=read(a.request)
 if r.get('schema')!='EldenNR.UnityTransformAnimationImport.v1':raise ValueError('Unsupported schema')
 actorPath=pin(r['actor']);indexPath=pin(r['actorIndex']);actor=unpack(actorPath);index=unpack(indexPath);state=actor['states'][r['stateKey']]
 if state['speed']!=1:raise ValueError('Source state speed unsupported')
 duration=float(r['duration']);fps=int(r['fps']);frames=round(duration*fps)+1
 if not 0<duration<=min(m['duration'] for m in state['motions']) or fps not in range(1,121) or abs((frames-1)/fps-duration)>1e-6:raise ValueError('Duration must be a source-bounded integer frame interval')
 composition=r.get('sourceIdleReturn')
 if composition is not None:
  if not isinstance(composition,dict) or set(composition)!={'skillEndSeconds','blendSeconds','idleStateKey','consumer'}:raise ValueError('Explicit sourceIdleReturn fields required')
  end=float(composition['skillEndSeconds']);blend=float(composition['blendSeconds']);idle=actor['states'][composition['idleStateKey']]
  if not 0<end<duration or not 0<blend<=2 or abs(duration-end-blend)>1e-9 or abs(end*fps-round(end*fps))>1e-9 or idle['layer']!=0 or idle['speed']!=1:raise ValueError('Source Idle return timing/state differs')
  pin(composition['consumer'])
 output=pathlib.Path(r['output']).resolve()
 if output.exists():raise ValueError('Fresh output required')
 times=np.arange(frames,dtype=float)/fps;clips={};records=[];root=pathlib.Path(r['sourceRoot']).resolve()
 needed=list(state['motions'])
 if composition is not None:needed.extend(idle['motions'])
 for w in actor.get('weapons',[]):
  for aa in w['animators']:
   st=aa['states'].get(state['name'])
   if st:needed.append(st)
 for mo in needed:
  key=mo['clip_key']
  if key in clips:continue
  ref=index['clips'][key];cp=(root/ref['script']).resolve()
  if not cp.is_relative_to(root):raise ValueError('Source clip escapes root')
  c=unpack(cp)
  if c['key']!=key or c['source']['sha256']!=ref['source']['sha256']:raise ValueError('Clip identity differs from index')
  d=c['dense'];c['_dense']=np.frombuffer(base64.b64decode(d['data']),dtype='<f4').reshape(d['frames'],d['count']);clips[key]=c
  records.append(dict(key=key,path=str(cp),sha256=sha(cp),native=c['source'],streamed=len(c['streamed']),dense=d['count'],constant=len(c['constant'])))
 srest,slocal,sworld=sample_nodes(actor['nodes'],state['motions'],clips,times)
 if composition is not None:
  _,ilocal,_=sample_nodes(actor['nodes'],idle['motions'],clips,np.maximum(0,times-end),respect_loop=True)
  u=np.clip((times-end)/blend,0,1)[:,None,None];old=slocal.copy()
  slocal[:,:,:3]=old[:,:,:3]*(1-u)+ilocal[:,:,:3]*u;slocal[:,:,7:]=old[:,:,7:]*(1-u)+ilocal[:,:,7:]*u
  slocal[:,:,3:7]=shortest_slerp(old[:,:,3:7],ilocal[:,:,3:7],u[:,:,0])
  # Keep every unblended float exactly as supplied by the original sampler.
  slocal[times<=end]=old[times<=end];sworld=fk(slocal,[n['parent'] for n in actor['nodes']])
 skXml=pin(r['targetSkeletonXml']);sk=pin(r['targetSkeleton']);names,parents,rest=target_skeleton(skXml);local,world,proof=retarget(actor['nodes'],srest,sworld,names,parents,rest,r)
 output.mkdir(parents=True)
 samplePath=output/'player-samples.json';save(samplePath,dict(schema='EldenNR.SampledTransforms.v1',duration=duration,frames=frames,boneIndices=list(range(len(names))),transforms=local.astype('float32').reshape((-1,10)).tolist()))
 sourceFrames=output/'source-world.f32';sourceWorld=sworld.astype('<f4');sourceFrames.write_bytes(sourceWorld.tobytes());targetFrames=output/'target-world.f32';targetFrames.write_bytes(world.astype('<f4').tobytes())
 save(output/'world-frames.json',dict(schema='EldenNR.UnityTargetWorldFrames.v1',frames=frames,fps=fps,duration=duration,layout='frame,bone,t3_q4_s3',sourceBoneNames=[n['name'] for n in actor['nodes']],sourceParents=[n['parent'] for n in actor['nodes']],sourceFile=sourceFrames.name,sourceSha256=sha(sourceFrames),targetBoneNames=names,targetParents=parents,targetFile=targetFrames.name,targetSha256=sha(targetFrames),basis=r['basis']))
 weapons=[]
 for w in actor.get('weapons',[]):
  aa=[a for a in w['animators'] if state['name'] in a['states']]
  if len(aa)!=1:raise ValueError('Weapon state ambiguous')
  ws=aa[0]['states'][state['name']];wr,wl,ww=sample_nodes(w['nodes'],[ws],clips,times);owner=w['owner'];slots=[v for v in owner['attachment']['slot_pair'] if v['slot_usage_from_column_label']=='use']
  if len(slots)!=1 or owner['attachment_status']!='PASS_SOURCE_TABLE_AND_ORIGINAL_NODE':raise ValueError('Weapon attachment unresolved')
  node=actor['bindings'][slots[0]['node_name']];attach=sworld[:,node];ww[:,:,:3]=attach[:,None,:3]+rotate(attach[:,None,3:7],ww[:,:,:3]*attach[:,None,7:]);ww[:,:,3:7]=unit(qm(attach[:,None,3:7],ww[:,:,3:7]));ww[:,:,7:]*=attach[:,None,7:]
  wwPath=output/(w['name']+'-source-world.f32');wwPath.write_bytes(ww.astype('<f4').tobytes());wp=output/(w['name']+'-local-samples.json');save(wp,dict(schema='EldenNR.SampledTransforms.v1',duration=duration,frames=frames,boneIndices=list(range(len(w['nodes']))),transforms=wl.astype('float32').reshape((-1,10)).tolist()))
  weapons.append(dict(name=w['name'],clip=ws,attachment=slots[0]['node_name'],sourceWorldFile=wwPath.name,sourceWorldSha256=sha(wwPath),sampleFile=wp.name,sampleSha256=sha(wp),boneNames=[n['name'] for n in w['nodes']],parents=[n['parent'] for n in w['nodes']],referencePose=wr.tolist(),meshSources=w['meshes']))
 save(output/'weapons.json',dict(frames=frames,fps=fps,layout='frame,bone,t3_q4_s3',weapons=weapons))
 if composition is not None:
  pin(composition['consumer'])
  save(output/'source-idle-composition.json',dict(schema='EldenNR.SourcePreviewIdleComposition.v1',sourceIdleReturn=composition,frames=frames,fps=fps,duration=duration,unblendedSourceFrameRange=[0,round(end*fps)],changedSourceFrameRange=[round(end*fps)+1,frames-1],entryBlendBaked=False,quaternionBlend='shortest-arc Three Quaternion.slerp',sourceRootMotionInferred=False,limits=['Pinned production preview Idle return; not a native Unity transition claim','Actual actor extracted motion must be chosen separately; a pose return must not implicitly return the player to the cast origin','Weapon body visibility and native private return transitions remain separate consumers']))
 for check in [r['actor'],r['actorIndex'],r['targetSkeletonXml'],r['targetSkeleton']]:pin(check)
 if any(sha(q['path'])!=q['sha256'] for q in records):raise ValueError('Source clip changed during sampling')
 save(output/'report.json',dict(status='SOURCE_TRANSFORM_RETARGET_SAMPLING_PASS',actorId=actor['role_id'],stateKey=r['stateKey'],sourceState=state['name'],sourceIdentity=actor['controller_source'],sourceClips=records,frames=frames,fps=fps,duration=duration,proof=proof,sourceUnresolved=[dict(layer=m['layer'],count=len(m['unresolved']),bindings=m['unresolved']) for m in state['motions']],limits=['Explicit mapped skeletal world rotation deltas with target reference proportions','Unmapped target transforms retain target reference pose','Source auxiliary cloth and non-Transform material/facial controls are recorded but not claimed as native target animation','Source runtime TranslateBehavior/IK/blending excluded; no root displacement inferred','Native gameplay consumption still requires private TAE/Behavior/HKS and game testing']))
 print('SOURCE_TRANSFORM_RETARGET_SAMPLING_PASS',frames,len(names),len(weapons))
if __name__=='__main__':main()
